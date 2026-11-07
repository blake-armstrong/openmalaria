/* This file is part of OpenMalaria.
 * 
 * Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
 * Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
 * Copyright (C) 2020-2026 University of Basel
 * Copyright (C) 2025-2026 The Kids Research Institute Australia
 *
 * OpenMalaria is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

// Note: this file is included by exactly one source (InterventionManager.cpp)
// and contains definitions as well as declarations.

// The includes here are more for documentation than required.
#include "core/Global.h"
#include "core/util/errors.h"
#include "components/clinical/ClinicalModel.h"
#include "components/clinical/CMDecisionTree.h"
#include "core/config/entomology.h"
#include "core/config/health_system.h"
#include "core/config/interventions.h"
#include "components/host/Population.h"
#include "components/transmission/TransmissionModel.h"
#include "components/transmission/VectorModel.h"
#include "components/transmission/PerHost.h"
#include "core/util/random.h"
#include "core/util/logging.h"
#include "core/util/errors.h"
#include <format>
#include <map>
#include <span>

#include <utility>

#include "core/util/SpeciesIndexChecker.h"
#include "components/host/Human.h"
#include "components/interventions/intervention_host.h"

namespace OM::interventions {

using Host::Human;

struct ByDeployTime; // forward decl for friend

// ———  TimedDeployment and derivatives  ———

/** Interface for timed deployment of an intervention. */
class TimedDeployment {
public:
    /// Create, passing time of deployment
    TimedDeployment(SimTime deploy_date, const Clock& clock) : date(deploy_date), sim_clock(&clock) {
        if (deploy_date < clock.start_date()) {
            throw util::XmlScenarioError("timed intervention deployment: may not be negative");
        } else if (deploy_date >= clock.end_date()) {
            logging::warn("Warning: timed intervention deployment at date {} happens after last survey", deploy_date);
        }
    }
    virtual ~TimedDeployment() = default;

    virtual void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) = 0;

    virtual void print_details(std::ostream& out) const = 0;

    // Read access required in this file; don't really need protection:
    SimTime date = Sim::never();

protected:
    const Clock& clock() const { return *sim_clock; }

private:
    const Clock* sim_clock;
};

class DummyTimedDeployment : public TimedDeployment {
public:
    explicit DummyTimedDeployment(const Clock& clock) : TimedDeployment(clock.start_date() /* hack */, clock) {
        // TimedDeployment's ctor checks that the deployment time-step is
        // within the intervention period. We want this time to be after the
        // last time-step, so set the time here after TimedDeployment's ctor
        // check has been done (hacky).
        date = Sim::future();
    }
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {}
    void print_details(std::ostream& out) const override { out << "Dummy"; }
};

class TimedChangeHSDeployment : public TimedDeployment {
public:
    TimedChangeHSDeployment(SimTime date, config::HealthSystem hs, Clinical::ClinicalParams& clinical,
                            Clinical::DecisionTreeLibrary& decision_trees, WithinHost::WithinHostModel& within_host,
                            const InterventionManager& interventions, const Clock& clock,
                            const util::CommandLineOptions& command_line)
        : TimedDeployment(date, clock), new_hs(std::make_unique<config::HealthSystem>(std::move(hs))),
          clinical(&clinical), decision_trees(&decision_trees), within_host(&within_host),
          interventions(&interventions), command_line(&command_line) {}
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        clinical->set_health_system(*new_hs, *decision_trees, *within_host, *interventions, clock(), *command_line);
        new_hs.reset();
    }
    void print_details(std::ostream& out) const override { out << "ChangeHS"; }
    const config::HealthSystem& health_system() const { return *new_hs; }

private:
    std::unique_ptr<config::HealthSystem> new_hs;
    Clinical::ClinicalParams* clinical;
    Clinical::DecisionTreeLibrary* decision_trees;
    WithinHost::WithinHostModel* within_host;
    const InterventionManager* interventions;
    const util::CommandLineOptions* command_line;
};

class TimedChangeEIRDeployment : public TimedDeployment {
public:
    TimedChangeEIRDeployment(SimTime date, config::NonVector nv, const Clock& clock)
        : TimedDeployment(date, clock), new_eir(std::make_unique<config::NonVector>(std::move(nv))) {}
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        transmission.change_eir_intervention(*new_eir);
        new_eir.reset();
    }
    void print_details(std::ostream& out) const override { out << "ChangeEIR"; }

