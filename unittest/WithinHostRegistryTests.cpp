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
#include "core/config/model_setup.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace OM::WithinHost { // NOLINT(readability-identifier-naming)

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

TEST_CASE("the default components register the within-host and infection models in order", "[registry][within_host]") {
    const ComponentRegistries registries = default_registries();
    CHECK(registries.within_host.names() == std::vector<std::string_view>{"descriptive", "common", "vivax"});
    CHECK(registries.infections.names() == std::vector<std::string_view>{"dummy", "empirical", "molineaux", "penny"});
}

TEST_CASE("the model options choose the within-host and infection model names", "[registry][within_host]") {
    struct Case {
        std::vector<std::string> options;
        int interval_days;
        std::string_view within_host;
        std::string_view infection;
    };
    const std::vector<Case> cases{
        {.options = {}, .interval_days = 5, .within_host = "descriptive", .infection = ""},
        {.options = {"VIVAX_SIMPLE_MODEL"}, .interval_days = 5, .within_host = "vivax", .infection = ""},
        {.options = {"DUMMY_WITHIN_HOST_MODEL"}, .interval_days = 1, .within_host = "common", .infection = "dummy"},
        {.options = {"EMPIRICAL_WITHIN_HOST_MODEL"},
         .interval_days = 1,
         .within_host = "common",
         .infection = "empirical"},
        {.options = {"MOLINEAUX_WITHIN_HOST_MODEL"},
         .interval_days = 1,
         .within_host = "common",
         .infection = "molineaux"},
        {.options = {"PENNY_WITHIN_HOST_MODEL"}, .interval_days = 1, .within_host = "common", .infection = "penny"},
    };
    const ComponentRegistries registries = default_registries();
    for (const Case& test : cases) {
        CAPTURE(test.options);
        const WithinHostModelNames names = model_names(flags_with(test.options, test.interval_days));
        CHECK(names.within_host == test.within_host);
        CHECK(names.infection == test.infection);
        CHECK(registries.within_host.contains(names.within_host));
        CHECK((names.infection.empty() || registries.infections.contains(names.infection)));
    }
}

TEST_CASE("an unknown infection model name lists the registered infection models", "[registry][within_host]") {
    const ComponentRegistries registries = default_registries();
    CHECK_THROWS_WITH(
        registries.infections.create("nope", config::Scenario{}, ModelParts{}),
        ContainsSubstring(R"(unknown infection model "nope"; registered: dummy, empirical, molineaux, penny)"));
}

}

}
