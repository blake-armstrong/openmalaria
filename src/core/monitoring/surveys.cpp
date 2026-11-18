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

#include "core/monitoring/surveys.h"
#include "core/util/errors.h"

#include <algorithm>

namespace OM::mon {

size_t add_condition(Surveys& surveys, const std::string& measure_name, double min_value, double max_value,
                     bool initial_state) {
    const OutMeasure om = find_out_measure(measure_name);
    if (om.measure == InvalidMeasure) {
        throw util::XmlScenarioError("unrecognised measure: " + measure_name);
    }

    if (!is_valid_condition(om.measure)) {
        throw util::XmlScenarioError("cannot use measure " + measure_name + " as condition of deployment");
    }
    surveys.conditions.push_back({.output = om, .min = min_value, .max = max_value, .initial_state = initial_state});
    return surveys.conditions.size() - 1;
}

bool measure_reported(const Surveys& surveys, Measure measure) {
    return std::ranges::any_of(surveys.reported_measures,
                               [measure](const OutMeasure& om) { return om.measure == measure; });
}

Recorder make_recorder(const Surveys& surveys) {
    Recorder recorder;
    init_stores(recorder, surveys.reported_measures, surveys.store_dims);
    for (const Condition& condition : surveys.conditions) {
        ensure_condition_store(recorder, condition.output);
        recorder.condition_values.push_back(condition.initial_state);
    }
    return recorder;
}

void update_age_group(const Surveys& surveys, size_t& index, SimTime age) {
    while (age >= surveys.age_group_upper_bound[index]) {
        ++index;
    }
}

uint32_t update_cohort_set(const Surveys& surveys, uint32_t old, size_t sub_pop, bool is_member) {
    auto it = surveys.cohort_sub_pop_ids.find(sub_pop);
    if (it == surveys.cohort_sub_pop_ids.end())
        return old;
    const uint32_t sub_pop_id = static_cast<uint32_t>(1) << it->second;
    return (old & ~sub_pop_id) | (is_member ? sub_pop_id : 0);
}

} // namespace OM::mon