private:
    std::unique_ptr<config::NonVector> new_eir;
};

class TimedUninfectVectorsDeployment : public TimedDeployment {
public:
    TimedUninfectVectorsDeployment(SimTime date, const Clock& clock) : TimedDeployment(date, clock) {}
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        transmission.uninfect_vectors();
    }
    void print_details(std::ostream& out) const override { out << "UninfectVectors"; }
};

void VaccineLimits::set(const config::Deployment& deploy) {
    if (deploy.vacc_min_prev_doses.has_value()) {
        const int v = *deploy.vacc_min_prev_doses;
        if (v < 0)
            throw util::XmlScenarioError("vaccMinPrevDoses: min value is 0");
        min_prev_doses = v;
    }
    if (deploy.vacc_max_cum_doses.has_value()) {
        const int v = *deploy.vacc_max_cum_doses;
        if (v < 0)
            throw util::XmlScenarioError("vaccMaxCumDoses: min value is 0");
        max_cum_doses = v;
    }
}

/// Base class for TimedHumanDeployment and ContinuousHumanDeployment
class HumanDeploymentBase {
protected:
    /**
     * @param deploy description of the deployment
     * @param intervention The intervention to deploy (list of components)
     * @param subPop Either ComponentId::wholePop() or a sub-population to which deployment is restricted
     * @param complement Whether to take the complement of the sub-population
     *  to which deployment will be restricted
     */
    HumanDeploymentBase(const config::Deployment& deploy, std::shared_ptr<const HumanIntervention> intervention,
                        ComponentId sub_pop, bool complement, const Transmission::PerHostParams& per_host_params)
        : coverage(deploy.coverage), sub_pop(sub_pop), complement(complement), intervention(std::move(intervention)),
          host_params(&per_host_params) {
        if (!(coverage >= 0.0 && coverage <= 1.0)) {
            throw util::XmlScenarioError("intervention deployment coverage must be in range [0,1]");
        }
        // If coverageCorr or coverageVar is present, then the user is asking for the copula
        if (deploy.coverage_corr.has_value() || deploy.coverage_var.has_value()) {
            if (!(deploy.coverage_corr.has_value() && deploy.coverage_var.has_value()))
                throw util::XmlScenarioError("[Gaussian copula]: both coverageCorr and coverageVar must be present");

            if (*deploy.coverage_var < 0)
                throw util::XmlScenarioError("[Gaussian copula]: negative variance is not allowed");

            // if variance is 0, then no copula and fall back to probability = coverage
            if (*deploy.coverage_var > 0) {
                coverage_corr = *deploy.coverage_corr;
                coverage_var = *deploy.coverage_var;
                copula = true;
            }
        }

        vacc_limits.set(deploy);
    }

    inline void deploy_to_human(InterventionHost& host, mon::DeployMethod method) const {
        intervention->deploy(host, method, vacc_limits);
    }

    bool copula = false;
    double coverage; // proportion coverage within group meeting above restrictions
    double coverage_corr = 0.0, coverage_var = 0.0;
    VaccineLimits vacc_limits;
    ComponentId sub_pop; // ComponentId::wholePop() if deployment is not restricted to a sub-population
    bool complement;
    std::shared_ptr<const HumanIntervention> intervention;

    const Transmission::PerHostParams& per_host_params() const { return *host_params; }

private:
    const Transmission::PerHostParams* host_params;
};

