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
#include "core/util/UnitParse.h"
#include "core/config/monitoring.h"
#include "core/util/logging.h"

namespace OM {

void Clock::init(const config::Monitoring& monitoring_config, int interval_days, const config::Demography& demography) {
    interval = interval_days;
    steps_in_year = in_steps(Sim::one_year());
    years_in_step = 1.0 / static_cast<double>(steps_in_year);
    max_age = from_years_d(demography.maximum_age_years);

    start = Sim::origin();
    if (monitoring_config.start_date.has_value()) {
        try {
            // on failure, this throws or returns sim::never()
            start = unit_parse::parse_date(*monitoring_config.start_date, *this);
            if (start == Sim::never()) {
                throw util::FormatError("invalid format (expected YYYY-MM-DD)");
            }
        } catch (const util::FormatError& e) {
            throw util::XmlScenarioError(std::string("monitoring/startDate: ").append(e.message()));
        }
    }

    interv = Sim::never(); // large negative number
}

SimTime Clock::to_steps(config::Duration duration) const {
    switch (duration.unit) {
    case config::DurationUnit::Days:
        return round_to_ts_from_days(duration.value);
    case config::DurationUnit::Steps:
        return from_ts(static_cast<int>(duration.value));
    case config::DurationUnit::Years:
        return from_years_n(duration.value);
    }
    throw SWITCH_DEFAULT_EXCEPTION;
}

double Clock::to_days(config::Duration duration) const {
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

SimTime Clock::to_date(config::Date date) const {
    return Sim::origin() + Sim::from_years_i(date.year) + round_to_ts_from_days(date.day_of_year());
}

SimTime Clock::to_date(const config::TimePoint& time) const {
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
