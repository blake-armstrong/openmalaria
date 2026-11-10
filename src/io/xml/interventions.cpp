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
#include "io/xml/entomology.h"
#include "io/xml/health_system.h"
#include "io/xml/optional_attribute.h"
#include "io/xml/time.h"
#include "io/xml/sampled_value.h"
#include "io/xml/vector_intervention.h"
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

template <class Vaccine> Vaccine vaccine_kind(const scnXml::VaccineDescription& vaccine, const LoadOptions& options) {
    return Vaccine{to_config(vaccine, options)};
}

config::HumanComponent::Kind component_kind(const scnXml::HumanInterventionComponent& component,
                                            const LoadOptions& options) {
    if (component.getScreen().present())
        return to_config(component.getScreen().get());
    if (component.getTreatSimple().present())
        return to_config(component.getTreatSimple().get(), options);
    if (component.getTreatPKPD().present())
        return to_config(component.getTreatPKPD().get());
    if (component.getDecisionTree().present())
        return to_config(component.getDecisionTree().get(), options);
    if (component.getPEV().present())
        return vaccine_kind<config::Pev>(component.getPEV().get(), options);
    if (component.getBSV().present())
        return vaccine_kind<config::Bsv>(component.getBSV().get(), options);
    if (component.getTBV().present())
        return vaccine_kind<config::Tbv>(component.getTBV().get(), options);
    if (component.getITN().present())
        return to_config(component.getITN().get(), options);
    if (component.getIRS().present())
        return to_config(component.getIRS().get(), options);
    if (component.getGVI().present())
        return to_config(component.getGVI().get(), options);
    if (component.getRecruitmentOnly().present())
        return config::RecruitmentOnly{};
    if (component.getClearImmunity().present())
        return config::ClearImmunity{};
    return std::monostate{};
}

std::vector<config::TimePoint> times(std::string_view where, const auto& deploys, const LoadOptions& options) {
    std::vector<config::TimePoint> out;
    out.reserve(deploys.size());
    for (const auto& deploy : deploys)
        out.push_back(parse_time_point(where, deploy.getTime(), DefaultUnit::Steps, options));
    return out;
}

void set_deployment(config::Deployment& out, const scnXml::DeploymentBase& deploy) {
    out.coverage = deploy.getCoverage();
    out.vacc_min_prev_doses = optional_attribute(deploy.getVaccMinPrevDoses());
    out.vacc_max_cum_doses = optional_attribute(deploy.getVaccMaxCumDoses());
    out.min_availability = optional_attribute(deploy.getMinAvailability());
    out.max_availability = optional_attribute(deploy.getMaxAvailability());
    out.coverage_corr = optional_attribute(deploy.getCoverageCorr());
    out.coverage_var = optional_attribute(deploy.getCoverageVar());
}

config::MassDeployment mass_deployment(const scnXml::MassDeployment& deploy, const LoadOptions& options) {
    constexpr std::string_view Where = "interventions/human/deployment/timed/deploy/time";
    config::MassDeployment out;
    set_deployment(out, deploy);
    out.time = parse_time_point(Where, deploy.getTime(), DefaultUnit::Steps, options);
    out.min_age = deploy.getMinAge();
    out.max_age = optional_attribute(deploy.getMaxAge());
    if (deploy.getRepeatStep().present())
        out.repeat_step = parse_duration(Where, deploy.getRepeatStep().get(), DefaultUnit::None, options);
    if (deploy.getRepeatEnd().present())
        out.repeat_end = parse_time_point(Where, deploy.getRepeatEnd().get(), DefaultUnit::None, options);
    return out;
}

config::ContinuousDeployment continuous_deployment(const scnXml::ContinuousDeployment& deploy,
                                                   const LoadOptions& options) {
    constexpr std::string_view Where = "interventions/human/deployment/continuous/deploy";
    config::ContinuousDeployment out;
    set_deployment(out, deploy);
    out.target_age_yrs = deploy.getTargetAgeYrs();
    if (deploy.getBegin().present())
        out.begin = parse_time_point(Where, deploy.getBegin().get(), DefaultUnit::Steps, options);
    if (deploy.getEnd().present())
        out.end = parse_time_point(Where, deploy.getEnd().get(), DefaultUnit::Steps, options);
    return out;
}

