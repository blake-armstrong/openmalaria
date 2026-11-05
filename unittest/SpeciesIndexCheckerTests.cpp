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

#include "core/util/SpeciesIndexChecker.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <cstddef>
#include <map>
#include <string>

namespace {

std::map<std::string, std::size_t> two_species() { return {{"gambiae_ss", 0}, {"funestus", 1}}; }

}

TEST_CASE("A species checker built from a string literal names its intervention", "[species_index_checker][F122]") {
    const auto species = two_species();
    OM::util::SpeciesIndexChecker checker("ITN", species);
    CHECK(checker.get_index("funestus") == 1);
    CHECK_THROWS_MATCHES(
        checker.get_index("funestus"), OM::util::XmlScenarioError,
        Catch::Matchers::Message(R"(Intervention "ITN" has multiple descriptions for vector species "funestus")"));
    CHECK_THROWS_MATCHES(
        checker.get_index("nope"), OM::util::XmlScenarioError,
        Catch::Matchers::Message(
            R"(Intervention "ITN" has a description for vector species "nope", but this species is not mentioned in the entomology section)"));
    CHECK_THROWS_MATCHES(
        checker.check_none_missed(), OM::util::XmlScenarioError,
        Catch::Matchers::Message(R"(Intervention "ITN" has a no description for vector species "gambiae_ss")"));
}

TEST_CASE("A species checker accepts every species once", "[species_index_checker]") {
    const auto species = two_species();
    OM::util::SpeciesIndexChecker checker("GVI intervention", species);
    CHECK(checker.get_index("gambiae_ss") == 0);
    CHECK(checker.get_index("funestus") == 1);
    CHECK_NOTHROW(checker.check_none_missed());
}
