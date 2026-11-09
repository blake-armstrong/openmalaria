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

#ifndef H_OM_CORE_MONITORING_CTS_COLUMNS
#define H_OM_CORE_MONITORING_CTS_COLUMNS

#include <cassert>
#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <utility>

namespace OM::mon { // NOLINT(readability-identifier-naming)

struct CtsColumn {
    std::string titles;
    std::function<void(std::ostream&)> write;
};

struct CtsColumns {
    std::map<std::string, CtsColumn> by_name;

    void register_callback(const std::string& name, std::string titles, std::function<void(std::ostream&)> write) {
        assert(!by_name.contains(name));
        by_name[name] = {.titles = std::move(titles), .write = std::move(write)};
    }
};

} // namespace OM::mon

#endif
