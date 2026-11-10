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

#include "io/xml/vector_intervention.h"

#include "io/xml/decay_function.h"
#include "io/xml/optional_attribute.h"
#include "schema/interventions.h"

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

std::optional<config::VectorEffect> effect_config(const auto& element, const LoadOptions& options) {
    if (!element.present())
        return std::nullopt;
    return config::VectorEffect{.initial = element.get().getInitial(),
                                .decay = to_config(element.get().getDecay(), options)};
}

}

config::VectorSpeciesIntervention to_config(const scnXml::VectorSpeciesIntervention& species,
                                            const LoadOptions& options) {
    return {
        .mosquito = species.getMosquito(),
        .seeking_death_rate_increase = effect_config(species.getSeekingDeathRateIncrease(), options),
        .prob_death_ovipositing = effect_config(species.getProbDeathOvipositing(), options),
        .emergence_reduction = effect_config(species.getEmergenceReduction(), options),
        .prob_additional_death_sugar_feeding = effect_config(species.getProbAdditionalDeathSugarFeeding(), options),
    };
}

config::VectorIntervention to_config(const scnXml::VectorIntervention& intervention, const LoadOptions& options) {
    config::VectorIntervention out{.name = intervention.getName()};
    out.anopheles.reserve(intervention.getDescription().getAnopheles().size());
    for (const scnXml::VectorSpeciesIntervention& species : intervention.getDescription().getAnopheles())
        out.anopheles.push_back(to_config(species, options));
    return out;
}

config::VectorTrap to_config(const scnXml::VectorTrap& trap, const LoadOptions& options) {
    config::VectorTrap out{.name = optional_attribute(trap.getName())};
    out.description.reserve(trap.getDescription().size());
    for (const scnXml::Description1& species : trap.getDescription())
        out.description.push_back({
            .mosquito = species.getMosquito(),
            .relative_availability = species.getRelativeAvailability().getValue(),
            .decay_of_availability = to_config(species.getDecayOfAvailability(), options),
        });
    return out;
}

}
