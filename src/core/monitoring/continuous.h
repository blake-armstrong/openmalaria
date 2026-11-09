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

#ifndef H_OM_CORE_MONITORING_CONTINUOUS
#define H_OM_CORE_MONITORING_CONTINUOUS

#include "core/Global.h"
#include "core/config/monitoring.h"
#include "core/monitoring/cts_columns.h"
#include "core/monitoring/reporter.h"

#include <optional>
#include <span>
#include <vector>

namespace OM {
class Clock;
namespace util {
class CommandLineOptions;
}
namespace mon {

class Continuous {
public:
    void init(const std::optional<config::Continuous>& options, const CtsColumns& columns, const Clock& clock,
              const util::CommandLineOptions& command_line);

    CtsLayout layout() const;

    void update(std::span<Reporter* const> reporters) const;

private:
    std::vector<CtsColumn> to_report;
    SimTime cts_period = Sim::zero();
    bool during_init = false;
    const Clock* sim_clock = nullptr;

    const Clock& clock() const { return *sim_clock; }
};

} // namespace mon
} // namespace OM
#endif
