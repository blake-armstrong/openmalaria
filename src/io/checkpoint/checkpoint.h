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

#ifndef HMOD_GENERAL_CHECKPOINT_H
#define HMOD_GENERAL_CHECKPOINT_H

#include "core/Global.h"
#include "components/clinical/ClinicalModel.h"
#include "components/clinical/NeonatalMortality.h"
#include "components/within_host/Genotypes.h"
#include "components/host/Population.h"
#include "components/transmission/transmission.h"
#include "components/interventions/InterventionManager.h"
#include "core/util/CommandLine.h"
#include "core/util/random.h"

#include <span>

namespace OM {
namespace mon {
class Reporter;
struct Recorder;
}

/** @brief checkpointing functions
    *
    * readCheckpoint/writeCheckpoint prepare to read/write the file,
    * and read/write read and write the actual data. */
void write_checkpoint(const bool started_from_checkpoint, const std::string& checkpoint_file_name,
                      const util::CommandLineOptions& command_line, Clock& clock, util::MasterRngs& master_rngs,
                      WithinHost::GenotypeRegistry& genotypes, Host::NeonatalMortality& neonatal_mortality,
                      Host::NewInfections& new_infections, Clinical::InfantMortality& infant_mortality,
                      std::span<mon::Reporter* const> reporters, mon::Recorder& recorder, SimTime& end_time,
                      SimTime& est_end_time, Population& population, Transmission::TransmissionModel& transmission,
                      interventions::InterventionManager& intervention_manager);

void read_checkpoint(const std::string& checkpoint_file_name, const util::CommandLineOptions& command_line,
                     Clock& clock, util::MasterRngs& master_rngs, WithinHost::GenotypeRegistry& genotypes,
                     Host::NeonatalMortality& neonatal_mortality, Host::NewInfections& new_infections,
                     Clinical::InfantMortality& infant_mortality, std::span<mon::Reporter* const> reporters,
                     mon::Recorder& recorder, SimTime& end_time, SimTime& est_end_time, Population& population,
                     Transmission::TransmissionModel& transmission,
                     interventions::InterventionManager& intervention_manager);
}

#endif