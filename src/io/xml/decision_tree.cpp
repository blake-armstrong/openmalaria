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

#include "io/xml/decision_tree.h"

#include "schema/healthSystem.h"

#include <vector>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::dt::TreatPkpd to_config(const scnXml::DTTreatPKPD& node) {
    return {.schedule = node.getSchedule(), .dosage = node.getDosage(), .delay_h = node.getDelay_h()};
}

config::dt::TreatSimple to_config(const scnXml::DTTreatSimple& node) {
    return {.duration_liver = node.getDurationLiver(), .duration_blood = node.getDurationBlood()};
}

namespace {

using xml::to_config;

template <class Out, class Seq, class Convert> std::vector<Out> to_vector(const Seq& seq, Convert convert) {
    std::vector<Out> out;
    out.reserve(seq.size());
    for (const auto& elt : seq)
        out.push_back(convert(elt));
    return out;
}

config::dt::CaseType to_config(const scnXml::DTCaseType& node) {
    return {.first_line = xml::to_config(node.getFirstLine()), .second_line = xml::to_config(node.getSecondLine())};
}

config::dt::InfectionOrigin to_config(const scnXml::DTInfectionOrigin& node) {
    return {.imported = xml::to_config(node.getImported()),
            .introduced = xml::to_config(node.getIntroduced()),
            .indigenous = xml::to_config(node.getIndigenous())};
}

config::dt::Diagnostic to_config(const scnXml::DTDiagnostic& node) {
    return {.diagnostic = node.getDiagnostic(),
            .positive = xml::to_config(node.getPositive()),
            .negative = xml::to_config(node.getNegative())};
}

config::dt::Uncomplicated to_config(const scnXml::DTUncomplicated& node) {
    return {.memory = node.getMemory(),
            .positive = xml::to_config(node.getPositive()),
            .negative = xml::to_config(node.getNegative())};
}

config::dt::Severe to_config(const scnXml::DTSevere& node) {
    return {.positive = xml::to_config(node.getPositive()), .negative = xml::to_config(node.getNegative())};
}

config::dt::Random to_config(const scnXml::DTRandom& node) {
    return {.outcomes = to_vector<config::dt::Outcome>(node.getOutcome(), [](const scnXml::Outcome& outcome) {
                return config::dt::Outcome{.p = outcome.getP(), .tree = xml::to_config(outcome)};
            })};
}

config::dt::Age to_config(const scnXml::DTAge& node) {
    return {.groups = to_vector<config::dt::AgeGroup>(node.getAge(), [](const scnXml::Age& age) {
                return config::dt::AgeGroup{.lower_bound = age.getLb(), .tree = xml::to_config(age)};
            })};
}

config::dt::Cohort to_config(const scnXml::DTCohort& node) {
    return {.component = node.getComponent(),
            .positive = xml::to_config(node.getPositive()),
            .negative = xml::to_config(node.getNegative())};
}

config::dt::Report to_config(const scnXml::DTReport& node) {
    if (node.getOutputNumber() == 0)
        return {};
    return {.output_number = node.getOutputNumber()};
}

config::dt::Deploy to_config(const scnXml::DTDeploy& node) { return {.component = node.getComponent()}; }

template <class Out, class Seq> std::vector<Out> convert_all(const Seq& seq) {
    return to_vector<Out>(seq, [](const auto& elt) { return to_config(elt); });
}

config::dt::Multiple to_config(const scnXml::DTMultiple& node) {
    return {.case_type = convert_all<config::dt::CaseType>(node.getCaseType()),
            .infection_origin = convert_all<config::dt::InfectionOrigin>(node.getInfectionOrigin()),
            .diagnostic = convert_all<config::dt::Diagnostic>(node.getDiagnostic()),
            .uncomplicated = convert_all<config::dt::Uncomplicated>(node.getUncomplicated()),
            .severe = convert_all<config::dt::Severe>(node.getSevere()),
            .random = convert_all<config::dt::Random>(node.getRandom()),
            .age = convert_all<config::dt::Age>(node.getAge()),
            .cohort = convert_all<config::dt::Cohort>(node.getCohort()),
            .treat_pkpd = convert_all<config::dt::TreatPkpd>(node.getTreatPKPD()),
            .treat_simple = convert_all<config::dt::TreatSimple>(node.getTreatSimple()),
            .report = convert_all<config::dt::Report>(node.getReport()),
            .deploy = convert_all<config::dt::Deploy>(node.getDeploy())};
}

config::DecisionTree::Node to_node(const scnXml::DecisionTree& tree) {
    if (tree.getMultiple().present())
        return to_config(tree.getMultiple().get());
    if (tree.getCaseType().present())
        return to_config(tree.getCaseType().get());
    if (tree.getInfectionOrigin().present())
        return to_config(tree.getInfectionOrigin().get());
    if (tree.getDiagnostic().present())
        return to_config(tree.getDiagnostic().get());
    if (tree.getUncomplicated().present())
        return to_config(tree.getUncomplicated().get());
    if (tree.getSevere().present())
        return to_config(tree.getSevere().get());
    if (tree.getRandom().present())
        return to_config(tree.getRandom().get());
    if (tree.getAge().present())
        return to_config(tree.getAge().get());
    if (tree.getCohort().present())
        return to_config(tree.getCohort().get());
    if (tree.getNoTreatment().present())
        return config::dt::NoTreatment{};
    if (!tree.getReport().empty())
        return convert_all<config::dt::Report>(tree.getReport());
    if (tree.getTreatFailure().present())
        return config::dt::TreatFailure{};
    if (!tree.getTreatPKPD().empty())
        return convert_all<config::dt::TreatPkpd>(tree.getTreatPKPD());
    if (!tree.getTreatSimple().empty())
        return convert_all<config::dt::TreatSimple>(tree.getTreatSimple());
    if (!tree.getDeploy().empty())
        return convert_all<config::dt::Deploy>(tree.getDeploy());
    return std::monostate{};
}

}

config::DecisionTree to_config(const scnXml::DecisionTree& tree) { return {.node = to_node(tree)}; }

}
