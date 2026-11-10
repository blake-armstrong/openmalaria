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

#ifndef HMOD_CONFIG_TIME
#define HMOD_CONFIG_TIME

#include <array>
#include <cstdint>
#include <variant>

namespace OM::config { // NOLINT(readability-identifier-naming)

enum class DurationUnit : std::uint8_t { Days, Steps, Years };

struct Duration {
    double value = 0.0;
    DurationUnit unit = DurationUnit::Days;
    bool operator==(const Duration&) const = default;
};

inline constexpr std::array<int, 12> DaysInMonth = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

struct Date {
    int year = 0;
    int month = 1;
    int day = 1;

    constexpr bool is_valid() const {
        return month >= 1 && month <= 12 && day >= 1 && day <= DaysInMonth.at(static_cast<std::size_t>(month) - 1);
    }
    constexpr int day_of_year() const {
        int days = day - 1;
        for (std::size_t earlier = 0; earlier + 1 < static_cast<std::size_t>(month); ++earlier)
            days += DaysInMonth.at(earlier);
        return days;
    }
    bool operator==(const Date&) const = default;
};

using TimePoint = std::variant<Date, Duration>;

}

#endif
