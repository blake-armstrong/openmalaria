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

#ifndef H_OM_CORE_MONITORING_RECORDER
#define H_OM_CORE_MONITORING_RECORDER

#include "core/Global.h"
#include "core/monitoring/OutMeasures.h"

#include <cassert>
#include <cstdint>
#include <iosfwd>
#include <limits>
#include <optional>
#include <variant>
#include <vector>

namespace OM::mon { // NOLINT(readability-identifier-naming)

inline constexpr size_t NotUsed = std::numeric_limits<size_t>::max();

enum class DeployMethod : std::uint8_t { Timed, Cts, Treat };

struct HostKey {
    size_t age_group = 0;
    uint32_t cohort_set = 0;
};

struct StoreDims {
    size_t n_surveys = 0, n_ages = 1, n_cohorts = 1, n_species = 1, n_genotypes = 1, n_drugs = 1;
};

namespace internal {

struct MeasureStore {
    OutMeasure output;
    size_t n_ages = 1, n_cohorts = 1, n_species = 1, n_genotypes = 1, n_drugs = 1;
    std::variant<std::vector<int>, std::vector<double>> reports;

    size_t size() const { return n_ages * n_cohorts * n_species * n_genotypes * n_drugs; }
    size_t index(size_t a, size_t c, size_t sp, size_t g, size_t d) const;
};

} // namespace internal

struct Recorder {
    bool is_init = false;
    size_t survey_index = 0;
    size_t stat_survey = NotUsed;
    size_t event_survey = NotUsed;
    size_t n_surveys = 0;
    std::vector<internal::MeasureStore> stores;
    std::vector<std::vector<size_t>> stores_by_measure;
    std::vector<bool> condition_values;
};

void init_stores(Recorder& recorder, const std::vector<OutMeasure>& enabled_measures, const StoreDims& dims);
void ensure_condition_store(Recorder& recorder, const OutMeasure& om);
double survey_sum(const Recorder& recorder, Measure measure, size_t survey);

inline bool is_reported(const Recorder& recorder) { return !recorder.is_init || recorder.stat_survey != NotUsed; }
inline bool is_used(const Recorder& recorder, Measure measure) {
    assert(measure < MeasureCount);
    return !recorder.stores_by_measure[measure].empty();
}
inline bool check_condition(const Recorder& recorder, size_t condition_key) {
    assert(condition_key < recorder.condition_values.size());
    return recorder.condition_values[condition_key];
}

void record_stat(Recorder& recorder, Measure measure, double val, size_t species = 0, size_t genotype = 0);
void record_stat(Recorder& recorder, Measure measure, HostKey host, double val = 1.0, size_t species = 0,
                 size_t genotype = 0, size_t drug = 0);
void record_event(Recorder& recorder, Measure measure, size_t survey, HostKey host);
void record_event(Recorder& recorder, Measure measure, HostKey host, double val = 1.0,
                  std::optional<int> output_number = {});

template <typename Stream> void checkpoint(Recorder& recorder, Stream& stream);
extern template void checkpoint<std::ostream>(Recorder& recorder, std::ostream& stream);
extern template void checkpoint<std::istream>(Recorder& recorder, std::istream& stream);

} // namespace OM::mon

#endif
