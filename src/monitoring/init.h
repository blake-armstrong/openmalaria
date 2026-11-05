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

#ifndef H_OM_MON_INIT
#define H_OM_MON_INIT

#include "core/Global.h"
#include "core/config/monitoring.h"

#include <cstddef>

namespace OM {
class Clock;
}
namespace OM::util {
class CommandLineOptions;
}
namespace OM::interventions {
class InterventionManager;
}
namespace OM::WithinHost { // NOLINT(readability-identifier-naming)
class DiagnosticRegistry;
class GenotypeRegistry;
}

namespace OM::mon {

struct MonitoringState;

SimTime read_survey_dates(MonitoringState& state, const config::Monitoring& monitoring, const Clock& clock,
                          const util::CommandLineOptions& command_line);
void init_reporting(MonitoringState& state, const config::SurveyOptions& survey_options, size_t n_species,
                    size_t n_drugs, const WithinHost::DiagnosticRegistry& diagnostics,
                    const WithinHost::GenotypeRegistry& genotypes);
void init_cohorts(MonitoringState& state, const config::Monitoring& monitoring,
                  const interventions::InterventionManager& interventions);

} // namespace OM::mon

#endif
