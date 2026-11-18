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

#include <memory>
#include <string_view>

namespace OM { // NOLINT(readability-identifier-naming)
struct ModelParts;
namespace Clinical {
class DecisionTreeLibrary;
}

namespace interventions {

using HumanComponentRegistry =
    Registry<HumanInterventionComponent, ComponentId, const ModelParts&, Clinical::DecisionTreeLibrary&>;

std::string_view component_name(const config::HumanComponent::Kind& kind);

void register_human_components(HumanComponentRegistry& registry);

std::unique_ptr<HumanInterventionComponent> create_human_component(const config::HumanComponent::Kind& kind,
                                                                   ComponentId id, const ModelParts& model,
                                                                   Clinical::DecisionTreeLibrary& decision_trees);

}

}

#endif
