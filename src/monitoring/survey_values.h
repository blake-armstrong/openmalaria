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

#ifndef H_OM_MONITORING_SURVEY_VALUES
#define H_OM_MONITORING_SURVEY_VALUES

#include "core/monitoring/OutMeasures.h"
#include "core/monitoring/recorder.h"
#include "core/monitoring/surveys.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace OM::mon { // NOLINT(readability-identifier-naming)

struct SurveyValue {
    const internal::MeasureStore* store = nullptr;
    size_t survey = 0;
    size_t age_group = 0;
    uint32_t cohort = 0;
    size_t species = 0;
    size_t genotype = 0;
    size_t drug = 0;
    double value = 0.0;
};

inline uint32_t cohort_set_output_id(const Surveys& surveys, uint32_t cohort_set) {
    uint32_t out_num = 0;
    assert((cohort_set >> surveys.cohort_sub_pop_numbers.size()) == 0);
    for (uint32_t i = 0; i < surveys.cohort_sub_pop_numbers.size(); ++i) {
        if (cohort_set & (static_cast<uint32_t>(1) << i)) {
            out_num += surveys.cohort_sub_pop_numbers[i];
        }
    }
    return out_num;
}

inline size_t output_age_groups(const internal::MeasureStore& store) {
    return store.n_ages == 1 ? 1 : store.n_ages - 1;
}

template <class Visit>
void for_each_store_value(const Surveys& surveys, size_t survey, const internal::MeasureStore& store, Visit visit) {
    const size_t survey_start = survey * store.size();
    assert(std::visit([](const auto& reports) { return reports.size(); }, store.reports) >=
           survey_start + store.size());
    if (store.output.dims & Dim::Species)
        assert(store.n_ages == 1 && store.n_cohorts == 1 && store.n_drugs == 1);
    if (store.output.dims & Dim::Drug)
        assert(store.n_species == 1 && store.n_genotypes == 1);
    for (size_t cohort_set = 0; cohort_set < store.n_cohorts; ++cohort_set) {
        const uint32_t cohort = cohort_set_output_id(surveys, static_cast<uint32_t>(cohort_set));
        for (size_t age_group = 0; age_group < output_age_groups(store); ++age_group) {
            for (size_t species = 0; species < store.n_species; ++species) {
                for (size_t genotype = 0; genotype < store.n_genotypes; ++genotype) {
                    for (size_t drug = 0; drug < store.n_drugs; ++drug) {
                        const size_t index = survey_start + store.index(age_group, cohort_set, species, genotype, drug);
                        const double value =
                            std::visit([index](const auto& reports) { return static_cast<double>(reports[index]); },
                                       store.reports);
                        visit(SurveyValue{.store = &store,
                                          .survey = survey,
                                          .age_group = age_group,
                                          .cohort = cohort,
                                          .species = species,
                                          .genotype = genotype,
                                          .drug = drug,
                                          .value = value});
                    }
                }
            }
        }
    }
}

template <class Visit> void for_each_survey_value(const Surveys& surveys, const Recorder& recorder, Visit visit) {
    for (size_t survey = 0; survey < surveys.n_surveys; ++survey) {
        for (const internal::MeasureStore& store : recorder.stores) {
            if (store.output.out_id >= 0)
                for_each_store_value(surveys, survey, store, visit);
        }
    }
}

} // namespace OM::mon

#endif
