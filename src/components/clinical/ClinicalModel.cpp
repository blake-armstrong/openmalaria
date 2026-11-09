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

#include "components/clinical/ClinicalModel.h"
#include "core/config/health_system.h"

#include <algorithm>

#include "components/clinical/EventScheduler.h"
#include "components/clinical/ImmediateOutcomes.h"
#include "components/clinical/DecisionTree5Day.h"
#include "components/clinical/CMDecisionTree.h"
#include "components/within_host/WithinHostModel.h"
#include "components/interventions/InterventionManager.h"
#include "components/clinical/NeonatalMortality.h"
#include "monitoring/Monitoring.h"
#include "core/util/ModelOptions.h"
#include "core/util/CommandLine.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/UnitParse.h"

#include <memory>
#include <string_view>
#include <utility>
#include <variant>

namespace OM::Clinical {

// -----  simulation-wide parameters  -----

ClinicalParams::ClinicalParams(const ClinicalSetup& setup) : diagnostics(setup.diagnostics), sim_clock(setup.clock) {
    const util::ModelOptionFlags& options = *setup.options;
    try {
        indirect_mort_bugfix = options.option(util::IndirectMortalityFix);
        //NOTE: if changing XSD, this should not have a default unit:
        health_system_memory = unit_parse::read_short_duration(setup.clinical->health_system_memory, unit_parse::STEPS,
                                                               *setup.clock, *setup.command_line);
        odds_ratio_threshold = exp((*setup.parameters)[Parameter::LogOddsRatioCfCommunity]);
        non_malaria_infant_mortality = (*setup.parameters)[Parameter::NonMalariaInfantMortality];
    } catch (const util::FormatError& e) {
        throw util::XmlScenarioError(std::string("model/clinical/healthSystemMemory: ").append(e.message()));
    }
    health_system_memory_fix = options.option(util::HealthSystemMemoryFix);
    vivax_simple_model = options.option(util::VivaxSimpleModel);
}

namespace {

std::unique_ptr<ClinicalParams> make_decision_tree_5day(const ClinicalSetup& setup) {
    auto params = std::make_unique<ClinicalParams>(setup);
    params->kind = ClinicalParams::Kind::DecisionTree5Day;
    params->five_day.cfr_pf_use_hospital = setup.options->option(util::CfrPfUseHospital);
    return params;
}

std::unique_ptr<ClinicalParams> make_immediate_outcomes(const ClinicalSetup& setup) {
    auto params = std::make_unique<ClinicalParams>(setup);
    params->kind = ClinicalParams::Kind::ImmediateOutcomes;
    if (setup.command_line->option(util::CommandLine::DeprecationWarnings)) {
        logging::warn("Deprecation warning: healthSystem: use of ImmediateOutcomes can be replaced by the more "
                      "flexible DecisionTree5Day (optional)");
    }
    params->five_day.cfr_pf_use_hospital = setup.options->option(util::CfrPfUseHospital);
    return params;
}

std::unique_ptr<ClinicalParams> make_event_scheduler(const ClinicalSetup& setup) {
    auto params = std::make_unique<ClinicalParams>(setup);
    params->kind = ClinicalParams::Kind::EventScheduler;
    params->event_scheduler =
        EventSchedulerParams(*setup.parameters, *setup.options, *setup.clinical, *setup.clock, *setup.command_line);
    return params;
}

}

std::string_view model_name(const util::ModelOptionFlags& options, const config::HealthSystem& initial_health_system) {
    if (options.option(util::ClinicalEventScheduler)) {
        return "event_scheduler";
    }
    if (std::holds_alternative<config::ImmediateOutcomes>(initial_health_system.model)) {
        return "immediate_outcomes";
    }
    return "decision_tree_5day";
}

void register_clinical_models(ClinicalModelRegistry& registry) {
    registry.add<ClinicalSetup>("decision_tree_5day", make_decision_tree_5day);
    registry.add<ClinicalSetup>("immediate_outcomes", make_immediate_outcomes);
    registry.add<ClinicalSetup>("event_scheduler", make_event_scheduler);
}

void ClinicalParams::set_health_system(const config::HealthSystem& health_system, DecisionTreeLibrary& decision_trees,
                                       WithinHost::WithinHostModel& within_host,
                                       const interventions::InterventionManager& interventions, const Clock& clock,
                                       const util::CommandLineOptions& command_line) {
    case_fatality_rate.set(health_system.cfr, "CFR", clock, command_line);
    p_sequelae_inpatient.set(health_system.p_sequelae_inpatient, "pSequelaeInpatient", clock, command_line);
    if (kind == Kind::EventScheduler) {
        const auto* section = std::get_if<config::EventScheduler>(&health_system.model);
        if (section == nullptr) {
            throw util::XmlScenarioError("Expected EventScheduler "
                                         "section in healthSystem data (initial or intervention)");
        }
        event_scheduler.set_health_system(*section, case_fatality_rate, decision_trees, clock, command_line);
    } else if (kind == Kind::ImmediateOutcomes) {
        const auto* section = std::get_if<config::ImmediateOutcomes>(&health_system.model);
        if (section == nullptr) {
            throw util::XmlScenarioError("Expected ImmediateOutcomes "
                                         "section in healthSystem data (initial or intervention)");
        }
        set_immediate_outcomes(*section, within_host, interventions, clock, command_line);
    } else {
        const auto* section = std::get_if<config::DecisionTree5Day>(&health_system.model);
        if (section == nullptr) {
            throw util::XmlScenarioError("Expected DecisionTree5Day "
                                         "section in healthSystem data (initial or intervention)");
        }
        set_decision_tree_5day(*section, decision_trees, within_host, interventions, clock, command_line);
    }
}

void check_health_system_changes(const ClinicalModelRegistry& registry, const ClinicalSetup& setup,
                                 const WithinHost::WithinHostModel& within_host,
                                 const interventions::InterventionManager& interventions) {
    const std::vector<const config::HealthSystem*> changes = interventions.health_system_changes();
    if (changes.empty())
        return;
    const util::CommandLineOptions quiet = setup.command_line->without(util::CommandLine::DeprecationWarnings)
                                               .without(util::CommandLine::SampleInterpolations);
    ClinicalSetup quiet_setup = setup;
    quiet_setup.command_line = &quiet;
    const Clock& clock = *setup.clock;
    const config::HealthSystem& initial_health_system = *setup.initial_health_system;
    ClinicalParams scratch =
        std::move(*registry.create(model_name(*setup.options, initial_health_system), quiet_setup));
    DecisionTreeLibrary scratch_trees(*setup.diagnostics, within_host.common.pk_pd, scratch.health_system_memory,
                                      interventions, clock, quiet);
    WithinHost::WithinHostModel scratch_within_host;
    scratch_within_host.vivax.deprecation_warnings = false;
    scratch.set_health_system(initial_health_system, scratch_trees, scratch_within_host, interventions, clock, quiet);
    for (const config::HealthSystem* change : changes)
        scratch.set_health_system(*change, scratch_trees, scratch_within_host, interventions, clock, quiet);
}

std::unique_ptr<ClinicalModel> ClinicalParams::create(double treatment_seeking_factor,
                                                      mon::MonitoringState& monitoring) const {
    if (kind == Kind::EventScheduler) {
        return std::make_unique<ClinicalEventScheduler>(*this, treatment_seeking_factor, monitoring);
    } else if (kind == Kind::ImmediateOutcomes) {
        return std::make_unique<ImmediateOutcomes>(*this, treatment_seeking_factor, monitoring);
    } else {
        return std::make_unique<DecisionTree5Day>(*this, treatment_seeking_factor, monitoring);
    }
}

double ClinicalModel::get_community_cfr(double case_fatality_ratio) const {
    const double x = case_fatality_ratio * params().odds_ratio_threshold;
    return x / (1 - case_fatality_ratio + x);
}

// -----  non-static construction, destruction and checkpointing  -----

ClinicalModel::ClinicalModel(const ClinicalParams& params, mon::MonitoringState& monitoring)
    : latest_report(monitoring, params.health_system_memory, params.health_system_memory_fix),
      clinical_params(&params) {}

// -----  other non-static methods  -----

bool ClinicalModel::is_dead(SimTime age) {
    if (age >= params().clock().max_human_age()) // too old (reached age limit)
        doomed = DoomedTooOld;
    return doomed > NotDoomed; // killed by some means
}

void ClinicalModel::update(Human& human, double age_years, bool new_born,
                           const Host::NeonatalMortality& neonatal_mortality) {
    if (doomed < NotDoomed) // Countdown to indirect mortality
        doomed -= params().clock().one_ts();

    //indirect death: if this human's about to die, don't worry about further episodes:
    if (doomed <= DoomedExpired) { //clinical bout 6 intervals before
        mon::record_event(human.monitoring(), mon::measure("nIndDeaths"), human.monitoring_key());
        doomed = DoomedIndirect;
        return;
    }
    if (new_born /* i.e. first update since birth */) {
        // Chance of neonatal mortality:
        if (neonatal_mortality.event_neonatal_mortality(human.clinical_rng)) {
            mon::record_event(human.monitoring(), mon::measure("nIndDeaths"), human.monitoring_key());
            doomed = DoomedNeonatal;
            return;
        }
    }

    const bool is_doomed = doomed != NotDoomed;
    WithinHost::Pathogenesis::StatePair pg = human.within_host_model->determine_morbidity(human, age_years, is_doomed);
    latest_state = static_cast<Episode::State>(pg.state);

    do_clinical_update(human, age_years, pg);
}

void ClinicalModel::update_infant_deaths(SimTime age, InfantMortality& infant_mortality) {
    // update array for the infant death rates
    if (age < Sim::one_year()) {
        const size_t index = age / params().clock().one_ts();

        // Testing doomed == DOOMED_NEXT_TS gives very slightly different results than
        // testing doomed == DOOMED_INDIRECT (due to above if(..))
        const bool is_doomed = doomed == DoomedComplicated || doomed == DoomedNextTs || doomed == DoomedNeonatal;
        infant_mortality.report_risk(index, is_doomed);
    }
}

void ClinicalModel::checkpoint(std::istream& stream) {
    latest_report & stream;
    doomed & stream;
}
void ClinicalModel::checkpoint(std::ostream& stream) {
    latest_report & stream;
    doomed & stream;
}

// ——— infant mortality ———

InfantMortality::InfantMortality(double non_malaria_mortality, const Clock& clock)
    : infant_deaths(clock.steps_per_year()), infant_intervals_at_risk(clock.steps_per_year()),
      non_malaria_mortality(non_malaria_mortality) {}

void InfantMortality::pre_main_sim_init() {
    std::ranges::fill(infant_deaths, 0);
    std::ranges::fill(infant_intervals_at_risk, 0);
}

void InfantMortality::checkpoint(std::istream& stream) {
    infant_deaths & stream;
    infant_intervals_at_risk & stream;
}
void InfantMortality::checkpoint(std::ostream& stream) {
    infant_deaths & stream;
    infant_intervals_at_risk & stream;
}

void InfantMortality::report_risk(size_t index, bool is_doomed) {
    infant_intervals_at_risk[index] += 1; // baseline
    if (is_doomed)
        infant_deaths[index] += 1; // deaths
}

double InfantMortality::all_cause() const {
    double infant_prop_surviving = 1.0; // use to calculate proportion surviving
    for (size_t i = 0; i < infant_deaths.size(); i += 1) {
        // multiply by proportion of infants surviving at each interval
        infant_prop_surviving *= static_cast<double>(infant_intervals_at_risk[i] - infant_deaths[i]) /
                                 static_cast<double>(infant_intervals_at_risk[i]);
    }
    // Child deaths due to malaria (per 1000), plus non-malaria child deaths. Deaths per 1000 births is the return unit.
    return (1.0 - infant_prop_surviving) * 1000.0 + non_malaria_mortality;
}

}
