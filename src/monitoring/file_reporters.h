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

#ifndef H_OM_MONITORING_FILE_REPORTERS
#define H_OM_MONITORING_FILE_REPORTERS

#include "core/monitoring/reporter.h"

#include <cstdint>
#include <fstream>
#include <string>
#include <utility>

namespace OM::mon { // NOLINT(readability-identifier-naming)

enum class SurveyFormat : std::uint8_t { Text, Binary };

class SurveyFileReporter : public Reporter {
public:
    SurveyFileReporter(std::string path, SurveyFormat format, bool compressed)
        : path(std::move(path)), format(format), compressed(compressed) {}

    void end(const SurveyResults& results) override;

private:
    std::string path;
    SurveyFormat format;
    bool compressed;
};

class CtsoutFileReporter : public Reporter {
public:
    explicit CtsoutFileReporter(std::string path) : path(std::move(path)) {}

    void begin(const ReportLayout& layout, bool resumed) override;
    void ctsout_row(const CtsRow& row) override;
    void checkpoint(std::ostream& stream) override;
    void checkpoint(std::istream& stream) override;

private:
    std::string path;
    std::fstream file;
    std::streamoff offset = 0;
    bool enabled = false;
};

} // namespace OM::mon

#endif
