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

#include "monitoring/Monitoring.h"

namespace OM::mon {

namespace {

void update_conditions(const Surveys& surveys, Recorder& recorder) {
    const size_t survey = recorder.stat_survey;
    if (survey == NotUsed)
        return;
    for (size_t i = 0; i < surveys.conditions.size(); ++i) {
        const Condition& cond = surveys.conditions[i];
        const double val = survey_sum(recorder, cond.output.measure, survey);
        recorder.condition_values[i] = (val >= cond.min && val <= cond.max);
    }
}

} // namespace

SimTime next_survey_date(const Surveys& surveys, const Recorder& recorder) {
    return recorder.is_init && recorder.survey_index < surveys.survey_dates.size()
               ? surveys.survey_dates[recorder.survey_index].date
               : Sim::future();
}

void update_survey_numbers(const Surveys& surveys, Recorder& recorder) {
    recorder.stat_survey = recorder.is_init && recorder.survey_index < surveys.survey_dates.size()
                               ? surveys.survey_dates[recorder.survey_index].num
                               : NotUsed;
    recorder.event_survey = NotUsed;
    for (size_t i = recorder.survey_index; i < surveys.survey_dates.size(); ++i) {
        recorder.event_survey = surveys.survey_dates[i].num;
        if (recorder.event_survey != NotUsed)
            break;
    }
}

void init_main_sim(const Surveys& surveys, Recorder& recorder) {
    recorder.survey_index = 0;
    recorder.is_init = true;
    update_survey_numbers(surveys, recorder);
}

void conclude_survey(const Surveys& surveys, Recorder& recorder) {
    update_conditions(surveys, recorder);
    recorder.survey_index += 1;
    update_survey_numbers(surveys, recorder);
}

} // namespace OM::mon
