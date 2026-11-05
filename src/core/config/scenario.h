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

#ifndef HMOD_CONFIG_SCENARIO
#define HMOD_CONFIG_SCENARIO

#include "core/config/age_group_values.h"
#include "core/config/demography.h"
#include "core/config/entomology.h"
#include "core/config/health_system.h"
#include "core/config/interventions.h"
#include "core/config/model_setup.h"
#include "core/config/monitoring.h"
#include "core/config/within_host.h"

#include <optional>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct Scenario {
    ModelSetup model_setup;
    std::optional<int> analysis_no;
    Demography demography;
    Entomology entomology;
    std::optional<ParasiteGenetics> parasite_genetics;
    Monitoring monitoring;
    std::vector<Diagnostic> diagnostics;
    AgeGroupValues availability_to_mosquitoes;
    Clinical clinical;
    WithinHost within_host;
    HealthSystem health_system;
    Interventions interventions;
    bool operator==(const Scenario&) const = default;
};

}

#endif
