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

#include "core/Global.h"
#include "core/util/errors.h"
#include "core/util/ModelOptions.h"
#include "core/config/monitoring.h"
#include "core/util/logging.h"

#include <cmath>
#include <limits>

namespace OM {

void TimeSettings::init(const config::Monitoring& monitoring_config, int interval_days,
                        const config::Demography& demography) {
    interval = interval_days;
    steps_in_year = in_steps(Sim::one_year());
    years_in_step = 1.0 / static_cast<double>(steps_in_year);
    max_age = from_years_d(demography.maximum_age_years);

    start = Sim::origin();
    if (monitoring_config.start_date.has_value())
        start = to_date(*monitoring_config.start_date);
}

namespace {

double days_within_range(double days, int interval) {
    const auto limit = static_cast<double>(std::numeric_limits<int>::max() - interval);
    if (!(days >= -limit && days <= limit))
        throw util::FormatError("duration underflow/overflow");
    return days;
}

}

SimTime TimeSettings::to_steps(config::Duration duration) const {
    switch (duration.unit) {
    case config::DurationUnit::Days:
        return round_to_ts_from_days(days_within_range(duration.value, interval));
    case config::DurationUnit::Steps:
        if (duration.value != std::trunc(duration.value))
            throw util::FormatError("a duration in time steps must be a whole number of steps");
        days_within_range(duration.value * interval, interval);
        return from_ts(static_cast<int>(duration.value));
    case config::DurationUnit::Years:
        return round_to_ts_from_days(days_within_range(Sim::DaysInYear * duration.value, interval));
    }
    throw SWITCH_DEFAULT_EXCEPTION;
}

double TimeSettings::to_days(config::Duration duration) const {
    switch (duration.unit) {
    case config::DurationUnit::Days:
        return duration.value;
    case config::DurationUnit::Steps:
        return duration.value * interval;
    case config::DurationUnit::Years:
        return duration.value * Sim::one_year();
    }
    throw SWITCH_DEFAULT_EXCEPTION;
}

SimTime TimeSettings::to_date(config::Date date) const {
    if (!date.is_valid())
        throw util::FormatError("invalid date (expected 1≤month≤12 and 1≤day≤(days in month))");
    return Sim::origin() + Sim::from_years_i(date.year) + round_to_ts_from_days(date.day_of_year());
}

SimTime TimeSettings::to_date(const config::TimePoint& time) const {
    if (const auto* duration = std::get_if<config::Duration>(&time))
        return start + to_steps(*duration);
    const SimTime date = to_date(std::get<config::Date>(time));
    if (date > start + Sim::from_years_i(500)) {
        logging::warn("Warning: date is a long time after start date. Did you forget to set monitoring/startDate?");
    } else if (date < start) {
        throw util::FormatError("date of event is before the start of monitoring");
    }
    return date;
}

void Clock::checkpoint_interv_time(std::istream& stream) { interv & stream; }

void Clock::checkpoint_interv_time(std::ostream& stream) { interv & stream; }

void Clock::checkpoint_step_times(std::istream& stream) {
    t0 & stream;
    t1 & stream;
}

void Clock::checkpoint_step_times(std::ostream& stream) {
    t0 & stream;
    t1 & stream;
}

}
