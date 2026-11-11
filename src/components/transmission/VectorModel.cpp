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

#include "components/transmission/VectorModel.h"
#include "components/host/Population.h"
#include "components/within_host/WHInterface.h"
#include "core/monitoring/cts_columns.h"
#include "core/util/vectors.h"
#include "core/util/ModelOptions.h"
#include "core/util/SpeciesIndexChecker.h"
#include "components/transmission/anopheles/SimpleMPDAnophelesModel.h"

#include <fstream>
#include <map>
#include <cmath>
#include <set>

namespace OM::Transmission {
using namespace OM::util;
using Anopheles::AnophelesModel;
using Anopheles::SimpleMPDAnophelesModel;

const std::string& reverse_lookup(const std::map<std::string, size_t>& m, size_t i) {
    for (const auto& it : m) {
        if (it.second == i)
            return it.first;
    }
    throw TRACED_EXCEPTION_DEFAULT("reverseLookup: key not found"); // shouldn't ever happen
}

VectorModel::VectorModel(std::vector<double> init_eir, int intervention_mode,
                         std::vector<std::unique_ptr<Anopheles::AnophelesModel>> species_list,
                         std::vector<std::unique_ptr<Anopheles::EmergenceRateEstimator>> emergence_rate_estimators_list,
                         std::map<std::string, size_t> species_index_list, int population_size,
                         util::MasterRng& transmission_rng, size_t n_genotypes, SimTime adult_age,
                         bool vaccine_genotype, const Clock& clock, mon::CtsColumns& continuous)
    : TransmissionModel(std::move(init_eir), intervention_mode, n_genotypes, adult_age, vaccine_genotype, clock,
                        continuous),
      rng(transmission_rng), quinquennial_kappa(5 * clock.steps_per_year(), 0.0), species(std::move(species_list)),
      emergence_rate_estimators(std::move(emergence_rate_estimators_list)),
      species_index(std::move(species_index_list)), opt_vaccine_genotype(vaccine_genotype) {
    // set VACCINE_GENOTYPE option

    // Calculate total annual EIR
    annual_eir = vectors::sum(initialisation_eir);

    const auto add_species_column = [this, &continuous](const std::string& name, const std::string& title,
                                                        double (*value)(const AnophelesModel&)) {
        continuous.add_column(name, species_titles(title), [this, value](mon::CtsValues& row) {
            for (size_t i = 0; i < species_index.size(); ++i)
                row.emplace_back(value(*species[i]));
        });
    };
    add_species_column("N_v0", "N_v0", [](const AnophelesModel& s) { return s.get_last_n_v0(); });
    add_species_column("P_A", "P_A", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PA); });
    add_species_column("P_Amu", "P_Amu", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PAmu); });
    add_species_column("P_A1", "P_A1", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PA1); });
    add_species_column("P_Ah", "P_Ah", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PAh); });
    add_species_column("P_df", "P_df", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PDF); });
    add_species_column("P_dif", "P_dif", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::PDIF); });
    add_species_column("N_v", "N_v", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::NV); });
    add_species_column("O_v", "O_v", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::OV); });
    add_species_column("S_v", "S_v", [](const AnophelesModel& s) { return s.get_last_vec_stat(Anopheles::SV); });
    add_species_column("resource availability", "res avail",
                       [](const AnophelesModel& s) { return s.get_res_availability(); });
    add_species_column("resource requirements", "res req",
                       [](const AnophelesModel& s) { return s.get_res_requirements(); });
}

VectorModel::~VectorModel() = default;

std::vector<std::string> VectorModel::species_titles(const std::string& title) const {
    std::vector<std::string> titles;
    titles.reserve(species.size());
    for (size_t i = 0; i < species.size(); ++i)
        titles.push_back(title + "(" + reverse_lookup(species_index, i) + ")");
    return titles;
}

void VectorModel::register_population_columns(mon::CtsColumns& columns, const std::vector<Host::Human>& population) {
    const auto add_mean_column = [this, &columns, &population](const std::string& name, const std::string& title,
                                                               auto value) {
        columns.add_column(name, species_titles(title), [this, &population, value](mon::CtsValues& row) {
            const SimTime now = clock().now();
            for (size_t i = 0; i < species_index.size(); ++i) {
                double total = 0.0;
                for (const Host::Human& human : population)
                    total += value(human.per_host_transmission, i, Sim::in_years(human.age(now)), now);
                row.emplace_back(total / static_cast<double>(population.size()));
            }
        });
    };
    add_mean_column("alpha", "alpha_i", [](const PerHost& host, size_t i, double age_years, SimTime now) {
        return host.ento_availability_full(i, age_years, now);
    });
    add_mean_column("P_B", "P_B",
                    [](const PerHost& host, size_t i, double, SimTime now) { return host.prob_mosq_biting(i, now); });
    add_mean_column("P_C*P_D", "P_C*P_D",
                    [](const PerHost& host, size_t i, double, SimTime now) { return host.prob_mosq_resting(i, now); });
}

