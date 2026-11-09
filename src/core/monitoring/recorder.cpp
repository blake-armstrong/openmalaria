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

#include "core/monitoring/recorder.h"
#include "core/util/errors.h"

#include <cmath>
#include <iostream>
#include <numeric>
#include <string>
#include <type_traits>

namespace OM::mon {

namespace internal {

size_t MeasureStore::index(size_t a, size_t c, size_t sp, size_t g, size_t d) const {
    assert(n_ages == 1 || a < n_ages);
    assert(n_cohorts == 1 || c < n_cohorts);
    assert(n_species == 1 || sp < n_species);
    assert(n_genotypes == 1 || g < n_genotypes);
    assert(n_drugs == 1 || d < n_drugs);
    return (d % n_drugs) +
           n_drugs * ((g % n_genotypes) +
                      n_genotypes * ((sp % n_species) + n_species * ((c % n_cohorts) + n_cohorts * (a % n_ages))));
}

} // namespace internal

namespace {

void add_store(Recorder& recorder, const OutMeasure& om, const StoreDims& dims, bool force_no_categories) {
    assert(om.measure < MeasureCount);
    internal::MeasureStore store;
    store.output = om;
    if (force_no_categories)
        store.output.out_id = -1;
    if (!force_no_categories && (om.dims & Dim::Age)) {
        assert(dims.n_ages > 0);
    }
    store.n_ages = force_no_categories ? 1 : (om.dims & Dim::Age ? dims.n_ages : 1);
    store.n_cohorts = force_no_categories ? 1 : (om.dims & Dim::Cohort ? dims.n_cohorts : 1);
    store.n_species = force_no_categories ? 1 : (om.dims & Dim::Species ? dims.n_species : 1);
    store.n_genotypes = force_no_categories ? 1 : (om.dims & Dim::Genotype ? dims.n_genotypes : 1);
    store.n_drugs = force_no_categories ? 1 : (om.dims & Dim::Drug ? dims.n_drugs : 1);
    const size_t report_count = store.size() * recorder.n_surveys;
    if (om.is_double)
        store.reports.emplace<std::vector<double>>(report_count, 0.0);
    else
        store.reports.emplace<std::vector<int>>(report_count, 0);
    recorder.stores_by_measure[om.measure].push_back(recorder.stores.size());
    recorder.stores.push_back(std::move(store));
}

void record_value(Recorder& recorder, Measure measure, size_t survey, HostKey host, size_t species, size_t genotype,
                  size_t drug, double val, std::optional<int> output_number = {}) {
    if (survey == NotUsed)
        return;
    assert(measure < recorder.stores_by_measure.size());
    for (const size_t idx : recorder.stores_by_measure[measure]) {
        internal::MeasureStore& store = recorder.stores[idx];
        if (output_number.has_value() && store.output.out_id != *output_number)
            continue;
        const size_t index =
            survey * store.size() + store.index(host.age_group, host.cohort_set, species, genotype, drug);
        std::visit(
            [index, val](auto& reports) {
                using Value = typename std::decay_t<decltype(reports)>::value_type;
                assert(index < reports.size());
                if constexpr (std::is_integral_v<Value>)
                    assert(std::trunc(val) == val);
                reports[index] += static_cast<Value>(val);
            },
            store.reports);
    }
}

} // namespace

void init_stores(Recorder& recorder, const std::vector<OutMeasure>& enabled_measures, const StoreDims& dims) {
    recorder.n_surveys = dims.n_surveys;
    recorder.stores.clear();
    recorder.stores_by_measure.assign(MeasureCount, {});
    for (const OutMeasure& om : enabled_measures)
        add_store(recorder, om, dims, false);
}

void ensure_condition_store(Recorder& recorder, const OutMeasure& om) {
    assert(om.measure < MeasureCount);
    if (recorder.stores_by_measure[om.measure].empty())
        add_store(recorder, om, StoreDims{.n_surveys = recorder.n_surveys}, true);
}

double survey_sum(const Recorder& recorder, Measure measure, size_t survey) {
    assert(measure < recorder.stores_by_measure.size());
    if (recorder.stores_by_measure[measure].empty())
        throw SWITCH_DEFAULT_EXCEPTION;
    const internal::MeasureStore& store = recorder.stores[recorder.stores_by_measure[measure].front()];
    const size_t begin = survey * store.size();
    return std::visit(
        [&](const auto& reports) {
            return std::accumulate(reports.begin() + begin, reports.begin() + begin + store.size(), 0.0);
        },
        store.reports);
}

void record_stat(Recorder& recorder, Measure measure, double val, size_t species, size_t genotype) {
    record_value(recorder, measure, recorder.stat_survey, HostKey{}, species, genotype, 0, val);
}

void record_stat(Recorder& recorder, Measure measure, HostKey host, double val, size_t species, size_t genotype,
                 size_t drug) {
    record_value(recorder, measure, recorder.stat_survey, host, species, genotype, drug, val);
}

void record_event(Recorder& recorder, Measure measure, size_t survey, HostKey host) {
    record_value(recorder, measure, survey, host, 0, 0, 0, 1.0);
}

void record_event(Recorder& recorder, Measure measure, HostKey host, double val, std::optional<int> output_number) {
    record_value(recorder, measure, recorder.event_survey, host, 0, 0, 0, val, output_number);
}

template <typename Stream> void checkpoint(Recorder& recorder, Stream& stream) {
    recorder.is_init & stream;
    recorder.survey_index & stream;
    recorder.event_survey & stream;
    for (internal::MeasureStore& store : recorder.stores) {
        std::visit(
            [&stream](auto& reports) {
                const size_t expected_size = reports.size();
                size_t stored_size = expected_size;
                stored_size & stream;
                if (stored_size != expected_size) {
                    throw util::CheckpointError("Monitoring report size mismatch: checkpoint has " +
                                                std::to_string(stored_size) + ", expected " +
                                                std::to_string(expected_size));
                }
                for (auto& report : reports)
                    report & stream;
            },
            store.reports);
    }
    for (size_t i = 0; i < recorder.condition_values.size(); ++i) {
        bool value = recorder.condition_values[i];
        value & stream;
        recorder.condition_values[i] = value;
    }
}
template void checkpoint<std::ostream>(Recorder& recorder, std::ostream& stream);
template void checkpoint<std::istream>(Recorder& recorder, std::istream& stream);

} // namespace OM::mon