/// Timed deployment of human-specific interventions
class TimedHumanDeployment : public TimedDeployment, protected HumanDeploymentBase {
public:
    /** 
     * @param date Time of deployment
     * @param mass the age range and compliance
     * (proportion of eligible individuals who receive the intervention).
     * @param intervention The HumanIntervention to deploy.
     * @param subPop Either ComponentId::wholePop() or a sub-population to which deployment is restricted
     */
    TimedHumanDeployment(SimTime date, const config::MassDeployment& mass,
                         std::shared_ptr<const HumanIntervention> intervention, ComponentId sub_pop, bool complement,
                         const Transmission::PerHostParams& per_host_params, const Clock& clock)
        : TimedDeployment(date, clock),
          HumanDeploymentBase(mass, std::move(intervention), sub_pop, complement, per_host_params),
          min_age(clock.from_years_n(mass.min_age)), max_age(Sim::future()) {
        if (mass.max_age.has_value())
            max_age = clock.from_years_n(*mass.max_age);

        if (min_age < Sim::zero() || max_age < min_age)
            throw util::XmlScenarioError("timed intervention must have 0 <= minAge <= maxAge");

        if (mass.max_availability.has_value())
            max_availability = *mass.max_availability;

        if (mass.min_availability.has_value())
            min_availability = *mass.min_availability;

        if (min_availability < Sim::zero() || max_availability < min_availability)
            throw util::XmlScenarioError("timed intervention must have 0 <= minAvailability <= maxAvailability <= 100");
    }

    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        const SimTime now = clock().now();
        for (Human& human : population) {
            InterventionHost& host = human;
            const SimTime age = host.age(now);
            if (age >= min_age && age < max_age) {
                const std::span<const double> ento_availability = host.ento_availability();
                double availability = 0.0;
                for (size_t i = 0; i < per_host_params().num_species(); ++i)
                    availability += ento_availability[i];

                double probability = coverage;

                if (copula && coverage > 0) {
                    try {
                        // Beta distribution for intervention (Beta distributed)
                        const double beta_mean = coverage;    // Assuming this value is given
                        const double beta_var = coverage_var; // Given as well
                        const double alpha = ((1.0 - beta_mean) / beta_var - 1.0 / beta_mean) * (beta_mean * beta_mean);
                        const double beta = alpha * (1.0 / beta_mean - 1.0);

                        if (per_host_params().num_species() > 1)
                            throw std::runtime_error("only supports one mosquito species");

                        const double ux =
                            per_host_params().get(0).ento_availability->cdf(host.ento_availability_raw()[0]);
                        if (ux < 1) {
                            const double xx = gsl_cdf_ugaussian_Pinv(ux); // Unit interval to Normal

                            // Apply the Gaussian copula transformation for correlation
                            const ComponentId cid = sub_pop;

                            /** host.rng().gauss(0.0, 1.0) is calculated once per component and per human. Re-deployment of
                             * the same component on the same human must use the same gaussian sample. Therefore we store
                             * this value in the human the first time it is calculated. */
                            double g = 0.0;
                            std::map<ComponentId, double>& copula_samples = host.copula_gaussian_samples();
                            const auto it = copula_samples.find(cid);
                            if (it != copula_samples.end())
                                g = it->second;
                            else {
                                g = host.rng().gauss(0.0, 1.0);
                                copula_samples[cid] = g;
                            }
                            const double yy = coverage_corr * xx + g * sqrt(1 - coverage_corr * coverage_corr);

                            // Transform back to unit interval
                            const double uy = gsl_cdf_ugaussian_P(yy);

                            if (alpha < 0 || beta < 0)
                                throw std::runtime_error("resulting alpha and beta parameters must be positive");

                            // Get the final probability from Beta distribution
                            probability = gsl_cdf_beta_Pinv(uy, alpha, beta);
                        } else // Gamma with CV=0
                            probability = host.rng().beta(alpha, beta);
                    } catch (const std::exception& e) {
                        throw std::runtime_error(
                            std::format("[Gaussian copula]: computing correlated intervention probability using "
                                        "Gaussian copula and Beta distribution: {}. Possible reason: coverage might be "
                                        "too high and/or population size might be too small.",
                                        e.what()));
                    }
                }

                if (availability >= per_host_params().ento_availability_percentile(min_availability) &&
                    availability <= per_host_params().ento_availability_percentile(max_availability)) {
                    if (sub_pop == ComponentId::whole_pop() || (host.is_in_sub_pop(sub_pop) != complement)) {
                        if (host.rng().bernoulli(probability)) {
                            deploy_to_human(host, mon::DeployMethod::Timed);
                        }
                    }
                }
            }
        }
    }

    void print_details(std::ostream& out) const override {
        out << "Human:" << std::endl;
        out << "\tage: " << Sim::in_years(min_age) << "y\tmax age: " << Sim::in_years(max_age) << "y\tsubpop: ";
        if (sub_pop == ComponentId::whole_pop())
            out << "whole";
        else
            out << sub_pop.id;
        out << "\tcomplement: " << complement << "\tcoverage: " << coverage << "\t";
        intervention->print_details(out);
    }