void VectorModel::init2(const std::vector<Host::Human>& population) {
    const SimTime now = clock().now();
    double sum_relative_availability = 0.0;
    for (const Host::Human& human : population) {
        sum_relative_availability +=
            human.per_host_transmission.relative_availability_age(Sim::in_years(human.age(now)));
    }
    const int pop_size = static_cast<int>(population.size());
    // value should be unimportant when no humans are available, though inf/nan is not acceptable
    if (pop_size > 0) {
        mean_avail = sum_relative_availability / pop_size; // mean-rel-avail
    }

    for (size_t i = 0; i < species_index.size(); ++i) {
        double sum_avail = 0.0;
        double sigma_f = 0.0;
        double sigma_df = 0.0;
        double sigma_dff = 0.0;

        for (const Host::Human& human : population) {
            const OM::Transmission::PerHost& host = human.per_host_transmission;
            double prod = host.ento_availability_full(i, Sim::in_years(human.age(now)), now);
            sum_avail += prod;
            prod *= host.prob_mosq_biting(i, now);
            sigma_f += prod;
            sigma_df += prod * host.prob_mosq_resting(i, now);
            sigma_dff += prod * host.prob_mosq_resting(i, now) * host.rel_mosq_fecundity(i, now);
        }

        species[i]->init2(static_cast<int>(population.size()), mean_avail, sum_avail, sigma_f, sigma_df, sigma_dff);
    }
    simulation_mode = ForcedEir; // now we should be ready to start
}

void VectorModel::init_vector_interv(const config::VectorIntervention& intervention, size_t instance,
                                     const Clock& clock) {
    SpeciesIndexChecker checker(intervention.name, species_index);
    for (const config::VectorSpeciesIntervention& anoph : intervention.anopheles) {
        species[checker.get_index(anoph.mosquito)]->init_vector_interv(anoph, instance, clock);
    }
    checker.check_none_missed();
}
void VectorModel::init_vector_trap(const config::VectorTrap& trap, size_t instance, const Clock& clock) {
    std::stringstream name_ss;
    if (trap.name.has_value())
        name_ss << *trap.name;
    else
        name_ss << "vector trap intervention " << (instance + 1);
    const std::string name = name_ss.str();
    SpeciesIndexChecker checker(name, species_index);
    for (const config::VectorTrapSpecies& anoph : trap.description) {
        species[checker.get_index(anoph.mosquito)]->init_vector_trap(anoph, instance, clock);
    }
    checker.check_none_missed();
}
void VectorModel::scale_eir(double factor) {
    for (size_t i = 0; i < species_index.size(); ++i)
        species[i]->scale_eir(factor);
    vectors::scale(initialisation_eir, factor);
    annual_eir = vectors::sum(initialisation_eir);
}

SimTime VectorModel::init_iterate() {
    if (intervention_mode != DynamicEir) {
        // allow forcing equilibrium mode like with non-vector model
        return Sim::zero(); // no initialization to do
    }

    // Fitting is done
    if (init_iterations < 0) {
        simulation_mode = DynamicEir;
        return Sim::zero();
    }

    if (++init_iterations > 30) {
        throw TRACED_EXCEPTION("Transmission warmup exceeded 30 iterations!", util::error::VectorWarmup);
    }

    const std::vector<double> kappa = mean_annual_kappa();
    bool need_iterate = false;
    for (size_t i = 0; i < species_index.size(); ++i) {
        const bool species_needs_iterate = emergence_rate_estimators[i]->estimate(*species[i], kappa, mean_avail);
        const bool species_fitted = species[i]->init_iterate();
        need_iterate = need_iterate || species_needs_iterate || !species_fitted;
    }

    if (need_iterate) {
        // stabilization + 5 years data-collection time:
        return Sim::one_year() + Sim::from_years_i(5);
    } else {
        // One year stabilisation, then we're finished:
        init_iterations = -1;
        return Sim::one_year();
    }
}

double VectorModel::update_kappa(const std::vector<Host::Human>& population) {
    const double kappa = TransmissionModel::update_kappa(population);
    quinquennial_kappa[clock().modulo_steps(clock().ts1(), static_cast<int>(quinquennial_kappa.size()))] = kappa;
    return kappa;
}

