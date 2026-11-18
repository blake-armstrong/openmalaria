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

#ifndef OM_TRANSMISSION_VECTOR_INTERVENTIONS
#define OM_TRANSMISSION_VECTOR_INTERVENTIONS

#include "core/config/interventions.h"
#include "core/config/vector_intervention.h"
#include "core/util/DecayFunction.h"
#include "core/util/SimpleDecayingValue.h"

#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace OM::Transmission { // NOLINT(readability-identifier-naming)

using SpeciesIndex = std::map<std::string, size_t>;

template <typename T> using PerSpecies = std::vector<std::pair<size_t, T>>;

struct VectorPopSpecies {
    std::optional<util::DecayingEffect> emergence_reduction;
    std::optional<util::DecayingEffect> prob_additional_death_sugar_feeding;
    std::optional<util::DecayingEffect> seeking_death_rate_increase;
    std::optional<util::DecayingEffect> prob_death_ovipositing;
};

struct TrapParams {
    double rel_avail = std::numeric_limits<double>::signaling_NaN();
    std::shared_ptr<const util::DecayFunction> avail_decay;
};

struct NhhModificationSpecies {
    std::optional<util::DecayingEffect> availability_reduction;
    std::optional<util::DecayingEffect> preprandial_killing;
    std::optional<util::DecayingEffect> postprandial_killing;
    std::optional<util::DecayingEffect> resting_killing;
    std::optional<util::DecayingEffect> fecundity_reduction;
};

struct NhhModification {
    std::string name;
    size_t instance = 0;
    PerSpecies<NhhModificationSpecies> species;
};

struct VectorInterventions {
    std::vector<PerSpecies<VectorPopSpecies>> vector_pop;
    std::vector<PerSpecies<TrapParams>> traps;
    std::vector<NhhModification> nhh_modifications;
};

PerSpecies<VectorPopSpecies> make_vector_pop(const config::VectorIntervention& intervention,
                                             const SpeciesIndex& species_index, const TimeSettings& settings);

PerSpecies<TrapParams> make_trap(const config::VectorTrap& trap, size_t instance, const SpeciesIndex& species_index,
                                 const TimeSettings& settings);

NhhModification make_nhh_modification(const config::NonHumanHostsModification& modification, size_t instance,
                                      const SpeciesIndex& species_index, const TimeSettings& settings);

}

#endif