protected:
    // restrictions on deployment
    SimTime min_age, max_age;
    SimTime min_availability{0}, max_availability{100};
};

/// Timed deployment of human-specific interventions in cumulative mode
class TimedCumulativeHumanDeployment : public TimedHumanDeployment {
public:
    /** 
     * @param date Time of deployment
     * @param mass the age range and compliance
     * (proportion of eligible individuals who receive the intervention).
     * @param intervention The HumanIntervention to deploy.
     * @param subPop Either ComponentId::wholePop() or a sub-population to which deployment is restricted
     * @param cumCuvId Id of component to test coverage for
     */
    TimedCumulativeHumanDeployment(SimTime date, const config::MassDeployment& mass,
                                   std::shared_ptr<const HumanIntervention> intervention, ComponentId sub_pop,
                                   bool complement, ComponentId cum_cuv_id,
                                   const Transmission::PerHostParams& per_host_params, const Clock& clock)
        : TimedHumanDeployment(date, mass, std::move(intervention), sub_pop, complement, per_host_params, clock),
          cum_cov_ind(cum_cuv_id) {}

    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        // Cumulative case: bring target group's coverage up to target coverage
        std::vector<InterventionHost*> unprotected;
        size_t total = 0; // number of humans within age bound and optionally subPop
        const SimTime now = clock().now();
        for (Host::Human& human : population) {
            InterventionHost& host = human;
            const SimTime age = host.age(now);
            if (age >= min_age && age < max_age) {
                const std::span<const double> ento_availability = host.ento_availability();
                double availability = 0.0;
                for (size_t i = 0; i < per_host_params().num_species(); ++i)
                    availability += ento_availability[i];
                if (availability >= per_host_params().ento_availability_percentile(min_availability) &&
                    availability <= per_host_params().ento_availability_percentile(max_availability)) {
                    if (sub_pop == ComponentId::whole_pop() || (host.is_in_sub_pop(sub_pop) != complement)) {
                        total += 1;
                        if (!host.is_in_sub_pop(cum_cov_ind))
                            unprotected.push_back(&host);
                    }
                }
            }
        }

        if (total == 0)
            return; // no humans to deploy to; avoid divide by zero
        const double prop_protected = static_cast<double>(total - unprotected.size()) / static_cast<double>(total);
        if (prop_protected < coverage) {
            // Proportion propProtected are already covered, so need to
            // additionally cover the proportion (coverage - propProtected),
            // selected from the list unprotected.
            const double additional_coverage = (coverage - prop_protected) / (1.0 - prop_protected);
            logging::debug("cum deployment: prop protected {:g}; additionalCoverage {:g}; total {}", prop_protected,
                           additional_coverage, total);
            for (InterventionHost* host : unprotected) {
                if (host->rng().uniform_01() < additional_coverage) {
                    deploy_to_human(*host, mon::DeployMethod::Timed);
                }
            }
        }
    }

protected:
    ComponentId cum_cov_ind;
};

class TimedVectorDeployment : public TimedDeployment {
public:
    TimedVectorDeployment(SimTime date, size_t instance, const Clock& clock)
        : TimedDeployment(date, clock), inst(instance) {}
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model)
            vector_model->deploy_vector_pop_interv(inst);
    }
    void print_details(std::ostream& out) const override { out << "Vector"; }

private:
    size_t inst;
};

class TimedTrapDeployment : public TimedDeployment {
public:
    TimedTrapDeployment(SimTime date, size_t instance, double ratio, SimTime lifespan, const Clock& clock)
        : TimedDeployment(date, clock), inst(instance), ratio(ratio), lifespan(lifespan) {}
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            const double number = static_cast<double>(population.size()) * ratio;
            vector_model->deploy_vector_trap(inst, number, lifespan);
        }
    }
    void print_details(std::ostream& out) const override {
        out << "VectorTrap:" << std::endl;
        out << "\tratio: " << ratio << "\tlifespan: " << lifespan;
    }

private:
    size_t inst;
    double ratio;
    SimTime lifespan = Sim::never();
};

