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
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace OM::mon { // NOLINT(readability-identifier-naming)

using CtsValue = std::variant<std::int64_t, double>;
using CtsValues = std::vector<CtsValue>;

struct CtsColumn {
    std::vector<std::string> titles;
    std::function<void(CtsValues&)> append;
};

struct CtsColumns {
    std::map<std::string, CtsColumn> by_name;

    void add_column(const std::string& name, std::vector<std::string> titles, std::function<void(CtsValues&)> append) {
        assert(!by_name.contains(name));
        by_name[name] = {.titles = std::move(titles), .append = std::move(append)};
    }

    void add_column(const std::string& name, std::function<void(CtsValues&)> append) {
        add_column(name, {name}, std::move(append));
    }
};

} // namespace OM::mon

#endif