std::optional<config::RestrictToSubPop> restrict_to_sub_pop(const auto& element) {
    if (!element.present())
        return std::nullopt;
    return config::RestrictToSubPop{.id = element.get().getId(), .complement = element.get().getComplement()};
}

config::ContinuousList continuous_list(const scnXml::ContinuousList& list, const LoadOptions& options) {
    config::ContinuousList out{.restrict_to_sub_pop = restrict_to_sub_pop(list.getRestrictToSubPop())};
    out.deploy.reserve(list.getDeploy().size());
    for (const scnXml::ContinuousDeployment& deploy : list.getDeploy())
        out.deploy.push_back(continuous_deployment(deploy, options));
    return out;
}

config::MassList mass_list(const scnXml::MassListWithCum& list, const LoadOptions& options) {
    config::MassList out{.restrict_to_sub_pop = restrict_to_sub_pop(list.getRestrictToSubPop())};
    if (list.getCumulativeCoverage().present())
        out.cumulative_coverage_component = list.getCumulativeCoverage().get().getComponent();
    out.deploy.reserve(list.getDeploy().size());
    for (const scnXml::MassDeployment& deploy : list.getDeploy())
        out.deploy.push_back(mass_deployment(deploy, options));
    return out;
}

config::HumanDeployment human_deployment(const scnXml::Deployment& deployment, const LoadOptions& options) {
    config::HumanDeployment out{.components = component_ids(deployment.getComponent())};
    for (const scnXml::Condition& condition : deployment.getCondition())
        out.conditions.push_back({.measure = condition.getMeasure(),
                                  .min_value = optional_attribute(condition.getMinValue()),
                                  .max_value = optional_attribute(condition.getMaxValue()),
                                  .initial_state = condition.getInitialState()});
    for (const scnXml::ContinuousList& list : deployment.getContinuous())
        out.continuous.push_back(continuous_list(list, options));
    for (const scnXml::MassListWithCum& list : deployment.getTimed())
        out.timed.push_back(mass_list(list, options));
    return out;
}

config::NonHumanHostsSpecies non_human_hosts_species(const scnXml::NonHumanHostsVectorSpecies& species) {
    return {.mosquito = species.getMosquito(),
            .mosq_relative_availability_human = species.getMosqRelativeAvailabilityHuman().getValue(),
            .mosq_prob_biting = species.getMosqProbBiting().getValue(),
            .mosq_prob_find_rest_site = species.getMosqProbFindRestSite().getValue(),
            .mosq_prob_resting = species.getMosqProbResting().getValue(),
            .host_fecundity_factor = species.getHostFecundityFactor().getValue()};
}

std::optional<double> optional_initial(const auto& element) {
    if (element.present())
        return element.get().getInitial();
    return std::nullopt;
}

config::NonHumanHostsSpeciesModification
non_human_hosts_species_modification(const scnXml::NonHumanHostsSpeciesIntervention& species) {
    return {.mosquito = species.getMosquito(),
            .availability_reduction = optional_initial(species.getAvailabilityReduction()),
            .preprandial_killing_effect = optional_initial(species.getPreprandialKillingEffect()),
            .postprandial_killing_effect = optional_initial(species.getPostprandialKillingEffect()),
            .resting_killing_effect = optional_initial(species.getRestingKillingEffect()),
            .fecundity_reduction = optional_initial(species.getFecundityReduction())};
}

}

config::Screen to_config(const scnXml::Screen& screen) {
    return {.diagnostic = screen.getDiagnostic(),
            .positive = component_ids(screen.getPositive()),
            .negative = component_ids(screen.getNegative())};
}

config::Vaccine to_config(const scnXml::VaccineDescription& vaccine, const LoadOptions& options) {
    config::Vaccine out{.decay = to_config(vaccine.getDecay(), options),
                        .efficacy_b = vaccine.getEfficacyB().getValue(),
                        .initial_efficacy = values(vaccine.getInitialEfficacy())};
    out.phenotypes.reserve(vaccine.getPhenotype().size());
    for (const scnXml::VaccinePhenotype& phenotype : vaccine.getPhenotype())
        out.phenotypes.push_back(phenotype_config(phenotype));
    return out;
}

