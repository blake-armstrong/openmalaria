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

#include "core/config/time.h"
#include "core/util/errors.h"
#include "io/xml/time.h"
#include "log_capture.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <vector>

using namespace OM;
using namespace OM::io::xml;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using config::Date;
using config::Duration;
using config::DurationUnit;
using config::TimePoint;

namespace {

constexpr LoadOptions Loud{.deprecation_warnings = true};
constexpr LoadOptions Quiet{.deprecation_warnings = false};

Duration days(double value) { return {.value = value, .unit = DurationUnit::Days}; }
Duration steps(double value) { return {.value = value, .unit = DurationUnit::Steps}; }
Duration years(double value) { return {.value = value, .unit = DurationUnit::Years}; }

auto rejected_with(const std::string& text) { return MessageMatches(ContainsSubstring(text)); }

constexpr const char* WholeWarning =
    "Deprecation warning: duration \"6\" specified without unit; it is recommended to do so (e.g. 5d or 1t)";
constexpr const char* FractionalWarning =
    "Deprecation warning: duration \"6\" specified without unit; it is recommended to do so (e.g. 5d or 1t or 0.5y)";
constexpr const char* DateWarning =
    "Deprecation warning: time specified via duration \"6\" where a date could be used; "
    "recommended to use a date (e.g. 2011-12-20)";

} // namespace

TEST_CASE("a whole duration is an integer with unit d or t", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_whole_duration("x", "5d", DefaultUnit::None, Loud) == days(5));
    CHECK(parse_whole_duration("x", "5D", DefaultUnit::None, Loud) == days(5));
    CHECK(parse_whole_duration("x", "-1t", DefaultUnit::None, Loud) == steps(-1));
    CHECK(parse_whole_duration("x", "3T", DefaultUnit::Days, Loud) == steps(3));
    CHECK(parse_whole_duration("x", "0", DefaultUnit::None, Loud) == Duration{});
    CHECK(parse_whole_duration("x", "", DefaultUnit::None, Loud) == Duration{});
    CHECK(log.messages.empty());
}

TEST_CASE("a whole duration without unit takes the default unit and warns", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_whole_duration("x", "6", DefaultUnit::Steps, Loud) == steps(6));
    CHECK(parse_whole_duration("x", "6", DefaultUnit::Days, Loud) == days(6));
    CHECK(log.texts() == std::vector<std::string>{WholeWarning, WholeWarning});
}

TEST_CASE("the loader's option silences the deprecation warnings", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_whole_duration("x", "6", DefaultUnit::Steps, Quiet) == steps(6));
    CHECK(parse_duration("x", "6", DefaultUnit::Steps, Quiet) == steps(6));
    CHECK(parse_fractional_duration("x", "6", DefaultUnit::Years, Quiet) == years(6));
    CHECK(parse_time_point("x", "6", DefaultUnit::Steps, Quiet) == TimePoint{steps(6)});
    CHECK(log.messages.empty());
}

TEST_CASE("a bad whole duration is rejected with its place", "[io][xml][time]") {
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "6", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: unit required but not given (try e.g. 5d or 12t)"));
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "1y", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: bad format: '1y' (try e.g. 1 or 2d or 3s)"));
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "1.5d", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("bad format: '1.5d'"));
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "soon", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("bad format: 'soon'"));
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "99999999999t", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: underflow/overflow"));
    CHECK_THROWS_MATCHES(parse_whole_duration("a/b", "99999999999", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: underflow/overflow"));
}

TEST_CASE("a duration takes d, t or y, and fractions only in years", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_duration("x", "10d", DefaultUnit::None, Loud) == days(10));
    CHECK(parse_duration("x", "73t", DefaultUnit::None, Loud) == steps(73));
    CHECK(parse_duration("x", "0.25y", DefaultUnit::None, Loud) == years(0.25));
    CHECK(parse_duration("x", "2Y", DefaultUnit::None, Loud) == years(2));
    CHECK(parse_duration("x", "0", DefaultUnit::None, Loud) == Duration{});
    CHECK(parse_duration("x", "", DefaultUnit::None, Loud) == Duration{});
    CHECK(log.messages.empty());
    CHECK(parse_duration("x", "6", DefaultUnit::Steps, Loud) == steps(6));
    CHECK(log.texts() == std::vector<std::string>{FractionalWarning});
}

