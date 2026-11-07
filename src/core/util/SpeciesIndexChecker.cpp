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

#include "core/util/SpeciesIndexChecker.h"
#include "core/util/errors.h"
#include <format>

namespace OM::util {

size_t SpeciesIndexChecker::get_index(const std::string& species) {
    if (found.count(species) > 0) {
        throw util::XmlScenarioError(std::format(
            R"(Intervention "{}" has multiple descriptions for vector species "{}")", interv_name, species));
    }
    auto s_index = indices.find(species);
    if (s_index == indices.end()) {
        throw util::XmlScenarioError(std::format(
            R"(Intervention "{}" has a description for vector species "{}", but this species is not mentioned in the entomology section)",
            interv_name, species));
    }
    found.insert(species);
    return s_index->second;
}

void SpeciesIndexChecker::check_none_missed() const {
    for (const auto& [species, index] : indices) {
        if (found.count(species) == 0)
            throw util::XmlScenarioError(
                std::format(R"(Intervention "{}" has a no description for vector species "{}")", interv_name, species));
    }
}

}
