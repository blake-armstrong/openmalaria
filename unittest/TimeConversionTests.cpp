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

#include "core/Clock.h"
#include "core/config/monitoring.h"
#include "core/config/time.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>

using namespace OM;
using config::Date;
using config::Duration;
using config::DurationUnit;
using config::TimePoint;

namespace {

Clock clock_with_interval(int interval_days) {
    Clock clock;
    clock.init(config::Monitoring{}, interval_days, config::Demography{.maximum_age_years = 90.0});
    return clock;
}

} // namespace

TEST_CASE("a date knows its day of the year in a 365-day calendar", "[config][time]") {
    CHECK(Date{.year = 2000, .month = 1, .day = 1}.day_of_year() == 0);
    CHECK(Date{.year = 2000, .month = 3, .day = 1}.day_of_year() == 59);
    CHECK(Date{.year = 2000, .month = 12, .day = 31}.day_of_year() == 364);
    CHECK(Date{.year = 2000, .month = 2, .day = 28}.is_valid());
    CHECK_FALSE(Date{.year = 2000, .month = 2, .day = 29}.is_valid());
    CHECK_FALSE(Date{.year = 2000, .month = 13, .day = 1}.is_valid());
    CHECK_FALSE(Date{.year = 2000, .month = 0, .day = 1}.is_valid());
    CHECK_FALSE(Date{.year = 2000, .month = 4, .day = 0}.is_valid());
}

TEST_CASE("the clock converts a duration to whole steps", "[core][clock][time]") {
    const Clock clock = clock_with_interval(5);
    CHECK(clock.to_steps(Duration{.value = 3, .unit = DurationUnit::Steps}) == 15);
    CHECK(clock.to_steps(Duration{.value = -1, .unit = DurationUnit::Steps}) == -5);
    CHECK(clock.to_steps(Duration{.value = 15, .unit = DurationUnit::Days}) == 15);
    CHECK(clock.to_steps(Duration{.value = 12, .unit = DurationUnit::Days}) == 10);
    CHECK(clock.to_steps(Duration{.value = 13, .unit = DurationUnit::Days}) == 15);
    CHECK(clock.to_steps(Duration{.value = 1, .unit = DurationUnit::Years}) == 365);
    CHECK(clock.to_steps(Duration{.value = 0.25, .unit = DurationUnit::Years}) == 90);
    CHECK(clock.to_steps(Duration{.value = 20.027, .unit = DurationUnit::Years}) == 7310);
    CHECK(clock.to_steps(Duration{}) == 0);
}

TEST_CASE("the clock rejects a duration the loader never produces", "[core][clock][time][F141]") {
    const Clock clock = clock_with_interval(5);
    CHECK_THROWS_AS(clock.to_steps(Duration{.value = 1.5, .unit = DurationUnit::Steps}), util::FormatError);
    CHECK_THROWS_AS(clock.to_steps(Duration{.value = 1e9, .unit = DurationUnit::Steps}), util::FormatError);
    CHECK_THROWS_AS(clock.to_steps(Duration{.value = -1e10, .unit = DurationUnit::Days}), util::FormatError);
    CHECK_THROWS_AS(clock.to_steps(Duration{.value = 1e8, .unit = DurationUnit::Years}), util::FormatError);
    CHECK(clock.to_steps(Duration{.value = 4e8, .unit = DurationUnit::Steps}) == 2000000000);
}

TEST_CASE("the clock rejects an invalid date", "[core][clock][time][F141]") {
    const Clock clock = clock_with_interval(5);
    CHECK_THROWS_AS(clock.to_date(Date{.year = 2000, .month = 13, .day = 1}), util::FormatError);
    CHECK_THROWS_AS(clock.to_date(Date{.year = 2000, .month = 2, .day = 29}), util::FormatError);
    CHECK_THROWS_AS(clock.to_date(TimePoint{Date{.year = 2000, .month = 0, .day = 1}}), util::FormatError);
}

TEST_CASE("the clock converts a duration to days without rounding", "[core][clock][time]") {
    const Clock clock = clock_with_interval(5);
    CHECK(clock.to_days(Duration{.value = 2.5, .unit = DurationUnit::Years}) == 912.5);
    CHECK(clock.to_days(Duration{.value = 12, .unit = DurationUnit::Days}) == 12.0);
    CHECK(clock.to_days(Duration{.value = 3, .unit = DurationUnit::Steps}) == 15.0);
}

TEST_CASE("the clock rounds only the day of the year of a date to a step", "[core][clock][time]") {
    const Clock clock = clock_with_interval(5);
    CHECK(clock.to_date(Date{.year = 0, .month = 1, .day = 1}) == 0);
    CHECK(clock.to_date(Date{.year = 2000, .month = 1, .day = 1}) == 730000);
    CHECK(clock.to_date(Date{.year = 2000, .month = 1, .day = 3}) == 730000);
    CHECK(clock.to_date(Date{.year = 2000, .month = 1, .day = 4}) == 730005);
    CHECK(clock.to_date(Date{.year = 2000, .month = 3, .day = 1}) == 730060);
}

TEST_CASE("a time point is a date or an offset from the start date", "[core][clock][time]") {
    const Clock clock = clock_with_interval(5);
    CHECK(clock.to_date(TimePoint{Duration{.value = 2, .unit = DurationUnit::Steps}}) == clock.start_date() + 10);
    CHECK(clock.to_date(TimePoint{Date{.year = 1, .month = 1, .day = 1}}) == 365);
    CHECK_THROWS_AS(clock.to_date(TimePoint{Date{.year = -1, .month = 1, .day = 1}}), util::FormatError);
}
