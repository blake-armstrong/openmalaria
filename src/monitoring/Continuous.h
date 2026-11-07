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
#include <string>
#include "components/host/Population.h"
#include "components/host/Human.h"
#include "core/config/monitoring.h"

#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <tuple>
#include <vector>

namespace OM {
class Population;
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
    void init(const std::optional<config::Continuous>& options, bool is_checkpoint, const Clock& clock,
              const util::CommandLineOptions& command_line);

    void checkpoint(std::ostream& stream);
    void checkpoint(std::istream& stream);

    /** Register a callback function which produces output.
	 *
	 * This function will be called to generate output, if enabled in XML.
	 * It may output more than one statistic, if for example vector output
	 * is wanted instead of a single value. It should then title these in
	 * the form "name(index)".
	 *
	 * @param optName	Name of this output, (used for XML on/off options)
	 * @param titles	Titles for the output table; each should be preceeded by a \t
	 * @param outputCb A callback function, which when called, outputs its
	 * data to the passed stream, with each entry preceeded by '\t'.
	 */
    void register_callback(const std::string& opt_name, const std::string& titles,
                           const std::function<void(std::ostream&)>& f);

    void register_callback(const std::string& opt_name, const std::string& titles,
                           const std::function<void(const std::vector<Host::Human>&, std::ostream&)>& f);

    void register_callback(const std::string& opt_name, const std::string& titles,
                           const std::function<void(Population&, std::ostream&)>& f);

    /// Generate time-step's output. Called at beginning of time step.
    /// Passed population since some callbacks use this to generate output.
    void update(Population& population);

private:
    /// This is used to output some statistics in a tab-deliminated-value file.
    /// (It used to be csv, but German Excel can't open csv directly.)
    std::fstream cts_stream;

    // Serializable output position used when resuming from a checkpoint.
    std::streamoff stream_offset = 0;

    std::map<std::string, std::tuple<std::string, std::function<void(Population&, std::ostream&)>>> registered;

    // List that we report.
    std::vector<std::tuple<std::string, std::function<void(Population&, std::ostream&)>>> to_report;

    SimTime cts_period = Sim::zero();

    bool during_init = false;

    const Clock* sim_clock = nullptr;

    const Clock& clock() const { return *sim_clock; }
};

} // namespace mon
} // namespace OM
#endif
