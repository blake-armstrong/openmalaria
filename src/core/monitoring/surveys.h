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

#ifndef H_OM_CORE_MONITORING_SURVEYS
#define H_OM_CORE_MONITORING_SURVEYS

#include "core/Global.h"
#include "core/monitoring/OutMeasures.h"
#include "core/monitoring/recorder.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace OM::mon { // NOLINT(readability-identifier-naming)

struct SurveyDate {
    SimTime date = Sim::never();
    size_t num = NotUsed;

    bool is_reported() const { return num != NotUsed; }
};

struct Condition {
    OutMeasure output;
    double min, max;
    bool initial_state;
};

struct Surveys {
    size_t n_surveys = 0;
    size_t n_cohorts = 1;
    int report_imr = -1;
    std::vector<SurveyDate> survey_dates;
    std::vector<SimTime> age_group_upper_bound;
    std::vector<uint32_t> cohort_sub_pop_numbers;
    std::map<size_t, uint32_t> cohort_sub_pop_ids;
    std::vector<Condition> conditions;
    std::vector<OutMeasure> reported_measures;
    StoreDims store_dims;
};

size_t add_condition(Surveys& surveys, const std::string& measure_name, double min_value, double max_value,
                     bool initial_state);
bool measure_reported(const Surveys& surveys, Measure measure);
Recorder make_recorder(const Surveys& surveys);
void update_age_group(const Surveys& surveys, size_t& index, SimTime age);
uint32_t update_cohort_set(const Surveys& surveys, uint32_t old, size_t sub_pop, bool is_member);

} // namespace OM::mon

#endif
