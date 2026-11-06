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

#include "components/interventions/InterventionManager.h"
#include "components/host/Population.h"
#include "core/util/CommandLine.h"
#include "core/util/UnitParse.h"
#include "core/util/logging.h"
#include "components/interventions/GVI.h"
#include "components/interventions/IRS.h"
#include "components/interventions/ITN.h"
#include "components/interventions/Vaccine.h"
#include "components/interventions/HumanInterventionComponents.h"
#include "components/interventions/Deployments.h"
#include "components/within_host/Diagnostic.h"
#include "components/transmission/VectorModel.h"
#include "components/clinical/ClinicalParams.h"
#include "components/within_host/WithinHostModel.h"

#include <algorithm>
#include <memory>
#include <format>
#include <sstream>
#include <utility>

namespace OM::interventions {

namespace {

template <typename Printable> string details(const Printable& printable) {
    std::ostringstream out;
    printable.print_details(out);
    return out.str();
}

}

// ———  HumanIntervention  ———

bool component_cmp(const HumanInterventionComponent* a, const HumanInterventionComponent* b) {
    return a->component_type() < b->component_type();
}
HumanIntervention::HumanIntervention(const std::vector<std::string>& component_ids,
                                     const std::vector<config::DeploymentCondition>& condition_list,
                                     const InterventionManager& manager, mon::MonitoringState& monitoring) {
    components.reserve(component_ids.size());
    for (const std::string& component_id : component_ids) {
        const ComponentId id = manager.get_component_id(component_id);
        const HumanInterventionComponent* component = &manager.get_component(id);
        components.push_back(component);
    }

    /** Sort components according to a standard order.
     * 
     * The point of this is to make results repeatable even when users change
     * the ordering of a list of intervention's components (since getting
     * repeatable results out of OpenMalaria is often a headache anyway, we
     * might as well at least remove this hurdle).
     * 
     * Note that when multiple interventions are deployed simultaneously, the
     * order of their deployments is still dependent on the order in the XML
     * file. */
    std::ranges::stable_sort(components, component_cmp);

    for (const auto& it : condition_list) {
        const double min = it.min_value.value_or(-numeric_limits<double>::infinity());
        const double max = it.max_value.value_or(numeric_limits<double>::infinity());
        conditions.push_back(mon::setup_condition(monitoring, it.measure, min, max, it.initial_state));
    }
}
HumanIntervention::HumanIntervention(const std::vector<config::dt::Deploy>& component_list,
                                     const InterventionManager& manager) {
    components.reserve(component_list.size());
    for (const auto& it : component_list) {
        const ComponentId id = manager.get_component_id(it.component);
        const HumanInterventionComponent* component = &manager.get_component(id);
        components.push_back(component);
    }

    /** Sort components according to a standard order.
     * 
     * The point of this is to make results repeatable even when users change
     * the ordering of a list of intervention's components (since getting
     * repeatable results out of OpenMalaria is often a headache anyway, we
     * might as well at least remove this hurdle).
     * 
     * Note that when multiple interventions are deployed simultaneously, the
     * order of their deployments is still dependent on the order in the XML
     * file. */
    std::ranges::stable_sort(components, component_cmp);
}

HumanIntervention::HumanIntervention(const std::vector<std::string>& component_ids,
                                     const InterventionManager& manager) {
    components.reserve(component_ids.size());
    for (const std::string& component_id : component_ids) {
        const ComponentId id = manager.get_component_id(component_id);
        components.push_back(&manager.get_component(id));
    }
    std::ranges::stable_sort(components, component_cmp);
}

void HumanIntervention::deploy(Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const {
    for (size_t cond : conditions) {
        // Abort deployment if any condition is false.
        if (!mon::check_condition(human.monitoring(), cond))
            return;
    }

    for (auto it : components) {
        const interventions::HumanInterventionComponent& component = *it;
        // we must report first, since it can change cohort and sub-population
        // which may affect what deployment does (at least in the case of reporting deployments)
        human.add_to_cohort(component.id(), component.duration());
        component.deploy(human, method, vacc_limits);
    }
}

void HumanIntervention::print_details(std::ostream& out) const {
    out << "human:";
    for (auto component : components) {
        out << '\t' << component->id().id;
    }
}

// ———  Utilities  ———

TriggeredDeployments::TriggeredDeployments(const std::vector<config::TriggeredDeploy>& deploy,
                                           const InterventionManager& manager, const Clock& clock) {
    lists.reserve(deploy.size());
    for (const auto& it : deploy) {
        lists.emplace_back(it, manager, clock);
    }
}
void TriggeredDeployments::deploy(Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const {
    for (const auto& list : lists) {
        list.deploy(human, method, vacc_limits);
    }
}

TriggeredDeployments::SubList::SubList(const config::TriggeredDeploy& elt, const InterventionManager& manager,
                                       const Clock& clock)
    : HumanIntervention(elt.components, manager), min_age(clock.from_years_n(elt.min_age)), max_age(Sim::future()),
      coverage(elt.p) {
    if (elt.max_age.has_value())
        max_age = clock.from_years_n(*elt.max_age);

    if (min_age < Sim::zero() || max_age < min_age) {
        throw util::XmlScenarioError("triggered intervention must have 0 <= minAge <= maxAge");
    }

    if (coverage < 0.0 || coverage > 1.0) {
        throw util::XmlScenarioError("triggered intervention must have 0 <= coverage <= 1");
    }

    // Zero coverage: optimise
    if (coverage <= 0.0 || min_age >= max_age)
        components.clear();
}
void TriggeredDeployments::SubList::deploy(Host::Human& human, mon::DeployMethod method,
                                           VaccineLimits vacc_limits) const {
    // This may be used within a time step; in that case we use human age at
    // the beginning of the step since this gives the expected result with age
    // limits of 0 to 1 time step.
    //TODO: why does the above contradict what we do? Is this due to a date being shifted later?
    const SimTime age = human.age(human.clock().now_or_ts1());
    if (age >= min_age && age < max_age) {
        if (coverage >= 1.0 || human.intervention_rng.bernoulli(coverage)) {
            HumanIntervention::deploy(human, method, vacc_limits);
        }
    }
}

// ———  InterventionManager  ———

InterventionManager::InterventionManager() = default;

InterventionManager::~InterventionManager() = default;

void InterventionManager::init(const config::Interventions& interventions,
                               Transmission::TransmissionModel& transmission,
                               const Transmission::PerHostParams& per_host_params,
                               const WithinHost::DiagnosticRegistry& diagnostics,
                               const WithinHost::GenotypeRegistry& genotypes, WithinHost::WithinHostModel& within_host,
                               Clinical::ClinicalParams& clinical, Clinical::DecisionTreeLibrary& decision_trees,
                               const util::ModelOptionFlags& options, const util::CommandLineOptions& command_line,
                               const Clock& clock, mon::MonitoringState& monitoring) {
    sim_clock = &clock;
    next_timed = 0;
    verbose = command_line.option(util::CommandLine::Verbose);

    for (const config::TimedChangeHealthSystem& change : interventions.change_hs) {
        try {
            const SimTime date = unit_parse::read_date(
                change.time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock, command_line);
            timed.push_back(std::make_unique<TimedChangeHSDeployment>(
                date, change.health_system, clinical, decision_trees, within_host, *this, clock, command_line));
        } catch (const util::FormatError& e) {
            throw util::XmlScenarioError(string("interventions/changeHS/timedDeployment/time: ").append(e.message()));
        }
    }
    for (const config::TimedChangeEir& change : interventions.change_eir) {
        try {
            const SimTime date = unit_parse::read_date(
                change.time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock, command_line);
            timed.push_back(std::make_unique<TimedChangeEIRDeployment>(date, change.eir, clock));
        } catch (const util::FormatError& e) {
            throw util::XmlScenarioError(string("interventions/changeEIR/timedDeployment/time: ").append(e.message()));
        }
    }
    // species_index_map is not available with the non-vector model or
    // non-dynamic mode, so setting it (lazily) also checks sim mode:
    map<string, size_t> species_index_map;

    {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model != nullptr)
            species_index_map = vector_model->get_species_index_map();
    }

    bool first_vaccine = true;

    // 1. Read components
    for (const config::HumanComponent& component : interventions.human.components) {
        if (identifier_map.count(component.id) > 0) {
            throw util::XmlScenarioError(
                std::format("The id attribute of interventions.human.component elements must be unique; found "
                            "\"{}\" twice.",
                            component.id));
        }
        const ComponentId id(human_components.size()); // i.e. index of next item
        identifier_map.insert(make_pair(component.id, id));

        SimTime expire_after = Sim::future();
        if (component.sub_pop_removal.has_value()) {
            const config::SubPopRemoval& remove_opts = *component.sub_pop_removal;
            if (remove_opts.on_first_bout) {
                remove_at_lists[sub_pop_remove::OnFirstBout].push_back(id);
            }
            if (remove_opts.on_first_infection) {
                remove_at_lists[sub_pop_remove::OnFirstInfection].push_back(id);
            }
            if (remove_opts.on_first_treatment) {
                remove_at_lists[sub_pop_remove::OnFirstTreatment].push_back(id);
            }
            if (remove_opts.after_years.has_value()) {
                expire_after = clock.from_years_n(*remove_opts.after_years);
            }
        }

        unique_ptr<HumanInterventionComponent> hi_component;
        if (const auto* screen = std::get_if<config::Screen>(&component.kind)) {
            hi_component = std::make_unique<ScreenComponent>(id, *screen, *this, diagnostics);
        } else if (const auto* treat_simple = std::get_if<config::dt::TreatSimple>(&component.kind)) {
            hi_component = std::make_unique<TreatSimpleComponent>(id, *treat_simple, options, clock, command_line);
        } else if (const auto* treat_pkpd = std::get_if<config::dt::TreatPkpd>(&component.kind)) {
            hi_component = std::make_unique<TreatPKPDComponent>(id, *treat_pkpd, within_host.common.pk_pd);
        } else if (const auto* tree = std::get_if<config::DecisionTree>(&component.kind)) {
            hi_component = std::make_unique<DecisionTreeComponent>(id, *tree, decision_trees);
        } else if (const auto* pev = std::get_if<config::Pev>(&component.kind)) {
            hi_component = std::make_unique<VaccineComponent>(
                id, *pev, vaccines::PEV, std::exchange(first_vaccine, false), options, genotypes, clock, command_line);
        } else if (const auto* bsv = std::get_if<config::Bsv>(&component.kind)) {
            hi_component = std::make_unique<VaccineComponent>(
                id, *bsv, vaccines::BSV, std::exchange(first_vaccine, false), options, genotypes, clock, command_line);
        } else if (const auto* tbv = std::get_if<config::Tbv>(&component.kind)) {
            hi_component = std::make_unique<VaccineComponent>(
                id, *tbv, vaccines::TBV, std::exchange(first_vaccine, false), options, genotypes, clock, command_line);
        } else if (const auto* itn = std::get_if<config::Itn>(&component.kind)) {
            hi_component = std::make_unique<ITNComponent>(id, *itn, species_index_map, clock, command_line);
        } else if (const auto* irs = std::get_if<config::Irs>(&component.kind)) {
            hi_component = std::make_unique<IRSComponent>(id, *irs, species_index_map, clock, command_line);
        } else if (const auto* gvi = std::get_if<config::Gvi>(&component.kind)) {
            hi_component = std::make_unique<GVIComponent>(id, *gvi, species_index_map, clock, command_line);
        } else if (std::holds_alternative<config::RecruitmentOnly>(component.kind)) {
            hi_component = std::make_unique<RecruitmentOnlyComponent>(id);
        } else if (std::holds_alternative<config::ClearImmunity>(component.kind)) {
            hi_component = std::make_unique<ClearImmunityComponent>(id);
        } else {
            throw util::XmlScenarioError("expected intervention.human.component element to have a "
                                         "child, didn't find it (perhaps I need updating)");
        }
        hi_component->set_expire_after(expire_after);
        human_components.push_back(std::move(hi_component));
    }

    // 2. Read the list of deployments
    for (const config::HumanDeployment& deployment : interventions.human.deployments) {
        // 2.a intervention components
        auto intervention =
            std::make_shared<HumanIntervention>(deployment.components, deployment.conditions, *this, monitoring);

        // 2.b intervention deployments
        for (const config::ContinuousList& cts_list : deployment.continuous) {
            ComponentId sub_pop = ComponentId::whole_pop();
            bool complement = false;
            if (cts_list.restrict_to_sub_pop.has_value()) {
                sub_pop = get_component_id(cts_list.restrict_to_sub_pop->id);
                complement = cts_list.restrict_to_sub_pop->complement;
            }
            for (const config::ContinuousDeployment& cts : cts_list.deploy) {
                try {
                    SimTime begin = clock.start_date();
                    if (cts.begin.has_value()) {
                        begin = unit_parse::read_date(*cts.begin,
                                                      unit_parse::STEPS /*STEPS is only for backwards compatibility*/,
                                                      clock, command_line);
                    }
                    SimTime end = Sim::future();
                    if (cts.end.has_value()) {
                        end = unit_parse::read_date(*cts.end,
                                                    unit_parse::STEPS /*STEPS is only for backwards compatibility*/,
                                                    clock, command_line);
                    }
                    continuous.emplace_back(begin, end, cts, intervention, sub_pop, complement, per_host_params, clock);
                } catch (const util::FormatError& e) {
                    throw util::XmlScenarioError(
                        string("interventions/human/deployment/continuous/deploy: ").append(e.message()));
                }
            }
        }
        for (const config::MassList& mass_list : deployment.timed) {
            ComponentId sub_pop = ComponentId::whole_pop();
            bool complement = false;
            if (mass_list.restrict_to_sub_pop.has_value()) {
                sub_pop = get_component_id(mass_list.restrict_to_sub_pop->id);
                complement = mass_list.restrict_to_sub_pop->complement;
            }
            try {
                multimap<SimTime, const config::MassDeployment*> deploy_times;
                for (const config::MassDeployment& mass : mass_list.deploy) {
                    SimTime date = unit_parse::read_date(
                        mass.time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock,
                        command_line);

                    if (mass.repeat_step.has_value() != mass.repeat_end.has_value()) {
                        throw util::XmlScenarioError("deploy: use of repeatStep or repeatEnd without other");
                    }
                    if (mass.repeat_step.has_value()) {
                        const SimTime step =
                            unit_parse::read_duration(*mass.repeat_step, unit_parse::NONE, clock, command_line);
                        if (step < clock.one_ts()) {
                            throw util::XmlScenarioError("deploy: repeatStep must be >= 1");
                        }
                        const SimTime end =
                            unit_parse::read_date(*mass.repeat_end, unit_parse::NONE, clock, command_line);
                        while (date < end) {
                            deploy_times.insert(make_pair(date, &mass));
                            date = date + step;
                        }
                    } else {
                        deploy_times.insert(make_pair(date, &mass));
                    }
                }
                SimTime last_date = Sim::never();
                for (auto& deploy_time : deploy_times) {
                    if (deploy_time.first == last_date) {
                        ostringstream msg;
                        msg << "Timed deployment of components ";
                        bool first = true;
                        for (const string& component_id : deployment.components) {
                            if (!first) {
                                msg << ", ";
                            } else {
                                first = false;
                            }
                            msg << component_id;
                        }
                        msg << " has multiple deployments at date " << last_date << " (step "
                            << clock.in_steps(last_date - clock.start_date()) << ')';
                        throw util::XmlScenarioError(msg.str());
                    }
                    last_date = deploy_time.first;
                }

                if (const std::optional<string>& cum_cov = mass_list.cumulative_coverage_component;
                    cum_cov.has_value()) {
                    const ComponentId cum_cov_component = get_component_id(*cum_cov);
                    for (auto& deploy_time : deploy_times) {
                        timed.push_back(std::make_unique<TimedCumulativeHumanDeployment>(
                            deploy_time.first, *deploy_time.second, intervention, sub_pop, complement,
                            cum_cov_component, per_host_params, clock));
                    }
                } else {
                    for (auto& deploy_time : deploy_times) {
                        timed.push_back(std::make_unique<TimedHumanDeployment>(deploy_time.first, *deploy_time.second,
                                                                               intervention, sub_pop, complement,
                                                                               per_host_params, clock));
                    }
                }
            } catch (const util::FormatError& e) {
                throw util::XmlScenarioError(
                    string("interventions/human/deployment/timed/deploy/time: ").append(e.message()));
            }
        }
    }
    if (interventions.imported_infections.has_value()) {
        imported_infections.init(*interventions.imported_infections, clock, command_line);
    }
    // Must come after vaccines are initialised:
    if (interventions.insert_r0_case) {
        throw util::XmlScenarioError("R_0 code is disabled to reduce "
                                     "maintenance. If you need it, either use an old OpenMalaria "
                                     "version (pre 32) or request it be reenabled.");
    }
    for (const string& time : interventions.uninfect_vectors) {
        const SimTime date = unit_parse::read_date(
            time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock, command_line);
        timed.push_back(std::make_unique<TimedUninfectVectorsDeployment>(date, clock));
    }
    if (interventions.vector_pop.has_value()) {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            size_t instance = 0;
            for (const config::VectorPopIntervention& elt : *interventions.vector_pop) {
                if (elt.timed.has_value()) {
                    vector_model->init_vector_interv(elt.intervention, instance, clock, command_line);

                    for (const string& time : *elt.timed) {
                        const SimTime date = unit_parse::read_date(
                            time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock, command_line);
                        timed.push_back(std::make_unique<TimedVectorDeployment>(date, instance, clock));
                    }
                    instance++;
                }
            }
        } else
            throw util::XmlScenarioError("vector model interventions can not be used with the non-vector model");
    }
    if (interventions.add_non_human_hosts.has_value()) {
        Transmission::VectorModel const* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            for (const config::NonHumanHosts& elt : *interventions.add_non_human_hosts) {
                for (const config::NonHumanHostsDeploy& deploy : elt.timed) {
                    const SimTime date = unit_parse::read_date(
                        deploy.time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock,
                        command_line);
                    const SimTime lifespan =
                        unit_parse::read_duration(deploy.lifespan, unit_parse::NONE, clock, command_line);
                    timed.push_back(std::make_unique<TimedAddNonHumanHostsDeployment>(
                        date, elt.name, lifespan, elt.anopheles, transmission, per_host_params, clock));
                }
            }
        } else
            throw util::XmlScenarioError("vector model interventions can not be used with the non-vector model");
    }
    if (interventions.non_human_hosts_modifications.has_value()) {
        Transmission::VectorModel const* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            size_t instance = 0;
            for (const config::NonHumanHostsModification& elt : *interventions.non_human_hosts_modifications) {
                if (elt.timed.has_value()) {
                    for (const string& time : *elt.timed) {
                        const SimTime date = unit_parse::read_date(
                            time, unit_parse::STEPS /*STEPS is only for backwards compatibility*/, clock, command_line);
                        timed.push_back(std::make_unique<TimedNonHumanHostsDeployment>(
                            date, instance, elt.non_human_hosts_name, elt.anopheles, elt.decay, transmission, clock,
                            command_line));
                    }
                    instance++;
                }
            }
        } else
            throw util::XmlScenarioError("vector model interventions can not be used with the non-vector model");
    }
    if (interventions.vector_trap.has_value()) {
        auto* vector_model = dynamic_cast<Transmission::VectorModel*>(&transmission);
        if (vector_model) {
            size_t instance = 0;
            for (const config::VectorTrapIntervention& trap : *interventions.vector_trap) {
                vector_model->init_vector_trap(trap.trap, instance, clock, command_line);
                for (const config::VectorTrapDeploy& deploy : trap.timed) {
                    const SimTime date = unit_parse::read_date(deploy.time, unit_parse::STEPS, clock, command_line);
                    const double ratio = deploy.ratio_to_humans;
                    const SimTime lifespan =
                        unit_parse::read_duration(deploy.lifespan, unit_parse::NONE, clock, command_line);
                    timed.push_back(std::make_unique<TimedTrapDeployment>(date, instance, ratio, lifespan, clock));
                }
                instance += 1;
            }
        } else
            throw util::XmlScenarioError("vector model interventions can not be used with the non-vector model");
    }

    // lists must be sorted, increasing
    // For reproducability, we need to use stable_sort, not sort.
    std::ranges::stable_sort(continuous, ByDeployTime{});
    std::ranges::stable_sort(timed, ByDeployTime{});

    // make sure the list ends with something always in the future, so we don't
    // have to check nextTimed is within range:
    timed.push_back(std::make_unique<DummyTimedDeployment>(clock));

    if (command_line.option(util::CommandLine::PrintInterventions)) {
        logging::info("Continuous deployments:");
        logging::info("begin\tend\tage\tsub pop\tcompl\tcoverag\tcomponents");
        for (auto& deployment : continuous)
            logging::info("{}", details(deployment));
        logging::info("Timed deployments:");
        logging::info("time\tmin age\tmax age\tsub pop\tcompl\tcoverag\tcomponents");
        for (auto& deploy : timed)
            logging::info("{}", details(*deploy));
        logging::info("Human components:");
        for (auto& component : human_components)
            logging::info("{}", details(*component));
    }
}