TEST_CASE("a bad duration is rejected with its place", "[io][xml][time]") {
    CHECK_THROWS_MATCHES(parse_duration("a/b", "1.5d", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: fractional values are only allowed when the unit is years (e.g. 0.25y)"));
    CHECK_THROWS_MATCHES(parse_duration("a/b", "1.5t", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("fractional values are only allowed"));
    CHECK_THROWS_MATCHES(parse_duration("a/b", "5s", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: unknown unit: '5s' (try e.g. 1 or 2d or 3s or 4y)"));
    CHECK_THROWS_MATCHES(parse_duration("a/b", "5 d", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: bad format: '5 d' (try e.g. 1 or 2d or 3s or 4y)"));
    CHECK_THROWS_MATCHES(parse_duration("a/b", "6", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: unit required but not given (try e.g. 5d or 12t or 2.3y)"));
    CHECK_THROWS_MATCHES(parse_duration("a/b", "1e20t", DefaultUnit::None, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: underflow/overflow"));
}

TEST_CASE("a fractional duration keeps fractions in any unit", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_fractional_duration("x", "2.5y", DefaultUnit::Years, Loud) == years(2.5));
    CHECK(parse_fractional_duration("x", "1.5d", DefaultUnit::Years, Loud) == days(1.5));
    CHECK(parse_fractional_duration("x", "0.5t", DefaultUnit::Years, Loud) == steps(0.5));
    CHECK(log.messages.empty());
    CHECK(parse_fractional_duration("x", "6", DefaultUnit::Years, Loud) == years(6));
    CHECK(log.texts() == std::vector<std::string>{FractionalWarning});
}

TEST_CASE("a date is YYYY-MM-DD in a calendar without leap years", "[io][xml][time]") {
    CHECK(parse_date("x", "2011-12-20") == Date{.year = 2011, .month = 12, .day = 20});
    CHECK(parse_date("x", "2011-2-3") == Date{.year = 2011, .month = 2, .day = 3});
    CHECK_THROWS_MATCHES(parse_date("monitoring/startDate", "2012-02-29"), util::XmlScenarioError,
                         rejected_with("monitoring/startDate: 2012-02-29 does not look like a date"));
    CHECK_THROWS_MATCHES(parse_date("monitoring/startDate", "2012-13-01"), util::XmlScenarioError,
                         rejected_with("does not look like a date"));
    CHECK_THROWS_MATCHES(parse_date("monitoring/startDate", "5t"), util::XmlScenarioError,
                         rejected_with("monitoring/startDate: invalid format (expected YYYY-MM-DD)"));
    CHECK_THROWS_MATCHES(parse_date("monitoring/startDate", " 2012-01-01"), util::XmlScenarioError,
                         rejected_with("invalid format"));
}

TEST_CASE("a time point is a date, or a duration with a warning", "[io][xml][time]") {
    const CapturedLog log;
    CHECK(parse_time_point("x", "2011-12-20", DefaultUnit::Steps, Loud) ==
          TimePoint{Date{.year = 2011, .month = 12, .day = 20}});
    CHECK(log.messages.empty());
    CHECK(parse_time_point("x", "6", DefaultUnit::Steps, Loud) == TimePoint{steps(6)});
    CHECK(log.texts() == std::vector<std::string>{DateWarning, FractionalWarning});
    CHECK(parse_time_point("x", "1y", DefaultUnit::None, Quiet) == TimePoint{years(1)});
    CHECK_THROWS_MATCHES(parse_time_point("a/b", "2011-02-30", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: 2011-02-30 does not look like a date"));
    CHECK_THROWS_MATCHES(parse_time_point("a/b", "1.5t", DefaultUnit::Steps, Quiet), util::XmlScenarioError,
                         rejected_with("a/b: fractional values are only allowed"));
}
