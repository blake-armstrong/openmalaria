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

#ifndef HMOD_COMPONENTS_MODEL_PARTS
#define HMOD_COMPONENTS_MODEL_PARTS

#include "components/clinical/CMDecisionTree.h"
#include "components/clinical/ClinicalParams.h"
#include "components/host/InfectionIncidenceModel.h"
#include "components/host/PopulationAgeStructure.h"
#include "components/interventions/InterventionManager.h"
#include "components/registries.h"
#include "components/transmission/PerHost.h"
#include "components/within_host/Diagnostic.h"
#include "components/within_host/Genotypes.h"
#include "components/within_host/WithinHostModel.h"
#include "core/Clock.h"
#include "core/Global.h"
#include "core/Parameters.h"
#include "core/config/scenario.h"
#include "core/monitoring/surveys.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace OM { // NOLINT(readability-identifier-naming)

struct ModelParts {
    util::CommandLineOptions command_line;
    ComponentRegistries registries;
    mon::Surveys surveys;
    TimeSettings time_settings;
    util::ModelOptionFlags options;
    Parameters parameters;
    WithinHost::GenotypeRegistry genotypes;
    WithinHost::DiagnosticRegistry diagnostics;
    WithinHost::WithinHostModel within_host;
    Clinical::DecisionTreeLibrary decision_trees;
    Clinical::ClinicalParams clinical;
    const WithinHost::Diagnostic* neonatal_diagnostic = nullptr;
    Host::InfectionIncidenceParams infection_incidence;
    AgeStructure age_structure;
    Transmission::PerHostParams per_host_params;
    interventions::InterventionManager interventions;
    config::Entomology entomology;
    std::optional<config::Continuous> continuous;
    size_t population_size = 0;
    uint64_t seed = 0;
    bool only_new_episode = false;
    double annual_eir = 0.0;
    SimTime warmup_length = 0;
};

}

#endif
