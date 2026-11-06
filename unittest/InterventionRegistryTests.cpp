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

#include "components/registries.h"
#include "core/Clock.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <string_view>
#include <variant>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace {

using Catch::Matchers::ContainsSubstring;
using interventions::ComponentId;
using interventions::ComponentSetup;
using interventions::HumanInterventionComponent;

ComponentRegistries default_registries() {
    ComponentRegistries registries;
    register_default_components(registries);
    return registries;
}

TEST_CASE("the default components register the intervention components in order", "[registry][interventions]") {
    const ComponentRegistries registries = default_registries();
    CHECK(registries.human_components.names() ==
          std::vector<std::string_view>{"screen", "treat_simple", "treat_pkpd", "decision_tree", "pev", "bsv", "tbv",
                                        "itn", "irs", "gvi", "recruitment_only", "clear_immunity"});
}

TEST_CASE("each component kind names a registered component", "[registry][interventions]") {
    struct Case {
        config::HumanComponent::Kind kind;
        std::string_view name;
    };
    const std::vector<Case> cases{
        {.kind = config::Screen{}, .name = "screen"},
        {.kind = config::dt::TreatSimple{}, .name = "treat_simple"},
        {.kind = config::dt::TreatPkpd{}, .name = "treat_pkpd"},
        {.kind = config::DecisionTree{}, .name = "decision_tree"},
        {.kind = config::Pev{}, .name = "pev"},
        {.kind = config::Bsv{}, .name = "bsv"},
        {.kind = config::Tbv{}, .name = "tbv"},
        {.kind = config::Itn{}, .name = "itn"},
        {.kind = config::Irs{}, .name = "irs"},
        {.kind = config::Gvi{}, .name = "gvi"},
        {.kind = config::RecruitmentOnly{}, .name = "recruitment_only"},
        {.kind = config::ClearImmunity{}, .name = "clear_immunity"},
    };
    REQUIRE(cases.size() + 1 == std::variant_size_v<config::HumanComponent::Kind>);
    const ComponentRegistries registries = default_registries();
    for (const Case& test : cases) {
        CAPTURE(test.name, test.kind.index());
        const std::string_view name = interventions::component_name(test.kind);
        CHECK(name == test.name);
        CHECK(registries.human_components.contains(name));
    }
}

TEST_CASE("a component without a kind is a scenario error", "[registry][interventions]") {
    const config::HumanComponent::Kind kind;
    CHECK_THROWS_AS(interventions::component_name(kind), util::XmlScenarioError);
    CHECK_THROWS_WITH(interventions::component_name(kind),
                      ContainsSubstring("expected intervention.human.component element to have a child, didn't find "
                                        "it (perhaps I need updating)"));
}

TEST_CASE("components without parameters are built with the given id", "[registry][interventions]") {
    const ComponentRegistries registries = default_registries();
    ComponentSetup setup;
    const std::unique_ptr<HumanInterventionComponent> recruitment = interventions::create_human_component(
        registries.human_components, config::RecruitmentOnly{}, ComponentId(3), setup);
    CHECK(recruitment->id() == ComponentId(3));
    CHECK(recruitment->component_type() == interventions::component_types::RecruitOnly);
    const std::unique_ptr<HumanInterventionComponent> clear = interventions::create_human_component(
        registries.human_components, config::ClearImmunity{}, ComponentId(4), setup);
    CHECK(clear->id() == ComponentId(4));
    CHECK(clear->component_type() == interventions::component_types::ClearImmunity);
}

TEST_CASE("the first vaccine built takes the deployment report", "[registry][interventions]") {
    const ComponentRegistries registries = default_registries();
    const util::ModelOptionFlags options;
    const WithinHost::GenotypeRegistry genotypes;
    const Clock clock;
    const util::CommandLineOptions command_line;
    ComponentSetup setup{.genotypes = &genotypes, .options = &options, .command_line = &command_line, .clock = &clock};
    config::Bsv bsv;
    bsv.decay.function = "constant";
    bsv.initial_efficacy = {0.5};
    config::Pev pev;
    pev.decay.function = "constant";
    pev.initial_efficacy = {0.5};

    REQUIRE(setup.first_vaccine);
    const std::unique_ptr<HumanInterventionComponent> first =
        interventions::create_human_component(registries.human_components, bsv, ComponentId(0), setup);
    CHECK(first->component_type() == interventions::component_types::BSV);
    CHECK_FALSE(setup.first_vaccine);
    const std::unique_ptr<HumanInterventionComponent> second =
        interventions::create_human_component(registries.human_components, pev, ComponentId(1), setup);
    CHECK(second->component_type() == interventions::component_types::PEV);
    CHECK_FALSE(setup.first_vaccine);
}

TEST_CASE("a component config of another kind is rejected", "[registry][interventions]") {
    const ComponentRegistries registries = default_registries();
    ComponentSetup setup;
    CHECK_THROWS_AS(registries.human_components.create("pev", config::Bsv{}, ComponentId(0), setup),
                    util::TracedException);
    CHECK(setup.first_vaccine);
}

TEST_CASE("an unknown component name lists the registered components", "[registry][interventions]") {
    const ComponentRegistries registries = default_registries();
    ComponentSetup setup;
    CHECK_THROWS_WITH(registries.human_components.create("nope", config::RecruitmentOnly{}, ComponentId(0), setup),
                      ContainsSubstring(R"(unknown intervention component "nope"; registered: screen, treat_simple, )"
                                        R"(treat_pkpd, decision_tree, pev, bsv, tbv, itn, irs, gvi, )"
                                        R"(recruitment_only, clear_immunity)"));
}

}

}
