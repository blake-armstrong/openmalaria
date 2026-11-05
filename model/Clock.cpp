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

#include "Global.h"
#include "util/errors.h"
#include "util/ModelOptions.h"
#include "util/UnitParse.h"
#include "config/monitoring.h"
#include "mon/init.h"
#include "mon/Monitoring.h"

namespace OM {

void Clock::init(const config::Monitoring& monitoring_config, int interval_days, const config::Demography& demography,
                 const util::CommandLineOptions& command_line, mon::MonitoringState& monitoring) {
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
                throw util::format_error("invalid format (expected YYYY-MM-DD)");
            }
        } catch (const util::format_error& e) {
            throw util::xml_scenario_error(string("monitoring/startDate: ").append(e.message()));
        }
    }

    interv = Sim::never(); // large negative number
    end = mon::read_survey_dates(monitoring, monitoring_config, *this, command_line);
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
