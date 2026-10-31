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
#include "config/decay_function.h"
#include "config/decision_tree.h"
#include "config/health_system.h"
#include "config/sampled_value.h"
#include "io/xml/age_group_values.h"
#include "io/xml/decay_function.h"
#include "io/xml/decision_tree.h"
#include "io/xml/health_system.h"
#include "io/xml/sampled_value.h"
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

namespace {

using OM::config::AgeGroupValues;

scnXml::AgeGroupValues xml_age_groups(double value) {
    scnXml::AgeGroupValues values;
    values.getGroup().push_back(scnXml::Group(value, 0.0));
    return values;
}

AgeGroupValues age_groups(double value) { return {.groups = {{.lower_bound = 0.0, .value = value}}}; }

scnXml::TreatmentOption xml_treatment(const std::string& stage) {
    scnXml::TreatmentOption option;
    option.getClearInfections().push_back(scnXml::TreatmentOption::ClearInfectionsType("1t", stage));
    return option;
}

OM::config::TreatmentOption treatment(const std::string& stage) {
    return {.clear_infections = {{.timesteps = "1t", .stage = stage}}};
}

}

TEST_CASE("an XML treatment option translates its triggered deployments and clearances", "[config][xml]") {
    scnXml::TreatmentOption option = xml_treatment("blood");
    scnXml::TriggeredDeployments::DeployType defaults;
    defaults.getComponent().push_back(scnXml::Component("a"));
    defaults.getComponent().push_back(scnXml::Component("b"));
    option.getDeploy().push_back(defaults);
    scnXml::TriggeredDeployments::DeployType limited;
    limited.getComponent().push_back(scnXml::Component("c"));
    limited.setMinAge(1.5);
    limited.setMaxAge(10.0);
    limited.setP(0.25);
    option.getDeploy().push_back(limited);

    CHECK(to_config(option) ==
          OM::config::TreatmentOption{
              .deploy = {{.components = {"a", "b"}, .min_age = 0.0, .max_age = std::nullopt, .p = 1.0},
                         {.components = {"c"}, .min_age = 1.5, .max_age = 10.0, .p = 0.25}},
              .clear_infections = {{.timesteps = "1t", .stage = "blood"}}});
}

TEST_CASE("an XML liver-stage drug keeps its optional values optional", "[config][xml]") {
    scnXml::LiverStageDrug drug(scnXml::DoubleValue(0.3), scnXml::DoubleValue(0.8));
    CHECK(to_config(drug) == OM::config::LiverStageDrug{.p_human_cannot_receive = 0.3, .effectiveness_on_use = 0.8});

    drug.setIgnoreCannotReceive(scnXml::BooleanValue(true));
    drug.setPUseUncomplicated(scnXml::DoubleValue(0.5));
    CHECK(to_config(drug) == OM::config::LiverStageDrug{.p_human_cannot_receive = 0.3,
                                                        .ignore_cannot_receive = true,
                                                        .p_use_uncomplicated = 0.5,
                                                        .effectiveness_on_use = 0.8});
}