std::vector<double> VectorModel::mean_annual_kappa() const {
    const size_t steps_per_year = clock().steps_per_year();
    std::vector<double> mean(steps_per_year, 0.0);
    for (size_t step = 0; step < steps_per_year; ++step) {
        double total = 0.0;
        for (size_t year = 0; year < 5; ++year)
            total += quinquennial_kappa[(year * steps_per_year) + step];
        mean[step] = total / 5;
    }
    return mean;
}

void VectorModel::calculate_eir(Host::Human& human, double age_years, std::vector<double>& genotype_eir_i,
                                std::vector<double>& genotype_eir_l) const {

    PerHost& host = human.per_host_transmission;
    host.update(human);
    const SimTime now = clock().now_or_ts1();
    if (simulation_mode == TransientEirKnown) {
        genotype_eir_i.assign(1, 0.0);
        genotype_eir_l.assign(1, 0.0);

        assert(simulation_mode == ForcedEir);
        for (size_t i = 0; i < species_index.size(); ++i) {
            /* Calculates EIR per individual (hence N_i == 1).
             *
             * See comment in AnophelesModel::advancePeriod for method. */
            const double eir = species[i]->get_intervention_eir() * host.relative_availability_age(age_years) *
                               host.ento_availability_het_vec_itv(i, now);
            mon::record_stat(human.recorder(), mon::measure("innoculationsPerAgeGroup"), human.monitoring_key(), eir);
            mon::record_stat(human.recorder(), mon::measure("innoculationsPerVector"), human.monitoring_key(), eir, i);
            // cout << host.availBite(i) << endl;
            // cout << "species: " << eir << " " << host.entoAvailabilityHetVecItv(i) << " " << host.entoAvailabilityHetVecItv(i) * (1000*0.00112608) << endl;
            genotype_eir_l[0] += eir;
        }
    } else if (simulation_mode == ForcedEir) {
        genotype_eir_i.assign(1, 0.0);
        genotype_eir_l.assign(1, 0.0);

        assert(simulation_mode == ForcedEir);
        for (size_t i = 0; i < species_index.size(); ++i) {
            /* Calculates EIR per individual (hence N_i == 1).
             *
             * See comment in AnophelesModel::advancePeriod for method. */
            const double eir = species[i]->get_init_partial_eir() * host.relative_availability_age(age_years) *
                               host.ento_availability_het_vec_itv(i, now);
            mon::record_stat(human.recorder(), mon::measure("innoculationsPerAgeGroup"), human.monitoring_key(), eir);
            mon::record_stat(human.recorder(), mon::measure("innoculationsPerVector"), human.monitoring_key(), eir, i);
            // cout << host.availBite(i) << endl;
            // cout << "species: " << eir << " " << host.entoAvailabilityHetVecItv(i) << " " << host.entoAvailabilityHetVecItv(i) * (1000*0.00112608) << endl;
            genotype_eir_l[0] += eir;
        }
    } else {
        assert(simulation_mode == DynamicEir);
        genotype_eir_i.assign(num_genotypes(), 0.0);
        genotype_eir_l.assign(num_genotypes(), 0.0);
        const double age_factor = host.relative_availability_age(age_years);
        for (size_t i = 0; i < species_index.size(); ++i) {
            const std::vector<double>& partial_eir_i = species[i]->get_partial_eir_imported();
            const std::vector<double>& partial_eir_l = species[i]->get_partial_eir_local();

            assert(genotype_eir_i.size() == partial_eir_i.size());
            assert(genotype_eir_l.size() == partial_eir_l.size());

            // if ((std::isnan)(vectors::sum(partialEIR_i))) { cerr << "partialEIR is not a number; " << i << endl; }

            /* Calculates EIR per individual (hence N_i == 1).
             *
             * See comment in AnophelesModel::advancePeriod for method. */
            const double ento_factor = age_factor * host.avail_bite(i, now);
            for (size_t g = 0; g < genotype_eir_i.size(); ++g) {
                const double eir_i = partial_eir_i[g] * ento_factor;
                const double eir_l = partial_eir_l[g] * ento_factor;
                mon::record_stat(human.recorder(), mon::measure("innoculationsPerAgeGroup"), human.monitoring_key(),
                                 eir_i + eir_l, 0, g);
                mon::record_stat(human.recorder(), mon::measure("innoculationsPerVector"), human.monitoring_key(),
                                 eir_i + eir_l, i, g);
                genotype_eir_i[g] += eir_i;
                genotype_eir_l[g] += eir_l;
            }
        }
    }
}