ComponentId InterventionManager::get_component_id(const string& text_id) const {
    auto it = identifier_map.find(text_id);
    if (it == identifier_map.end()) {
        throw util::XmlScenarioError(std::format(
            "unable to find an intervention component with id \"{}\" (wrong name, no definition or used before "
            "definition?)",
            text_id));
    }
    return it->second;
}

void InterventionManager::load_from_checkpoint(vector<Host::Human>& population,
                                               Transmission::TransmissionModel& transmission) {
    const SimTime date = clock().interv_date();
    // We need to re-deploy changeHS and changeEIR interventions, but nothing
    // else. nextTimed should be zero so we can go through all past interventions.
    // Only redeploy those which happened before this time step.
    assert(next_timed == 0);
    while (timed[next_timed]->date < date) {
        TimedDeployment* deployment = &*timed[next_timed];
        if (dynamic_cast<TimedChangeHSDeployment*>(deployment) != nullptr ||
            dynamic_cast<TimedChangeEIRDeployment*>(deployment) != nullptr) {
            // Note: neither changeHS nor changeEIR interventions care what the
            // current time step is when they are deployed, so we don't need to
            // tell them the deployment date.
            deployment->deploy(population, transmission);
        }
        next_timed += 1;
    }
}

std::vector<const config::HealthSystem*> InterventionManager::health_system_changes() const {
    std::vector<const config::HealthSystem*> changes;
    for (const unique_ptr<TimedDeployment>& deployment : timed) {
        if (const auto* change = dynamic_cast<const TimedChangeHSDeployment*>(deployment.get()))
            changes.push_back(&change->health_system());
    }
    return changes;
}

void InterventionManager::deploy(vector<Host::Human>& population, Transmission::TransmissionModel& transmission) {
    if (clock().interv_time() < Sim::zero())
        return;

    // deploy imported infections (not strictly speaking an intervention)
    imported_infections.import(population);

    // deploy timed interventions
    const SimTime now = clock().interv_date();
    while (timed[next_timed]->date <= now) {
        if (verbose) {
            logging::info("deploy::{}::Timed{}", now, details(*timed[next_timed]));
        }

        timed[next_timed]->deploy(population, transmission);
        next_timed += 1;
    }

    // deploy continuous interventions
    for (Host::Human& human : population) {
        uint32_t next_cts_dist = human.next_cts_dist;
        // deploy continuous interventions
        while (next_cts_dist < continuous.size()) {
            if (verbose) {
                logging::info("deploy::{}::Continuous{}", now, details(continuous[next_cts_dist]));
            }
            if (!continuous[next_cts_dist].filter_and_deploy(human))
                break; // deployment (and all remaining) happens in the future
            next_cts_dist = ++human.next_cts_dist;
        }
    }
}

} // namespace OM::interventions
