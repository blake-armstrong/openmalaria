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

#include "monitoring/init.h"

#include "monitoring/Monitoring.h"
#include "core/util/CommandLine.h"
#include "core/util/UnitParse.h"
#include "core/util/errors.h"
#include "core/util/logging.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <map>
#include <ranges>
#include <utility>

namespace OM::mon {

namespace {

constexpr uint32_t MaxCohortNumber = uint32_t{1} << 21;

void init_age_groups(Surveys& surveys, const config::MonitoringAgeGroups& age_groups, const Clock& clock) {
    const std::vector<double>& upper_bounds = age_groups.upper_bounds;
    if (!(age_groups.lower_bound <= 0.0)) {
        throw util::XmlScenarioError("Expected survey age-group lowerbound of 0");
    }

    surveys.age_group_upper_bound.resize(upper_bounds.size() + 1);
    for (size_t i = 0; i < upper_bounds.size(); ++i) {
        surveys.age_group_upper_bound[i] = clock.from_years_d(upper_bounds[i]);
    }
    surveys.age_group_upper_bound[upper_bounds.size()] = Sim::future();
}

} // namespace

void init_reporting(Surveys& surveys, Recorder& recorder, const config::SurveyOptions& survey_options, size_t n_species,
                    size_t n_drugs, size_t n_genotypes, bool diagnostic_allows_false_positives) {
    surveys.report_imr = -1;
    std::vector<OutMeasure> reported_measures;
    reported_measures.reserve(survey_options.options.size());

    std::set<int> out_ids;
    for (const config::SurveyOption& option : survey_options.options) {
        if (!option.value)
            continue;

        OutMeasure om = find_out_measure(option.name);
        if (om.measure == InvalidMeasure) {
            if (is_obsolete_measure(option.name)) {
                throw util::XmlScenarioError("obsolete survey option: " + option.name);
            }
            throw util::XmlScenarioError("unrecognised survey option: " + option.name);
        }
        if ((om.measure == measure("sumlogDens") || om.measure == measure("logDensByGenotype")) &&
            diagnostic_allows_false_positives) {
            throw util::XmlScenarioError("measure " + option.name +
                                         " may not be used when the monitoring diagnostic can give false positives "
                                         "(specificity < 1 or a deterministic limit ≤ 0)");
        }

        auto apply_category = [&](Dim flag, const std::optional<bool>& category, const char* label) {
            if (!category.has_value())
                return;
            if (*category && !(om.dims & flag)) {
                throw util::XmlScenarioError("measure " + option.name + " does not support categorisation by " + label);
            }
            if (!*category)
                om.dims &= ~flag;
        };
        apply_category(Dim::Age, option.by_age, "age group");
        apply_category(Dim::Cohort, option.by_cohort, "cohort");
        apply_category(Dim::Species, option.by_species, "species");
        apply_category(Dim::Genotype, option.by_genotype, "genotype");
        apply_category(Dim::Drug, option.by_drug_type, "drug type");

        if (option.output_number.has_value())
            om.out_id = *option.output_number;
        if (om.out_id < 0) {
            throw util::XmlScenarioError("monitoring output number must not be negative");
        }
        if (!out_ids.insert(om.out_id).second) {
            throw util::XmlScenarioError("monitoring output number " + std::to_string(om.out_id) +
                                         " used more than once");
        }
        if (om.measure == AllCauseImr) {
            surveys.report_imr = om.out_id;
            continue;
        }
        reported_measures.push_back(om);
    }
    std::ranges::sort(reported_measures,
                      [](const OutMeasure& lhs, const OutMeasure& rhs) { return lhs.out_id < rhs.out_id; });
    init_stores(recorder, reported_measures,
                StoreDims{.n_surveys = surveys.n_surveys,
                          .n_ages = surveys.age_group_upper_bound.size(),
                          .n_cohorts = surveys.n_cohorts,
                          .n_species = n_species,
                          .n_genotypes = n_genotypes,
                          .n_drugs = n_drugs});
}

SimTime read_survey_dates(Surveys& surveys, const config::Monitoring& monitoring, const Clock& clock,
                          const util::CommandLineOptions& command_line) {
    std::map<SimTime, bool> reported_by_date;

    auto add_survey = [&reported_by_date](SimTime date, bool reporting) {
        if (reporting)
            reported_by_date[date] = true;
        else
            reported_by_date.insert(std::make_pair(date, false));
    };

    for (const config::SurveyTime& surv : monitoring.surveys.times) {
        try {
            std::string s = surv.time;
            s.erase(s.begin(), std::ranges::find_if(s, [](unsigned char ch) { return !std::isspace(ch); }));
            s.erase(
                std::ranges::find_if(std::views::reverse(s), [](unsigned char ch) { return !std::isspace(ch); }).base(),
                s.end());
            SimTime cur = unit_parse::read_date(s, unit_parse::STEPS, clock, command_line);
            const bool reporting = surv.reported;
            if (surv.repeat_step.has_value() != surv.repeat_end.has_value()) {
                throw util::XmlScenarioError("surveyTime: use of repeatStep or repeatEnd without other");
            }
            if (surv.repeat_step.has_value()) {
                const SimTime step =
                    unit_parse::read_duration(*surv.repeat_step, unit_parse::NONE, clock, command_line);
                if (step < clock.one_ts()) {
                    throw util::XmlScenarioError("surveyTime: repeatStep must be >= 1");
                }
                const SimTime end = unit_parse::read_date(*surv.repeat_end, unit_parse::NONE, clock, command_line);
                while (cur < end) {
                    add_survey(cur, reporting);
                    cur = cur + step;
                }
            } else {
                add_survey(cur, reporting);
            }
        } catch (const util::FormatError& e) {
            throw util::XmlScenarioError(std::string("surveyTime: ").append(e.message()));
        }
    }

    surveys.survey_dates.clear();
    surveys.survey_dates.reserve(reported_by_date.size());
    surveys.n_surveys = 0;
    for (const auto& [date, reporting] : reported_by_date) {
        const size_t num = reporting ? surveys.n_surveys++ : NotUsed;
        surveys.survey_dates.push_back({.date = date, .num = num});
    }
    if (surveys.survey_dates.empty()) {
        throw util::XmlScenarioError("Scenario defines no surveys; at least one is required.");
    }
    if (!surveys.survey_dates.back().is_reported()) {
        logging::warn("Warning: the last survey is unreported. Having surveys beyond the last reported survey is "
                      "pointless.");
    }

    if (command_line.option(util::CommandLine::PrintSurveyTimes)) {
        logging::info("Survey\tsteps\tdate");
        for (const SurveyDate& survey_date : surveys.survey_dates) {
            if (!survey_date.is_reported())
                continue;
            logging::info("{}\t{}\t{}", survey_date.num + 1, clock.in_steps(survey_date.date - clock.start_date()),
                          survey_date.date);
        }
    }

    surveys.n_cohorts = 1;
    if (monitoring.cohorts.has_value()) {
        surveys.n_cohorts = static_cast<uint32_t>(1) << monitoring.cohorts->size();
    }
    init_age_groups(surveys, monitoring.age_groups, clock);
    return surveys.survey_dates.back().date;
}

void init_cohorts(Surveys& surveys, const config::Monitoring& monitoring,
                  const std::function<size_t(const std::string&)>& component_index) {
    surveys.cohort_sub_pop_numbers.clear();
    surveys.cohort_sub_pop_ids.clear();
    if (!monitoring.cohorts.has_value())
        return;

    uint32_t next_id = 0;
    for (const config::CohortSubPop& sub_pop : *monitoring.cohorts) {
        const bool inserted =
            surveys.cohort_sub_pop_ids.insert(std::make_pair(component_index(sub_pop.id), next_id)).second;
        if (!inserted) {
            throw util::XmlScenarioError(std::string("cohort specification uses sub-population \"")
                                             .append(sub_pop.id)
                                             .append("\" more than once"));
        }
        const long long number = sub_pop.number;
        if (number < 1 || std::cmp_greater(number, MaxCohortNumber) ||
            !std::has_single_bit(static_cast<uint32_t>(number))) {
            throw util::XmlScenarioError(std::string("cohort specification assigns sub-population \"")
                                             .append(sub_pop.id)
                                             .append("\" a number which is not a power of 2 between 1 and ")
                                             .append(std::to_string(MaxCohortNumber)));
        }
        surveys.cohort_sub_pop_numbers.push_back(number);
        next_id += 1;
    }
}

} // namespace OM::mon