TEST_CASE("an XML ImmediateOutcomes health system translates field by field", "[config][xml]") {
    scnXml::TreatmentDetails acr(scnXml::DoubleValue(0.9));
    acr.setSP(scnXml::DoubleValue(0.7));
    acr.setACT(scnXml::DoubleValue(0.95));
    scnXml::HSImmediateOutcomes::TreatmentActionsType actions;
    actions.setSP(xml_treatment("blood"));
    actions.setACT(xml_treatment("both"));
    scnXml::HSImmediateOutcomes io(
        scnXml::HSImmediateOutcomes::DrugRegimenType("SP", "ACT", "QN"), acr,
        scnXml::TreatmentDetails(scnXml::DoubleValue(0.8)), scnXml::TreatmentDetails(scnXml::DoubleValue(0.1)), actions,
        scnXml::DoubleValue(0.04), scnXml::DoubleValue(0.01), scnXml::DoubleValue(0.05), scnXml::DoubleValue(0.48));
    scnXml::HealthSystem hs(xml_age_groups(0.1), xml_age_groups(0.02));
    hs.setImmediateOutcomes(io);

    const OM::config::ImmediateOutcomes expected{
        .drug_regimen = {.first_line = "SP", .second_line = "ACT", .inpatient = "QN"},
        .initial_acr = {.sp = 0.7, .act = 0.95, .self_treatment = 0.9},
        .compliance = {.self_treatment = 0.8},
        .non_compliers_effective = {.self_treatment = 0.1},
        .treatment_actions = {.sp = treatment("blood"), .act = treatment("both")},
        .p_seek_official_care_uncomplicated1 = 0.04,
        .p_self_treat_uncomplicated = 0.01,
        .p_seek_official_care_uncomplicated2 = 0.05,
        .p_seek_official_care_severe = 0.48,
        .liver_stage_drug = std::nullopt,
        .use_diagnostic_uc = false};
    CHECK(to_config(hs) == OM::config::HealthSystem{
                               .model = expected, .cfr = age_groups(0.1), .p_sequelae_inpatient = age_groups(0.02)});
}

TEST_CASE("an XML DecisionTree5Day health system translates its trees and severe treatment", "[config][xml]") {
    scnXml::HSDT5Day dt5(scnXml::DoubleValue(0.04), scnXml::DoubleValue(0.01), scnXml::DoubleValue(0.05),
                         scnXml::DoubleValue(0.48), xml_no_treatment(), xml_treat_failure(), scnXml::DoubleValue(0.99),
                         xml_treatment("liver"));
    dt5.setLiverStageDrug(scnXml::LiverStageDrug(scnXml::DoubleValue(0.3), scnXml::DoubleValue(0.8)));
    scnXml::HealthSystem hs(xml_age_groups(0.1), xml_age_groups(0.02));
    hs.setDecisionTree5Day(dt5);

    const OM::config::DecisionTree5Day expected{
        .p_seek_official_care_uncomplicated1 = 0.04,
        .p_self_treat_uncomplicated = 0.01,
        .p_seek_official_care_uncomplicated2 = 0.05,
        .p_seek_official_care_severe = 0.48,
        .liver_stage_drug = OM::config::LiverStageDrug{.p_human_cannot_receive = 0.3, .effectiveness_on_use = 0.8},
        .tree_uc_official = no_treatment(),
        .tree_uc_self_treat = treat_failure(),
        .cure_rate_severe = 0.99,
        .treatment_severe = treatment("liver")};
    CHECK(to_config(hs) == OM::config::HealthSystem{
                               .model = expected, .cfr = age_groups(0.1), .p_sequelae_inpatient = age_groups(0.02)});
}

TEST_CASE("an XML EventScheduler health system translates its outcomes and non-malaria fevers", "[config][xml]") {
    scnXml::ClinicalOutcomes outcomes(3, 3, 5, 6);
    outcomes.getDailyPrImmUCTS().push_back(0.25);
    outcomes.getDailyPrImmUCTS().push_back(0.75);
    scnXml::HSEventScheduler es(xml_no_treatment(), xml_treat_failure(), outcomes);
    scnXml::HealthSystem hs(xml_age_groups(0.1), xml_age_groups(0.02));
    hs.setEventScheduler(es);

    OM::config::EventScheduler expected{.uncomplicated = no_treatment(),
                                        .complicated = treat_failure(),
                                        .clinical_outcomes = {.max_uc_seeking_memory = 3,
                                                              .uncomplicated_case_duration = 3,
                                                              .complicated_case_duration = 5,
                                                              .complicated_risk_duration = 6,
                                                              .daily_pr_imm_ucts = {0.25, 0.75}}};
    CHECK(to_config(hs) == OM::config::HealthSystem{
                               .model = expected, .cfr = age_groups(0.1), .p_sequelae_inpatient = age_groups(0.02)});

    hs.getEventScheduler().get().setNonMalariaFevers(
        scnXml::HSESNMF(0.6, 0.2, 1.5, 3.0, 0.9, xml_age_groups(0.01), 0.95));
    expected.non_malaria_fevers = OM::config::EventSchedulerNmf{.pr_treatment = 0.6,
                                                                .effect_negative_test = 0.2,
                                                                .effect_positive_test = 1.5,
                                                                .effect_need = 3.0,
                                                                .effect_informal = 0.9,
                                                                .cfr = age_groups(0.01),
                                                                .treatment_efficacy = 0.95};
    CHECK(std::get<OM::config::EventScheduler>(to_config(hs).model) == expected);
}