class TimedNonHumanHostsDeployment : public TimedDeployment {
public:
    TimedNonHumanHostsDeployment(SimTime date, size_t instance, const std::string& interv_name,
                                 const std::vector<config::NonHumanHostsSpeciesModification>& list,
                                 const config::DecayFunction& decay_config,
                                 Transmission::TransmissionModel& transmission, const Clock& clock,
                                 const util::CommandLineOptions& command_line)
        : TimedDeployment(date, clock), instance(instance), interv_name(interv_name) {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            util::SpeciesIndexChecker checker(interv_name, vector_model->species_index);
            for (const config::NonHumanHostsSpeciesModification& anoph : list) {
                const std::string& mosq_name = anoph.mosquito;
                const size_t i = checker.get_index(mosq_name);

                Transmission::Anopheles::AnophelesModel* anoph_model = vector_model->species[i].get();

                if (anoph_model->reduce_nhh_availability[interv_name].size() <= instance)
                    anoph_model->reduce_nhh_availability[interv_name].resize(instance + 1);
                if (anoph_model->reduce_p_b_i[interv_name].size() <= instance)
                    anoph_model->reduce_p_b_i[interv_name].resize(instance + 1);
                if (anoph_model->reduce_p_c_i[interv_name].size() <= instance)
                    anoph_model->reduce_p_c_i[interv_name].resize(instance + 1);
                if (anoph_model->reduce_p_d_i[interv_name].size() <= instance)
                    anoph_model->reduce_p_d_i[interv_name].resize(instance + 1);
                if (anoph_model->reduce_fecundity[interv_name].size() <= instance)
                    anoph_model->reduce_fecundity[interv_name].resize(instance + 1);

                if (anoph.availability_reduction.has_value()) {
                    const double initial = *anoph.availability_reduction;
                    if (initial > 1.0)
                        throw util::XmlScenarioError("availabilityReduction intervention: initial effect must be <= 1");
                    anoph_model->reduce_nhh_availability[interv_name][instance].set(
                        initial, decay_config, "availabilityReduction", clock, command_line);
                }
                if (anoph.preprandial_killing_effect.has_value()) {
                    const double initial = *anoph.preprandial_killing_effect;
                    if (initial < 0 || initial > 1)
                        throw util::XmlScenarioError(
                            "PreprandialKillingEffect intervention: initial effect must be between 0 and 1");
                    anoph_model->reduce_p_b_i[interv_name][instance].set(initial, decay_config, "reduceP_B_I", clock,
                                                                         command_line);
                }
                if (anoph.postprandial_killing_effect.has_value()) {
                    const double initial = *anoph.postprandial_killing_effect;
                    if (initial < 0 || initial > 1)
                        throw util::XmlScenarioError(
                            "PostprandialKillingEffect intervention: initial effect must be between 0 and 1");
                    anoph_model->reduce_p_c_i[interv_name][instance].set(initial, decay_config, "reduceP_C_I", clock,
                                                                         command_line);
                }
                if (anoph.resting_killing_effect.has_value()) {
                    const double initial = *anoph.resting_killing_effect;
                    if (initial < 0 || initial > 1)
                        throw util::XmlScenarioError(
                            "RestingKillingEffect intervention: initial effect must be be between 0 and 1");
                    anoph_model->reduce_p_d_i[interv_name][instance].set(initial, decay_config, "reduceP_D_I", clock,
                                                                         command_line);
                }
                if (anoph.fecundity_reduction.has_value()) {
                    const double initial = *anoph.fecundity_reduction;
                    if (initial < 0 || initial > 1)
                        throw util::XmlScenarioError(
                            "FecundityReduction intervention: initial effect must be be between 0 and 1");
                    anoph_model->reduce_fecundity[interv_name][instance].set(initial, decay_config, "reduceFecundity",
                                                                             clock, command_line);
                }
            }
            checker.check_none_missed();
        }
    }
    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            const SimTime now = clock().now();
            for (size_t i = 0; i < vector_model->species_index.size(); ++i) {
                Transmission::Anopheles::AnophelesModel* anoph_model = vector_model->species[i].get();

                if (anoph_model->nhh_instances.count(interv_name) == 0)
                    throw util::XmlScenarioError("non human hosts type " + interv_name +
                                                 " not deployed during non human hosts intervention deployment");

                anoph_model->reduce_nhh_availability[interv_name][instance].deploy(vector_model->rng, now);
                anoph_model->reduce_p_b_i[interv_name][instance].deploy(vector_model->rng, now);
                anoph_model->reduce_p_c_i[interv_name][instance].deploy(vector_model->rng, now);
                anoph_model->reduce_p_d_i[interv_name][instance].deploy(vector_model->rng, now);
                anoph_model->reduce_fecundity[interv_name][instance].deploy(vector_model->rng, now);
            }
        }
    }
    void print_details(std::ostream& out) const override { out << "NonHumanHosts(" << interv_name << ")"; }

