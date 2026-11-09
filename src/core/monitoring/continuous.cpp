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

#include "core/monitoring/continuous.h"
#include "core/util/errors.h"
#include "core/util/CommandLine.h"
#include "core/util/UnitParse.h"

namespace OM::mon {
using util::XmlScenarioError;

void Continuous::init(const std::optional<config::Continuous>& options, const CtsColumns& columns, const Clock& clock,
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
        auto registered_output = columns.by_name.find(option.name);
        if (registered_output == columns.by_name.end()) {
            throw XmlScenarioError("monitoring.continuous: no output " + option.name);
        }
        if (option.value)
            to_report.push_back(registered_output->second);
    }
}

CtsLayout Continuous::layout() const {
    CtsLayout layout{.enabled = cts_period != Sim::zero(), .during_init = during_init, .titles = {}};
    for (const CtsColumn& column : to_report)
        layout.titles.insert(layout.titles.end(), column.titles.begin(), column.titles.end());
    return layout;
}

void Continuous::update(std::span<Reporter* const> reporters) const {
    if (cts_period == Sim::zero())
        return;
    CtsRow row;
    if (during_init) {
        if (mod_nn(clock().now(), cts_period) != Sim::zero())
            return;
        row.simulation_step = clock().in_steps(clock().now());
    } else if (clock().interv_time() < Sim::zero() || mod_nn(clock().interv_time(), cts_period) != Sim::zero()) {
        return;
    }
    if (clock().interv_time() >= Sim::zero())
        row.intervention_step = clock().in_steps(clock().interv_time());
    for (const CtsColumn& column : to_report)
        column.append(row.values);
    for (Reporter* reporter : reporters)
        reporter->ctsout_row(row);
}
} // namespace OM::mon
