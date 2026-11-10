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

#include "io/xml/time.h"
#include "schema/healthSystem.h"

#include <vector>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::dt::TreatPkpd to_config(const scnXml::DTTreatPKPD& node) {
    return {.schedule = node.getSchedule(), .dosage = node.getDosage(), .delay_h = node.getDelay_h()};
}

config::dt::TreatSimple to_config(const scnXml::DTTreatSimple& node, const LoadOptions& options) {
    return {.duration_liver = parse_whole_duration("treatSimple", node.getDurationLiver(), DefaultUnit::None, options),
            .duration_blood = parse_whole_duration("treatSimple", node.getDurationBlood(), DefaultUnit::None, options)};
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

config::dt::CaseType to_config(const scnXml::DTCaseType& node, const LoadOptions& options) {
    return {.first_line = xml::to_config(node.getFirstLine(), options),
            .second_line = xml::to_config(node.getSecondLine(), options)};
}

config::dt::InfectionOrigin to_config(const scnXml::DTInfectionOrigin& node, const LoadOptions& options) {
    return {.imported = xml::to_config(node.getImported(), options),
            .introduced = xml::to_config(node.getIntroduced(), options),
            .indigenous = xml::to_config(node.getIndigenous(), options)};
}

config::dt::Diagnostic to_config(const scnXml::DTDiagnostic& node, const LoadOptions& options) {
    return {.diagnostic = node.getDiagnostic(),
            .positive = xml::to_config(node.getPositive(), options),
            .negative = xml::to_config(node.getNegative(), options)};
}

config::dt::Uncomplicated to_config(const scnXml::DTUncomplicated& node, const LoadOptions& options) {
    return {.memory = parse_whole_duration("decisionTree/uncomplicated/memory", node.getMemory(), DefaultUnit::Steps,
                                           options),
            .positive = xml::to_config(node.getPositive(), options),
            .negative = xml::to_config(node.getNegative(), options)};
}

config::dt::Severe to_config(const scnXml::DTSevere& node, const LoadOptions& options) {
    return {.positive = xml::to_config(node.getPositive(), options),
            .negative = xml::to_config(node.getNegative(), options)};
}

config::dt::Random to_config(const scnXml::DTRandom& node, const LoadOptions& options) {
    return {.outcomes = to_vector<config::dt::Outcome>(node.getOutcome(), [&options](const scnXml::Outcome& outcome) {
                return config::dt::Outcome{.p = outcome.getP(), .tree = xml::to_config(outcome, options)};
            })};
}

config::dt::Age to_config(const scnXml::DTAge& node, const LoadOptions& options) {
    return {.groups = to_vector<config::dt::AgeGroup>(node.getAge(), [&options](const scnXml::Age& age) {
                return config::dt::AgeGroup{.lower_bound = age.getLb(), .tree = xml::to_config(age, options)};
            })};
}

config::dt::Cohort to_config(const scnXml::DTCohort& node, const LoadOptions& options) {
    return {.component = node.getComponent(),
            .positive = xml::to_config(node.getPositive(), options),
            .negative = xml::to_config(node.getNegative(), options)};
}

config::dt::Report to_config(const scnXml::DTReport& node) {
    if (node.getOutputNumber() == 0)
        return {};
    return {.output_number = node.getOutputNumber()};
}

config::dt::Deploy to_config(const scnXml::DTDeploy& node) { return {.component = node.getComponent()}; }

template <class Out, class Seq> std::vector<Out> convert_all(const Seq& seq, const LoadOptions& options) {
    return to_vector<Out>(seq, [&options](const auto& elt) {
        if constexpr (requires { to_config(elt, options); })
            return to_config(elt, options);
        else
            return to_config(elt);
    });
}

config::dt::Multiple to_config(const scnXml::DTMultiple& node, const LoadOptions& options) {
    return {.case_type = convert_all<config::dt::CaseType>(node.getCaseType(), options),
            .infection_origin = convert_all<config::dt::InfectionOrigin>(node.getInfectionOrigin(), options),
            .diagnostic = convert_all<config::dt::Diagnostic>(node.getDiagnostic(), options),
            .uncomplicated = convert_all<config::dt::Uncomplicated>(node.getUncomplicated(), options),
            .severe = convert_all<config::dt::Severe>(node.getSevere(), options),
            .random = convert_all<config::dt::Random>(node.getRandom(), options),
            .age = convert_all<config::dt::Age>(node.getAge(), options),
            .cohort = convert_all<config::dt::Cohort>(node.getCohort(), options),
            .treat_pkpd = convert_all<config::dt::TreatPkpd>(node.getTreatPKPD(), options),
            .treat_simple = convert_all<config::dt::TreatSimple>(node.getTreatSimple(), options),
            .report = convert_all<config::dt::Report>(node.getReport(), options),
            .deploy = convert_all<config::dt::Deploy>(node.getDeploy(), options)};
}

config::DecisionTree::Node to_node(const scnXml::DecisionTree& tree, const LoadOptions& options) {
    if (tree.getMultiple().present())
        return to_config(tree.getMultiple().get(), options);
    if (tree.getCaseType().present())
        return to_config(tree.getCaseType().get(), options);
    if (tree.getInfectionOrigin().present())
        return to_config(tree.getInfectionOrigin().get(), options);
    if (tree.getDiagnostic().present())
        return to_config(tree.getDiagnostic().get(), options);
    if (tree.getUncomplicated().present())
        return to_config(tree.getUncomplicated().get(), options);
    if (tree.getSevere().present())
        return to_config(tree.getSevere().get(), options);
    if (tree.getRandom().present())
        return to_config(tree.getRandom().get(), options);
    if (tree.getAge().present())
        return to_config(tree.getAge().get(), options);
    if (tree.getCohort().present())
        return to_config(tree.getCohort().get(), options);
    if (tree.getNoTreatment().present())
        return config::dt::NoTreatment{};
    if (!tree.getReport().empty())
        return convert_all<config::dt::Report>(tree.getReport(), options);
    if (tree.getTreatFailure().present())
        return config::dt::TreatFailure{};
    if (!tree.getTreatPKPD().empty())
        return convert_all<config::dt::TreatPkpd>(tree.getTreatPKPD(), options);
    if (!tree.getTreatSimple().empty())
        return convert_all<config::dt::TreatSimple>(tree.getTreatSimple(), options);
    if (!tree.getDeploy().empty())
        return convert_all<config::dt::Deploy>(tree.getDeploy(), options);
    return std::monostate{};
}

}

config::DecisionTree to_config(const scnXml::DecisionTree& tree, const LoadOptions& options) {
    return {.node = to_node(tree, options)};
}

}