// Every Global::interval days:
void VectorModel::vector_update(const std::vector<Host::Human>& population) {
    std::vector<double> prob_transmission_i, prob_transmission_l;
    std::vector<double> sum_avail(species_index.size());
    std::vector<double> sigma_df(species_index.size());
    std::vector<double> sigma_dff(species_index.size());
    std::vector<std::vector<double>> sigma_dif_i(species_index.size(), std::vector<double>(num_genotypes())),
        sigma_dif_l(species_index.size(), std::vector<double>(num_genotypes()));
    const SimTime ts1 = clock().ts1();
    for (const Host::Human& human : population) {
        const OM::Transmission::PerHost& host = human.per_host_transmission;
        const WithinHost::WHInterface& whm = *human.within_host_model;

        prob_transmission_i.assign(num_genotypes(), 0.0);
        prob_transmission_l.assign(num_genotypes(), 0.0);
        whm.prob_transmission_to_mosquito(clock(), prob_transmission_i, prob_transmission_l);

        for (size_t s = 0; s < species_index.size(); ++s) {
            // NOTE: calculate availability relative to age at end of time step;
            // not my preference but consistent with TransmissionModel::getEIR().
            // TODO: even stranger since probTransmission comes from the previous time step
            const double avail = host.ento_availability_full(s, Sim::in_years(human.age(ts1)), ts1);
            sum_avail[s] += avail;
            const double df = avail * host.prob_mosq_biting(s, ts1) * host.prob_mosq_resting(s, ts1);
            sigma_df[s] += df;
            for (size_t g = 0; g < num_genotypes(); ++g) {
                const double tbv_fac =
                    human.vaccine.get_factor(interventions::vaccines::TBV, ts1, opt_vaccine_genotype ? g : 0);
                sigma_dif_i[s][g] += df * prob_transmission_i[g] * tbv_fac;
                sigma_dif_l[s][g] += df * prob_transmission_l[g] * tbv_fac;
            }
            sigma_dff[s] += df * host.rel_mosq_fecundity(s, ts1);
        }
    }

    for (size_t s = 0; s < species_index.size(); ++s) {
        species[s]->advance_period(sum_avail[s], sigma_df[s], sigma_dif_i[s], sigma_dif_l[s], sigma_dff[s],
                                   simulation_mode == DynamicEir);
    }
}

constexpr const char* VecModeErr = "vector interventions can only be used in "
                                   "dynamic transmission mode (mode=\"dynamic\")";

void VectorModel::deploy_vector_pop_interv(size_t instance) {
    if (intervention_mode != DynamicEir) {
        throw XmlScenarioError(VecModeErr);
    }
    for (auto& specie : species) {
        specie->deploy_vector_pop_interv(rng, instance);
    }
}
void VectorModel::deploy_vector_trap(size_t instance, double number, SimTime lifespan) {
    if (intervention_mode != DynamicEir) {
        throw XmlScenarioError(VecModeErr);
    }
    for (size_t i = 0; i < species_index.size(); ++i) {
        species[i]->deploy_vector_trap(rng, i, instance, number, lifespan);
    }
}

void VectorModel::change_eir_intervention(const config::NonVector& non_vector_data) {
    if ((simulation_mode != ForcedEir) && (simulation_mode != TransientEirKnown))
        throw util::XmlScenarioError("changeEIR intervention can only be used in forced EIR mode");

    simulation_mode = TransientEirKnown;

    if (species_index.size() != 1)
        throw util::XmlScenarioError("changeEIR intervention can only be used with a single anopheles species");

    species[0]->change_eir_intervention(non_vector_data);
}

void VectorModel::uninfect_vectors() {
    for (size_t i = 0; i < species_index.size(); ++i)
        species[i]->uninfect_vectors();
}

void VectorModel::summarize(mon::Recorder& monitoring) {
    TransmissionModel::summarize(monitoring);

    for (size_t i = 0; i < species_index.size(); ++i) {
        species[i]->summarize(monitoring, i);
    }
}

void VectorModel::checkpoint(std::istream& stream) {
    TransmissionModel::checkpoint(stream);
    rng.checkpoint(stream);
    init_iterations & stream;
    quinquennial_kappa & stream;
    // species & stream;
    for (auto& s : species)
        s->checkpoint(stream);
}
void VectorModel::checkpoint(std::ostream& stream) {
    TransmissionModel::checkpoint(stream);
    rng.checkpoint(stream);
    init_iterations & stream;
    quinquennial_kappa & stream;
    for (auto& s : species)
        s->checkpoint(stream);
}

} // namespace OM::Transmission
