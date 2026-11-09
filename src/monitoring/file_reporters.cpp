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

#include <variant>

namespace OM::mon {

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

} // namespace OM::mon
