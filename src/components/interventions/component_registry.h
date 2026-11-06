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

#ifndef HMOD_INTERVENTIONS_COMPONENT_REGISTRY
#define HMOD_INTERVENTIONS_COMPONENT_REGISTRY

#include "components/interventions/Interfaces.h"
#include "core/config/interventions.h"
#include "core/registry.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace OM { // NOLINT(readability-identifier-naming)
namespace util {
class ModelOptionFlags;
class CommandLineOptions;
}
namespace WithinHost { // NOLINT(readability-identifier-naming)
class DiagnosticRegistry;
class GenotypeRegistry;
}
namespace pk_pd {
struct PkPdParams;
}
namespace Clinical {
class DecisionTreeLibrary;
}

namespace interventions {

class InterventionManager;

struct ComponentSetup {
    const InterventionManager* manager = nullptr;
    const WithinHost::DiagnosticRegistry* diagnostics = nullptr;
    const WithinHost::GenotypeRegistry* genotypes = nullptr;
    const pk_pd::PkPdParams* pk_pd = nullptr;
    Clinical::DecisionTreeLibrary* decision_trees = nullptr;
    const util::ModelOptionFlags* options = nullptr;
    const util::CommandLineOptions* command_line = nullptr;
    const Clock* clock = nullptr;
    const std::map<std::string, std::size_t>* species_index_map = nullptr;
    bool first_vaccine = true;
};

using HumanComponentRegistry = Registry<HumanInterventionComponent, ComponentId, ComponentSetup&>;

std::string_view component_name(const config::HumanComponent::Kind& kind);

void register_human_components(HumanComponentRegistry& registry);

std::unique_ptr<HumanInterventionComponent> create_human_component(const HumanComponentRegistry& registry,
                                                                   const config::HumanComponent::Kind& kind,
                                                                   ComponentId id, ComponentSetup& setup);

}

}

#endif
