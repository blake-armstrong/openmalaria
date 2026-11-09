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

#include "core/Simulation.h"

#include "core/Parameters.h"
#include "io/checkpoint/checkpoint.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/random.h"

#include "monitoring/Continuous.h"
#include "monitoring/Monitoring.h"
#include "monitoring/init.h"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace OM {

namespace {

void print_progress(int& last_percent, SimTime now, SimTime est_end_time) {
    const int percent = (now * 100) / est_end_time;
    if (percent != last_percent) { // avoid huge amounts of output for performance/log-file size reasons
        last_percent = percent;
        std::cerr << "\r" << percent << "%\t" << std::flush;
    }
}

size_t species_count(const config::Entomology& entomology) {
    if (const auto* vector = std::get_if<config::Vector>(&entomology.data))
        return vector->anopheles.size();
    return 1;
}

size_t drug_count(const config::WithinHost& within_host) {
    return within_host.pharmacology.has_value() ? within_host.pharmacology->drugs.size() : 1;
}

void print_errno(SimTime now) {
    if (errno != 0) {
        logging::error("t = {} Please report! Error: : {}", static_cast<int>(now), std::strerror(errno));
        errno = 0;
    }
}

}

Simulation::Simulation(const config::Scenario& scenario, util::CommandLineOptions options)
    : command_line(std::move(options)), master_rngs(scenario.model_setup.iseed),
      continuous_config(scenario.monitoring.continuous),
      only_new_episode(scenario.monitoring.survey_options.only_new_episode) {
    register_default_components(registries);

    // 1) elements with no dependencies on other elements initialised here:
    const config::Entomology& entomology = scenario.entomology;
    genotypes = WithinHost::GenotypeRegistry(scenario.parasite_genetics, entomology, command_line);
    const config::ModelSetup& model_setup = scenario.model_setup;
    const config::ExpandedModelSetup model = config::expand_named_model(model_setup);
    const config::Demography& demography = scenario.demography;
    const config::Monitoring& monitoring_config = scenario.monitoring;

    // 2) elements depending on only elements initialised in (1):
    clock.init(monitoring_config, model.interval, demography);
    clock.set_end_date(mon::read_survey_dates(surveys, monitoring_config, clock, command_line));

    // 3) elements depending on only elements initialised in (2).
    parameters = Parameters(model.preset_parameters, model_setup.parameters, command_line);
    model_options = util::ModelOptionFlags(model.options, command_line, clock.one_ts());

    // 4) elements depending on only elements initialised in (3).
    diagnostics = WithinHost::DiagnosticRegistry(parameters, model_options, command_line, scenario.diagnostics,
                                                 monitoring_config.surveys.diagnostic,
                                                 scenario.analysis_no); // Depends on Parameters.

    // 5) elements depending on only elements initialised in (4).
    const config::WithinHost& within_host_config = scenario.within_host;
    mon::init_reporting(surveys, recorder, monitoring_config.survey_options, species_count(entomology),
                        drug_count(within_host_config), genotypes.count(),
                        diagnostics.monitoring_diagnostic().allows_false_positives());

    // Init models used by humans
    per_host_params = Transmission::PerHostParams(scenario.availability_to_mosquitoes, clock, command_line);
    infection_incidence = Host::InfectionIncidenceParams(parameters, model_options, clock);
    cts_columns.add_column("new infections",
                           [this](mon::CtsValues& row) { row.emplace_back(new_infections.take_count()); });
    const config::Clinical& clinical_config = scenario.clinical;
    const WithinHost::WithinHostModelNames within_host_names = WithinHost::model_names(model_options);
    within_host_model = std::move(
        *registries.within_host.create(within_host_names.within_host,
                                       WithinHost::WithinHostSetup{
                                           .parameters = &parameters,
                                           .options = &model_options,
                                           .command_line = &command_line,
                                           .genotypes = &genotypes,
                                           .diagnostics = &diagnostics,
                                           .recorder = &recorder,
                                           .within_host = &within_host_config,
                                           .model_parameters = &model_setup.parameters,
                                           .clinical = &clinical_config,
                                           .clock = &clock,
                                           .infection = within_host_names.infection,
                                           .pathogenesis = WithinHost::Pathogenesis::model_name(model_options),
                                       },
                                       registries.infections, registries.pathogenesis));
    const config::HealthSystem& initial_health_system = scenario.health_system;
    const Clinical::ClinicalSetup clinical_setup{.parameters = &parameters,
                                                 .options = &model_options,
                                                 .command_line = &command_line,
                                                 .diagnostics = &diagnostics,
                                                 .clinical = &clinical_config,
                                                 .initial_health_system = &initial_health_system,
                                                 .clock = &clock};
    clinical = std::move(
        *registries.clinical.create(Clinical::model_name(model_options, initial_health_system), clinical_setup));
    decision_trees =
        Clinical::DecisionTreeLibrary(diagnostics, within_host_model.common.pk_pd, clinical.health_system_memory,
                                      intervention_manager, clock, command_line);
    infant_mortality = Clinical::InfantMortality(clinical.non_malaria_infant_mortality, clock);
    neonatal_mortality = Host::NeonatalMortality(clinical_config, diagnostics, command_line, clock);
    age_structure = AgeStructure(demography, clock);

    // 3) elements depending on other elements; dependencies on (1) are not mentioned:
    // Transmission model initialisation depends on Transmission::PerHost and
    // genotypes (both from Human, from Population::init()) and
    // monitoring age groups (from Surveys.init()):
    // Note: PerHost dependency can be postponed; it is only used to set adultAge
    if (demography.pop_size < 1)
        throw util::XmlScenarioError("demography.popSize must be at least 1");
    const auto pop_size = static_cast<size_t>(demography.pop_size);

    population_model = std::make_unique<Population>(pop_size, age_structure,
                                                    Host::HumanParams{.per_host = &per_host_params,
                                                                      .infection_incidence = &infection_incidence,
                                                                      .options = &model_options,
                                                                      .within_host = &within_host_model,
                                                                      .clinical = &clinical,
                                                                      .interventions = &intervention_manager,
                                                                      .surveys = &surveys,
                                                                      .recorder = &recorder,
                                                                      .clock = &clock},
                                                    master_rngs.population);
    transmission_model = Transmission::create_transmission_model(
        registries.transmission,
        Transmission::TransmissionSetup{.entomology = &entomology,
                                        .population_size = static_cast<int>(pop_size),
                                        .genotypes = &genotypes,
                                        .options = &model_options,
                                        .clock = &clock,
                                        .command_line = &command_line},
        per_host_params, master_rngs.transmission, cts_columns);

    register_continuous_population_callbacks(cts_columns, *population_model, diagnostics);
    transmission_model->register_population_columns(cts_columns, population_model->humans);

    // Depends on transmission model (for species indexes):
    // MDA1D may depend on health system (too complex to verify)
    const config::Interventions& interventions = scenario.interventions;
    intervention_manager.init(interventions, registries.human_components, *transmission_model, per_host_params,
                              diagnostics, genotypes, within_host_model, clinical, decision_trees, model_options,
                              command_line, clock, surveys, recorder);
    clinical.set_health_system(initial_health_system, decision_trees, within_host_model, intervention_manager, clock,
                               command_line); // Depends on interventions, PK/PD (from humanPop)
    Clinical::check_health_system_changes(registries.clinical, clinical_setup, within_host_model, intervention_manager);
    mon::init_cohorts(surveys, monitoring_config,
                      [this](const std::string& name) { return intervention_manager.get_component_id(name).id; });

    clock.reset_time();

    // Make sure warmup period is at least as long as a human lifespan, as the
    // length required by vector warmup, and is a whole number of years.
    SimTime warmup = clock.max_human_age();
    if (transmission_model->intervention_mode != Transmission::ForcedEir)
        warmup =
            std::max(warmup, Sim::from_years_i(55)); // Data is summed over 5 years; add an extra 50 for stabilization.

    warmup_length = Sim::from_years_i(static_cast<int>(ceil(Sim::in_years(warmup))));
}

