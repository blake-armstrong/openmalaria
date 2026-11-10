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

#include "io/xml/health_system.h"
#include "io/xml/time.h"

#include "io/xml/age_group_values.h"
#include "io/xml/decision_tree.h"
#include "schema/healthSystem.h"

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

template <class T, class Optional> std::optional<T> optional_value(const Optional& elt) {
    if (!elt.present())
        return std::nullopt;
    return elt.get().getValue();
}

config::TreatmentDetails to_config(const scnXml::TreatmentDetails& details) {
    return {.cq = optional_value<double>(details.getCQ()),
            .sp = optional_value<double>(details.getSP()),
            .aq = optional_value<double>(details.getAQ()),
            .spaq = optional_value<double>(details.getSPAQ()),
            .act = optional_value<double>(details.getACT()),
            .qn = optional_value<double>(details.getQN()),
            .self_treatment = details.getSelfTreatment().getValue()};
}

template <class Optional>
std::optional<config::TreatmentOption> optional_treatment(const Optional& elt, const LoadOptions& options) {
    if (!elt.present())
        return std::nullopt;
    return xml::to_config(elt.get(), options);
}

config::TreatmentActions to_config(const scnXml::TreatmentActions& actions, const LoadOptions& options) {
    return {.cq = optional_treatment(actions.getCQ(), options),
            .sp = optional_treatment(actions.getSP(), options),
            .aq = optional_treatment(actions.getAQ(), options),
            .spaq = optional_treatment(actions.getSPAQ(), options),
            .act = optional_treatment(actions.getACT(), options),
            .qn = optional_treatment(actions.getQN(), options)};
}

template <class Optional> std::optional<config::LiverStageDrug> optional_liver_stage_drug(const Optional& elt) {
    if (!elt.present())
        return std::nullopt;
    return xml::to_config(elt.get());
}

config::ImmediateOutcomes to_config(const scnXml::HSImmediateOutcomes& hs, const LoadOptions& options) {
    return {.drug_regimen = {.first_line = hs.getDrugRegimen().getFirstLine(),
                             .second_line = hs.getDrugRegimen().getSecondLine(),
                             .inpatient = hs.getDrugRegimen().getInpatient()},
            .initial_acr = to_config(hs.getInitialACR()),
            .compliance = to_config(hs.getCompliance()),
            .non_compliers_effective = to_config(hs.getNonCompliersEffective()),
            .treatment_actions = to_config(hs.getTreatmentActions(), options),
            .p_seek_official_care_uncomplicated1 = hs.getPSeekOfficialCareUncomplicated1().getValue(),
            .p_self_treat_uncomplicated = hs.getPSelfTreatUncomplicated().getValue(),
            .p_seek_official_care_uncomplicated2 = hs.getPSeekOfficialCareUncomplicated2().getValue(),
            .p_seek_official_care_severe = hs.getPSeekOfficialCareSevere().getValue(),
            .liver_stage_drug = optional_liver_stage_drug(hs.getLiverStageDrug()),
            .use_diagnostic_uc = hs.getUseDiagnosticUC()};
}

config::DecisionTree5Day to_config(const scnXml::HSDT5Day& hs, const LoadOptions& options) {
    return {.p_seek_official_care_uncomplicated1 = hs.getPSeekOfficialCareUncomplicated1().getValue(),
            .p_self_treat_uncomplicated = hs.getPSelfTreatUncomplicated().getValue(),
            .p_seek_official_care_uncomplicated2 = hs.getPSeekOfficialCareUncomplicated2().getValue(),
            .p_seek_official_care_severe = hs.getPSeekOfficialCareSevere().getValue(),
            .liver_stage_drug = optional_liver_stage_drug(hs.getLiverStageDrug()),
            .tree_uc_official = xml::to_config(hs.getTreeUCOfficial(), options),
            .tree_uc_self_treat = xml::to_config(hs.getTreeUCSelfTreat(), options),
            .cure_rate_severe = hs.getCureRateSevere().getValue(),
            .treatment_severe = xml::to_config(hs.getTreatmentSevere(), options)};
}

config::ClinicalOutcomes to_config(const scnXml::ClinicalOutcomes& outcomes) {
    return {.max_uc_seeking_memory = outcomes.getMaxUCSeekingMemory(),
            .uncomplicated_case_duration = outcomes.getUncomplicatedCaseDuration(),
            .complicated_case_duration = outcomes.getComplicatedCaseDuration(),
            .complicated_risk_duration = outcomes.getComplicatedRiskDuration(),
            .daily_pr_imm_ucts = {outcomes.getDailyPrImmUCTS().begin(), outcomes.getDailyPrImmUCTS().end()}};
}

