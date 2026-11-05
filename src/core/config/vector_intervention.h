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

#ifndef HMOD_CONFIG_VECTOR_INTERVENTION
#define HMOD_CONFIG_VECTOR_INTERVENTION

#include "core/config/decay_function.h"

#include <optional>
#include <string>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct VectorEffect {
    double initial = 0.0;
    DecayFunction decay;
    bool operator==(const VectorEffect&) const = default;
};

struct VectorSpeciesIntervention {
    std::string mosquito;
    std::optional<VectorEffect> seeking_death_rate_increase;
    std::optional<VectorEffect> prob_death_ovipositing;
    std::optional<VectorEffect> emergence_reduction;
    std::optional<VectorEffect> prob_additional_death_sugar_feeding;
    bool operator==(const VectorSpeciesIntervention&) const = default;
};

struct VectorIntervention {
    std::string name;
    std::vector<VectorSpeciesIntervention> anopheles;
    bool operator==(const VectorIntervention&) const = default;
};

struct VectorTrapSpecies {
    std::string mosquito;
    double relative_availability = 0.0;
    DecayFunction decay_of_availability;
    bool operator==(const VectorTrapSpecies&) const = default;
};

struct VectorTrap {
    std::optional<std::string> name;
    std::vector<VectorTrapSpecies> description;
    bool operator==(const VectorTrap&) const = default;
};

}

#endif
