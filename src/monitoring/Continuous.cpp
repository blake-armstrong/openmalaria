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

#include "monitoring/Continuous.h"
#include "core/util/errors.h"
#include "core/util/CommandLine.h"
#include "core/util/UnitParse.h"

#include <vector>
#include <map>
#include <fstream>

namespace OM::mon {
using util::XmlScenarioError;

/* Initialise: enable outputs registered and requested in XML.
         * Search for Continuous::registerCallback to see outputs available. */
void Continuous::init(const std::optional<config::Continuous>& options, bool is_checkpoint, const Clock& clock,
                      const util::CommandLineOptions& command_line) {
    sim_clock = &clock;
    if (!options.has_value()) {
        cts_period = Sim::zero();
        return;
    }
    try {
        //NOTE: if changing XSD, this should not have a default unit:
        cts_period = unit_parse::read_short_duration(options->period, unit_parse::STEPS, clock, command_line);
        if (cts_period < clock.one_ts())
            throw util::FormatError("must be >= 1 time step");
    } catch (const util::FormatError& e) {
        throw XmlScenarioError(std::string("monitoring/continuous/period: ").append(e.message()));
    }

    if (options->during_init.has_value())
        during_init = *options->during_init;

    for (const config::ContinuousOption& option : options->options) {
        auto registered_output = registered.find(option.name);
        if (registered_output == registered.end()) {
            throw XmlScenarioError("monitoring.continuous: no output " + option.name);
        }
        if (option.value)
            to_report.push_back(registered_output->second);
    }

    if (is_checkpoint) {
        // When loading a check-point, we resume reporting to this file.
        cts_stream.open(command_line.ctsout_name(), std::ios::binary | std::ios::ate | std::ios::in | std::ios::out);
        if (cts_stream.fail())
            throw util::CheckpointError("Continuous: resume error (no file)");
        return; // checkpoint() sets the saved output position later
    }

    cts_stream.open(command_line.ctsout_name(), std::ios::binary | std::ios::out);
    cts_stream << "##\t##\n"; // live-graph needs a delimiter specifier when it is not a comma
    if (during_init)
        cts_stream << "simulation time\t";
    cts_stream << "timestep"; // TODO: change to days or remove or leave?
    for (const auto& report : to_report)
        cts_stream << std::get<0>(report);
    cts_stream << '\n' << std::flush;
    stream_offset = cts_stream.tellp();
}

void Continuous::checkpoint(std::ostream& stream) {
    if (cts_period == Sim::zero())
        return; // output disabled

    stream_offset & stream;
}
void Continuous::checkpoint(std::istream& stream) {
    if (cts_period == Sim::zero())
        return; // output disabled

    /* We attempt to resume output correctly after a reload by recording
            * the last position, and relocating there.
            * 
            * (Keeping results in memory until end of sim would be another,
            * slightly safer, option, but loses real-time output.) */
    stream_offset & stream;
    // We skip back to the last write-point, so anything written after the
    // last checkpoint will be repeated:
    cts_stream.seekp(stream_offset, std::ios_base::beg);

    if (cts_stream.fail())
        throw util::CheckpointError("Continuous: resume error (bad pos/file)");
}

void Continuous::register_callback(const std::string& opt_name, const std::string& titles,
                                   const std::function<void(std::ostream&)>& f) {
    assert(registered.count(opt_name) == 0); // name clash/registered twice?
    const std::function<void(const Population&, std::ostream&)> wrapped = [f](const Population&,
                                                                              std::ostream& ostream) { f(ostream); };
    registered[opt_name] = {titles, wrapped};
}

void Continuous::register_callback(const std::string& opt_name, const std::string& titles,
                                   const std::function<void(const std::vector<Host::Human>&, std::ostream&)>& f) {
    assert(registered.count(opt_name) == 0); // name clash/registered twice?
    const std::function<void(const Population&, std::ostream&)> wrapped =
        [f](const Population& p, std::ostream& ostream) { f(p.humans, ostream); };
    registered[opt_name] = {titles, wrapped};
}

void Continuous::register_callback(const std::string& opt_name, const std::string& titles,
                                   const std::function<void(Population&, std::ostream&)>& f) {
    assert(registered.count(opt_name) == 0); // name clash/registered twice?
    registered[opt_name] = {titles, f};
}

void Continuous::update(Population& population) {
    if (cts_period == Sim::zero())
        return; // output disabled
    if (!during_init) {
        if (clock().interv_time() < Sim::zero() || mod_nn(clock().interv_time(), cts_period) != Sim::zero())
            return;
    } else {
        if (mod_nn(clock().now(), cts_period) != Sim::zero())
            return;
        cts_stream << clock().in_steps(clock().now()) << '\t';
    }

    if (during_init && clock().interv_time() < Sim::zero()) {
        cts_stream << "nan";
    } else {
        // NOTE: we could switch this to output dates, but (1) it would be
        // breaking change and (2) it may be harder to use.
        cts_stream << clock().in_steps(clock().interv_time());
    }
    for (const auto& report : to_report)
        std::get<1>(report)(population, cts_stream);

    // We must flush often to avoid temporarily outputting partial lines
    // (resulting in incorrect real-time graphs).
    cts_stream << '\n' << std::flush;

    stream_offset = cts_stream.tellp();
}
} // namespace OM::mon