config::Itn to_config(const scnXml::ITNDescription& itn, const LoadOptions& options) {
    config::Itn out{.usage = optional_value(itn.getUsage()),
                    .hole_rate = to_config(itn.getHoleRate()),
                    .rip_rate = to_config(itn.getRipRate()),
                    .rip_factor = itn.getRipFactor().getValue(),
                    .initial_insecticide = to_config(itn.getInitialInsecticide()),
                    .insecticide_decay = to_config(itn.getInsecticideDecay(), options),
                    .attrition_of_nets = to_config(itn.getAttritionOfNets(), options)};
    out.anopheles_params.reserve(itn.getAnophelesParams().size());
    for (const auto& anopheles : itn.getAnophelesParams())
        out.anopheles_params.push_back(itn_anopheles(anopheles));
    return out;
}

config::Irs to_config(const scnXml::IRSDescription& irs, const LoadOptions& options) {
    config::Irs out{.usage = optional_value(irs.getUsage()),
                    .initial_insecticide = to_config(irs.getInitialInsecticide()),
                    .insecticide_decay = to_config(irs.getInsecticideDecay(), options)};
    out.anopheles_params.reserve(irs.getAnophelesParams().size());
    for (const auto& anopheles : irs.getAnophelesParams())
        out.anopheles_params.push_back(irs_anopheles(anopheles));
    return out;
}

config::Gvi to_config(const scnXml::GVIDescription& gvi, const LoadOptions& options) {
    config::Gvi out{.usage = optional_value(gvi.getUsage()), .decay = to_config(gvi.getDecay(), options)};
    out.anopheles_params.reserve(gvi.getAnophelesParams().size());
    for (const auto& anopheles : gvi.getAnophelesParams())
        out.anopheles_params.push_back(gvi_anopheles(anopheles));
    return out;
}

config::HumanComponent to_config(const scnXml::HumanInterventionComponent& component, const LoadOptions& options) {
    config::HumanComponent out{.id = component.getId(), .kind = component_kind(component, options)};
    if (component.getSubPopRemoval().present()) {
        const scnXml::SubPopRemoval& removal = component.getSubPopRemoval().get();
        out.sub_pop_removal = config::SubPopRemoval{.on_first_bout = removal.getOnFirstBout(),
                                                    .on_first_infection = removal.getOnFirstInfection(),
                                                    .on_first_treatment = removal.getOnFirstTreatment(),
                                                    .after_years = optional_attribute(removal.getAfterYears())};
    }
    return out;
}

config::HumanInterventions to_config(const scnXml::HumanInterventions& human, const LoadOptions& options) {
    config::HumanInterventions out;
    out.components.reserve(human.getComponent().size());
    for (const scnXml::HumanInterventionComponent& component : human.getComponent())
        out.components.push_back(to_config(component, options));
    out.deployments.reserve(human.getDeployment().size());
    for (const scnXml::Deployment& deployment : human.getDeployment())
        out.deployments.push_back(human_deployment(deployment, options));
    return out;
}

config::ImportedInfections to_config(const scnXml::ImportedInfections& imported, const LoadOptions& options) {
    const scnXml::ImportedInfections::TimedType& timed = imported.getTimed();
    config::ImportedInfections out{.period = parse_duration("interventions/importedInfections/timed/period",
                                                            timed.getPeriod(), DefaultUnit::Steps, options)};
    out.rates.reserve(timed.getRate().size());
    for (const scnXml::Rate& rate : timed.getRate())
        out.rates.push_back({.time = parse_time_point("interventions/importedInfections/timed/time", rate.getTime(),
                                                      DefaultUnit::Steps, options),
                             .value = rate.getValue()});
    return out;
}

config::NonHumanHosts to_config(const scnXml::NonHumanHosts2& hosts, const LoadOptions& options) {
    config::NonHumanHosts out{.name = hosts.getName()};
    for (const scnXml::NonHumanHostsVectorSpecies& species : hosts.getDescription().getAnopheles())
        out.anopheles.push_back(non_human_hosts_species(species));
    if (hosts.getTimed().present()) {
        for (const scnXml::Deploy2& deploy : hosts.getTimed().get().getDeploy())
            out.timed.push_back(
                {.time = parse_time_point("interventions/addNonHumanHosts/nonHumanHosts/timed/deploy/time",
                                          deploy.getTime(), DefaultUnit::Steps, options),
                 .lifespan = parse_duration("interventions/addNonHumanHosts/nonHumanHosts/timed/deploy/lifespan",
                                            deploy.getLifespan(), DefaultUnit::None, options)});
    }
    return out;
}