private:
    size_t instance;
    std::string interv_name;
};

constexpr const char* VecModeErr =
    "vector interventions can only be used in dynamic transmission mode (mode=\"dynamic\")";

class TimedAddNonHumanHostsDeployment : public TimedDeployment {
public:
    TimedAddNonHumanHostsDeployment(SimTime date, const std::string& interv_name, SimTime lifespan,
                                    const std::vector<config::NonHumanHostsSpecies>& list,
                                    Transmission::TransmissionModel& transmission,
                                    const Transmission::PerHostParams& per_host_params, const Clock& clock)
        : TimedDeployment(date, clock), interv_name(interv_name), lifespan(lifespan),
          per_host_params(&per_host_params) {
        Transmission::VectorModel const* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            util::SpeciesIndexChecker checker(interv_name, vector_model->species_index);
            for (const config::NonHumanHostsSpecies& anoph : list) {
                const std::string& mosq_name = anoph.mosquito;
                checker.get_index(mosq_name);

                NhhParamsInterv nhh{};
                nhh.mosq_relative_availability_human = anoph.mosq_relative_availability_human;
                nhh.mosq_prob_biting = anoph.mosq_prob_biting;
                nhh.mosq_prob_finding_rest_site = anoph.mosq_prob_find_rest_site;
                nhh.mosq_prob_resting = anoph.mosq_prob_resting;
                nhh.host_fecundity_factor = anoph.host_fecundity_factor;
                nhh_params[mosq_name] = nhh;
            }
            checker.check_none_missed();
        }
    }

    void deploy(std::vector<Host::Human>& population, Transmission::TransmissionModel& transmission) override {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            const auto pop_size = static_cast<double>(population.size());
            if (vector_model->intervention_mode != Transmission::SimulationMode::DynamicEir) {
                throw util::XmlScenarioError(VecModeErr);
            }
            for (size_t i = 0; i < vector_model->species_index.size(); ++i) {
                Transmission::Anopheles::AnophelesModel* anoph_model = vector_model->species[i].get();

                if (anoph_model->nhh_instances.count(interv_name) != 0)
                    throw util::XmlScenarioError("non human hosts type " + interv_name +
                                                 " already deployed during non human hosts deployment");

                const NhhParamsInterv& p = nhh_params[anoph_model->mosq.name];
                const double adult_avail = per_host_params->get(i).ento_availability->mean();
                const double avail_i = per_host_params->get(i).ento_availability_factor * pop_size * adult_avail *
                                       p.mosq_relative_availability_human;
                Transmission::Anopheles::Nhh nhh;

                nhh.avail_i = avail_i;
                nhh.p_b_i = p.mosq_prob_biting;
                nhh.p_c_i = p.mosq_prob_finding_rest_site;
                nhh.p_d_i = p.mosq_prob_resting;
                nhh.rel_fecundity = p.host_fecundity_factor;
                nhh.expiry = clock().now() + lifespan;

                // add the nhh to the active nhh instances
                anoph_model->nhh_instances[interv_name] = nhh;
            }
        }
    }
    void print_details(std::ostream& out) const override {
        out << "AddNonHumanHosts(" << interv_name << "):" << std::endl;
        out << "\tlifespan: " << lifespan;
    }

private:
    struct NhhParamsInterv {
        double mosq_relative_availability_human;
        double mosq_prob_biting;
        double mosq_prob_finding_rest_site;
        double mosq_prob_resting;
        double host_fecundity_factor;
    };
    std::string interv_name;
    SimTime lifespan = Sim::never();
    std::map<std::string, NhhParamsInterv> nhh_params;
    const Transmission::PerHostParams* per_host_params;
};

