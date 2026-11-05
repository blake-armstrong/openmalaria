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

#include "io/xml/entomology.h"

#include "io/xml/optional_attribute.h"
#include "io/xml/sampled_value.h"
#include "schema/entomology.h"
#include "core/util/errors.h"

#include <cassert>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

config::FourierSeries fourier_series_config(const scnXml::FourierSeries& series) {
    config::FourierSeries out{.eir_rotate_angle = optional_attribute(series.getEIRRotateAngle())};
    out.coeffic.reserve(series.getCoeffic().size());
    for (const scnXml::Coeffic& coeffic : series.getCoeffic())
        out.coeffic.push_back({.a = coeffic.getA(), .b = coeffic.getB()});
    return out;
}

config::MonthlyValues monthly_values_config(const scnXml::MonthlyValues& monthly) {
    return {
        .values = {monthly.getValue().begin(), monthly.getValue().end()},
        .smoothing = monthly.getSmoothing(),
        .eir_rotate_angle = optional_attribute(monthly.getEIRRotateAngle()),
    };
}

config::Seasonality seasonality_config(const scnXml::Seasonality& seasonality) {
    config::Seasonality out{.input = seasonality.getInput(),
                            .annual_eir = optional_attribute(seasonality.getAnnualEIR())};
    if (seasonality.getFourierSeries().present())
        out.values = fourier_series_config(seasonality.getFourierSeries().get());
    else if (seasonality.getMonthlyValues().present())
        out.values = monthly_values_config(seasonality.getMonthlyValues().get());
    else {
        assert(seasonality.getDailyValues().present());
        const scnXml::DailyValues::ValueSequence& daily = seasonality.getDailyValues().get().getValue();
        out.values = config::DailyValues{.values = {daily.begin(), daily.end()}};
    }
    return out;
}

config::SimpleMpd simple_mpd_config(const scnXml::SimpleMPD& simple_mpd) {
    return {
        .development_duration = simple_mpd.getDevelopmentDuration().getValue(),
        .development_survival = simple_mpd.getDevelopmentSurvival().getValue(),
        .female_eggs_laid_by_oviposit = simple_mpd.getFemaleEggsLaidByOviposit().getValue(),
    };
}

config::NonHumanHost non_human_host_config(const scnXml::NonHumanHosts& host) {
    return {
        .name = host.getName(),
        .mosq_relative_ento_availability = host.getMosqRelativeEntoAvailability().getValue(),
        .mosq_prob_biting = host.getMosqProbBiting().getValue(),
        .mosq_prob_find_rest_site = host.getMosqProbFindRestSite().getValue(),
        .mosq_prob_resting = host.getMosqProbResting().getValue(),
        .host_fecundity_factor = host.getHostFecundityFactor().present()
                                     ? std::optional<double>(host.getHostFecundityFactor().get().getValue())
                                     : std::nullopt,
    };
}

}

config::Mosq to_config(const scnXml::Mosq& mosq) {
    return {
        .rest_duration = mosq.getMosqRestDuration().getValue(),
        .extrinsic_incubation_period = mosq.getExtrinsicIncubationPeriod().getValue(),
        .laid_eggs_same_day_proportion = mosq.getMosqLaidEggsSameDayProportion().getValue(),
        .seeking_duration = mosq.getMosqSeekingDuration().getValue(),
        .survival_feeding_cycle_probability = mosq.getMosqSurvivalFeedingCycleProbability().getValue(),
        .availability = to_config(mosq.getAvailability()),
        .prob_biting = to_config(mosq.getMosqProbBiting()),
        .prob_find_rest_site = to_config(mosq.getMosqProbFindRestSite()),
        .prob_resting = to_config(mosq.getMosqProbResting()),
        .prob_ovipositing = mosq.getMosqProbOvipositing().getValue(),
        .human_blood_index = mosq.getMosqHumanBloodIndex().getValue(),
        .min_infected_threshold = mosq.getMinInfectedThreshold(),
    };
}

config::AnophelesParams to_config(const scnXml::AnophelesParams& anopheles) {
    config::AnophelesParams out{
        .mosquito = anopheles.getMosquito(),
        .seasonality = seasonality_config(anopheles.getSeasonality()),
        .mosq = to_config(anopheles.getMosq()),
    };
    if (anopheles.getSimpleMPD().present())
        out.simple_mpd = simple_mpd_config(anopheles.getSimpleMPD().get());
    out.non_human_hosts.reserve(anopheles.getNonHumanHosts().size());
    for (const scnXml::NonHumanHosts& host : anopheles.getNonHumanHosts())
        out.non_human_hosts.push_back(non_human_host_config(host));
    return out;
}

config::NonVector to_config(const scnXml::NonVector& non_vector) {
    return {
        .eip_duration = non_vector.getEipDuration(),
        .eir_daily = {non_vector.getEIRDaily().begin(), non_vector.getEIRDaily().end()},
    };
}

config::Entomology to_config(const scnXml::Entomology& entomology) {
    config::Entomology out{.mode = entomology.getMode(),
                           .scaled_annual_eir = optional_attribute(entomology.getScaledAnnualEIR())};
    if (entomology.getVector().present()) {
        config::Vector vector;
        vector.anopheles.reserve(entomology.getVector().get().getAnopheles().size());
        for (const scnXml::AnophelesParams& anopheles : entomology.getVector().get().getAnopheles())
            vector.anopheles.push_back(to_config(anopheles));
        out.data = std::move(vector);
    } else if (entomology.getNonVector().present())
        out.data = to_config(entomology.getNonVector().get());
    else
        throw util::XmlScenarioError("Neither vector nor non-vector data present in the XML!");
    return out;
}

}
