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

#include "io/xml/interventions.h"

#include "io/xml/decay_function.h"
#include "io/xml/decision_tree.h"
#include "io/xml/optional_attribute.h"
#include "io/xml/sampled_value.h"
#include "schema/interventions.h"

#include <vector>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

std::vector<std::string> component_ids(const auto& components) {
    std::vector<std::string> ids;
    ids.reserve(components.size());
    for (const scnXml::Component& component : components)
        ids.push_back(component.getId());
    return ids;
}

std::vector<double> values(const auto& sequence) {
    std::vector<double> out;
    out.reserve(sequence.size());
    for (const scnXml::DoubleValue& value : sequence)
        out.push_back(value.getValue());
    return out;
}

std::optional<double> optional_value(const auto& element) {
    if (element.present())
        return element.get().getValue();
    return std::nullopt;
}

config::VaccinePhenotype phenotype_config(const scnXml::VaccinePhenotype& phenotype) {
    config::VaccinePhenotype out{.name = optional_attribute(phenotype.getName()),
                                 .initial_efficacy = values(phenotype.getInitialEfficacy())};
    out.restrictions.reserve(phenotype.getRestriction().size());
    for (const scnXml::PhenotypeRestriction& restriction : phenotype.getRestriction())
        out.restrictions.push_back({.on_locus = restriction.getOnLocus(), .to_allele = restriction.getToAllele()});
    return out;
}

config::IrsDeterrency irs_deterrency(const scnXml::IRSDeterrency& elt) {
    return {.insecticide_factor = elt.getInsecticideFactor(),
            .insecticide_scaling_factor = elt.getInsecticideScalingFactor()};
}

config::IrsKillingEffect irs_killing_effect(const scnXml::IRSKillingEffect& elt) {
    return {.base_factor = elt.getBaseFactor(),
            .insecticide_factor = elt.getInsecticideFactor(),
            .insecticide_scaling_factor = elt.getInsecticideScalingFactor()};
}

config::ItnDeterrency itn_deterrency(const scnXml::ITNDeterrency& elt) {
    return {.hole_factor = elt.getHoleFactor(),
            .insecticide_factor = elt.getInsecticideFactor(),
            .interaction_factor = elt.getInteractionFactor(),
            .hole_scaling_factor = elt.getHoleScalingFactor(),
            .insecticide_scaling_factor = elt.getInsecticideScalingFactor()};
}

config::ItnKillingEffect itn_killing_effect(const scnXml::ITNKillingEffect& elt) {
    return {.base_factor = elt.getBaseFactor(),
            .hole_factor = elt.getHoleFactor(),
            .insecticide_factor = elt.getInsecticideFactor(),
            .interaction_factor = elt.getInteractionFactor(),
            .hole_scaling_factor = elt.getHoleScalingFactor(),
            .insecticide_scaling_factor = elt.getInsecticideScalingFactor()};
}

config::ItnEffectLogit itn_effect_logit(const scnXml::ITNEffectLogit& elt) {
    return {.base_factor = elt.getBaseFactor(),
            .hole_factor = elt.getHoleFactor(),
            .insecticide_factor = elt.getInsecticideFactor(),
            .interaction_factor = elt.getInteractionFactor()};
}

config::ItnEffect itn_effect(const auto& killing, const auto& logit) {
    if (killing.present())
        return itn_killing_effect(killing.get());
    return itn_effect_logit(logit.get());
}

config::ItnTwoStageDeterrency two_stage_deterrency(const scnXml::TwoStageDeterrency& elt) {
    config::ItnTwoStageDeterrency out{.attacking = itn_effect(elt.getAttacking(), elt.getAttackingLogit())};
    if (elt.getEntering().present()) {
        out.entering = irs_deterrency(elt.getEntering().get());
    } else {
        const scnXml::ITNEnteringDeterrencyLogit& logit = elt.getEnteringLogit().get();
        out.entering = config::ItnEnteringDeterrencyLogit{.base_factor = logit.getBaseFactor(),
                                                          .insecticide_factor = logit.getInsecticideFactor()};
    }
    return out;
}

config::ItnAnopheles itn_anopheles(const scnXml::ITNDescription::AnophelesParamsType& elt) {
    config::ItnAnopheles out{
        .mosquito = elt.getMosquito(),
        .prop_active = elt.getPropActive(),
        .hole_index_max = optional_value(elt.getHoleIndexMax()),
        .preprandial_killing_effect =
            itn_effect(elt.getPreprandialKillingEffect(), elt.getPreprandialKillingEffectLogit()),
        .postprandial_killing_effect =
            itn_effect(elt.getPostprandialKillingEffect(), elt.getPostprandialKillingEffectLogit()),
    };
    if (elt.getDeterrency().present())
        out.deterrency = itn_deterrency(elt.getDeterrency().get());
    else
        out.deterrency = two_stage_deterrency(elt.getTwoStageDeterrency().get());
    if (elt.getFecundityReduction().present() || elt.getFecundityReductionLogit().present())
        out.fecundity_reduction = itn_effect(elt.getFecundityReduction(), elt.getFecundityReductionLogit());
    return out;
}

