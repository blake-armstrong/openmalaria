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

#include "core/monitoring/recorder.h"
#include "core/monitoring/surveys.h"

#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <vector>

using namespace OM;

namespace {

mon::Recorder recorder_with_conditions(const std::vector<bool>& initial_states) {
    mon::Recorder recorder;
    mon::Surveys surveys;
    mon::init_stores(recorder, {}, mon::StoreDims{.n_surveys = 2});
    for (const bool initial_state : initial_states)
        mon::add_condition(surveys, "nTreatments1", 0.0, 1.0, initial_state);
    mon::add_condition_stores(recorder, surveys);
    return recorder;
}

} // namespace

TEST_CASE("a recorder's checkpoint restores its condition values", "[monitoring][checkpoint]") {
    mon::Recorder written = recorder_with_conditions({true, false, true});
    written.condition_values = {false, true, true};
    std::stringstream stream;
    mon::checkpoint(written, static_cast<std::ostream&>(stream));

    mon::Recorder read = recorder_with_conditions({true, false, true});
    mon::checkpoint(read, static_cast<std::istream&>(stream));
    CHECK(read.condition_values == std::vector<bool>{false, true, true});
    CHECK(stream.peek() == std::stringstream::traits_type::eof());
}
