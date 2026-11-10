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

#include "io/xml/monitoring.h"
#include "io/xml/optional_attribute.h"
#include "io/xml/time.h"
#include "io/xml/within_host.h"
#include "schema/monitoring.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

config::Continuous to_config(const scnXml::Continuous& continuous, const LoadOptions& options) {
    config::Continuous out{.period = parse_whole_duration("monitoring/continuous/period", continuous.getPeriod(),
                                                          DefaultUnit::Steps, options),
                           .during_init = optional_attribute(continuous.getDuringInit())};
    out.options.reserve(continuous.getOption().size());
    for (const scnXml::Option& option : continuous.getOption())
        out.options.push_back({.name = option.getName(), .value = option.getValue()});
    return out;
}

config::SurveyOptions to_config(const scnXml::MonitoringOptions& options) {
    config::SurveyOptions out{.only_new_episode = options.getOnlyNewEpisode()};
    out.options.reserve(options.getOption().size());
    for (const scnXml::MonitoringOption& option : options.getOption()) {
        out.options.push_back({.name = option.getName(),
                               .value = option.getValue(),
                               .output_number = optional_attribute(option.getOutputNumber()),
                               .by_age = optional_attribute(option.getByAge()),
                               .by_cohort = optional_attribute(option.getByCohort()),
                               .by_species = optional_attribute(option.getBySpecies()),
                               .by_genotype = optional_attribute(option.getByGenotype()),
                               .by_drug_type = optional_attribute(option.getByDrugType())});
    }
    return out;
}

std::string trimmed(std::string_view text) {
    const auto is_space = [](unsigned char ch) { return std::isspace(ch) != 0; };
    const auto first = std::ranges::find_if_not(text, is_space);
    const auto last = std::ranges::find_if_not(std::views::reverse(text), is_space).base();
    return first < last ? std::string(first, last) : std::string();
}

config::SurveyTime to_config(const scnXml::SurveyTime& time, const LoadOptions& options) {
    config::SurveyTime out{.time = parse_time_point("surveyTime", trimmed(time), DefaultUnit::Steps, options),
                           .reported = time.getReported()};
    if (time.getRepeatStep().present())
        out.repeat_step = parse_duration("surveyTime", time.getRepeatStep().get(), DefaultUnit::None, options);
    if (time.getRepeatEnd().present())
        out.repeat_end = parse_time_point("surveyTime", time.getRepeatEnd().get(), DefaultUnit::None, options);
    return out;
}

config::Surveys to_config(const scnXml::Surveys& surveys, const LoadOptions& options) {
    config::Surveys out{.diagnostic = survey_diagnostic(surveys)};
    out.times.reserve(surveys.getSurveyTime().size());
    for (const scnXml::SurveyTime& time : surveys.getSurveyTime())
        out.times.push_back(to_config(time, options));
    return out;
}

config::MonitoringAgeGroups to_config(const scnXml::MonAgeGroup& age_groups) {
    config::MonitoringAgeGroups out{.lower_bound = age_groups.getLowerbound()};
    out.upper_bounds.reserve(age_groups.getGroup().size());
    for (const scnXml::MonGroupBounds& group : age_groups.getGroup())
        out.upper_bounds.push_back(group.getUpperbound());
    return out;
}

std::vector<config::CohortSubPop> to_config(const scnXml::Cohorts& cohorts) {
    std::vector<config::CohortSubPop> out;
    out.reserve(cohorts.getSubPop().size());
    for (const scnXml::CohortSubPop& sub_pop : cohorts.getSubPop())
        out.push_back({.id = sub_pop.getId(), .number = sub_pop.getNumber()});
    return out;
}

}

config::Monitoring to_config(const scnXml::Monitoring& monitoring, const LoadOptions& options) {
    config::Monitoring out{.survey_options = to_config(monitoring.getSurveyOptions()),
                           .surveys = to_config(monitoring.getSurveys(), options),
                           .age_groups = to_config(monitoring.getAgeGroup())};
    if (monitoring.getStartDate().present())
        out.start_date = parse_date("monitoring/startDate", monitoring.getStartDate().get());
    if (monitoring.getContinuous().present())
        out.continuous = to_config(monitoring.getContinuous().get(), options);
    if (monitoring.getCohorts().present())
        out.cohorts = to_config(monitoring.getCohorts().get());
    return out;
}

}
