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

#ifndef HMOD_CONFIG_ENTOMOLOGY
#define HMOD_CONFIG_ENTOMOLOGY

#include "core/config/sampled_value.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct FourierCoefficient {
    double a = 0.0;
    double b = 0.0;
    bool operator==(const FourierCoefficient&) const = default;
};

struct FourierSeries {
    std::vector<FourierCoefficient> coeffic;
    std::optional<double> eir_rotate_angle;
    bool operator==(const FourierSeries&) const = default;
};

struct MonthlyValues {
    std::vector<double> values;
    std::string smoothing;
    std::optional<double> eir_rotate_angle;
    bool operator==(const MonthlyValues&) const = default;
};

struct DailyValues {
    std::vector<double> values;
    bool operator==(const DailyValues&) const = default;
};

struct Seasonality {
    std::string input;
    std::optional<double> annual_eir;
    std::variant<FourierSeries, MonthlyValues, DailyValues> values;
    bool operator==(const Seasonality&) const = default;
};

struct Mosq {
    int rest_duration = 0;
    int extrinsic_incubation_period = 0;
    double laid_eggs_same_day_proportion = 0.0;
    double seeking_duration = 0.0;
    double survival_feeding_cycle_probability = 0.0;
    SampledValueCV availability;
    BetaMeanSample prob_biting;
    BetaMeanSample prob_find_rest_site;
    BetaMeanSample prob_resting;
    double prob_ovipositing = 0.0;
    double human_blood_index = 0.0;
    double min_infected_threshold = 0.0;
    bool operator==(const Mosq&) const = default;
};

struct SimpleMpd {
    int development_duration = 0;
    double development_survival = 0.0;
    double female_eggs_laid_by_oviposit = 0.0;
    bool operator==(const SimpleMpd&) const = default;
};

struct NonHumanHost {
    std::string name;
    double mosq_relative_ento_availability = 0.0;
    double mosq_prob_biting = 0.0;
    double mosq_prob_find_rest_site = 0.0;
    double mosq_prob_resting = 0.0;
    std::optional<double> host_fecundity_factor;
    bool operator==(const NonHumanHost&) const = default;
};

struct AnophelesParams {
    std::string mosquito;
    Seasonality seasonality;
    Mosq mosq;
    std::optional<SimpleMpd> simple_mpd;
    std::vector<NonHumanHost> non_human_hosts;
    bool operator==(const AnophelesParams&) const = default;
};

struct NonVector {
    int eip_duration = 0;
    std::vector<double> eir_daily;
    bool operator==(const NonVector&) const = default;
};

struct Vector {
    std::vector<AnophelesParams> anopheles;
    bool operator==(const Vector&) const = default;
};

struct Entomology {
    std::string mode;
    std::optional<double> scaled_annual_eir;
    std::variant<NonVector, Vector> data;
    bool operator==(const Entomology&) const = default;
};

}

#endif
