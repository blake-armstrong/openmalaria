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

#include "components/transmission/vector_interventions.h"
#include "core/util/SpeciesIndexChecker.h"
#include "core/util/errors.h"

#include <format>

namespace OM::Transmission { // NOLINT(readability-identifier-naming)

namespace {

util::DecayingEffect decaying(double initial, const config::DecayFunction& decay, const char* name,
                              const TimeSettings& settings) {
    return {.initial = initial, .decay = util::DecayFunction::make_object(decay, name, settings)};
}

void check_in_unit_range(double initial, const char* message) {
    if (initial < 0 || initial > 1)
        throw util::XmlScenarioError(message);
}

}

PerSpecies<VectorPopSpecies> make_vector_pop(const config::VectorIntervention& intervention,
                                             const SpeciesIndex& species_index, const TimeSettings& settings) {
    PerSpecies<VectorPopSpecies> species;
    util::SpeciesIndexChecker checker(intervention.name, species_index);
    for (const config::VectorSpeciesIntervention& anoph : intervention.anopheles) {
        const size_t index = checker.get_index(anoph.mosquito);
        VectorPopSpecies effects;
        if (anoph.emergence_reduction.has_value()) {
            const config::VectorEffect& effect = *anoph.emergence_reduction;
            if (effect.initial > 1.0)
                throw util::XmlScenarioError("emergenceReduction intervention: initial effect must be ≤ 1");
            effects.emergence_reduction = decaying(effect.initial, effect.decay, "emergenceReduction", settings);
        }
        if (anoph.prob_additional_death_sugar_feeding.has_value()) {
            const config::VectorEffect& effect = *anoph.prob_additional_death_sugar_feeding;
            if (effect.initial < -1.0)
                throw util::XmlScenarioError(
                    "probAdditionalDeathSugarFeeding intervention: initial effect must be ≥ -1");
            effects.prob_additional_death_sugar_feeding =
                decaying(effect.initial, effect.decay, "seekingDeathRateIncrease", settings);
        }
        if (anoph.seeking_death_rate_increase.has_value()) {
            const config::VectorEffect& effect = *anoph.seeking_death_rate_increase;
            if (effect.initial < -1.0)
                throw util::XmlScenarioError("seekingDeathRateIncrease intervention: initial effect must be ≥ -1");
            effects.seeking_death_rate_increase =
                decaying(effect.initial, effect.decay, "seekingDeathRateIncrease", settings);
        }
        if (anoph.prob_death_ovipositing.has_value()) {
            const config::VectorEffect& effect = *anoph.prob_death_ovipositing;
            if (effect.initial < 0.0 || effect.initial > 1.0)
                throw util::XmlScenarioError(
                    "probDeathOvipositing intrevention: initial effect must be in range [0,1]");
            effects.prob_death_ovipositing = decaying(effect.initial, effect.decay, "probDeathOvipositing", settings);
        }
        species.emplace_back(index, std::move(effects));
    }
    checker.check_none_missed();
    return species;
}

PerSpecies<TrapParams> make_trap(const config::VectorTrap& trap, size_t instance, const SpeciesIndex& species_index,
                                 const TimeSettings& settings) {
    const std::string name = trap.name.value_or(std::format("vector trap intervention {}", instance + 1));
    PerSpecies<TrapParams> species;
    util::SpeciesIndexChecker checker(name, species_index);
    for (const config::VectorTrapSpecies& anoph : trap.description) {
        const size_t index = checker.get_index(anoph.mosquito);
        species.emplace_back(index, TrapParams{.rel_avail = anoph.relative_availability,
                                               .avail_decay = util::DecayFunction::make_object(
                                                   anoph.decay_of_availability, "decayOfAvailability", settings)});
    }
    checker.check_none_missed();
    return species;
}

NhhModification make_nhh_modification(const config::NonHumanHostsModification& modification, size_t instance,
                                      const SpeciesIndex& species_index, const TimeSettings& settings) {
    NhhModification result{.name = modification.non_human_hosts_name, .instance = instance, .species = {}};
    const config::DecayFunction& decay = modification.decay;
    util::SpeciesIndexChecker checker(result.name, species_index);
    for (const config::NonHumanHostsSpeciesModification& anoph : modification.anopheles) {
        const size_t index = checker.get_index(anoph.mosquito);
        NhhModificationSpecies effects;
        if (anoph.availability_reduction.has_value()) {
            const double initial = *anoph.availability_reduction;
            if (initial > 1.0)
                throw util::XmlScenarioError("availabilityReduction intervention: initial effect must be <= 1");
            effects.availability_reduction = decaying(initial, decay, "availabilityReduction", settings);
        }
        if (anoph.preprandial_killing_effect.has_value()) {
            const double initial = *anoph.preprandial_killing_effect;
            check_in_unit_range(initial,
                                "PreprandialKillingEffect intervention: initial effect must be between 0 and 1");
            effects.preprandial_killing = decaying(initial, decay, "reduceP_B_I", settings);
        }
        if (anoph.postprandial_killing_effect.has_value()) {
            const double initial = *anoph.postprandial_killing_effect;
            check_in_unit_range(initial,
                                "PostprandialKillingEffect intervention: initial effect must be between 0 and 1");
            effects.postprandial_killing = decaying(initial, decay, "reduceP_C_I", settings);
        }
        if (anoph.resting_killing_effect.has_value()) {
            const double initial = *anoph.resting_killing_effect;
            check_in_unit_range(initial,
                                "RestingKillingEffect intervention: initial effect must be be between 0 and 1");
            effects.resting_killing = decaying(initial, decay, "reduceP_D_I", settings);
        }
        if (anoph.fecundity_reduction.has_value()) {
            const double initial = *anoph.fecundity_reduction;
            check_in_unit_range(initial, "FecundityReduction intervention: initial effect must be be between 0 and 1");
            effects.fecundity_reduction = decaying(initial, decay, "reduceFecundity", settings);
        }
        result.species.emplace_back(index, std::move(effects));
    }
    checker.check_none_missed();
    return result;
}

}
