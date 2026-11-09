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

#include "monitoring/file_reporters.h"
#include "core/util/checkpoint.h"
#include "core/util/errors.h"

#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <gzstream/gzstream.h>
#include <limits>
#include <variant>

namespace OM::mon {

namespace {

uint32_t cohort_set_output_id(const Surveys& surveys, uint32_t cohort_set) {
    uint32_t out_num = 0;
    assert((cohort_set >> surveys.cohort_sub_pop_numbers.size()) == 0);
    for (uint32_t i = 0; i < surveys.cohort_sub_pop_numbers.size(); ++i) {
        if (cohort_set & (static_cast<uint32_t>(1) << i)) {
            out_num += surveys.cohort_sub_pop_numbers[i];
        }
    }
    return out_num;
}

template <typename T> void write_binary_value(std::ostream& stream, const T& value) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    stream.write(reinterpret_cast<const char*>(&value), sizeof(value));
}

void write_text_row(std::ostream& stream, int survey, int column, int measure, double value, bool is_double) {
    stream << survey << '\t' << column << '\t' << measure << '\t';
    if (is_double) {
        stream << value;
    } else {
        assert(std::trunc(value) == value);
        stream << static_cast<long long>(value);
    }
    stream << '\n';
}

size_t output_age_groups(const internal::MeasureStore& store) { return store.n_ages == 1 ? 1 : store.n_ages - 1; }

template <class Writer>
void write_measure(const Surveys& surveys, std::ostream& stream, Writer write_row, size_t survey,
                   const internal::MeasureStore& store) {
    const OutMeasure& om = store.output;
    const size_t survey_start = survey * store.size();
    const size_t report_count = std::visit([](const auto& reports) { return reports.size(); }, store.reports);
    assert(report_count >= survey_start + store.size());
    const bool by_species = om.dims & Dim::Species;
    const bool by_drug = om.dims & Dim::Drug;
    const int age_group_add = om.dims & Dim::Age ? 1 : 0;

    if (by_species)
        assert(store.n_ages == 1 && store.n_cohorts == 1 && store.n_drugs == 1);
    if (by_drug)
        assert(store.n_species == 1 && store.n_genotypes == 1);
    for (size_t cohort_set = 0; cohort_set < store.n_cohorts; ++cohort_set) {
        for (size_t age_group = 0; age_group < output_age_groups(store); ++age_group) {
            for (size_t species = 0; species < store.n_species; ++species) {
                for (size_t genotype = 0; genotype < store.n_genotypes; ++genotype) {
                    for (size_t drug = 0; drug < store.n_drugs; ++drug) {
                        const int col2 = static_cast<int>(
                            by_species ? species + 1 + 1000000 * genotype
                                       : age_group + age_group_add +
                                             static_cast<size_t>(1000 * cohort_set_output_id(surveys, cohort_set)) +
                                             1000000 * (by_drug ? drug + 1 : genotype));
                        const size_t index = survey_start + store.index(age_group, cohort_set, species, genotype, drug);
                        const double value =
                            std::visit([index](const auto& reports) { return static_cast<double>(reports[index]); },
                                       store.reports);
                        write_row(stream, static_cast<int>(survey + 1), col2, om.out_id, value, om.is_double);
                    }
                }
            }
        }
    }
}

enum class ValueType : std::uint8_t { All, Integer, Double };

template <class Writer>
void write_rows(const Surveys& surveys, const Recorder& recorder, std::ostream& stream, double all_cause_imr,
                Writer write_row, ValueType type = ValueType::All) {
    for (size_t survey = 0; survey < surveys.n_surveys; ++survey) {
        for (const internal::MeasureStore& store : recorder.stores) {
            if (store.output.out_id < 0 || (type == ValueType::Integer && store.output.is_double) ||
                (type == ValueType::Double && !store.output.is_double))
                continue;
            write_measure(surveys, stream, write_row, survey, store);
        }
    }
    if (surveys.report_imr >= 0 && type != ValueType::Integer) {
        write_row(stream, 1, 1, surveys.report_imr, all_cause_imr, true);
    }
}

uint64_t count_rows(const Surveys& surveys, const Recorder& recorder, bool is_double) {
    uint64_t count = is_double && surveys.report_imr >= 0 ? 1 : 0;
    for (const internal::MeasureStore& store : recorder.stores) {
        if (store.output.out_id < 0 || store.output.is_double != is_double)
            continue;
        count += static_cast<uint64_t>(surveys.n_surveys) * output_age_groups(store) * store.n_cohorts *
                 store.n_species * store.n_genotypes * store.n_drugs;
    }
    return count;
}

void write_binary(const Surveys& surveys, const Recorder& recorder, std::ostream& stream, double all_cause_imr) {
    static_assert(std::endian::native == std::endian::little, "output.bin uses little-endian values");
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559, "output.bin needs IEEE-754 doubles");
    static_assert(std::numeric_limits<int>::digits <= std::numeric_limits<int32_t>::digits,
                  "integer monitoring values must fit in int32_t");
    constexpr std::array<char, 8> Magic = {'O', 'M', 'O', 'U', 'T', 'B', 'I', 'N'};
    const uint32_t version = 2;
    const uint64_t integer_rows = count_rows(surveys, recorder, false);
    const uint64_t double_rows = count_rows(surveys, recorder, true);
    stream.write(Magic.data(), Magic.size());
    write_binary_value(stream, version);
    write_binary_value(stream, integer_rows);
    write_binary_value(stream, double_rows);

