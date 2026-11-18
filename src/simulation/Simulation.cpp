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

#include "simulation/Simulation.h"

#include "io/checkpoint/checkpoint.h"
#include "core/util/CommandLine.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/random.h"

#include "monitoring/Monitoring.h"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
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

void print_errno(SimTime now) {
    if (errno != 0) {
        logging::error("t = {} Please report! Error: : {}", static_cast<int>(now), std::strerror(errno));
        errno = 0;
    }
}

}

Simulation::Simulation(const std::shared_ptr<const Model>& model) : Simulation(model, model->seed()) {}

Simulation::Simulation(std::shared_ptr<const Model> model, uint64_t seed)
    : shared_model(std::move(model)), recorder(mon::make_recorder(shared_model->surveys())),
      clock(shared_model->time_settings()), master_rngs(seed), current_health_system(shared_model->clinical(), clock),
      infant_mortality(shared_model->clinical().non_malaria_infant_mortality, clock),
      neonatal_mortality(shared_model->neonatal_diagnostic(), clock) {
    const Model& m = *shared_model;
    cts_columns.add_column("new infections",
                           [this](mon::CtsValues& row) { row.emplace_back(new_infections.take_count()); });
    population_model = std::make_unique<Population>(m.population_size(), m.age_structure(),
                                                    Host::HumanParams{.per_host = &m.per_host_params(),
                                                                      .infection_incidence = &m.infection_incidence(),
                                                                      .options = &m.options(),
                                                                      .within_host = &m.within_host(),
                                                                      .clinical = &current_health_system,
                                                                      .interventions = &m.interventions(),
                                                                      .surveys = &m.surveys(),
                                                                      .recorder = &recorder,
                                                                      .clock = &clock},
                                                    master_rngs.population);
    transmission_model = Transmission::create_transmission_model(
        m.registries().transmission,
        Transmission::TransmissionSetup{.entomology = &m.entomology(),
                                        .population_size = static_cast<int>(m.population_size()),
                                        .genotypes = &m.genotypes(),
                                        .options = &m.options(),
                                        .clock = &clock},
        m.per_host_params(), master_rngs.transmission, cts_columns);

    register_continuous_population_callbacks(cts_columns, *population_model, m.diagnostics());
    transmission_model->register_population_columns(cts_columns, population_model->humans);
    if (auto* vector_model = dynamic_cast<Transmission::VectorModel*>(transmission_model.get()))
        vector_model->apply_interventions(m.interventions().vector_interventions_to_apply());

    clock.reset_time();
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

    est_end_time = shared_model->human_warmup_length() + (clock.end_date() - clock.start_date()) + clock.one_ts();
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
    continuous.init(shared_model->continuous(), cts_columns, clock);
    const mon::ReportLayout layout{.surveys = &shared_model->surveys(), .ctsout = continuous.layout()};
    for (mon::Reporter* reporter : reporters)
        reporter->begin(layout, resumed);
}

void Simulation::resume(const std::string& checkpoint_file) {
    begin_reports(true);
    read_checkpoint(checkpoint_file, shared_model->command_line(), clock, master_rngs, neonatal_mortality,
                    new_infections, infant_mortality, reporters, recorder, end_time, est_end_time, *population_model,
                    *transmission_model, shared_model->interventions(), deployment_state, current_health_system);
    mon::update_survey_numbers(shared_model->surveys(), recorder);
}

void Simulation::start_new(const CheckpointOptions& checkpointing) {
    begin_reports(false);
    population_model->create_initial_humans();
    transmission_model->init2(population_model->humans);

    /** Warm-up phase: 
     * Run the simulation using the equilibrium inoculation rates over one
     * complete lifespan (clock.max_human_age()) to reach immunological
     * equilibrium in all age classes. Don't report any events. */
    end_time = shared_model->human_warmup_length();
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
    population_model->reset_recent_births();
    transmission_model->summarize(recorder); // Only to reset TransmissionModel::inoculationsPerAgeGroup
    mon::init_main_sim(shared_model->surveys(), recorder);

    if (checkpointing.enabled) {
        write_checkpoint(false, checkpointing.file_name, shared_model->command_line(), clock, master_rngs,
                         neonatal_mortality, new_infections, infant_mortality, reporters, recorder, end_time,
                         est_end_time, *population_model, *transmission_model, deployment_state);
        if (checkpointing.stop_after_write)
            throw util::CmdException("Checkpoint test: checkpoint written", util::error::None);
    }
}

void Simulation::finish() {
    std::cerr << '\r' << std::flush; // clean last line of progress-output

    for (Host::Human& human : population_model->humans)
        human.clinical_model->flush_reports();

    const mon::SurveyResults results{
        .surveys = &shared_model->surveys(), .recorder = &recorder, .all_cause_imr = infant_mortality.all_cause()};
    for (mon::Reporter* reporter : reporters)
        reporter->end(results);
}

void Simulation::run_phase(const std::string& phase, SimTime end) {
    if (shared_model->command_line().option(util::CommandLine::Verbose))
        logging::info("Starting {}...", phase);

    run_until(end);

    if (shared_model->command_line().option(util::CommandLine::Verbose))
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

    if (shared_model->command_line().option(util::CommandLine::Verbose) && clock.interv_date() > 0)
        logging::info("Time step: {}, internal days: {} | {}, Intervention Date: {}", clock.now() / clock.one_ts(),
                      clock.now(), est_end_time, clock.interv_date());

    // Monitoring. clock.now() gives time of end of last step,
    // and is when reporting happens in our time-series.
    continuous.update(reporters);
    if (clock.interv_date() == mon::next_survey_date(shared_model->surveys(), recorder)) {
        for (Host::Human& human : population.humans)
            Host::summarize(human, shared_model->survey_only_new_episode());
        transmission.summarize(recorder);
        mon::conclude_survey(shared_model->surveys(), recorder);
    }

    // Deploy interventions, at time clock.now().
    shared_model->interventions().deploy(deployment_state, {.population = &population.humans,
                                                            .transmission = &transmission,
                                                            .clock = &clock,
                                                            .health_system = &current_health_system});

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
        if (human.get_dob() + clock.max_human_age() >=
            shared_model->human_warmup_length()) // this is last time of possible update
            Host::update(human, transmission, neonatal_mortality, infant_mortality, new_infections);
    }

    population.update();

    // Doesn't matter whether non-updated humans are included (value isn't used
    // before all humans are updated).
    transmission.update_kappa(population.humans);
    transmission.survey_eir();

    clock.end_update();

    if (shared_model->command_line().option(util::CommandLine::Progress))
        print_progress(last_percent, clock.now(), est_end_time);
    print_errno(clock.now());
}

}
