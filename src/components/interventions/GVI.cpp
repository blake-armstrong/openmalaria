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

#include "core/Global.h"
#include "components/interventions/GVI.h"
#include "components/interventions/intervention_host.h"
#include "core/util/SpeciesIndexChecker.h"
#include "core/util/errors.h"
#include "core/util/CommandLine.h"
#include "core/config/interventions.h"
#include <cmath>

namespace OM::interventions {

GVIComponent::GVIComponent(ComponentId id, const config::Gvi& elt,
                           const std::map<std::string, size_t>& species_name_map, const Clock& clock,
                           const util::CommandLineOptions& command_line)
    : Transmission::HumanVectorInterventionComponent(id), sim_clock(&clock) {
    decay = DecayFunction::make_object(elt.decay, "interventions.human.vector.decay", clock, command_line);
    const double prop_use = elt.usage.value_or(1.0);
    if (!(prop_use >= 0.0 && prop_use <= 1.0)) {
        throw util::XmlScenarioError("GVI.description.usage: must be within range [0,1]");
    }

    species.resize(species_name_map.size());
    util::SpeciesIndexChecker checker("GVI intervention", species_name_map);
    for (const config::GviAnopheles& it : elt.anopheles_params) {
        species[checker.get_index(it.mosquito)].init(it, prop_use);
    }
    checker.check_none_missed();
}

void GVIComponent::deploy(InterventionHost& host, mon::DeployMethod method, VaccineLimits) const {
    host.deploy_vector_component(*this);
    host.record_deploy(mon::measure("nMassGVI"), mon::measure("nCtsGVI"), method);
}

component_types::Type GVIComponent::component_type() const { return component_types::GVI; }

void GVIComponent::print_details(std::ostream& out) const { out << id().id << "\tGVI"; }

std::unique_ptr<PerHostInterventionData> GVIComponent::make_human_part(LocalRng& rng) const {
    return std::make_unique<HumanGVI>(rng, *this);
}
std::unique_ptr<PerHostInterventionData> GVIComponent::make_human_part(std::istream& stream, ComponentId id) const {
    return std::make_unique<HumanGVI>(stream, id, *this);
}

void GVIComponent::GVIAnopheles::init(const config::GviAnopheles& elt, double proportion_use) {
    assert((std::isnan)(deterrency)); // double init
    deterrency = elt.deterrency.value_or(0.0);
    preprandial_killing = elt.preprandial_killing_effect.value_or(0.0);
    postprandial_killing = elt.postprandial_killing_effect.value_or(0.0);
    fecundity_reduction = elt.fecundity_reduction.value_or(0.0);
    // Simpler version of ITN usage/action:
    const double prop_active = elt.prop_active;
    if (prop_active != 1.0 && prop_active != 0.0)
        throw util::XmlScenarioError("GVI.description.propActive: must be either 0 or 1");

    assert(proportion_use >= 0.0 && proportion_use <= 1.0);
    assert(prop_active >= 0.0 && prop_active <= 1.0);
    proportion_protected = proportion_use * prop_active;
    proportion_unprotected = 1.0 - proportion_protected;
}

// ———  per-human data  ———
HumanGVI::HumanGVI(LocalRng& rng, const GVIComponent& params)
    : PerHostInterventionData(params.id(), params.clock().now_or_ts1()), component(&params) {
    // Varience factor of decay is sampled once per human: human is assumed
    // to account for most variance.
    decay_het = params.decay->het_sample(rng);
}

void HumanGVI::redeploy(LocalRng& rng, const Transmission::HumanVectorInterventionComponent&) {
    deploy_time = component->clock().now_or_ts1();
}

void HumanGVI::update(InterventionHost& host) {}

double HumanGVI::relative_attractiveness(size_t species_index) const {
    const GVIComponent& params = *component;
    const GVIComponent::GVIAnopheles& anoph = params.species[species_index];
    const double effect = (1.0 - anoph.deterrency * get_effect_survival(params));
    return anoph.by_protection(effect);
}

double HumanGVI::preprandial_survival_factor(size_t species_index) const {
    const GVIComponent& params = *component;
    const GVIComponent::GVIAnopheles& anoph = params.species[species_index];
    const double effect = (1.0 - anoph.preprandial_killing * get_effect_survival(params));
    return anoph.by_protection(effect);
}

double HumanGVI::postprandial_survival_factor(size_t species_index) const {
    const GVIComponent& params = *component;
    const GVIComponent::GVIAnopheles& anoph = params.species[species_index];
    const double effect = (1.0 - anoph.postprandial_killing * get_effect_survival(params));
    return anoph.by_protection(effect);
}
double HumanGVI::rel_fecundity(size_t species_index) const {
    const GVIComponent& params = *component;
    const GVIComponent::GVIAnopheles& anoph = params.species[species_index];
    const double effect = (1.0 - anoph.fecundity_reduction * get_effect_survival(params));
    return anoph.by_protection(effect);
}

void HumanGVI::checkpoint(std::ostream& stream) {
    deploy_time & stream;
    component->decay->checkpoint_sample(decay_het, stream);
}
HumanGVI::HumanGVI(std::istream& stream, ComponentId id, const GVIComponent& params)
    : PerHostInterventionData(id, params.clock().now()), component(&params) {
    deploy_time & stream;
    component->decay->checkpoint_sample(decay_het, stream);
}

}
