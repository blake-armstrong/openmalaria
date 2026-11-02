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

#include "io/xml/within_host.h"

#include "io/xml/age_group_values.h"
#include "io/xml/optional_attribute.h"
#include "io/xml/pharmacology.h"
#include "io/xml/sampled_value.h"
#include "schema/scenario.h"
#include "util/errors.h"

#include <string>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

config::VivaxEventProbability to_config(const scnXml::ProbVivaxEvent& probability) {
    return {.a = probability.getA(), .b = probability.getB()};
}

}

config::Diagnostic to_config(const scnXml::Diagnostic& diagnostic) {
    config::Diagnostic out{.name = diagnostic.getName(), .mechanism = diagnostic.getMechanism()};
    if (diagnostic.getUnits().present())
        out.units = std::string(diagnostic.getUnits().get());
    if (diagnostic.getDeterministic().present()) {
        out.test = config::DeterministicDiagnostic{.min_density = diagnostic.getDeterministic().get().getMinDensity()};
    } else if (diagnostic.getStochastic().present()) {
        const scnXml::Stochastic& stochastic = diagnostic.getStochastic().get();
        out.test = config::StochasticDiagnostic{.dens_50 = stochastic.getDens_50(),
                                                .specificity = stochastic.getSpecificity()};
    } else {
        throw SWITCH_DEFAULT_EXCEPTION;
    }
    return out;
}

std::vector<config::Diagnostic> to_config(const scnXml::Diagnostics& diagnostics) {
    std::vector<config::Diagnostic> out;
    out.reserve(diagnostics.getDiagnostic().size());
    for (const scnXml::Diagnostic& diagnostic : diagnostics.getDiagnostic())
        out.push_back(to_config(diagnostic));
    return out;
}

config::SurveyDiagnostic survey_diagnostic(const scnXml::Surveys& surveys) {
    return {.detection_limit = optional_attribute(surveys.getDetectionLimit()),
            .diagnostic = optional_attribute(surveys.getDiagnostic())};
}

config::ParasiteGenetics to_config(const scnXml::ParasiteGenetics& genetics) {
    config::ParasiteGenetics out{.sampling_mode = genetics.getSamplingMode()};
    out.loci.reserve(genetics.getLocus().size());
    for (const scnXml::ParasiteLocus& locus : genetics.getLocus()) {
        config::ParasiteLocus& out_locus = out.loci.emplace_back(config::ParasiteLocus{.name = locus.getName()});
        out_locus.alleles.reserve(locus.getAllele().size());
        for (const scnXml::ParasiteAllele& allele : locus.getAllele()) {
            out_locus.alleles.push_back({.name = allele.getName(),
                                         .initial_frequency = allele.getInitialFrequency(),
                                         .fitness = allele.getFitness(),
                                         .hrp2_deletion = allele.getHrp2_deletion()});
        }
    }
    return out;
}

config::HypnozoiteReleaseDistribution to_config(const scnXml::HypnozoiteReleaseDistribution& distribution) {
    config::HypnozoiteReleaseDistribution out;
    static_cast<config::SampledValueLN&>(out) = to_config(static_cast<const scnXml::SampledValueLN&>(distribution));
    out.latent_relapse = distribution.getLatentRelapse();
    return out;
}

config::Vivax to_config(const scnXml::Vivax& vivax) {
    const scnXml::HypnozoiteRelease& release = vivax.getHypnozoiteRelease();
    const scnXml::ClinicalEvents& events = vivax.getClinicalEvents();
    config::Vivax out{
        .prob_blood_stage_infectious_to_mosq = vivax.getProbBloodStageInfectiousToMosq().getValue(),
        .hypnozoite_release =
            {
                .max_number_hypnozoites = release.getNumberHypnozoites().getMax(),
                .base_number_hypnozoites = release.getNumberHypnozoites().getBase(),
                .first_release_days = to_config(release.getFirstReleaseDays()),
                .p_second_release = release.getPSecondRelease(),
            },
        .blood_stage_protection_latency = vivax.getBloodStageProtectionLatency().getValue(),
        .blood_stage_length_days = to_config(vivax.getBloodStageLengthDays()),
        .clinical_events =
            {
                .p_primary_infection = to_config(events.getPPrimaryInfection()),
                .p_relapse_one = to_config(events.getPRelapseOne()),
                .p_relapse_two_plus = to_config(events.getPRelapseTwoPlus()),
                .p_event_is_severe = events.getPEventIsSevere().getValue(),
                .vivax_clin_option = events.getVivaxClinOption(),
            },
    };
    if (release.getSecondReleaseDays().present())
        out.hypnozoite_release.second_release_days = to_config(release.getSecondReleaseDays().get());
    return out;
}

config::HumanWeight to_config(const scnXml::Weight& weight) {
    config::HumanWeight out;
    static_cast<config::AgeGroupValues&>(out) = to_config(static_cast<const scnXml::AgeGroupValues&>(weight));
    out.mult_std_dev = weight.getMultStdDev();
    return out;
}

config::WithinHost within_host_config(const scnXml::Scenario& scenario) {
    const scnXml::Model& model = scenario.getModel();
    config::WithinHost out;
    if (model.getParameters().present())
        out.latent_p = model.getParameters().get().getLatentp();
    if (model.getVivax().present())
        out.vivax = to_config(model.getVivax().get());
    if (model.getHuman().getWeight().present())
        out.weight = to_config(model.getHuman().getWeight().get());
    if (scenario.getPharmacology().present())
        out.pharmacology = to_config(scenario.getPharmacology().get());
    return out;
}

}