// ———  ContinuousHumanDeployment  ———

/** Interface for continuous deployment of an intervention. */
class ContinuousHumanDeployment : protected HumanDeploymentBase {
public:
    /// Create, passing deployment age
    ContinuousHumanDeployment(SimTime begin, SimTime end, const config::ContinuousDeployment& elt,
                              std::shared_ptr<const HumanIntervention> intervention, ComponentId sub_pop,
                              bool complement, const Transmission::PerHostParams& per_host_params, const Clock& clock)
        : HumanDeploymentBase(elt, std::move(intervention), sub_pop, complement, per_host_params), begin(begin),
          end(end), deploy_age(clock.from_years_n(elt.target_age_yrs)), sim_clock(&clock) {
        if (begin < clock.start_date() || end < begin) {
            throw util::XmlScenarioError("continuous intervention must have startDate <= begin <= end");
        }
        if (deploy_age <= Sim::zero()) {
            throw util::XmlScenarioError(
                std::format("continuous intervention with target age {:g} years corresponds to time step {}; must be "
                            "at least 1.",
                            elt.target_age_yrs, clock.in_steps(deploy_age)));
        }
        if (deploy_age > clock.max_human_age()) {
            std::ostringstream msg;
            msg << "continuous intervention must have target age no greater than ";
            msg << Sim::in_years(clock.max_human_age());
            throw util::XmlScenarioError(msg.str());
        }
        if (elt.max_availability.has_value())
            max_availability = *elt.max_availability;

        if (elt.min_availability.has_value())
            min_availability = *elt.min_availability;

        if (min_availability < Sim::zero() || max_availability < min_availability)
            throw util::XmlScenarioError("timed intervention must have 0 <= minAvailability <= maxAvailability <= 100");
    }

    /** Apply filters and potentially deploy.
     * 
     * @returns false iff this deployment (and thus all later ones in the
     *  ordered list) happens in the future. */
    bool filter_and_deploy(InterventionHost& host) const {
        const SimTime age = host.age(clock().now());
        if (deploy_age > age) {
            // stop processing continuous deployments for this
            // human for now because remaining ones happen in the future
            return false;
        } else if (deploy_age == age) {
            const std::span<const double> ento_availability_raw = host.ento_availability_raw();
            double availability = 0.0;
            for (size_t i = 0; i < per_host_params().num_species(); ++i)
                availability += ento_availability_raw[i];

            if (availability >= per_host_params().ento_availability_percentile(min_availability) &&
                availability <= per_host_params().ento_availability_percentile(max_availability)) {
                auto now = clock().interv_date();
                if (begin <= now && now < end &&
                    (sub_pop == ComponentId::whole_pop() || (host.is_in_sub_pop(sub_pop) != complement)) &&
                    host.rng().uniform_01() < coverage) // RNG call should be last test
                {
                    deploy_to_human(host, mon::DeployMethod::Cts);
                }
            }
        } //else: for some reason, a deployment age was missed; ignore it
        return true;
    }

    inline void print_details(std::ostream& out) const {
        out << "Human:" << std::endl;
        out << "\tbegin: " << begin << "\tend: ";
        if (end == Sim::future())
            out << "(none)";
        else
            out << end;
        out << "\tdeployAge: " << Sim::in_years(deploy_age) << "y\tsubpop: ";
        if (sub_pop == ComponentId::whole_pop())
            out << "whole";
        else
            out << sub_pop.id;
        out << "\tcomplement: " << complement << "\tcoverage: " << coverage << "\t";
        intervention->print_details(out);
    }

protected:
    SimTime begin, end; // first time step active and first time step no-longer active
    SimTime deploy_age = Sim::never();
    SimTime min_availability{0}, max_availability{100};

    friend ByDeployTime;

private:
    const Clock& clock() const { return *sim_clock; }

    const Clock* sim_clock;
};

struct ByDeployTime {
    bool operator()(const std::unique_ptr<TimedDeployment>& a, const std::unique_ptr<TimedDeployment>& b) const {
        return a->date < b->date;
    }

    bool operator()(const ContinuousHumanDeployment& a, const ContinuousHumanDeployment& b) const {
        return a.deploy_age < b.deploy_age;
    }
};

}
