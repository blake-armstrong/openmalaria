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

#ifndef HMOD_CONFIG_SAMPLED_VALUE
#define HMOD_CONFIG_SAMPLED_VALUE

#include <optional>
#include <string>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct SampledValueCV {
    std::string distr = "const";
    std::optional<double> cv;
    std::optional<double> variance;
    std::optional<double> truncate;
    bool operator==(const SampledValueCV&) const = default;
};

struct SampledValueLN : SampledValueCV {
    double mean = 0.0;
    bool operator==(const SampledValueLN&) const = default;
};

struct SampledValueN {
    double mean = 0.0;
    std::string distr = "const";
    std::optional<double> sd;
    bool operator==(const SampledValueN&) const = default;
};

struct BetaMeanSample {
    double mean = 0.0;
    double variance = 0.0;
    bool operator==(const BetaMeanSample&) const = default;
};

struct WeibullSample {
    double scale = 0.0;
    double shape = 0.0;
    bool operator==(const WeibullSample&) const = default;
};

}

#endif
