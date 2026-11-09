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

#ifndef H_OM_CORE_MONITORING_REPORTER
#define H_OM_CORE_MONITORING_REPORTER

#include "core/monitoring/cts_columns.h"
#include "core/monitoring/recorder.h"
#include "core/monitoring/surveys.h"

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace OM::mon { // NOLINT(readability-identifier-naming)

struct CtsLayout {
    bool enabled = false;
    bool during_init = false;
    std::vector<std::string> titles;
};

struct ReportLayout {
    const Surveys* surveys = nullptr;
    CtsLayout ctsout;
};

struct CtsRow {
    std::optional<int> simulation_step;
    std::optional<int> intervention_step;
    CtsValues values;
};

struct SurveyResults {
    const Surveys* surveys = nullptr;
    const Recorder* recorder = nullptr;
    double all_cause_imr = 0.0;
};

class Reporter {
public:
    Reporter() = default;
    Reporter(const Reporter&) = delete;
    Reporter& operator=(const Reporter&) = delete;
    Reporter(Reporter&&) = delete;
    Reporter& operator=(Reporter&&) = delete;
    virtual ~Reporter() = default;

    virtual void begin(const ReportLayout&, bool) {}
    virtual void ctsout_row(const CtsRow&) {}
    virtual void end(const SurveyResults&) {}
    virtual void checkpoint(std::ostream&) {}
    virtual void checkpoint(std::istream&) {}
};

} // namespace OM::mon

#endif