    auto write_id_column = [&](auto select) {
        for (const ValueType type : {ValueType::Integer, ValueType::Double}) {
            write_rows(
                surveys, recorder, stream, all_cause_imr,
                [&](std::ostream& output, int survey, int column, int measure, double, bool) {
                    write_binary_value<int32_t>(output, select(survey, column, measure));
                },
                type);
        }
    };
    write_id_column([](int survey, int, int) { return survey; });
    write_id_column([](int, int column, int) { return column; });
    write_id_column([](int, int, int measure) { return measure; });
    write_rows(
        surveys, recorder, stream, all_cause_imr,
        [](std::ostream& output, int, int, int, double value, bool) {
            assert(std::trunc(value) == value);
            write_binary_value<int32_t>(output, static_cast<int32_t>(value));
        },
        ValueType::Integer);
    write_rows(
        surveys, recorder, stream, all_cause_imr,
        [](std::ostream& output, int, int, int, double value, bool) { write_binary_value<double>(output, value); },
        ValueType::Double);
}

void write_text(const Surveys& surveys, const Recorder& recorder, std::ostream& stream, double all_cause_imr) {
    write_rows(surveys, recorder, stream, all_cause_imr, write_text_row);
}

template <class Stream, class Writer>
void write_output(const std::string& filename, std::ios::openmode mode, Writer writer) {
    Stream stream(filename.c_str(), mode);
    if (!stream.rdbuf()->is_open()) {
        throw util::BaseException("Unable to open monitoring output file \"" + filename + "\"", util::error::FileIO);
    }
    writer(stream);
    stream.close();
    if (!stream) {
        throw util::BaseException("Unable to write monitoring output file \"" + filename + "\"", util::error::FileIO);
    }
}

} // namespace

void CtsoutFileReporter::begin(const ReportLayout& layout, bool resumed) {
    enabled = layout.ctsout.enabled;
    if (!enabled)
        return;
    if (resumed) {
        file.open(path, std::ios::binary | std::ios::ate | std::ios::in | std::ios::out);
        if (file.fail())
            throw util::CheckpointError("Continuous: resume error (no file)");
        return;
    }
    file.open(path, std::ios::binary | std::ios::out);
    file << "##\t##\n";
    if (layout.ctsout.during_init)
        file << "simulation time\t";
    file << "timestep";
    for (const std::string& title : layout.ctsout.titles)
        file << '\t' << title;
    file << '\n' << std::flush;
    offset = file.tellp();
}

void CtsoutFileReporter::ctsout_row(const CtsRow& row) {
    if (row.simulation_step.has_value())
        file << *row.simulation_step << '\t';
    if (row.intervention_step.has_value())
        file << *row.intervention_step;
    else
        file << "nan";
    for (const CtsValue& value : row.values)
        std::visit([this](auto v) { file << '\t' << v; }, value);
    file << '\n' << std::flush;
    offset = file.tellp();
}

void CtsoutFileReporter::checkpoint(std::ostream& stream) {
    if (enabled)
        offset & stream;
}

void CtsoutFileReporter::checkpoint(std::istream& stream) {
    if (!enabled)
        return;
    offset & stream;
    file.seekp(offset, std::ios_base::beg);
    if (file.fail())
        throw util::CheckpointError("Continuous: resume error (bad pos/file)");
}

void SurveyFileReporter::end(const SurveyResults& results) {
    const auto write = format == SurveyFormat::Binary ? write_binary : write_text;
    const auto writer = [&](std::ostream& stream) {
        write(*results.surveys, *results.recorder, stream, results.all_cause_imr);
    };
    const std::ios::openmode mode = std::ios::out | std::ios::binary;
    if (compressed)
        write_output<ogzstream>(path, mode, writer);
    else
        write_output<std::ofstream>(path, mode, writer);
}

} // namespace OM::mon