TEST_CASE("XML model/clinical translates with its optional parts", "[config][xml]") {
    scnXml::Clinical clinical("5d");
    CHECK(to_config(clinical) == OM::config::Clinical{.health_system_memory = "5d"});

    clinical.setNeonatalMortality(scnXml::Clinical::NeonatalMortalityType("RDT"));
    scnXml::Clinical::NonMalariaFeversType nmf(xml_age_groups(0.5));
    nmf.setPrNeedTreatmentMF(xml_age_groups(0.25));
    clinical.setNonMalariaFevers(nmf);
    CHECK(to_config(clinical) == OM::config::Clinical{.health_system_memory = "5d",
                                                      .neonatal_mortality_diagnostic = "RDT",
                                                      .non_malaria_fevers = OM::config::ClinicalNmf{
                                                          .incidence = age_groups(0.5),
                                                          .pr_need_treatment_nmf = std::nullopt,
                                                          .pr_need_treatment_mf = age_groups(0.25)}});
}

TEST_CASE("an XML decay function translates with the schema defaults", "[config][xml]") {
    CHECK(to_config(scnXml::DecayFunction("exponential")) == OM::config::DecayFunction{.function = "exponential"});

    scnXml::DecayFunction weibull("weibull");
    weibull.setL("2.5y");
    weibull.setK(0.7);
    weibull.setCV(0.3);
    weibull.setIncreasing(true);
    weibull.setInitialEfficacy(0.9);
    CHECK(to_config(weibull) ==
          OM::config::DecayFunction{
              .function = "weibull", .l = "2.5y", .k = 0.7, .cv = 0.3, .increasing = true, .initial_efficacy = 0.9});
}

TEST_CASE("an XML decay function translates its Emax parameters and nested functions in order", "[config][xml]") {
    scnXml::DecayFunction linear("linear");
    linear.setL("10");
    scnXml::DecayFunction plus("plus");
    plus.getDecay().push_back(linear);
    plus.getDecay().push_back(scnXml::DecayFunction("constant"));
    scnXml::DecayFunction emax("emax");
    emax.setEmax(0.8);
    emax.setIC50(1.5);
    emax.setSlope(2.0);
    emax.setInitialConcentration(3.0);
    emax.getDecay().push_back(plus);

    const OM::config::DecayFunction expected{
        .function = "emax",
        .initial_concentration = 3.0,
        .emax = 0.8,
        .slope = 2.0,
        .ic50 = 1.5,
        .decay = {{.function = "plus", .decay = {{.function = "linear", .l = "10"}, {.function = "constant"}}}},
    };
    CHECK(to_config(emax) == expected);
}

TEST_CASE("XML sampled values translate with their optional attributes", "[config][xml]") {
    CHECK(to_config(scnXml::SampledValueCV()) == OM::config::SampledValueCV{});

    scnXml::SampledValueCV gamma;
    gamma.setDistr("gamma");
    gamma.setVariance(2.0);
    gamma.setTruncate(25.0);
    CHECK(to_config(gamma) == OM::config::SampledValueCV{.distr = "gamma", .variance = 2.0, .truncate = 25.0});

    scnXml::SampledValueLN lognormal(7.1);
    lognormal.setDistr("lognormal");
    lognormal.setCV(0.3);
    OM::config::SampledValueLN expected;
    expected.distr = "lognormal";
    expected.cv = 0.3;
    expected.mean = 7.1;
    CHECK(to_config(lognormal) == expected);

    CHECK(to_config(scnXml::BetaMeanSample(0.95, 0.01)) == OM::config::BetaMeanSample{.mean = 0.95, .variance = 0.01});
}
