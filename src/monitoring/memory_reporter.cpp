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

#include "monitoring/memory_reporter.h"
#include "core/util/checkpoint.h"
#include "core/util/errors.h"
#include "monitoring/survey_values.h"

#include <cassert>
#include <cstddef>
#include <map>
#include <utility>

namespace OM::mon {

namespace {

constexpr long MaxCheckpointRows = 100'000'000;

template <class T> void checkpoint_rows(std::vector<T>& rows, std::ostream& stream) {
    rows.size() & stream;
    for (T& row : rows)
        row & stream;
}

template <class T> void checkpoint_rows(std::vector<T>& rows, std::istream& stream) {
    size_t count = 0;
    count & stream;
    util::checkpoint::validate_list_size(static_cast<long>(count), MaxCheckpointRows);
    rows.resize(count);
    for (T& row : rows)
        row & stream;
}

void append(CtsoutValues& column, const CtsValue& value) {
    std::visit(
        [&column](auto v) {
            using Value = decltype(v);
            if (std::visit([](const auto& values) { return values.empty(); }, column))
                column.emplace<std::vector<Value>>();
            auto* values = std::get_if<std::vector<Value>>(&column);
            if (values == nullptr)
                throw TRACED_EXCEPTION_DEFAULT("a ctsout column changed between integer and double values");
            values->push_back(v);
        },
        value);
}

} // namespace

void MemoryReporter::begin(const ReportLayout& layout, bool) {
    survey_table = {};
    ctsout_table = {};
    if (!layout.ctsout.enabled)
        return;
    ctsout_table.columns.reserve(layout.ctsout.titles.size());
    for (const std::string& title : layout.ctsout.titles)
        ctsout_table.columns.push_back({.title = title, .values = {}});
}

void MemoryReporter::ctsout_row(const CtsRow& row) {
    assert(row.values.size() == ctsout_table.columns.size());
    if (row.simulation_step.has_value())
        ctsout_table.simulation_step.push_back(*row.simulation_step);
    ctsout_table.intervention_step.push_back(row.intervention_step);
    for (size_t i = 0; i < row.values.size(); ++i)
        append(ctsout_table.columns[i].values, row.values[i]);
}

void MemoryReporter::end(const SurveyResults& results) {
    const Surveys& surveys = *results.surveys;
    std::vector<SimTime> dates(surveys.n_surveys, Sim::never());
    for (const SurveyDate& date : surveys.survey_dates) {
        if (date.is_reported())
            dates[date.num] = date.date;
    }

    SurveyTable table;
    std::map<const internal::MeasureStore*, uint32_t> measure_index;
    for (const internal::MeasureStore& store : results.recorder->stores) {
        if (store.output.out_id < 0)
            continue;
        measure_index[&store] = static_cast<uint32_t>(table.measures.size());
        table.measures.push_back({.name = store.output.name,
                                  .out_id = store.output.out_id,
                                  .is_double = store.output.is_double,
                                  .dims = store.output.dims});
    }
    for_each_survey_value(surveys, *results.recorder, [&](const SurveyValue& value) {
        table.measure.push_back(measure_index.at(value.store));
        table.survey.push_back(static_cast<uint32_t>(value.survey));
        table.survey_date.push_back(dates[value.survey]);
        table.age_group.push_back(static_cast<uint32_t>(value.age_group));
        table.cohort.push_back(value.cohort);
        table.species.push_back(static_cast<uint32_t>(value.species));
        table.genotype.push_back(static_cast<uint32_t>(value.genotype));
        table.drug.push_back(static_cast<uint32_t>(value.drug));
        table.value.push_back(value.value);
    });
    if (surveys.report_imr >= 0)
        table.all_cause_imr = results.all_cause_imr;
    survey_table = std::move(table);
}

void MemoryReporter::checkpoint(std::ostream& stream) {
    checkpoint_rows(ctsout_table.simulation_step, stream);
    ctsout_table.intervention_step.size() & stream;
    for (const std::optional<int>& step : ctsout_table.intervention_step) {
        step.has_value() & stream;
        step.value_or(0) & stream;
    }
    for (CtsoutSeries& column : ctsout_table.columns) {
        column.values.index() & stream;
        std::visit([&stream](auto& values) { checkpoint_rows(values, stream); }, column.values);
    }
}

void MemoryReporter::checkpoint(std::istream& stream) {
    checkpoint_rows(ctsout_table.simulation_step, stream);
    size_t count = 0;
    count & stream;
    util::checkpoint::validate_list_size(static_cast<long>(count), MaxCheckpointRows);
    ctsout_table.intervention_step.assign(count, std::nullopt);
    for (std::optional<int>& step : ctsout_table.intervention_step) {
        bool known = false;
        int value = 0;
        known & stream;
        value & stream;
        if (known)
            step = value;
    }
    for (CtsoutSeries& column : ctsout_table.columns) {
        size_t type = 0;
        type & stream;
        if (type == 0)
            column.values.emplace<std::vector<std::int64_t>>();
        else if (type == 1)
            column.values.emplace<std::vector<double>>();
        else
            throw util::CheckpointError("MemoryReporter: bad ctsout column type");
        std::visit([&stream](auto& values) { checkpoint_rows(values, stream); }, column.values);
    }
}

} // namespace OM::mon
