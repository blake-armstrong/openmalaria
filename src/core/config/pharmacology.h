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

#ifndef HMOD_CONFIG_PHARMACOLOGY
#define HMOD_CONFIG_PHARMACOLOGY

#include "core/config/sampled_value.h"

#include <optional>
#include <string>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

namespace pkpd {

struct Restriction {
    std::string on_locus;
    std::string to_allele;
    bool operator==(const Restriction&) const = default;
};

struct Phenotype {
    std::optional<std::string> name;
    std::vector<Restriction> restrictions;
    double max_killing_rate = 0.0;
    SampledValueLN ic50;
    double slope = 0.0;
    bool operator==(const Phenotype&) const = default;
};

struct Conversion {
    std::string metabolite;
    SampledValueLN rate;
    double mol_ratio = 0.0;
    double ic50_log_correlation = 0.0;
    bool operator==(const Conversion&) const = default;
};

struct Compartment2 {
    SampledValueLN k12;
    SampledValueLN k21;
    bool operator==(const Compartment2&) const = default;
};

struct Compartment3 {
    SampledValueLN k13;
    SampledValueLN k31;
    bool operator==(const Compartment3&) const = default;
};

struct Pk {
    double negligible_concentration = 0.0;
    std::optional<double> half_life;
    std::optional<SampledValueLN> k;
    std::optional<double> m_exponent;
    std::optional<SampledValueLN> k_a;
    std::optional<Conversion> conversion;
    SampledValueLN vol_dist;
    std::optional<Compartment2> compartment2;
    std::optional<Compartment3> compartment3;
    bool operator==(const Pk&) const = default;
};

struct Drug {
    std::string abbrev;
    Pk pk;
    std::vector<Phenotype> pd;
    bool operator==(const Drug&) const = default;
};

struct Medication {
    std::string drug;
    double mg = 0.0;
    double hour = 0.0;
    bool operator==(const Medication&) const = default;
};

struct Schedule {
    std::string name;
    std::vector<Medication> medicate;
    bool operator==(const Schedule&) const = default;
};

struct DosageRange {
    double lowerbound = 0.0;
    double dose_mult = 0.0;
    bool operator==(const DosageRange&) const = default;
};

struct Dosages {
    std::string name;
    std::vector<DosageRange> age;
    std::vector<DosageRange> bodymass;
    std::optional<std::string> multiply_by;
    bool operator==(const Dosages&) const = default;
};

}

struct Pharmacology {
    std::vector<pkpd::Drug> drugs;
    std::vector<pkpd::Schedule> schedules;
    std::vector<pkpd::Dosages> dosages;
    bool operator==(const Pharmacology&) const = default;
};

}

#endif
