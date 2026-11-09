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

#ifndef HMOD_OUTPUT_CONTINUOUS
#define HMOD_OUTPUT_CONTINUOUS

#include "core/Global.h"
#include "core/config/monitoring.h"
#include "core/monitoring/cts_columns.h"

#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace OM {
class Clock;
namespace util {
class CommandLineOptions;
}
namespace mon {

/** Functions dealing with continuous output data.
     *
     * Requirements:
     *  (1) frequency of and which data is output should be controllable
     *  (2) format should be compatible with LiveGraph and (German) Excel.
     */
class Continuous {
public:
    Continuous() = default;
    Continuous(const Continuous&) = delete;
    Continuous& operator=(const Continuous&) = delete;
    Continuous(Continuous&&) = delete;
    Continuous& operator=(Continuous&&) = delete;
    ~Continuous() = default;

    /** Load XML description of options. If resuming from a checkpoint,
	 * append to output; if not, make sure it's not there (on boinc we
	 * assume we shouldn't overwrite existing files for security reasons).
	 * 
	 * Callbacks should be registered before init() is called. */
    void init(const std::optional<config::Continuous>& options, const CtsColumns& columns, bool is_checkpoint,
              const Clock& clock, const util::CommandLineOptions& command_line);

    void checkpoint(std::ostream& stream);
    void checkpoint(std::istream& stream);

    /// Generate time-step's output. Called at beginning of time step.
    void update();

private:
    /// This is used to output some statistics in a tab-deliminated-value file.
    /// (It used to be csv, but German Excel can't open csv directly.)
    std::fstream cts_stream;

    // Serializable output position used when resuming from a checkpoint.
    std::streamoff stream_offset = 0;

    // List that we report.
    std::vector<CtsColumn> to_report;

    SimTime cts_period = Sim::zero();

    bool during_init = false;

    const Clock* sim_clock = nullptr;

    const Clock& clock() const { return *sim_clock; }
};

} // namespace mon
} // namespace OM
#endif
