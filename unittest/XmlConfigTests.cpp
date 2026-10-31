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

#include "config/age_group_values.h"
#include "config/decision_tree.h"
#include "io/xml/age_group_values.h"
#include "io/xml/decision_tree.h"
#include "schema/healthSystem.h"
#include "schema/util.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using OM::config::DecisionTree;
using OM::io::xml::to_config;
namespace dt = OM::config::dt;

scnXml::DecisionTree xml_no_treatment() {
    scnXml::DecisionTree tree;
    tree.setNoTreatment(scnXml::DTNoTreatment());
    return tree;
}

scnXml::DecisionTree xml_treat_failure() {
    scnXml::DecisionTree tree;
    tree.setTreatFailure(scnXml::DTTreatFailure());
    return tree;
}

DecisionTree no_treatment() { return {.node = dt::NoTreatment{}}; }

DecisionTree treat_failure() { return {.node = dt::TreatFailure{}}; }

}

TEST_CASE("an empty XML decision tree translates to the empty alternative", "[config][xml]") {
    CHECK(to_config(scnXml::DecisionTree()) == DecisionTree{});
}

TEST_CASE("XML decision tree actions translate to config actions", "[config][xml]") {
    CHECK(to_config(xml_no_treatment()) == no_treatment());
    CHECK(to_config(xml_treat_failure()) == treat_failure());

    scnXml::DecisionTree reports;
    reports.getReport().push_back(scnXml::DTReport());
    scnXml::DTReport numbered;
    numbered.setOutputNumber(7);
    reports.getReport().push_back(numbered);
    CHECK(to_config(reports) ==
          DecisionTree{.node = std::vector<dt::Report>{{.output_number = 0}, {.output_number = 7}}});

    scnXml::DecisionTree pkpd;
    pkpd.getTreatPKPD().push_back(scnXml::DTTreatPKPD("sched1", "dosage1"));
    scnXml::DTTreatPKPD delayed("sched2", "dosage2");
    delayed.setDelay_h(12.5);
    pkpd.getTreatPKPD().push_back(delayed);
    CHECK(to_config(pkpd) == DecisionTree{.node = std::vector<dt::TreatPkpd>{
                                              {.schedule = "sched1", .dosage = "dosage1", .delay_h = 0.0},
                                              {.schedule = "sched2", .dosage = "dosage2", .delay_h = 12.5}}});

    scnXml::DecisionTree simple;
    simple.getTreatSimple().push_back(scnXml::DTTreatSimple("15d", "-1t"));
    CHECK(to_config(simple) ==
          DecisionTree{.node = std::vector<dt::TreatSimple>{{.duration_liver = "15d", .duration_blood = "-1t"}}});

    scnXml::DecisionTree deploy;
    deploy.getDeploy().push_back(scnXml::DTDeploy("mda"));
    deploy.getDeploy().push_back(scnXml::DTDeploy("vaccine"));
    CHECK(to_config(deploy) ==
          DecisionTree{.node = std::vector<dt::Deploy>{{.component = "mda"}, {.component = "vaccine"}}});
}