config::NonHumanHostsModification to_config(const scnXml::NonHumanHostsIntervention& modification,
                                            const LoadOptions& options) {
    config::NonHumanHostsModification out{.non_human_hosts_name = modification.getNonHumanHostsName(),
                                          .decay = to_config(modification.getDecay(), options)};
    for (const scnXml::NonHumanHostsSpeciesIntervention& species : modification.getDescription().getAnopheles())
        out.anopheles.push_back(non_human_hosts_species_modification(species));
    if (modification.getTimed().present())
        out.timed = times("interventions/nonHumanHostsModifications/intervention/timed/deploy/time",
                          modification.getTimed().get().getDeploy(), options);
    return out;
}

config::VectorTrapIntervention vector_trap_intervention(const scnXml::VectorTrap& trap, const LoadOptions& options) {
    config::VectorTrapIntervention out{.trap = to_config(trap, options)};
    if (trap.getTimed().present()) {
        for (const scnXml::Deploy1& deploy : trap.getTimed().get().getDeploy())
            out.timed.push_back(
                {.time = parse_time_point("interventions/vectorTrap/intervention/timed/deploy/time", deploy.getTime(),
                                          DefaultUnit::Steps, options),
                 .ratio_to_humans = deploy.getRatioToHumans(),
                 .lifespan = parse_duration("interventions/vectorTrap/intervention/timed/deploy/lifespan",
                                            deploy.getLifespan(), DefaultUnit::None, options)});
    }
    return out;
}

config::Interventions to_config(const scnXml::Interventions& interventions, const LoadOptions& options) {
    config::Interventions out;
    if (interventions.getChangeHS().present()) {
        for (const auto& timed : interventions.getChangeHS().get().getTimedDeployment())
            out.change_hs.push_back({.time = parse_time_point("interventions/changeHS/timedDeployment/time",
                                                              timed.getTime(), DefaultUnit::Steps, options),
                                     .health_system = to_config(timed, options)});
    }
    if (interventions.getChangeEIR().present()) {
        for (const auto& timed : interventions.getChangeEIR().get().getTimedDeployment())
            out.change_eir.push_back({.time = parse_time_point("interventions/changeEIR/timedDeployment/time",
                                                               timed.getTime(), DefaultUnit::Steps, options),
                                      .eir = to_config(timed)});
    }
    if (interventions.getHuman().present())
        out.human = to_config(interventions.getHuman().get(), options);
    if (interventions.getImportedInfections().present())
        out.imported_infections = to_config(interventions.getImportedInfections().get(), options);
    out.insert_r0_case = interventions.getInsertR_0Case().present();
    if (interventions.getUninfectVectors().present())
        out.uninfect_vectors = times("interventions/uninfectVectors/timedDeployment/time",
                                     interventions.getUninfectVectors().get().getTimedDeployment(), options);
    if (interventions.getVectorPop().present()) {
        std::vector<config::VectorPopIntervention> list;
        for (const scnXml::VectorIntervention& intervention : interventions.getVectorPop().get().getIntervention()) {
            config::VectorPopIntervention item{.intervention = to_config(intervention, options)};
            if (intervention.getTimed().present())
                item.timed = times("interventions/vectorPop/intervention/timed/deploy/time",
                                   intervention.getTimed().get().getDeploy(), options);
            list.push_back(std::move(item));
        }
        out.vector_pop = std::move(list);
    }
    if (interventions.getAddNonHumanHosts().present()) {
        std::vector<config::NonHumanHosts> list;
        for (const scnXml::NonHumanHosts2& hosts : interventions.getAddNonHumanHosts().get().getNonHumanHosts())
            list.push_back(to_config(hosts, options));
        out.add_non_human_hosts = std::move(list);
    }
    if (interventions.getNonHumanHostsModifications().present()) {
        std::vector<config::NonHumanHostsModification> list;
        for (const scnXml::NonHumanHostsIntervention& modification :
             interventions.getNonHumanHostsModifications().get().getIntervention())
            list.push_back(to_config(modification, options));
        out.non_human_hosts_modifications = std::move(list);
    }
    if (interventions.getVectorTrap().present()) {
        std::vector<config::VectorTrapIntervention> list;
        for (const scnXml::VectorTrap& trap : interventions.getVectorTrap().get().getIntervention())
            list.push_back(vector_trap_intervention(trap, options));
        out.vector_trap = std::move(list);
    }
    return out;
}

}
