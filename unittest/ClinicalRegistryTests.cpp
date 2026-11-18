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

#include "components/model_parts.h"
#include "components/registries.h"
#include "core/config/scenario.h"
#include "core/config/health_system.h"
#include "core/config/model_setup.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace {

using Catch::Matchers::ContainsSubstring;

util::ModelOptionFlags flags_with(const std::vector<std::string>& names, int interval_days) {
    std::vector<config::ModelOption> options;
    options.reserve(names.size());
    for (const std::string& name : names)
        options.push_back(config::ModelOption{.name = name});
    return {options, util::CommandLineOptions{}, Sim::from_days(interval_days)};
}

ComponentRegistries default_registries() {
    ComponentRegistries registries;
    register_default_components(registries);
    return registries;
}

TEST_CASE("the default components register the pathogenesis and clinical models in order", "[registry][clinical]") {
    const ComponentRegistries registries = default_registries();
    CHECK(registries.pathogenesis.names() == std::vector<std::string_view>{"pyrogen", "mueller", "predetermined"});
    CHECK(registries.clinical.names() ==
          std::vector<std::string_view>{"decision_tree_5day", "immediate_outcomes", "event_scheduler"});
}

TEST_CASE("the model options choose the pathogenesis model name", "[registry][clinical]") {
    struct Case {
        std::vector<std::string> options;
        std::string_view name;
    };
    const std::vector<Case> cases{
        {.options = {}, .name = "pyrogen"},
        {.options = {"MUELLER_PRESENTATION_MODEL"}, .name = "mueller"},
        {.options = {"PREDETERMINED_EPISODES"}, .name = "predetermined"},
    };
    const ComponentRegistries registries = default_registries();
    for (const Case& test : cases) {
        CAPTURE(test.options);
        const std::string_view name = WithinHost::Pathogenesis::model_name(flags_with(test.options, 5));
        CHECK(name == test.name);
        CHECK(registries.pathogenesis.contains(name));
    }
}

TEST_CASE("the Predetermined and Mueller pathogenesis flags are rejected together", "[registry][clinical][F125]") {
    CHECK_THROWS_WITH(flags_with({"PREDETERMINED_EPISODES", "MUELLER_PRESENTATION_MODEL"}, 5),
                      "Incompatible model options: MUELLER_PRESENTATION_MODEL=1 is incompatible with "
                      "flags:\tPREDETERMINED_EPISODES=1");
}

TEST_CASE("the event scheduler flag, then the health system, choose the clinical model name", "[registry][clinical]") {
    const config::HealthSystem event_scheduler{.model = config::EventScheduler{}};
    const config::HealthSystem immediate_outcomes{.model = config::ImmediateOutcomes{}};
    const config::HealthSystem decision_tree_5day{.model = config::DecisionTree5Day{}};
    const util::ModelOptionFlags no_flag = flags_with({}, 5);
    const util::ModelOptionFlags es_flag = flags_with({"CLINICAL_EVENT_SCHEDULER"}, 1);
    struct Case {
        const util::ModelOptionFlags* options;
        const config::HealthSystem* health_system;
        std::string_view name;
    };
    const std::vector<Case> cases{
        {.options = &no_flag, .health_system = &immediate_outcomes, .name = "immediate_outcomes"},
        {.options = &no_flag, .health_system = &decision_tree_5day, .name = "decision_tree_5day"},
        {.options = &es_flag, .health_system = &event_scheduler, .name = "event_scheduler"},
        {.options = &es_flag, .health_system = &immediate_outcomes, .name = "event_scheduler"},
        {.options = &es_flag, .health_system = &decision_tree_5day, .name = "event_scheduler"},
    };
    const ComponentRegistries registries = default_registries();
    for (const Case& test : cases) {
        CAPTURE(test.name, test.health_system->model.index());
        const std::string_view name = Clinical::model_name(*test.options, *test.health_system);
        CHECK(name == test.name);
        CHECK(registries.clinical.contains(name));
    }
}

TEST_CASE("unknown pathogenesis and clinical model names list the registered models", "[registry][clinical]") {
    const ComponentRegistries registries = default_registries();
    CHECK_THROWS_WITH(
        registries.pathogenesis.create("nope", config::Scenario{}, ModelParts{}),
        ContainsSubstring(R"(unknown pathogenesis model "nope"; registered: pyrogen, mueller, predetermined)"));
    CHECK_THROWS_WITH(
        registries.clinical.create("nope", config::Scenario{}, ModelParts{}),
        ContainsSubstring(
            R"(unknown clinical model "nope"; registered: decision_tree_5day, immediate_outcomes, event_scheduler)"));
}

}

}