Simulation::~Simulation() = default;

void Simulation::run(const CheckpointOptions& checkpointing) {
    bool started_from_checkpoint = false;
    if (checkpointing.enabled) {
        const std::ifstream checkpoint_file(checkpointing.file_name, std::ios::in);
        started_from_checkpoint = checkpoint_file.is_open();
        if (!started_from_checkpoint)
            errno = 0; // Cleanup errno if file doesn't exist
    }

    est_end_time = warmup_length + (clock.end_date() - clock.start_date()) + clock.one_ts();
    assert(est_end_time + Sim::never() < Sim::zero());

    if (started_from_checkpoint)
        resume(checkpointing.file_name);
    else
        start_new(checkpointing);

    // Main phase loop
    run_phase("Intervention period", end_time);

    finish();
}

void Simulation::begin_reports(bool resumed) {
    continuous.init(continuous_config, cts_columns, clock, command_line);
    const mon::ReportLayout layout{.surveys = surveys, .ctsout = continuous.layout()};
    for (mon::Reporter* reporter : reporters)
        reporter->begin(layout, resumed);
}

void Simulation::resume(const std::string& checkpoint_file) {
    begin_reports(true);
    read_checkpoint(checkpoint_file, command_line, clock, master_rngs, genotypes, neonatal_mortality, new_infections,
                    infant_mortality, reporters, recorder, end_time, est_end_time, *population_model,
                    *transmission_model, intervention_manager);
    mon::update_survey_numbers(surveys, recorder);

    /** Calculate ento availability percentiles **/
    per_host_params.calc_availability_percentiles();
}

