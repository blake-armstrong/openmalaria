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

#ifndef OM_UTIL_SPECIES_INDEX_CHECKER
#define OM_UTIL_SPECIES_INDEX_CHECKER

#include "core/Global.h"

#include <set>
#include <utility>

namespace OM::util {
using std::set;

/** Checks keys exist and that all are used. Fails with an XmlScenarioError
 * and a suitable error message. */
class SpeciesIndexChecker {
public:
    SpeciesIndexChecker(std::string interv_name, const std::map<std::string, size_t>& indices)
        : interv_name(std::move(interv_name)), indices(indices) {}

    /** Return the index in speciesIndex of mosquito, throwing if not found. */
    size_t get_index(const std::string& species);

    /** Throw if some species was missed. */
    void check_none_missed() const;

private:
    std::string interv_name;
    const std::map<std::string, size_t>& indices;
    set<std::string> found;
};

}

#endif