config::EventSchedulerNmf to_config(const scnXml::HSESNMF& nmf) {
    return {.pr_treatment = nmf.getPrTreatment(),
            .effect_negative_test = nmf.getEffectNegativeTest(),
            .effect_positive_test = nmf.getEffectPositiveTest(),
            .effect_need = nmf.getEffectNeed(),
            .effect_informal = nmf.getEffectInformal(),
            .cfr = xml::to_config(nmf.getCFR()),
            .treatment_efficacy = nmf.getTreatmentEfficacy()};
}

config::EventScheduler to_config(const scnXml::HSEventScheduler& hs, const LoadOptions& options) {
    config::EventScheduler out{.uncomplicated = xml::to_config(hs.getUncomplicated(), options),
                               .complicated = xml::to_config(hs.getComplicated(), options),
                               .clinical_outcomes = to_config(hs.getClinicalOutcomes())};
    if (hs.getNonMalariaFevers().present())
        out.non_malaria_fevers = to_config(hs.getNonMalariaFevers().get());
    return out;
}

decltype(config::HealthSystem::model) to_model(const scnXml::HealthSystem& health_system, const LoadOptions& options) {
    if (health_system.getEventScheduler().present())
        return to_config(health_system.getEventScheduler().get(), options);
    if (health_system.getImmediateOutcomes().present())
        return to_config(health_system.getImmediateOutcomes().get(), options);
    return to_config(health_system.getDecisionTree5Day().get(), options);
}

}

config::TreatmentOption to_config(const scnXml::TreatmentOption& option, const LoadOptions& options) {
    config::TreatmentOption out;
    out.deploy.reserve(option.getDeploy().size());
    for (const auto& deploy : option.getDeploy()) {
        config::TriggeredDeploy list{.min_age = deploy.getMinAge(), .p = deploy.getP()};
        list.components.reserve(deploy.getComponent().size());
        for (const auto& component : deploy.getComponent())
            list.components.push_back(component.getId());
        if (deploy.getMaxAge().present())
            list.max_age = deploy.getMaxAge().get();
        out.deploy.push_back(std::move(list));
    }
    out.clear_infections.reserve(option.getClearInfections().size());
    for (const auto& clear : option.getClearInfections())
        out.clear_infections.push_back(
            {.timesteps = parse_whole_duration(".../clearInfections/timesteps", clear.getTimesteps(),
                                               DefaultUnit::Steps, options),
             .stage = clear.getStage()});
    return out;
}

config::LiverStageDrug to_config(const scnXml::LiverStageDrug& drug) {
    return {.p_human_cannot_receive = drug.getPHumanCannotReceive().getValue(),
            .ignore_cannot_receive = optional_value<bool>(drug.getIgnoreCannotReceive()),
            .p_use_uncomplicated = optional_value<double>(drug.getPUseUncomplicated()),
            .effectiveness_on_use = drug.getEffectivenessOnUse().getValue()};
}

config::HealthSystem to_config(const scnXml::HealthSystem& health_system, const LoadOptions& options) {
    return {.model = to_model(health_system, options),
            .cfr = xml::to_config(health_system.getCFR()),
            .p_sequelae_inpatient = xml::to_config(health_system.getPSequelaeInpatient())};
}

config::Clinical to_config(const scnXml::Clinical& clinical, const LoadOptions& options) {
    config::Clinical out{.health_system_memory =
                             parse_whole_duration("model/clinical/healthSystemMemory", clinical.getHealthSystemMemory(),
                                                  DefaultUnit::Steps, options)};
    if (clinical.getNeonatalMortality().present())
        out.neonatal_mortality_diagnostic = clinical.getNeonatalMortality().get().getDiagnostic();
    if (clinical.getNonMalariaFevers().present()) {
        const auto& nmf = clinical.getNonMalariaFevers().get();
        config::ClinicalNmf out_nmf{.incidence = xml::to_config(nmf.getIncidence())};
        if (nmf.getPrNeedTreatmentNMF().present())
            out_nmf.pr_need_treatment_nmf = xml::to_config(nmf.getPrNeedTreatmentNMF().get());
        if (nmf.getPrNeedTreatmentMF().present())
            out_nmf.pr_need_treatment_mf = xml::to_config(nmf.getPrNeedTreatmentMF().get());
        out.non_malaria_fevers = std::move(out_nmf);
    }
    return out;
}

}