TEST_CASE("XML decision tree branches translate with their children in place", "[config][xml]") {
    scnXml::DecisionTree case_type;
    case_type.setCaseType(scnXml::DTCaseType(xml_no_treatment(), xml_treat_failure()));
    CHECK(to_config(case_type) ==
          DecisionTree{.node = dt::CaseType{.first_line = no_treatment(), .second_line = treat_failure()}});

    scnXml::DecisionTree origin;
    origin.setInfectionOrigin(scnXml::DTInfectionOrigin(xml_no_treatment(), xml_treat_failure(), xml_no_treatment()));
    CHECK(to_config(origin) == DecisionTree{.node = dt::InfectionOrigin{.imported = no_treatment(),
                                                                        .introduced = treat_failure(),
                                                                        .indigenous = no_treatment()}});

    scnXml::DecisionTree diagnostic;
    diagnostic.setDiagnostic(scnXml::DTDiagnostic(xml_no_treatment(), xml_treat_failure(), "RDT"));
    CHECK(to_config(diagnostic) ==
          DecisionTree{
              .node = dt::Diagnostic{.diagnostic = "RDT", .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::DecisionTree uncomplicated_default;
    uncomplicated_default.setUncomplicated(scnXml::DTUncomplicated(xml_no_treatment(), xml_treat_failure()));
    CHECK(to_config(uncomplicated_default) ==
          DecisionTree{.node =
                           dt::Uncomplicated{.memory = "1", .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::DTUncomplicated with_memory(xml_no_treatment(), xml_treat_failure());
    with_memory.setMemory("3t");
    scnXml::DecisionTree uncomplicated;
    uncomplicated.setUncomplicated(with_memory);
    CHECK(to_config(uncomplicated) ==
          DecisionTree{.node =
                           dt::Uncomplicated{.memory = "3t", .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::DecisionTree severe;
    severe.setSevere(scnXml::DTSevere(xml_treat_failure(), xml_no_treatment()));
    CHECK(to_config(severe) ==
          DecisionTree{.node = dt::Severe{.positive = treat_failure(), .negative = no_treatment()}});

    scnXml::DecisionTree cohort;
    cohort.setCohort(scnXml::DTCohort(xml_no_treatment(), xml_treat_failure(), "cohort1"));
    CHECK(to_config(cohort) ==
          DecisionTree{
              .node = dt::Cohort{.component = "cohort1", .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::Outcome first(0.25);
    first.setNoTreatment(scnXml::DTNoTreatment());
    scnXml::Outcome second(0.75);
    second.setTreatFailure(scnXml::DTTreatFailure());
    scnXml::DTRandom random_node;
    random_node.getOutcome().push_back(first);
    random_node.getOutcome().push_back(second);
    scnXml::DecisionTree random;
    random.setRandom(random_node);
    CHECK(to_config(random) == DecisionTree{.node = dt::Random{.outcomes = {{.p = 0.25, .tree = no_treatment()},
                                                                            {.p = 0.75, .tree = treat_failure()}}}});

    scnXml::Age young(0.0);
    young.setTreatFailure(scnXml::DTTreatFailure());
    scnXml::Age old(5.0);
    old.setNoTreatment(scnXml::DTNoTreatment());
    scnXml::DTAge age_node;
    age_node.getAge().push_back(young);
    age_node.getAge().push_back(old);
    scnXml::DecisionTree age;
    age.setAge(age_node);
    CHECK(to_config(age) == DecisionTree{.node = dt::Age{.groups = {{.lower_bound = 0.0, .tree = treat_failure()},
                                                                    {.lower_bound = 5.0, .tree = no_treatment()}}}});
}

TEST_CASE("an XML multiple node keeps each kind of child in its own list, in order", "[config][xml]") {
    scnXml::DTMultiple multiple;
    multiple.getCaseType().push_back(scnXml::DTCaseType(xml_no_treatment(), xml_treat_failure()));
    multiple.getInfectionOrigin().push_back(
        scnXml::DTInfectionOrigin(xml_no_treatment(), xml_no_treatment(), xml_no_treatment()));
    multiple.getDiagnostic().push_back(scnXml::DTDiagnostic(xml_no_treatment(), xml_no_treatment(), "first"));
    multiple.getDiagnostic().push_back(scnXml::DTDiagnostic(xml_no_treatment(), xml_no_treatment(), "second"));
    multiple.getUncomplicated().push_back(scnXml::DTUncomplicated(xml_no_treatment(), xml_no_treatment()));
    multiple.getSevere().push_back(scnXml::DTSevere(xml_no_treatment(), xml_no_treatment()));
    scnXml::Outcome certain(1.0);
    certain.setNoTreatment(scnXml::DTNoTreatment());
    scnXml::DTRandom random_node;
    random_node.getOutcome().push_back(certain);
    multiple.getRandom().push_back(random_node);
    scnXml::Age all_ages(0.0);
    all_ages.setNoTreatment(scnXml::DTNoTreatment());
    scnXml::DTAge age_node;
    age_node.getAge().push_back(all_ages);
    multiple.getAge().push_back(age_node);
    multiple.getCohort().push_back(scnXml::DTCohort(xml_no_treatment(), xml_no_treatment(), "c"));
    multiple.getTreatPKPD().push_back(scnXml::DTTreatPKPD("s", "d"));
    multiple.getTreatSimple().push_back(scnXml::DTTreatSimple("0t", "1t"));
    multiple.getReport().push_back(scnXml::DTReport());
    multiple.getDeploy().push_back(scnXml::DTDeploy("mda"));
    scnXml::DecisionTree tree;
    tree.setMultiple(multiple);

    const dt::Multiple expected{
        .case_type = {{.first_line = no_treatment(), .second_line = treat_failure()}},
        .infection_origin = {{.imported = no_treatment(), .introduced = no_treatment(), .indigenous = no_treatment()}},
        .diagnostic = {{.diagnostic = "first", .positive = no_treatment(), .negative = no_treatment()},
                       {.diagnostic = "second", .positive = no_treatment(), .negative = no_treatment()}},
        .uncomplicated = {{.memory = "1", .positive = no_treatment(), .negative = no_treatment()}},
        .severe = {{.positive = no_treatment(), .negative = no_treatment()}},
        .random = {{.outcomes = {{.p = 1.0, .tree = no_treatment()}}}},
        .age = {{.groups = {{.lower_bound = 0.0, .tree = no_treatment()}}}},
        .cohort = {{.component = "c", .positive = no_treatment(), .negative = no_treatment()}},
        .treat_pkpd = {{.schedule = "s", .dosage = "d", .delay_h = 0.0}},
        .treat_simple = {{.duration_liver = "0t", .duration_blood = "1t"}},
        .report = {{.output_number = 0}},
        .deploy = {{.component = "mda"}}};
    CHECK(to_config(tree) == DecisionTree{.node = expected});
}

TEST_CASE("a copied config decision tree is deep and equal", "[config]") {
    const DecisionTree original{.node = dt::CaseType{.first_line = no_treatment(), .second_line = treat_failure()}};
    DecisionTree copy = original;
    CHECK(copy == original);
    std::get<dt::CaseType>(copy.node).first_line = treat_failure();
    CHECK(copy != original);
    CHECK(std::get<dt::CaseType>(original.node).first_line == no_treatment());
}

TEST_CASE("XML age-group values translate with their interpolation, if given", "[config][xml]") {
    scnXml::AgeGroupValues values;
    values.getGroup().push_back(scnXml::Group(0.5, 0.0));
    values.getGroup().push_back(scnXml::Group(0.25, 5.0));
    CHECK(OM::io::xml::to_config(values) ==
          OM::config::AgeGroupValues{
              .groups = {{.lower_bound = 0.0, .value = 0.5}, {.lower_bound = 5.0, .value = 0.25}}});

    values.setInterpolation("none");
    CHECK(OM::io::xml::to_config(values).interpolation == std::optional<std::string>("none"));
}
