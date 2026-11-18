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

#include <iostream>
#include <format>
#include <fstream>
#include <gzstream/gzstream.h>

#include "core/Global.h"
#include "core/monitoring/reporter.h"
#include "core/monitoring/recorder.h"
#include "components/interventions/InterventionManager.h"
#include "components/clinical/NeonatalMortality.h"
#include "components/clinical/ClinicalModel.h"

#include "io/checkpoint/checkpoint.h"
#include "core/util/logging.h"

namespace OM {

/** @brief checkpointing functions
*
* readCheckpoint/writeCheckpoint prepare to read/write the file,
* and read/write read and write the actual data. */
//@{
int read_checkpoint_num(const std::string& checkpoint_file_name) {
    std::ifstream checkpoint_file;
    checkpoint_file.open(checkpoint_file_name, std::fstream::in);
    int checkpoint_num = 0;
    checkpoint_file >> checkpoint_num;
    checkpoint_file.close();
    if (!checkpoint_file)
        throw util::CheckpointError("error reading from file \"checkpoint\"");
    return checkpoint_num;
}

void checkpoint(std::istream& stream, const util::CommandLineOptions& command_line, Clock& clock,
                util::MasterRngs& master_rngs, Host::NeonatalMortality& neonatal_mortality,
                Host::NewInfections& new_infections, Clinical::InfantMortality& infant_mortality,
                std::span<mon::Reporter* const> reporters, mon::Recorder& recorder, SimTime& end_time,
                SimTime& est_end_time, Population& population, Transmission::TransmissionModel& transmission,
                const interventions::InterventionManager& intervention_manager,
                interventions::DeploymentState& deployment_state, Clinical::CurrentHealthSystem& health_system) {
    try {
        util::checkpoint::header(stream);
        command_line.checkpoint(stream);
        neonatal_mortality.checkpoint(stream);
        new_infections.checkpoint(stream);
        infant_mortality.checkpoint(stream);
        for (mon::Reporter* reporter : reporters)
            reporter->checkpoint(stream);
        mon::checkpoint(recorder, stream);

        clock.checkpoint_interv_time(stream);
        end_time & stream;
        est_end_time & stream;
        transmission & stream;
        population.checkpoint(stream);
        deployment_state.checkpoint(stream);
        intervention_manager.redeploy_after_resume(deployment_state, {.population = &population.humans,
                                                                      .transmission = &transmission,
                                                                      .clock = &clock,
                                                                      .health_system = &health_system});

        // read last, because other loads may use random numbers or expect time
        // to be negative
        clock.checkpoint_step_times(stream);
        master_rngs.checkpoint(stream);
    } catch (const util::CheckpointError& e) { // append " (pos X of Y bytes)"
        const std::streamoff pos = stream.tellg();
        stream.ignore(std::numeric_limits<std::streamsize>::max() - 1); // skip to end of file
        const std::streamoff size = stream.tellg();
        throw util::CheckpointError(std::format("{} (pos {} of {} bytes)", e.what(), pos, size));
    }

    stream.ignore(std::numeric_limits<std::streamsize>::max() - 1); // skip to end of file
    if (stream.gcount() != 0) {
        throw util::CheckpointError(std::format("Checkpointing file has {} bytes remaining.\n", stream.gcount()));
    } else if (stream.fail())
        throw util::CheckpointError("stream read error");
}

void checkpoint(std::ostream& stream, const util::CommandLineOptions& command_line, Clock& clock,
                util::MasterRngs& master_rngs, Host::NeonatalMortality& neonatal_mortality,
                Host::NewInfections& new_infections, Clinical::InfantMortality& infant_mortality,
                std::span<mon::Reporter* const> reporters, mon::Recorder& recorder, SimTime& end_time,
                SimTime& est_end_time, Population& population, Transmission::TransmissionModel& transmission,
                interventions::DeploymentState& deployment_state) {
    util::checkpoint::header(stream);
    if (!stream.good())
        throw util::CheckpointError("Unable to write to file");

    command_line.checkpoint(stream);
    neonatal_mortality.checkpoint(stream);
    new_infections.checkpoint(stream);
    infant_mortality.checkpoint(stream);
    for (mon::Reporter* reporter : reporters)
        reporter->checkpoint(stream);
    mon::checkpoint(recorder, stream);

    clock.checkpoint_interv_time(stream);
    end_time & stream;
    est_end_time & stream;
    transmission & stream;
    population.checkpoint(stream);
    deployment_state.checkpoint(stream);

    clock.checkpoint_step_times(stream);
    master_rngs.checkpoint(stream);

    if (stream.fail())
        throw util::CheckpointError("stream write error");
}

void write_checkpoint(const bool started_from_checkpoint, const std::string& checkpoint_file_name,
                      const util::CommandLineOptions& command_line, Clock& clock, util::MasterRngs& master_rngs,
                      Host::NeonatalMortality& neonatal_mortality, Host::NewInfections& new_infections,
                      Clinical::InfantMortality& infant_mortality, std::span<mon::Reporter* const> reporters,
                      mon::Recorder& recorder, SimTime& end_time, SimTime& est_end_time, Population& population,
                      Transmission::TransmissionModel& transmission, interventions::DeploymentState& deployment_state) {
    // We alternate between two checkpoints, in case program is closed while writing.
    const int num_checkpoints = 2;

    int old_checkpoint_num = 0, checkpoint_num = 0;
    if (started_from_checkpoint) {
        old_checkpoint_num = read_checkpoint_num(checkpoint_file_name);
        checkpoint_num = mod_nn(old_checkpoint_num + 1, num_checkpoints); // Get next checkpoint number:
    }

    { // Open the next checkpoint file for writing:
        const std::string name = std::format("{}{}.gz", checkpoint_file_name, checkpoint_num);
        ogzstream out(name.c_str(), std::ios::out | std::ios::binary);
        checkpoint(out, command_line, clock, master_rngs, neonatal_mortality, new_infections, infant_mortality,
                   reporters, recorder, end_time, est_end_time, population, transmission, deployment_state);
        out.close();
    }

    { // Indicate which is the latest checkpoint file.
        std::ofstream checkpoint_file;
        checkpoint_file.open(checkpoint_file_name, std::ios::out);
        checkpoint_file << checkpoint_num;
        checkpoint_file.close();
        if (!checkpoint_file)
            throw util::CheckpointError("error writing to file \"checkpoint\"");
    }

    // Truncate the old checkpoint to save disk space, when it existed
    if (old_checkpoint_num != checkpoint_num) {
        const std::string name = std::format("{}{}.gz", checkpoint_file_name, old_checkpoint_num);
        std::ofstream out(name, std::ios::out | std::ios::binary);
        out.close();
    }
}

void read_checkpoint(const std::string& checkpoint_file_name, const util::CommandLineOptions& command_line,
                     Clock& clock, util::MasterRngs& master_rngs, Host::NeonatalMortality& neonatal_mortality,
                     Host::NewInfections& new_infections, Clinical::InfantMortality& infant_mortality,
                     std::span<mon::Reporter* const> reporters, mon::Recorder& recorder, SimTime& end_time,
                     SimTime& est_end_time, Population& population, Transmission::TransmissionModel& transmission,
                     const interventions::InterventionManager& intervention_manager,
                     interventions::DeploymentState& deployment_state, Clinical::CurrentHealthSystem& health_system) {
    const int checkpoint_num = read_checkpoint_num(checkpoint_file_name);

    // Open the latest file
    const std::string name = std::format("{}{}.gz", checkpoint_file_name, checkpoint_num);
    igzstream in(name.c_str(), std::ios::in | std::ios::binary);
    //Note: gzstreams are considered "good" when file not open!
    if (!(in.good() && in.rdbuf()->is_open()))
        throw util::CheckpointError("Unable to read file");
    checkpoint(in, command_line, clock, master_rngs, neonatal_mortality, new_infections, infant_mortality, reporters,
               recorder, end_time, est_end_time, population, transmission, intervention_manager, deployment_state,
               health_system);
    in.close();

    logging::info("{}t loaded checkpoint", clock.in_steps(clock.now()));
}

}
