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

#include "components/clinical/ESCaseManagement.h"
#include "components/clinical/CMDecisionTree.h"
#include "core/config/health_system.h"
#include "components/clinical/EventScheduler.h"
#include "core/util/errors.h"
#include "core/util/ModelOptions.h"

#include <set>
#include <sstream>

namespace OM::Clinical {
using namespace OM::util;

// -----  ESCaseManagement  -----

EventSchedulerHealthSystem EventSchedulerParams::health_system(const config::EventScheduler& es_data,
                                                               util::AgeGroupInterpolator& case_fatality_rate,
                                                               DecisionTreeLibrary& decision_trees,
                                                               const TimeSettings& clock,
                                                               const util::CommandLineOptions& command_line) const {
    const CMDecisionTree& uncomplicated = decision_trees.create(es_data.uncomplicated, true);
    const CMDecisionTree& complicated = decision_trees.create(es_data.complicated, false);
    EventSchedulerHealthSystem out = parameters(es_data, case_fatality_rate, clock, command_line);
    out.uncomplicated_tree = &uncomplicated;
    out.complicated_tree = &complicated;
    return out;
}

CMDTOut ESCaseManagement::execute(const EventSchedulerHealthSystem& params, const CMHostData& host_data) {
    assert(host_data.pg_state & Episode::Sick);
    //TODO: should we remove any existing prescriptions?
    //TODO: Note that these trees do both "access" and "case management" decisions.
    //TODO: medicateQueue.clear();

    const CMDecisionTree& tree =
        (host_data.pg_state & Episode::Complicated) ? *params.complicated_tree : *params.uncomplicated_tree;
    return tree.exec(host_data);
}

}
