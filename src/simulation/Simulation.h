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

#ifndef HMOD_SIMULATION
#define HMOD_SIMULATION

#include "components/clinical/ClinicalModel.h"
#include "components/clinical/ClinicalParams.h"
#include "components/clinical/NeonatalMortality.h"
#include "components/host/InfectionIncidenceModel.h"
#include "components/host/Population.h"
#include "components/interventions/InterventionManager.h"
#include "components/transmission/TransmissionModel.h"
#include "core/Clock.h"
#include "core/Global.h"
#include "core/monitoring/continuous.h"
#include "core/monitoring/cts_columns.h"
#include "core/monitoring/recorder.h"
#include "core/monitoring/reporter.h"
#include "core/util/random.h"
#include "simulation/Model.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace OM {

struct CheckpointOptions {
    std::string file_name = "checkpoint";
    bool enabled = false;
    bool stop_after_write = false;
};

class Simulation {
public:
    explicit Simulation(const std::shared_ptr<const Model>& model);
    Simulation(std::shared_ptr<const Model> model, uint64_t seed);
    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;
    Simulation(Simulation&&) = delete;
    Simulation& operator=(Simulation&&) = delete;
    ~Simulation();

    void run(const CheckpointOptions& checkpointing);
    void run_phase(const std::string& phase, SimTime end);
    void run_until(SimTime end);
    void step();
    void set_step_hook(std::function<void()> hook) { step_hook = std::move(hook); }
    void add_reporter(mon::Reporter& reporter) { reporters.push_back(&reporter); }

    Population& population() { return *population_model; }
    Transmission::TransmissionModel& transmission() { return *transmission_model; }

private:
    void start_new(const CheckpointOptions& checkpointing);
    void resume(const std::string& checkpoint_file);
    void finish();
    void begin_reports(bool resumed);
    const ModelParts& parts() const { return shared_model->parts(); }

    std::shared_ptr<const Model> shared_model;
    std::function<void()> step_hook;
    std::vector<mon::Reporter*> reporters;
    mon::Recorder recorder;
    mon::CtsColumns cts_columns;
    mon::Continuous continuous;
    Clock clock;
    util::MasterRngs master_rngs;
    Clinical::CurrentHealthSystem current_health_system;
    Clinical::InfantMortality infant_mortality;
    Host::NeonatalMortality neonatal_mortality;
    Host::NewInfections new_infections;
    interventions::DeploymentState deployment_state;
    std::unique_ptr<Population> population_model;
    std::unique_ptr<Transmission::TransmissionModel> transmission_model;
    SimTime end_time = 0;
    SimTime est_end_time = 0;
    int last_percent = -1;
};

}

#endif
