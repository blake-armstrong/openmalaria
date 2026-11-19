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

#ifndef HMOD_CONFIG_WITHIN_HOST
#define HMOD_CONFIG_WITHIN_HOST

#include "core/config/age_group_values.h"
#include "core/config/pharmacology.h"
#include "core/config/sampled_value.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct DeterministicDiagnostic {
    double min_density = 0.0;
    bool operator==(const DeterministicDiagnostic&) const = default;
};

struct StochasticDiagnostic {
    double dens_50 = 0.0;
    double specificity = 0.0;
    bool operator==(const StochasticDiagnostic&) const = default;
};

struct Diagnostic {
    std::string name;
    std::optional<std::string> units;
    std::string mechanism = "Other";
    std::variant<DeterministicDiagnostic, StochasticDiagnostic> test;
    bool operator==(const Diagnostic&) const = default;
};

struct SurveyDiagnostic {
    std::optional<double> detection_limit;
    std::optional<std::string> diagnostic;
    bool operator==(const SurveyDiagnostic&) const = default;
};

struct ParasiteAllele {
    std::string name;
    double initial_frequency = 0.0;
    double fitness = 1.0;
    bool hrp2_deletion = false;
    bool operator==(const ParasiteAllele&) const = default;
};

struct ParasiteLocus {
    std::string name;
    std::vector<ParasiteAllele> alleles;
    bool operator==(const ParasiteLocus&) const = default;
};

struct ParasiteGenetics {
    std::string sampling_mode;
    std::vector<ParasiteLocus> loci;
    bool operator==(const ParasiteGenetics&) const = default;
};

struct HypnozoiteReleaseDistribution : SampledValueLN {
    double latent_relapse = 0.0;
    bool operator==(const HypnozoiteReleaseDistribution&) const = default;
};

struct HypnozoiteRelease {
    int max_number_hypnozoites = 0;
    double base_number_hypnozoites = 0.0;
    HypnozoiteReleaseDistribution first_release_days;
    std::optional<HypnozoiteReleaseDistribution> second_release_days;
    double p_second_release = 0.0;
    bool operator==(const HypnozoiteRelease&) const = default;
};

struct VivaxEventProbability {
    double a = 0.0;
    double b = 0.0;
    bool operator==(const VivaxEventProbability&) const = default;
};

struct VivaxClinicalEvents {
    VivaxEventProbability p_primary_infection;
    VivaxEventProbability p_relapse_one;
    VivaxEventProbability p_relapse_two_plus;
    double p_event_is_severe = 0.0;
    std::string vivax_clin_option;
    bool operator==(const VivaxClinicalEvents&) const = default;
};

struct Vivax {
    double prob_blood_stage_infectious_to_mosq = 0.0;
    HypnozoiteRelease hypnozoite_release;
    double blood_stage_protection_latency = 0.0;
    WeibullSample blood_stage_length_days;
    VivaxClinicalEvents clinical_events;
    bool operator==(const Vivax&) const = default;
};

struct HumanWeight : AgeGroupValues {
    double mult_std_dev = 0.0;
    bool operator==(const HumanWeight&) const = default;
};

struct ResourceFile {
    std::string path;
    std::optional<std::string> text;
    bool operator==(const ResourceFile&) const = default;
};

struct WithinHost {
    std::optional<Vivax> vivax;
    std::optional<HumanWeight> weight;
    std::optional<Pharmacology> pharmacology;
    ResourceFile descriptive_densities;
    ResourceFile empirical_auto_regression;
    bool operator==(const WithinHost&) const = default;
};

}

#endif
