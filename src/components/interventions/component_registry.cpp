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

#include "components/interventions/component_registry.h"
#include "components/interventions/GVI.h"
#include "components/interventions/HumanInterventionComponents.h"
#include "components/interventions/IRS.h"
#include "components/interventions/ITN.h"
#include "components/interventions/Vaccine.h"
#include "components/model_parts.h"
#include "core/util/errors.h"

#include <type_traits>
#include <variant>

namespace OM::interventions {

namespace {

template <class Config> constexpr std::string_view name_of() {
    if constexpr (std::is_same_v<Config, config::Screen>) {
        return "screen";
    } else if constexpr (std::is_same_v<Config, config::dt::TreatSimple>) {
        return "treat_simple";
    } else if constexpr (std::is_same_v<Config, config::dt::TreatPkpd>) {
        return "treat_pkpd";
    } else if constexpr (std::is_same_v<Config, config::DecisionTree>) {
        return "decision_tree";
    } else if constexpr (std::is_same_v<Config, config::Pev>) {
        return "pev";
    } else if constexpr (std::is_same_v<Config, config::Bsv>) {
        return "bsv";
    } else if constexpr (std::is_same_v<Config, config::Tbv>) {
        return "tbv";
    } else if constexpr (std::is_same_v<Config, config::Itn>) {
        return "itn";
    } else if constexpr (std::is_same_v<Config, config::Irs>) {
        return "irs";
    } else if constexpr (std::is_same_v<Config, config::Gvi>) {
        return "gvi";
    } else if constexpr (std::is_same_v<Config, config::RecruitmentOnly>) {
        return "recruitment_only";
    } else {
        static_assert(std::is_same_v<Config, config::ClearImmunity>);
        return "clear_immunity";
    }
}

template <class Config, class Factory> void add_component(HumanComponentRegistry& registry, Factory factory) {
    registry.add<Config>(std::string(name_of<Config>()), factory);
}

std::unique_ptr<HumanInterventionComponent> make_screen(const config::Screen& config, ComponentId id,
                                                        const ModelParts& model,
                                                        Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<ScreenComponent>(id, config, model.interventions, model.diagnostics);
}

std::unique_ptr<HumanInterventionComponent> make_treat_simple(const config::dt::TreatSimple& config, ComponentId id,
                                                              const ModelParts& model,
                                                              Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<TreatSimpleComponent>(id, config, model.options, model.time_settings);
}

std::unique_ptr<HumanInterventionComponent> make_treat_pkpd(const config::dt::TreatPkpd& config, ComponentId id,
                                                            const ModelParts& model,
                                                            Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<TreatPKPDComponent>(id, config, model.within_host.common.pk_pd);
}

std::unique_ptr<HumanInterventionComponent> make_decision_tree(const config::DecisionTree& config, ComponentId id,
                                                               const ModelParts& model,
                                                               Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<DecisionTreeComponent>(id, config, decision_trees);
}

template <class Vaccine, vaccines::Types Type>
std::unique_ptr<HumanInterventionComponent> make_vaccine(const Vaccine& config, ComponentId id, const ModelParts& model,
                                                         Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<VaccineComponent>(id, config, Type, model.options, model.genotypes, model.time_settings);
}

std::unique_ptr<HumanInterventionComponent> make_itn(const config::Itn& config, ComponentId id, const ModelParts& model,
                                                     Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<ITNComponent>(id, config, model.per_host_params.species_index(), model.time_settings);
}

std::unique_ptr<HumanInterventionComponent> make_irs(const config::Irs& config, ComponentId id, const ModelParts& model,
                                                     Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<IRSComponent>(id, config, model.per_host_params.species_index(), model.time_settings);
}

std::unique_ptr<HumanInterventionComponent> make_gvi(const config::Gvi& config, ComponentId id, const ModelParts& model,
                                                     Clinical::DecisionTreeLibrary& decision_trees) {
    return std::make_unique<GVIComponent>(id, config, model.per_host_params.species_index(), model.time_settings);
}

std::unique_ptr<HumanInterventionComponent> make_recruitment_only(const config::RecruitmentOnly& /*config*/,
                                                                  ComponentId id, const ModelParts& /*model*/,
                                                                  Clinical::DecisionTreeLibrary& /*decision_trees*/) {
    return std::make_unique<RecruitmentOnlyComponent>(id);
}

std::unique_ptr<HumanInterventionComponent> make_clear_immunity(const config::ClearImmunity& /*config*/, ComponentId id,
                                                                const ModelParts& /*model*/,
                                                                Clinical::DecisionTreeLibrary& /*decision_trees*/) {
    return std::make_unique<ClearImmunityComponent>(id);
}

}

std::string_view component_name(const config::HumanComponent::Kind& kind) {
    return std::visit(
        []<class Config>(const Config& /*config*/) -> std::string_view {
            if constexpr (std::is_same_v<Config, std::monostate>) {
                throw util::XmlScenarioError("expected intervention.human.component element to have a "
                                             "child, didn't find it (perhaps I need updating)");
            } else {
                return name_of<Config>();
            }
        },
        kind);
}

void register_human_components(HumanComponentRegistry& registry) {
    add_component<config::Screen>(registry, make_screen);
    add_component<config::dt::TreatSimple>(registry, make_treat_simple);
    add_component<config::dt::TreatPkpd>(registry, make_treat_pkpd);
    add_component<config::DecisionTree>(registry, make_decision_tree);
    add_component<config::Pev>(registry, make_vaccine<config::Pev, vaccines::PEV>);
    add_component<config::Bsv>(registry, make_vaccine<config::Bsv, vaccines::BSV>);
    add_component<config::Tbv>(registry, make_vaccine<config::Tbv, vaccines::TBV>);
    add_component<config::Itn>(registry, make_itn);
    add_component<config::Irs>(registry, make_irs);
    add_component<config::Gvi>(registry, make_gvi);
    add_component<config::RecruitmentOnly>(registry, make_recruitment_only);
    add_component<config::ClearImmunity>(registry, make_clear_immunity);
}

std::unique_ptr<HumanInterventionComponent> create_human_component(const config::HumanComponent::Kind& kind,
                                                                   ComponentId id, const ModelParts& model,
                                                                   Clinical::DecisionTreeLibrary& decision_trees) {
    const std::string_view name = component_name(kind);
    return std::visit(
        [&](const auto& config) {
            return model.registries.human_components.create(name, config, id, model, decision_trees);
        },
        kind);
}

}
