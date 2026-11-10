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

#ifndef HMOD_CONFIG_MONITORING
#define HMOD_CONFIG_MONITORING

#include "core/config/time.h"
#include "core/config/within_host.h"

#include <optional>
#include <string>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct ContinuousOption {
    std::string name;
    bool value = true;
    bool operator==(const ContinuousOption&) const = default;
};

struct Continuous {
    Duration period;
    std::optional<bool> during_init;
    std::vector<ContinuousOption> options;
    bool operator==(const Continuous&) const = default;
};

struct SurveyOption {
    std::string name;
    bool value = true;
    std::optional<int> output_number;
    std::optional<bool> by_age;
    std::optional<bool> by_cohort;
    std::optional<bool> by_species;
    std::optional<bool> by_genotype;
    std::optional<bool> by_drug_type;
    bool operator==(const SurveyOption&) const = default;
};

struct SurveyOptions {
    bool only_new_episode = false;
    std::vector<SurveyOption> options;
    bool operator==(const SurveyOptions&) const = default;
};

struct SurveyTime {
    TimePoint time;
    bool reported = true;
    std::optional<Duration> repeat_step;
    std::optional<TimePoint> repeat_end;
    bool operator==(const SurveyTime&) const = default;
};

struct Surveys {
    std::vector<SurveyTime> times;
    SurveyDiagnostic diagnostic;
    bool operator==(const Surveys&) const = default;
};

struct MonitoringAgeGroups {
    double lower_bound = 0.0;
    std::vector<double> upper_bounds;
    bool operator==(const MonitoringAgeGroups&) const = default;
};

struct CohortSubPop {
    std::string id;
    long long number = 0;
    bool operator==(const CohortSubPop&) const = default;
};

struct Monitoring {
    std::optional<Date> start_date;
    std::optional<Continuous> continuous;
    SurveyOptions survey_options;
    Surveys surveys;
    MonitoringAgeGroups age_groups;
    std::optional<std::vector<CohortSubPop>> cohorts;
    bool operator==(const Monitoring&) const = default;
};

}

#endif