config::IrsAnopheles irs_anopheles(const scnXml::IRSDescription::AnophelesParamsType& elt) {
    config::IrsAnopheles out{
        .mosquito = elt.getMosquito(),
        .prop_active = elt.getPropActive(),
        .deterrency = irs_deterrency(elt.getDeterrency()),
        .preprandial_killing_effect = irs_killing_effect(elt.getPreprandialKillingEffect()),
        .postprandial_killing_effect = irs_killing_effect(elt.getPostprandialKillingEffect()),
    };
    if (elt.getFecundityReduction().present())
        out.fecundity_reduction = irs_killing_effect(elt.getFecundityReduction().get());
    return out;
}

config::GviAnopheles gvi_anopheles(const scnXml::GVIDescription::AnophelesParamsType& elt) {
    return {.mosquito = elt.getMosquito(),
            .prop_active = elt.getPropActive(),
            .deterrency = optional_value(elt.getDeterrency()),
            .preprandial_killing_effect = optional_value(elt.getPreprandialKillingEffect()),
            .postprandial_killing_effect = optional_value(elt.getPostprandialKillingEffect()),
            .fecundity_reduction = optional_value(elt.getFecundityReduction())};
}

template <class Vaccine> Vaccine vaccine_kind(const scnXml::VaccineDescription& vaccine) {
    return Vaccine{to_config(vaccine)};
}

config::HumanComponent::Kind component_kind(const scnXml::HumanInterventionComponent& component) {
    if (component.getScreen().present())
        return to_config(component.getScreen().get());
    if (component.getTreatSimple().present())
        return to_config(component.getTreatSimple().get());
    if (component.getTreatPKPD().present())
        return to_config(component.getTreatPKPD().get());
    if (component.getDecisionTree().present())
        return to_config(component.getDecisionTree().get());
    if (component.getPEV().present())
        return vaccine_kind<config::Pev>(component.getPEV().get());
    if (component.getBSV().present())
        return vaccine_kind<config::Bsv>(component.getBSV().get());
    if (component.getTBV().present())
        return vaccine_kind<config::Tbv>(component.getTBV().get());
    if (component.getITN().present())
        return to_config(component.getITN().get());
    if (component.getIRS().present())
        return to_config(component.getIRS().get());
    if (component.getGVI().present())
        return to_config(component.getGVI().get());
    if (component.getRecruitmentOnly().present())
        return config::RecruitmentOnly{};
    if (component.getClearImmunity().present())
        return config::ClearImmunity{};
    return std::monostate{};
}

}

config::Screen to_config(const scnXml::Screen& screen) {
    return {.diagnostic = screen.getDiagnostic(),
            .positive = component_ids(screen.getPositive()),
            .negative = component_ids(screen.getNegative())};
}

config::Vaccine to_config(const scnXml::VaccineDescription& vaccine) {
    config::Vaccine out{.decay = to_config(vaccine.getDecay()),
                        .efficacy_b = vaccine.getEfficacyB().getValue(),
                        .initial_efficacy = values(vaccine.getInitialEfficacy())};
    out.phenotypes.reserve(vaccine.getPhenotype().size());
    for (const scnXml::VaccinePhenotype& phenotype : vaccine.getPhenotype())
        out.phenotypes.push_back(phenotype_config(phenotype));
    return out;
}

config::Itn to_config(const scnXml::ITNDescription& itn) {
    config::Itn out{.usage = optional_value(itn.getUsage()),
                    .hole_rate = to_config(itn.getHoleRate()),
                    .rip_rate = to_config(itn.getRipRate()),
                    .rip_factor = itn.getRipFactor().getValue(),
                    .initial_insecticide = to_config(itn.getInitialInsecticide()),
                    .insecticide_decay = to_config(itn.getInsecticideDecay()),
                    .attrition_of_nets = to_config(itn.getAttritionOfNets())};
    out.anopheles_params.reserve(itn.getAnophelesParams().size());
    for (const auto& anopheles : itn.getAnophelesParams())
        out.anopheles_params.push_back(itn_anopheles(anopheles));
    return out;
}

config::Irs to_config(const scnXml::IRSDescription& irs) {
    config::Irs out{.usage = optional_value(irs.getUsage()),
                    .initial_insecticide = to_config(irs.getInitialInsecticide()),
                    .insecticide_decay = to_config(irs.getInsecticideDecay())};
    out.anopheles_params.reserve(irs.getAnophelesParams().size());
    for (const auto& anopheles : irs.getAnophelesParams())
        out.anopheles_params.push_back(irs_anopheles(anopheles));
    return out;
}

config::Gvi to_config(const scnXml::GVIDescription& gvi) {
    config::Gvi out{.usage = optional_value(gvi.getUsage()), .decay = to_config(gvi.getDecay())};
    out.anopheles_params.reserve(gvi.getAnophelesParams().size());
    for (const auto& anopheles : gvi.getAnophelesParams())
        out.anopheles_params.push_back(gvi_anopheles(anopheles));
    return out;
}

config::HumanComponent to_config(const scnXml::HumanInterventionComponent& component) {
    config::HumanComponent out{.id = component.getId(), .kind = component_kind(component)};
    if (component.getSubPopRemoval().present()) {
        const scnXml::SubPopRemoval& removal = component.getSubPopRemoval().get();
        out.sub_pop_removal = config::SubPopRemoval{.on_first_bout = removal.getOnFirstBout(),
                                                    .on_first_infection = removal.getOnFirstInfection(),
                                                    .on_first_treatment = removal.getOnFirstTreatment(),
                                                    .after_years = optional_attribute(removal.getAfterYears())};
    }
    return out;
}

}
