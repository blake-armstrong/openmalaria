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
#include "components/transmission/PerHost.h"
#include "core/config/entomology.h"
#include "core/util/random.h"
#include "core/monitoring/cts_columns.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string_view>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace {

using Catch::Matchers::ContainsSubstring;

ComponentRegistries default_registries() {
    ComponentRegistries registries;
    register_default_components(registries);
    return registries;
}

TEST_CASE("the default components register the transmission models in order", "[registry][transmission]") {
    const ComponentRegistries registries = default_registries();
    CHECK(registries.transmission.names() == std::vector<std::string_view>{"non_vector", "vector"});
}

TEST_CASE("the entomology data chooses the transmission model name", "[registry][transmission]") {
    const config::Entomology non_vector{.mode = "forced", .data = config::NonVector{}};
    const config::Entomology vector{.mode = "dynamic", .data = config::Vector{}};
    const config::Entomology default_entomology{};
    struct Case {
        const config::Entomology* entomology;
        std::string_view name;
    };
    const std::vector<Case> cases{
        {.entomology = &non_vector, .name = "non_vector"},
        {.entomology = &vector, .name = "vector"},
        {.entomology = &default_entomology, .name = "non_vector"},
    };
    const ComponentRegistries registries = default_registries();
    for (const Case& test : cases) {
        CAPTURE(test.name, test.entomology->data.index());
        const std::string_view name = Transmission::model_name(*test.entomology);
        CHECK(name == test.name);
        CHECK(registries.transmission.contains(name));
    }
}

TEST_CASE("an unknown transmission model name lists the registered models", "[registry][transmission]") {
    const ComponentRegistries registries = default_registries();
    Transmission::PerHostParams per_host_params;
    util::MasterRng transmission_rng(0, 1);
    mon::CtsColumns continuous;
    CHECK_THROWS_WITH(registries.transmission.create("nope", Transmission::TransmissionSetup{}, per_host_params,
                                                     transmission_rng, continuous),
                      ContainsSubstring(R"(unknown transmission model "nope"; registered: non_vector, vector)"));
}

}

}
