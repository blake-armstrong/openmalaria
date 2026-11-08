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

#include "core/Parameters.h"
#include "core/config/model_setup.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

namespace {

std::vector<ModelOption> base_options() {
    return {{.name = "MAX_DENS_CORRECTION", .value = false},
            {.name = "INNATE_MAX_DENS", .value = false},
            {.name = "INDIRECT_MORTALITY_FIX", .value = false},
            {.name = "HEALTH_SYSTEM_MEMORY_FIX", .value = false}};
}

}

TEST_CASE("Without a model name the scenario's setup is used as it is", "[model_setup]") {
    const ModelSetup setup{.parameters = ModelParameters{.interval = 1, .values = {{.number = 1, .value = 0.5}}},
                           .options = {{.name = "TRANS_HET"}}};
    const ExpandedModelSetup expanded = expand_named_model(setup);
    CHECK(expanded.interval == 1);
    CHECK(expanded.preset_parameters.empty());
    CHECK(expanded.options == setup.options);
}

TEST_CASE("A setup without a model name or parameters is an error", "[model_setup]") {
    CHECK_THROWS_MATCHES(expand_named_model(ModelSetup{.options = {{.name = "TRANS_HET"}}}), util::XmlScenarioError,
                         Catch::Matchers::Message("a model setup needs a model name or parameters"));
}

TEST_CASE("The base model sets the interval, parameters and options", "[model_setup]") {
    const ExpandedModelSetup expanded = expand_named_model(ModelSetup{.name = "base"});
    CHECK(expanded.interval == 5);
    REQUIRE(expanded.preset_parameters.size() == 29);
    CHECK(expanded.preset_parameters.front() == ModelParameter{.number = 1, .value = 0.050736});
    CHECK(expanded.preset_parameters.back() == ModelParameter{.number = 30, .value = 0.117383});
    CHECK(expanded.options == base_options());
}

TEST_CASE("The scenario's interval and options follow the base model's", "[model_setup]") {
    const ModelSetup setup{.name = "base",
                           .parameters = ModelParameters{.interval = 1, .values = {{.number = 1, .value = 0.5}}},
                           .options = {{.name = "MAX_DENS_CORRECTION"}}};
    const ExpandedModelSetup expanded = expand_named_model(setup);
    CHECK(expanded.interval == 1);
    CHECK(expanded.preset_parameters.size() == 29);
    std::vector<ModelOption> options = base_options();
    options.push_back({.name = "MAX_DENS_CORRECTION"});
    CHECK(expanded.options == options);
}

TEST_CASE("An unknown model name is an error", "[model_setup]") {
    CHECK_THROWS_MATCHES(expand_named_model(ModelSetup{.name = "nope"}), util::XmlScenarioError,
                         Catch::Matchers::Message("Unrecognized model name: nope"));
}

TEST_CASE("Parameters take the base model's values", "[model_setup]") {
    const ExpandedModelSetup expanded = expand_named_model(ModelSetup{.name = "base"});
    const Parameters parameters(expanded.preset_parameters, std::nullopt, util::CommandLineOptions{});
    CHECK(parameters[Parameter::NegLogOneMinusSinf] == 0.050736);
    CHECK(parameters[Parameter::CriticalAgeForComorbidity] == 0.117383);
}

TEST_CASE("The scenario's parameters override the base model's", "[model_setup]") {
    const ModelSetup setup{.name = "base",
                           .parameters = ModelParameters{.interval = 5, .values = {{.number = 1, .value = 0.5}}}};
    const ExpandedModelSetup expanded = expand_named_model(setup);
    const Parameters parameters(expanded.preset_parameters, setup.parameters, util::CommandLineOptions{});
    CHECK(parameters[Parameter::NegLogOneMinusSinf] == 0.5);
    CHECK(parameters[Parameter::EStar] == 0.03247);
}

TEST_CASE("The base model turns every model option off", "[model_setup]") {
    const ExpandedModelSetup expanded = expand_named_model(ModelSetup{.name = "base"});
    const util::ModelOptionFlags flags(expanded.options, util::CommandLineOptions{}, Sim::from_days(5));
    for (int code = 0; code < util::NumOptions; ++code)
        CHECK_FALSE(flags.option(static_cast<util::OptionCodes>(code)));
}

}