void Simulation::start_new(const CheckpointOptions& checkpointing) {
    begin_reports(false);
    population_model->create_initial_humans();
    transmission_model->init2(population_model->humans);

    /** Calculate ento availability percentiles **/
    per_host_params.calc_availability_percentiles();

    /** Warm-up phase: 
     * Run the simulation using the equilibrium inoculation rates over one
     * complete lifespan (clock.max_human_age()) to reach immunological
     * equilibrium in all age classes. Don't report any events. */
    end_time = warmup_length;
    run_phase("Warmup", end_time);

    /** Transmission init phase:
     * Fit the emergence rate to the input EIR */
    SimTime iterate = transmission_model->init_iterate();
    while (iterate > Sim::zero()) {
        end_time = end_time + iterate;
        // adjust estimation of final time step: end of current period + length of main phase
        est_end_time = end_time + (clock.end_date() - clock.start_date()) + clock.one_ts();
        run_phase("EIR Calibration", end_time);
        iterate = transmission_model->init_iterate();
    }

    /** Main phase:
     * This procedure starts with the current state of the simulation 
     * It continues updating assuming:
     * (i)         the default (exponential) demographic model
     * (ii)        the entomological input defined by the EIRs in intEIR()
     * (iii)       the intervention packages defined in Intervention()
     * (iv)        the survey times defined in Survey() */
    // reset endTime and estEndTime to their exact value after initIterate()
    est_end_time = end_time = end_time + (clock.end_date() - clock.start_date()) + clock.one_ts();
    clock.start_intervention_period();
    new_infections.pre_main_sim_init();
    infant_mortality.pre_main_sim_init();
    genotypes.pre_main_sim_init();
    population_model->reset_recent_births();
    transmission_model->summarize(recorder); // Only to reset TransmissionModel::inoculationsPerAgeGroup
    mon::init_main_sim(surveys, recorder);

    if (checkpointing.enabled) {
        write_checkpoint(false, checkpointing.file_name, command_line, clock, master_rngs, genotypes,
                         neonatal_mortality, new_infections, infant_mortality, reporters, recorder, end_time,
                         est_end_time, *population_model, *transmission_model, intervention_manager);
        if (checkpointing.stop_after_write)
            throw util::CmdException("Checkpoint test: checkpoint written", util::error::None);
    }
}

void Simulation::finish() {
    std::cerr << '\r' << std::flush; // clean last line of progress-output

    for (Host::Human& human : population_model->humans)
        human.clinical_model->flush_reports();

    const mon::SurveyResults results{
        .surveys = surveys, .recorder = recorder, .all_cause_imr = infant_mortality.all_cause()};
    for (mon::Reporter* reporter : reporters)
        reporter->end(results);
}

void Simulation::run_phase(const std::string& phase, SimTime end) {
    if (command_line.option(util::CommandLine::Verbose))
        logging::info("Starting {}...", phase);

    run_until(end);

    if (command_line.option(util::CommandLine::Verbose))
        logging::info("Finishing {}...", phase);
}

void Simulation::run_until(SimTime end) {
    while (clock.now() < end) {
        step();
        if (step_hook)
            step_hook();
    }
}

void Simulation::step() {
    Population& population = *population_model;
    Transmission::TransmissionModel& transmission = *transmission_model;

    if (command_line.option(util::CommandLine::Verbose) && clock.interv_date() > 0)
        logging::info("Time step: {}, internal days: {} | {}, Intervention Date: {}", clock.now() / clock.one_ts(),
                      clock.now(), est_end_time, clock.interv_date());

    // Monitoring. clock.now() gives time of end of last step,
    // and is when reporting happens in our time-series.
    continuous.update(reporters);
    if (clock.interv_date() == mon::next_survey_date(surveys, recorder)) {
        for (Host::Human& human : population.humans)
            Host::summarize(human, only_new_episode);
        transmission.summarize(recorder);
        mon::conclude_survey(surveys, recorder);
    }

    // Deploy interventions, at time clock.now().
    intervention_manager.deploy(population.humans, transmission);

    // Time step updates. Time steps are mid-day to mid-day.
    // clock.ts0() gives the date at the start of the step, clock.ts1() the date at the end.
    clock.start_update();

    // This should be called before humans contract new infections in the simulation step.
    // This needs the whole population (it is an approximation before all humans are updated).
    transmission.vector_update(population.humans);

    // NOTE: no neonatal mortalities will occur in the first 20 years of warmup
    // (until humans old enough to be pregnate get updated and can be infected).
    neonatal_mortality.update(population.humans, clock);

    for (Host::Human& human : population.humans) {
        if (human.get_dob() + clock.max_human_age() >= warmup_length) // this is last time of possible update
            Host::update(human, transmission, neonatal_mortality, infant_mortality, new_infections);
    }

    population.update();

    // Doesn't matter whether non-updated humans are included (value isn't used
    // before all humans are updated).
    transmission.update_kappa(population.humans);
    transmission.survey_eir();

    clock.end_update();

    if (command_line.option(util::CommandLine::Progress))
        print_progress(last_percent, clock.now(), est_end_time);
    print_errno(clock.now());
}

}
