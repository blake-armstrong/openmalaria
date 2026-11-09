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

#ifndef H_OM_MONITORING_MEMORY_REPORTER
#define H_OM_MONITORING_MEMORY_REPORTER

#include "core/monitoring/reporter.h"
#include "core/sim.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::mon { // NOLINT(readability-identifier-naming)

struct SurveyMeasure {
    std::string name;
    int out_id = -1;
    bool is_double = false;
    uint8_t dims = 0;

    bool operator==(const SurveyMeasure&) const = default;
};

struct SurveyTable {
    std::vector<SurveyMeasure> measures;
    std::vector<uint32_t> measure;
    std::vector<uint32_t> survey;
    std::vector<SimTime> survey_date;
    std::vector<uint32_t> age_group;
    std::vector<uint32_t> cohort;
    std::vector<uint32_t> species;
    std::vector<uint32_t> genotype;
    std::vector<uint32_t> drug;
    std::vector<double> value;
    std::optional<double> all_cause_imr;

    size_t size() const { return value.size(); }
};

using CtsoutValues = std::variant<std::vector<std::int64_t>, std::vector<double>>;

struct CtsoutSeries {
    std::string title;
    CtsoutValues values;
};

struct CtsoutTable {
    std::vector<int> simulation_step;
    std::vector<std::optional<int>> intervention_step;
    std::vector<CtsoutSeries> columns;

    size_t size() const { return intervention_step.size(); }
};

class MemoryReporter : public Reporter {
public:
    void begin(const ReportLayout& layout, bool resumed) override;
    void ctsout_row(const CtsRow& row) override;
    void end(const SurveyResults& results) override;
    void checkpoint(std::ostream& stream) override;
    void checkpoint(std::istream& stream) override;

    const SurveyTable& surveys() const { return survey_table; }
    const CtsoutTable& ctsout() const { return ctsout_table; }

private:
    SurveyTable survey_table;
    CtsoutTable ctsout_table;
};

} // namespace OM::mon

#endif
