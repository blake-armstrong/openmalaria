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

#ifndef HMOD_CONFIG_DECISION_TREE
#define HMOD_CONFIG_DECISION_TREE

#include "core/config/box.h"

#include "core/config/time.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct DecisionTree;

namespace dt {

struct CaseType {
    Box<DecisionTree> first_line;
    Box<DecisionTree> second_line;
    bool operator==(const CaseType&) const = default;
};

struct InfectionOrigin {
    Box<DecisionTree> imported;
    Box<DecisionTree> introduced;
    Box<DecisionTree> indigenous;
    bool operator==(const InfectionOrigin&) const = default;
};

struct Diagnostic {
    std::string diagnostic;
    Box<DecisionTree> positive;
    Box<DecisionTree> negative;
    bool operator==(const Diagnostic&) const = default;
};

struct Uncomplicated {
    Duration memory{.value = 1.0, .unit = DurationUnit::Steps};
    Box<DecisionTree> positive;
    Box<DecisionTree> negative;
    bool operator==(const Uncomplicated&) const = default;
};

struct Severe {
    Box<DecisionTree> positive;
    Box<DecisionTree> negative;
    bool operator==(const Severe&) const = default;
};

struct Outcome {
    double p = 0.0;
    Box<DecisionTree> tree;
    bool operator==(const Outcome&) const = default;
};

struct Random {
    std::vector<Outcome> outcomes;
    bool operator==(const Random&) const = default;
};

struct AgeGroup {
    double lower_bound = 0.0;
    Box<DecisionTree> tree;
    bool operator==(const AgeGroup&) const = default;
};

struct Age {
    std::vector<AgeGroup> groups;
    bool operator==(const Age&) const = default;
};

struct Cohort {
    std::string component;
    Box<DecisionTree> positive;
    Box<DecisionTree> negative;
    bool operator==(const Cohort&) const = default;
};

struct NoTreatment {
    bool operator==(const NoTreatment&) const = default;
};

struct TreatFailure {
    bool operator==(const TreatFailure&) const = default;
};

struct Report {
    std::optional<int> output_number;
    bool operator==(const Report&) const = default;
};

struct TreatPkpd {
    std::string schedule;
    std::string dosage;
    double delay_h = 0.0;
    bool operator==(const TreatPkpd&) const = default;
};

struct TreatSimple {
    Duration duration_liver;
    Duration duration_blood;
    bool operator==(const TreatSimple&) const = default;
};

struct Deploy {
    std::string component;
    bool operator==(const Deploy&) const = default;
};

struct Multiple {
    std::vector<CaseType> case_type;
    std::vector<InfectionOrigin> infection_origin;
    std::vector<Diagnostic> diagnostic;
    std::vector<Uncomplicated> uncomplicated;
    std::vector<Severe> severe;
    std::vector<Random> random;
    std::vector<Age> age;
    std::vector<Cohort> cohort;
    std::vector<TreatPkpd> treat_pkpd;
    std::vector<TreatSimple> treat_simple;
    std::vector<Report> report;
    std::vector<Deploy> deploy;
    bool operator==(const Multiple&) const = default;
};

}

struct DecisionTree {
    using Node = std::variant<std::monostate, dt::Multiple, dt::CaseType, dt::InfectionOrigin, dt::Diagnostic,
                              dt::Uncomplicated, dt::Severe, dt::Random, dt::Age, dt::Cohort, dt::NoTreatment,
                              std::vector<dt::Report>, dt::TreatFailure, std::vector<dt::TreatPkpd>,
                              std::vector<dt::TreatSimple>, std::vector<dt::Deploy>>;

    Node node;
    bool operator==(const DecisionTree&) const = default;
};

}

#endif
