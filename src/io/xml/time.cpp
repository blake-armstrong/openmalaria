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

#include "io/xml/time.h"

#include "core/util/errors.h"
#include "core/util/logging.h"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <optional>
#include <regex>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

using config::Duration;
using config::DurationUnit;

DurationUnit unit_or_days(DefaultUnit unit) {
    switch (unit) {
    case DefaultUnit::Steps:
        return DurationUnit::Steps;
    case DefaultUnit::Years:
        return DurationUnit::Years;
    case DefaultUnit::None:
    case DefaultUnit::Days:
        return DurationUnit::Days;
    }
    throw SWITCH_DEFAULT_EXCEPTION;
}

void check_fits_int(double value) {
    if (!(value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max()))
        throw util::FormatError("underflow/overflow");
}

Duration whole_duration(const std::string& text, DefaultUnit default_unit, const LoadOptions& options) {
    const char* begin = text.c_str();
    char* end = nullptr;
    const long number = std::strtol(begin, &end, 10);
    const auto value = static_cast<double>(number);
    const std::size_t length = end - begin;
    if (length == text.size()) {
        if (number == 0)
            return Duration{};
        if (default_unit == DefaultUnit::None)
            throw util::FormatError("unit required but not given (try e.g. 5d or 12t)");
        if (options.deprecation_warnings) {
            logging::warn("Deprecation warning: duration \"{}\" specified without unit; it is recommended to do "
                          "so (e.g. 5d or 1t)",
                          text);
        }
        if (default_unit == DefaultUnit::Steps)
            check_fits_int(value);
        return Duration{.value = value, .unit = unit_or_days(default_unit)};
    }
    if (length + 1 == text.size()) {
        const char unit = text[length];
        if (unit == 'd' || unit == 'D')
            return Duration{.value = value, .unit = DurationUnit::Days};
        if (unit == 't' || unit == 'T') {
            check_fits_int(value);
            return Duration{.value = value, .unit = DurationUnit::Steps};
        }
    }
    throw util::FormatError(std::string("bad format: '").append(text).append("' (try e.g. 1 or 2d or 3s)"));
}

Duration fractional_duration(const std::string& text, DefaultUnit default_unit, const LoadOptions& options) {
    const char* begin = text.c_str();
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    const std::size_t length = end - begin;
    if (length + 1 == text.size()) {
        const char unit = text[length];
        if (unit == 'y' || unit == 'Y')
            return Duration{.value = value, .unit = DurationUnit::Years};
        if (unit == 'd' || unit == 'D')
            return Duration{.value = value, .unit = DurationUnit::Days};
        if (unit == 't' || unit == 'T')
            return Duration{.value = value, .unit = DurationUnit::Steps};
        throw util::FormatError(std::string("unknown unit: '").append(text).append("' (try e.g. 1 or 2d or 3s or 4y)"));
    }
    if (length != text.size())
        throw util::FormatError(std::string("bad format: '").append(text).append("' (try e.g. 1 or 2d or 3s or 4y)"));
    if (value == 0.0)
        return Duration{};
    if (default_unit == DefaultUnit::None)
        throw util::FormatError("unit required but not given (try e.g. 5d or 12t or 2.3y)");
    if (options.deprecation_warnings) {
        logging::warn("Deprecation warning: duration \"{}\" specified without unit; it is recommended to do so "
                      "(e.g. 5d or 1t or 0.5y)",
                      text);
    }
    return Duration{.value = value, .unit = unit_or_days(default_unit)};
}

Duration duration(const std::string& text, DefaultUnit default_unit, const LoadOptions& options) {
    const Duration parsed = fractional_duration(text, default_unit, options);
    if (parsed.unit == DurationUnit::Years)
        return parsed;
    if (parsed.value != std::floor(parsed.value))
        throw util::FormatError("fractional values are only allowed when the unit is years (e.g. 0.25y)");
    if (parsed.unit == DurationUnit::Steps)
        check_fits_int(parsed.value);
    return parsed;
}

std::optional<config::Date> date_if_shaped_like_one(const std::string& text) {
    static const std::regex DatePattern(R"((\d{4})-(\d{1,2})-(\d{1,2}))");
    std::smatch match;
    if (!std::regex_match(text, match, DatePattern))
        return std::nullopt;
    const config::Date date{
        .year = std::stoi(match[1].str()), .month = std::stoi(match[2].str()), .day = std::stoi(match[3].str())};
    if (!date.is_valid()) {
        throw util::FormatError(std::string(text).append(
            " does not look like a date (expected YYYY-MM-DD with 1≤MM≤12 and 1≤DD≤(days in month))"));
    }
    return date;
}

auto at(std::string_view where, const auto& parse) {
    try {
        return parse();
    } catch (const util::FormatError& e) {
        throw util::XmlScenarioError(std::string(where).append(": ").append(e.message()));
    }
}

} // namespace

config::Duration parse_whole_duration(std::string_view where, const std::string& text, DefaultUnit default_unit,
                                      const LoadOptions& options) {
    return at(where, [&] { return whole_duration(text, default_unit, options); });
}

config::Duration parse_duration(std::string_view where, const std::string& text, DefaultUnit default_unit,
                                const LoadOptions& options) {
    return at(where, [&] { return duration(text, default_unit, options); });
}

config::Duration parse_fractional_duration(std::string_view where, const std::string& text, DefaultUnit default_unit,
                                           const LoadOptions& options) {
    return at(where, [&] { return fractional_duration(text, default_unit, options); });
}

config::Date parse_date(std::string_view where, const std::string& text) {
    return at(where, [&] {
        const std::optional<config::Date> date = date_if_shaped_like_one(text);
        if (!date.has_value())
            throw util::FormatError("invalid format (expected YYYY-MM-DD)");
        return *date;
    });
}

config::TimePoint parse_time_point(std::string_view where, const std::string& text, DefaultUnit default_unit,
                                   const LoadOptions& options) {
    return at(where, [&]() -> config::TimePoint {
        if (const std::optional<config::Date> date = date_if_shaped_like_one(text))
            return *date;
        if (options.deprecation_warnings) {
            logging::warn("Deprecation warning: time specified via duration \"{}\" where a date could be used; "
                          "recommended to use a date (e.g. 2011-12-20)",
                          text);
        }
        return duration(text, default_unit, options);
    });
}

}
