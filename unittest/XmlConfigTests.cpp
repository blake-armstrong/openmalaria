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

#include "core/config/age_group_values.h"
#include "core/config/decay_function.h"
#include "core/config/decision_tree.h"
#include "core/config/demography.h"
#include "core/config/entomology.h"
#include "core/config/health_system.h"
#include "core/config/interventions.h"
#include "core/config/model_setup.h"
#include "core/config/monitoring.h"
#include "core/config/pharmacology.h"
#include "core/config/sampled_value.h"
#include "core/config/scenario.h"
#include "core/config/vector_intervention.h"
#include "core/config/within_host.h"
#include "io/xml/age_group_values.h"
#include "io/xml/decay_function.h"
#include "io/xml/decision_tree.h"
#include "io/xml/demography.h"
#include "io/xml/entomology.h"
#include "io/xml/health_system.h"
#include "io/xml/interventions.h"
#include "io/xml/model_setup.h"
#include "io/xml/monitoring.h"
#include "io/xml/pharmacology.h"
#include "io/xml/sampled_value.h"
#include "io/xml/scenario.h"
#include "io/xml/vector_intervention.h"
#include "io/xml/within_host.h"
#include "schema/demography.h"
#include "schema/entomology.h"
#include "schema/healthSystem.h"
#include "schema/interventions.h"
#include "schema/monitoring.h"
#include "schema/pharmacology.h"
#include "schema/scenario.h"
#include "schema/util.h"
#include "log_capture.h"
#include "time_values.h"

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

scnXml::Mosq xml_mosq() {
    return {scnXml::IntValue(3),
            scnXml::IntValue(11),
            scnXml::DoubleValue(0.313),
            scnXml::DoubleValue(0.33),
            scnXml::DoubleValue(0.623),
            scnXml::SampledValueCV(),
            scnXml::BetaMeanSample(0.95, 0.01),
            scnXml::BetaMeanSample(0.9, 0.02),
            scnXml::BetaMeanSample(0.99, 0.03),
            scnXml::DoubleValue(0.88),
            scnXml::DoubleValue(0.939)};
}

OM::config::Mosq mosq() {
    return {
        .rest_duration = 3,
        .extrinsic_incubation_period = 11,
        .laid_eggs_same_day_proportion = 0.313,
        .seeking_duration = 0.33,
        .survival_feeding_cycle_probability = 0.623,
        .prob_biting = {.mean = 0.95, .variance = 0.01},
        .prob_find_rest_site = {.mean = 0.9, .variance = 0.02},
        .prob_resting = {.mean = 0.99, .variance = 0.03},
        .prob_ovipositing = 0.88,
        .human_blood_index = 0.939,
    };
}

scnXml::AnophelesParams xml_anopheles(const std::string& name, const scnXml::Seasonality& seasonality) {
    return {seasonality, xml_mosq(), name};
}

scnXml::Seasonality xml_daily(const std::vector<double>& values) {
    scnXml::DailyValues daily;
    for (double value : values)
        daily.getValue().push_back(value);
    scnXml::Seasonality seasonality("EIR");
    seasonality.setDailyValues(daily);
    return seasonality;
}

}

TEST_CASE("an empty XML decision tree translates to the empty alternative", "[config][xml]") {
    CHECK(to_config(scnXml::DecisionTree(), QuietLoad) == DecisionTree{});
}

TEST_CASE("XML decision tree actions translate to config actions", "[config][xml]") {
    CHECK(to_config(xml_no_treatment(), QuietLoad) == no_treatment());
    CHECK(to_config(xml_treat_failure(), QuietLoad) == treat_failure());

    scnXml::DecisionTree reports;
    reports.getReport().push_back(scnXml::DTReport());
    scnXml::DTReport numbered;
    numbered.setOutputNumber(7);
    reports.getReport().push_back(numbered);
    CHECK(to_config(reports, QuietLoad) == DecisionTree{.node = std::vector<dt::Report>{{}, {.output_number = 7}}});

    scnXml::DecisionTree pkpd;
    pkpd.getTreatPKPD().push_back(scnXml::DTTreatPKPD("sched1", "dosage1"));
    scnXml::DTTreatPKPD delayed("sched2", "dosage2");
    delayed.setDelay_h(12.5);
    pkpd.getTreatPKPD().push_back(delayed);
    CHECK(
        to_config(pkpd, QuietLoad) ==
        DecisionTree{.node = std::vector<dt::TreatPkpd>{{.schedule = "sched1", .dosage = "dosage1", .delay_h = 0.0},
                                                        {.schedule = "sched2", .dosage = "dosage2", .delay_h = 12.5}}});

    scnXml::DecisionTree simple;
    simple.getTreatSimple().push_back(scnXml::DTTreatSimple("15d", "-1t"));
    CHECK(to_config(simple, QuietLoad) ==
          DecisionTree{
              .node = std::vector<dt::TreatSimple>{{.duration_liver = in_days(15), .duration_blood = in_steps(-1)}}});

    scnXml::DecisionTree deploy;
    deploy.getDeploy().push_back(scnXml::DTDeploy("mda"));
    deploy.getDeploy().push_back(scnXml::DTDeploy("vaccine"));
    CHECK(to_config(deploy, QuietLoad) ==
          DecisionTree{.node = std::vector<dt::Deploy>{{.component = "mda"}, {.component = "vaccine"}}});
}

TEST_CASE("XML decision tree branches translate with their children in place", "[config][xml]") {
    scnXml::DecisionTree case_type;
    case_type.setCaseType(scnXml::DTCaseType(xml_no_treatment(), xml_treat_failure()));
    CHECK(to_config(case_type, QuietLoad) ==
          DecisionTree{.node = dt::CaseType{.first_line = no_treatment(), .second_line = treat_failure()}});

    scnXml::DecisionTree origin;
    origin.setInfectionOrigin(scnXml::DTInfectionOrigin(xml_no_treatment(), xml_treat_failure(), xml_no_treatment()));
    CHECK(to_config(origin, QuietLoad) == DecisionTree{.node = dt::InfectionOrigin{.imported = no_treatment(),
                                                                                   .introduced = treat_failure(),
                                                                                   .indigenous = no_treatment()}});

    scnXml::DecisionTree diagnostic;
    diagnostic.setDiagnostic(scnXml::DTDiagnostic(xml_no_treatment(), xml_treat_failure(), "RDT"));
    CHECK(to_config(diagnostic, QuietLoad) ==
          DecisionTree{
              .node = dt::Diagnostic{.diagnostic = "RDT", .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::DecisionTree uncomplicated_default;
    uncomplicated_default.setUncomplicated(scnXml::DTUncomplicated(xml_no_treatment(), xml_treat_failure()));
    CHECK(to_config(uncomplicated_default, QuietLoad) ==
          DecisionTree{.node = dt::Uncomplicated{
                           .memory = in_steps(1), .positive = no_treatment(), .negative = treat_failure()}});

    scnXml::DTUncomplicated with_memory(xml_no_treatment(), xml_treat_failure());
    with_memory.setMemory("3t");
    scnXml::DecisionTree uncomplicated;
    uncomplicated.setUncomplicated(with_memory);
    CHECK(to_config(uncomplicated, QuietLoad) == DecisionTree{.node = dt::Uncomplicated{.memory = in_steps(3),
                                                                                        .positive = no_treatment(),
                                                                                        .negative = treat_failure()}});

    scnXml::DecisionTree severe;
    severe.setSevere(scnXml::DTSevere(xml_treat_failure(), xml_no_treatment()));
    CHECK(to_config(severe, QuietLoad) ==
          DecisionTree{.node = dt::Severe{.positive = treat_failure(), .negative = no_treatment()}});

    scnXml::DecisionTree cohort;
    cohort.setCohort(scnXml::DTCohort(xml_no_treatment(), xml_treat_failure(), "cohort1"));
    CHECK(to_config(cohort, QuietLoad) ==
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
    CHECK(to_config(random, QuietLoad) ==
          DecisionTree{.node = dt::Random{
                           .outcomes = {{.p = 0.25, .tree = no_treatment()}, {.p = 0.75, .tree = treat_failure()}}}});

    scnXml::Age young(0.0);
    young.setTreatFailure(scnXml::DTTreatFailure());
    scnXml::Age old(5.0);
    old.setNoTreatment(scnXml::DTNoTreatment());
    scnXml::DTAge age_node;
    age_node.getAge().push_back(young);
    age_node.getAge().push_back(old);
    scnXml::DecisionTree age;
    age.setAge(age_node);
    CHECK(to_config(age, QuietLoad) ==
          DecisionTree{.node = dt::Age{.groups = {{.lower_bound = 0.0, .tree = treat_failure()},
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
        .uncomplicated = {{.memory = in_steps(1), .positive = no_treatment(), .negative = no_treatment()}},
        .severe = {{.positive = no_treatment(), .negative = no_treatment()}},
        .random = {{.outcomes = {{.p = 1.0, .tree = no_treatment()}}}},
        .age = {{.groups = {{.lower_bound = 0.0, .tree = no_treatment()}}}},
        .cohort = {{.component = "c", .positive = no_treatment(), .negative = no_treatment()}},
        .treat_pkpd = {{.schedule = "s", .dosage = "d", .delay_h = 0.0}},
        .treat_simple = {{.duration_liver = in_steps(0), .duration_blood = in_steps(1)}},
        .report = {dt::Report{}},
        .deploy = {{.component = "mda"}}};
    CHECK(to_config(tree, QuietLoad) == DecisionTree{.node = expected});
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
    return {.clear_infections = {{.timesteps = in_steps(1), .stage = stage}}};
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

    CHECK(to_config(option, QuietLoad) ==
          OM::config::TreatmentOption{
              .deploy = {{.components = {"a", "b"}, .min_age = 0.0, .max_age = std::nullopt, .p = 1.0},
                         {.components = {"c"}, .min_age = 1.5, .max_age = 10.0, .p = 0.25}},
              .clear_infections = {{.timesteps = in_steps(1), .stage = "blood"}}});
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
    CHECK(to_config(hs, QuietLoad) == OM::config::HealthSystem{.model = expected,
                                                               .cfr = age_groups(0.1),
                                                               .p_sequelae_inpatient = age_groups(0.02)});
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
    CHECK(to_config(hs, QuietLoad) == OM::config::HealthSystem{.model = expected,
                                                               .cfr = age_groups(0.1),
                                                               .p_sequelae_inpatient = age_groups(0.02)});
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
    CHECK(to_config(hs, QuietLoad) == OM::config::HealthSystem{.model = expected,
                                                               .cfr = age_groups(0.1),
                                                               .p_sequelae_inpatient = age_groups(0.02)});

    hs.getEventScheduler().get().setNonMalariaFevers(
        scnXml::HSESNMF(0.6, 0.2, 1.5, 3.0, 0.9, xml_age_groups(0.01), 0.95));
    expected.non_malaria_fevers = OM::config::EventSchedulerNmf{.pr_treatment = 0.6,
                                                                .effect_negative_test = 0.2,
                                                                .effect_positive_test = 1.5,
                                                                .effect_need = 3.0,
                                                                .effect_informal = 0.9,
                                                                .cfr = age_groups(0.01),
                                                                .treatment_efficacy = 0.95};
    CHECK(std::get<OM::config::EventScheduler>(to_config(hs, QuietLoad).model) == expected);
}

TEST_CASE("XML model/clinical translates with its optional parts", "[config][xml]") {
    scnXml::Clinical clinical("5d");
    CHECK(to_config(clinical, QuietLoad) == OM::config::Clinical{.health_system_memory = in_days(5)});

    clinical.setNeonatalMortality(scnXml::Clinical::NeonatalMortalityType("RDT"));
    scnXml::Clinical::NonMalariaFeversType nmf(xml_age_groups(0.5));
    nmf.setPrNeedTreatmentMF(xml_age_groups(0.25));
    clinical.setNonMalariaFevers(nmf);
    CHECK(to_config(clinical, QuietLoad) == OM::config::Clinical{.health_system_memory = in_days(5),
                                                                 .neonatal_mortality_diagnostic = "RDT",
                                                                 .non_malaria_fevers = OM::config::ClinicalNmf{
                                                                     .incidence = age_groups(0.5),
                                                                     .pr_need_treatment_nmf = std::nullopt,
                                                                     .pr_need_treatment_mf = age_groups(0.25)}});
}

TEST_CASE("an XML decay function translates with the schema defaults", "[config][xml]") {
    CHECK(to_config(scnXml::DecayFunction("exponential"), QuietLoad) ==
          OM::config::DecayFunction{.function = "exponential"});

    scnXml::DecayFunction weibull("weibull");
    weibull.setL("2.5y");
    weibull.setK(0.7);
    weibull.setCV(0.3);
    weibull.setIncreasing(true);
    weibull.setInitialEfficacy(0.9);
    CHECK(to_config(weibull, QuietLoad) == OM::config::DecayFunction{.function = "weibull",
                                                                     .l = in_years(2.5),
                                                                     .k = 0.7,
                                                                     .cv = 0.3,
                                                                     .increasing = true,
                                                                     .initial_efficacy = 0.9});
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
        .decay = {{.function = "plus", .decay = {{.function = "linear", .l = in_years(10)}, {.function = "constant"}}}},
    };
    CHECK(to_config(emax, QuietLoad) == expected);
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

    CHECK(to_config(scnXml::SampledValueN(0.5)) == OM::config::SampledValueN{.mean = 0.5});
    scnXml::SampledValueN normal(0.7);
    normal.setDistr("normal");
    normal.setSD(0.1);
    CHECK(to_config(normal) == OM::config::SampledValueN{.mean = 0.7, .distr = "normal", .sd = 0.1});

    CHECK(to_config(scnXml::BetaMeanSample(0.95, 0.01)) == OM::config::BetaMeanSample{.mean = 0.95, .variance = 0.01});
}

TEST_CASE("an XML mosquito translates field by field with the schema default threshold", "[config][xml]") {
    CHECK(to_config(xml_mosq()) == mosq());

    scnXml::Mosq with_threshold = xml_mosq();
    with_threshold.setMinInfectedThreshold(0.001);
    OM::config::Mosq expected = mosq();
    expected.min_infected_threshold = 0.001;
    CHECK(to_config(with_threshold) == expected);
}

TEST_CASE("XML seasonality translates each alternative with its optional attributes", "[config][xml]") {
    scnXml::FourierSeries fourier;
    fourier.getCoeffic().push_back(scnXml::Coeffic(0.1, 0.2));
    fourier.getCoeffic().push_back(scnXml::Coeffic(-0.3, 0.4));
    fourier.setEIRRotateAngle(1.5);
    scnXml::Seasonality fourier_seasonality("EIR");
    fourier_seasonality.setAnnualEIR(24.8);
    fourier_seasonality.setFourierSeries(fourier);
    CHECK(to_config(xml_anopheles("a", fourier_seasonality)).seasonality ==
          OM::config::Seasonality{
              .input = "EIR",
              .annual_eir = 24.8,
              .values = OM::config::FourierSeries{.coeffic = {{.a = 0.1, .b = 0.2}, {.a = -0.3, .b = 0.4}},
                                                  .eir_rotate_angle = 1.5},
          });

    scnXml::MonthlyValues monthly("none");
    for (int month = 1; month <= 12; ++month)
        monthly.getValue().push_back(month);
    scnXml::Seasonality monthly_seasonality("EIR");
    monthly_seasonality.setMonthlyValues(monthly);
    OM::config::MonthlyValues expected_monthly{.smoothing = "none"};
    for (int month = 1; month <= 12; ++month)
        expected_monthly.values.push_back(month);
    CHECK(to_config(xml_anopheles("a", monthly_seasonality)).seasonality ==
          OM::config::Seasonality{.input = "EIR", .values = expected_monthly});

    CHECK(to_config(xml_anopheles("a", xml_daily({0.5, 0.25, 2.0}))).seasonality ==
          OM::config::Seasonality{.input = "EIR", .values = OM::config::DailyValues{.values = {0.5, 0.25, 2.0}}});
}

TEST_CASE("an XML anopheles keeps its non-human hosts in order and its simpleMPD if given", "[config][xml]") {
    scnXml::AnophelesParams anopheles = xml_anopheles("gambiae", xml_daily({1.0}));
    const OM::config::AnophelesParams plain = to_config(anopheles);
    CHECK(plain.mosquito == "gambiae");
    CHECK(plain.mosq == mosq());
    CHECK_FALSE(plain.simple_mpd.has_value());
    CHECK(plain.non_human_hosts.empty());

    anopheles.setSimpleMPD(scnXml::SimpleMPD(scnXml::IntValue(11), scnXml::DoubleValue(0.6), scnXml::DoubleValue(50)));
    scnXml::NonHumanHosts cattle(scnXml::DoubleValue(1.0), scnXml::DoubleValue(0.95), scnXml::DoubleValue(0.9),
                                 scnXml::DoubleValue(0.99), "cattle");
    scnXml::NonHumanHosts goats(scnXml::DoubleValue(0.5), scnXml::DoubleValue(0.8), scnXml::DoubleValue(0.7),
                                scnXml::DoubleValue(0.6), "goats");
    goats.setHostFecundityFactor(scnXml::DoubleValue(1.5));
    anopheles.getNonHumanHosts().push_back(cattle);
    anopheles.getNonHumanHosts().push_back(goats);

    const OM::config::AnophelesParams full = to_config(anopheles);
    CHECK(full.simple_mpd == OM::config::SimpleMpd{.development_duration = 11,
                                                   .development_survival = 0.6,
                                                   .female_eggs_laid_by_oviposit = 50});
    CHECK(full.non_human_hosts == std::vector<OM::config::NonHumanHost>{
                                      {.name = "cattle",
                                       .mosq_relative_ento_availability = 1.0,
                                       .mosq_prob_biting = 0.95,
                                       .mosq_prob_find_rest_site = 0.9,
                                       .mosq_prob_resting = 0.99},
                                      {.name = "goats",
                                       .mosq_relative_ento_availability = 0.5,
                                       .mosq_prob_biting = 0.8,
                                       .mosq_prob_find_rest_site = 0.7,
                                       .mosq_prob_resting = 0.6,
                                       .host_fecundity_factor = 1.5},
                                  });
}

TEST_CASE("XML entomology translates its vector species in order, or the non-vector EIR", "[config][xml]") {
    scnXml::NonVector non_vector(10);
    non_vector.getEIRDaily().push_back(scnXml::EIRDaily(0.5));
    non_vector.getEIRDaily().push_back(scnXml::EIRDaily(1.5));
    scnXml::Entomology forced("forced", "forced");
    forced.setNonVector(non_vector);
    CHECK(to_config(forced) ==
          OM::config::Entomology{.mode = "forced",
                                 .data = OM::config::NonVector{.eip_duration = 10, .eir_daily = {0.5, 1.5}}});

    scnXml::Vector vector;
    vector.getAnopheles().push_back(xml_anopheles("second", xml_daily({1.0})));
    vector.getAnopheles().push_back(xml_anopheles("first", xml_daily({2.0})));
    scnXml::Entomology dynamic("dynamic", "dynamic");
    dynamic.setScaledAnnualEIR(16.0);
    dynamic.setVector(vector);
    const OM::config::Entomology translated = to_config(dynamic);
    CHECK(translated.mode == "dynamic");
    CHECK(translated.scaled_annual_eir == 16.0);
    const auto* species = std::get_if<OM::config::Vector>(&translated.data);
    REQUIRE(species != nullptr);
    REQUIRE(species->anopheles.size() == 2);
    CHECK(species->anopheles[0].mosquito == "second");
    CHECK(species->anopheles[1].mosquito == "first");
}

TEST_CASE("an XML vector-population intervention keeps only the effects given", "[config][xml]") {
    scnXml::VectorSpeciesIntervention gambiae("gambiae");
    gambiae.setEmergenceReduction(scnXml::EmergenceReduction(scnXml::DecayFunction("step"), 0.6));
    gambiae.setProbAdditionalDeathSugarFeeding(
        scnXml::ProbAdditionalDeathSugarFeeding(scnXml::DecayFunction("constant"), 0.3));
    scnXml::VectorSpeciesIntervention funestus("funestus");
    funestus.setSeekingDeathRateIncrease(scnXml::SeekingDeathRateIncrease(scnXml::DecayFunction("linear"), 0.5));
    funestus.setProbDeathOvipositing(scnXml::ProbDeathOvipositing(scnXml::DecayFunction("exponential"), 0.8));
    scnXml::Description description;
    description.getAnopheles().push_back(gambiae);
    description.getAnopheles().push_back(funestus);

    CHECK(to_config(scnXml::VectorIntervention(description, "larviciding"), QuietLoad) ==
          OM::config::VectorIntervention{
              .name = "larviciding",
              .anopheles = {{.mosquito = "gambiae",
                             .emergence_reduction =
                                 OM::config::VectorEffect{.initial = 0.6, .decay = {.function = "step"}},
                             .prob_additional_death_sugar_feeding =
                                 OM::config::VectorEffect{.initial = 0.3, .decay = {.function = "constant"}}},
                            {.mosquito = "funestus",
                             .seeking_death_rate_increase =
                                 OM::config::VectorEffect{.initial = 0.5, .decay = {.function = "linear"}},
                             .prob_death_ovipositing =
                                 OM::config::VectorEffect{.initial = 0.8, .decay = {.function = "exponential"}}}},
          });
}

TEST_CASE("an XML vector trap keeps its species in order and its name only if given", "[config][xml]") {
    scnXml::VectorTrap trap;
    trap.getDescription().push_back(
        scnXml::Description1(scnXml::DoubleValue(1.0), scnXml::DecayFunction("constant"), "gambiae"));
    trap.getDescription().push_back(
        scnXml::Description1(scnXml::DoubleValue(0.5), scnXml::DecayFunction("linear"), "funestus"));
    const OM::config::VectorTrap expected{
        .description =
            {{.mosquito = "gambiae", .relative_availability = 1.0, .decay_of_availability = {.function = "constant"}},
             {.mosquito = "funestus", .relative_availability = 0.5, .decay_of_availability = {.function = "linear"}}},
    };
    CHECK(to_config(trap, QuietLoad) == expected);

    trap.setName("baited traps");
    OM::config::VectorTrap named = expected;
    named.name = "baited traps";
    CHECK(to_config(trap, QuietLoad) == named);
}

namespace {

OM::config::SampledValueLN lognormal_mean(double mean) {
    OM::config::SampledValueLN value;
    value.mean = mean;
    return value;
}

scnXml::PKPDDrug xml_drug(const char* abbrev, const scnXml::PK& pk, double ic50) {
    scnXml::PD pd;
    pd.getPhenotype().push_back(scnXml::Phenotype(3.45, scnXml::SampledValueLN(ic50), 1.6));
    return {pd, pk, abbrev};
}

}

TEST_CASE("an XML drug's PK keeps the half-life or rate form and only the parts given", "[config][xml]") {
    scnXml::PK half_life(0.00036, scnXml::SampledValueLN(300));
    half_life.setHalf_life(30.006);
    const OM::config::pkpd::Drug cq = to_config(xml_drug("CQ", half_life, 0.02));
    CHECK(cq.abbrev == "CQ");
    CHECK(cq.pk == OM::config::pkpd::Pk{
                       .negligible_concentration = 0.00036, .half_life = 30.006, .vol_dist = lognormal_mean(300)});

    scnXml::PK compartments(0.005, scnXml::SampledValueLN(57.5625));
    compartments.setK(scnXml::SampledValueLN(16.3));
    compartments.setM_exponent(1.0);
    compartments.setK_a(scnXml::SampledValueLN(3.48));
    compartments.setCompartment2(scnXml::Compartment2(scnXml::SampledValueLN(1.85), scnXml::SampledValueLN(1.15)));
    compartments.setCompartment3(scnXml::Compartment3(scnXml::SampledValueLN(0.9), scnXml::SampledValueLN(0.08)));
    CHECK(to_config(xml_drug("PPQ3", compartments, 0.02)).pk ==
          OM::config::pkpd::Pk{
              .negligible_concentration = 0.005,
              .k = lognormal_mean(16.3),
              .m_exponent = 1.0,
              .k_a = lognormal_mean(3.48),
              .vol_dist = lognormal_mean(57.5625),
              .compartment2 = OM::config::pkpd::Compartment2{.k12 = lognormal_mean(1.85), .k21 = lognormal_mean(1.15)},
              .compartment3 = OM::config::pkpd::Compartment3{.k13 = lognormal_mean(0.9), .k31 = lognormal_mean(0.08)},
          });

    scnXml::PK conversion(1e-45, scnXml::SampledValueLN(7.1));
    conversion.setK(scnXml::SampledValueLN(0));
    conversion.setM_exponent(0.0);
    conversion.setK_a(scnXml::SampledValueLN(252));
    conversion.setConversion(scnXml::Conversion("DHA", scnXml::SampledValueLN(30.96), 0.741155, 0.5));
    CHECK(to_config(xml_drug("AS", conversion, 0.0016)).pk.conversion ==
          OM::config::pkpd::Conversion{
              .metabolite = "DHA", .rate = lognormal_mean(30.96), .mol_ratio = 0.741155, .ic50_log_correlation = 0.5});
}

TEST_CASE("an XML drug keeps its phenotypes in order, with a name only if given", "[config][xml]") {
    scnXml::Phenotype sensitive(3.45, scnXml::SampledValueLN(0.02), 1.6);
    sensitive.setName("sensitive");
    sensitive.getRestriction().push_back(scnXml::Restriction("mdr", "sensitive"));
    sensitive.getRestriction().push_back(scnXml::Restriction("hrp2", "present"));
    scnXml::Phenotype unnamed(2.5, scnXml::SampledValueLN(0.2), 4.0);
    unnamed.getRestriction().push_back(scnXml::Restriction("mdr", "resistant"));
    scnXml::PD pd;
    pd.getPhenotype().push_back(sensitive);
    pd.getPhenotype().push_back(unnamed);
    scnXml::PK pk(0.00036, scnXml::SampledValueLN(300));
    pk.setHalf_life(30.006);

    CHECK(to_config(scnXml::PKPDDrug(pd, pk, "CQ")).pd ==
          std::vector<OM::config::pkpd::Phenotype>{
              {.name = "sensitive",
               .restrictions = {{.on_locus = "mdr", .to_allele = "sensitive"},
                                {.on_locus = "hrp2", .to_allele = "present"}},
               .max_killing_rate = 3.45,
               .ic50 = lognormal_mean(0.02),
               .slope = 1.6},
              {.restrictions = {{.on_locus = "mdr", .to_allele = "resistant"}},
               .max_killing_rate = 2.5,
               .ic50 = lognormal_mean(0.2),
               .slope = 4.0},
          });
}

TEST_CASE("XML pharmacology keeps its drugs, schedules and each dosage form in order", "[config][xml]") {
    scnXml::PK pk(0.00036, scnXml::SampledValueLN(300));
    pk.setHalf_life(30.006);
    scnXml::Drugs drugs;
    drugs.getDrug().push_back(xml_drug("CQ", pk, 0.02));
    drugs.getDrug().push_back(xml_drug("MQ", pk, 0.027));

    scnXml::PKPDSchedule three_dose("CQ_3_dose");
    three_dose.getMedicate().push_back(scnXml::PKPDMedication("CQ", 10, 0));
    three_dose.getMedicate().push_back(scnXml::PKPDMedication("MQ", 5, 12));
    scnXml::PKPDDosages by_age("age");
    by_age.getAge().push_back(scnXml::PKPDDosageRange(0, 1));
    by_age.getAge().push_back(scnXml::PKPDDosageRange(5, 5));
    scnXml::PKPDDosages by_mass("mass");
    by_mass.getBodymass().push_back(scnXml::PKPDDosageRange(0, 5));
    by_mass.getBodymass().push_back(scnXml::PKPDDosageRange(10, 20));
    scnXml::PKPDDosages per_kg("per_kg");
    per_kg.setMultiply(scnXml::Multiply("kg"));
    scnXml::Treatments treatments;
    treatments.getSchedule().push_back(three_dose);
    treatments.getSchedule().push_back(scnXml::PKPDSchedule("empty"));
    treatments.getDosages().push_back(by_age);
    treatments.getDosages().push_back(by_mass);
    treatments.getDosages().push_back(per_kg);

    const OM::config::Pharmacology pharmacology = to_config(scnXml::Pharmacology(treatments, drugs));
    REQUIRE(pharmacology.drugs.size() == 2);
    CHECK(pharmacology.drugs[0].abbrev == "CQ");
    CHECK(pharmacology.drugs[1].abbrev == "MQ");
    CHECK(pharmacology.drugs[1].pd[0].ic50 == lognormal_mean(0.027));
    CHECK(pharmacology.schedules ==
          std::vector<OM::config::pkpd::Schedule>{
              {.name = "CQ_3_dose",
               .medicate = {{.drug = "CQ", .mg = 10, .hour = 0}, {.drug = "MQ", .mg = 5, .hour = 12}}},
              {.name = "empty"},
          });
    CHECK(pharmacology.dosages ==
          std::vector<OM::config::pkpd::Dosages>{
              {.name = "age", .age = {{.lowerbound = 0, .dose_mult = 1}, {.lowerbound = 5, .dose_mult = 5}}},
              {.name = "mass", .bodymass = {{.lowerbound = 0, .dose_mult = 5}, {.lowerbound = 10, .dose_mult = 20}}},
              {.name = "per_kg", .multiply_by = "kg"},
          });
}

TEST_CASE("XML diagnostics keep their order, test, units only if given and mechanism", "[config][xml]") {
    scnXml::Diagnostic microscopy("microscopy");
    microscopy.setDeterministic(scnXml::Deterministic(40));
    microscopy.setUnits("Garki");
    scnXml::Diagnostic rdt("RDT");
    rdt.setStochastic(scnXml::Stochastic(50, 0.942));
    rdt.setMechanism("HRP2");
    scnXml::Diagnostics diagnostics;
    diagnostics.getDiagnostic().push_back(microscopy);
    diagnostics.getDiagnostic().push_back(rdt);

    CHECK(to_config(diagnostics) == std::vector<OM::config::Diagnostic>{
                                        {.name = "microscopy",
                                         .units = "Garki",
                                         .mechanism = "Other",
                                         .test = OM::config::DeterministicDiagnostic{.min_density = 40}},
                                        {.name = "RDT",
                                         .mechanism = "HRP2",
                                         .test = OM::config::StochasticDiagnostic{.dens_50 = 50, .specificity = 0.942}},
                                    });
}

TEST_CASE("XML surveys keep the detection limit or diagnostic only if given", "[config][xml]") {
    scnXml::Surveys surveys;
    CHECK(OM::io::xml::survey_diagnostic(surveys) == OM::config::SurveyDiagnostic{});
    surveys.setDetectionLimit(40);
    CHECK(OM::io::xml::survey_diagnostic(surveys) == OM::config::SurveyDiagnostic{.detection_limit = 40});
    surveys.getDetectionLimit().reset();
    surveys.setDiagnostic("standard");
    CHECK(OM::io::xml::survey_diagnostic(surveys) == OM::config::SurveyDiagnostic{.diagnostic = "standard"});
}

TEST_CASE("XML parasite genetics keep the sampling mode and loci and alleles in order", "[config][xml]") {
    scnXml::ParasiteLocus mdr("mdr");
    mdr.getAllele().push_back(scnXml::ParasiteAllele("sensitive", 0.6, 1.0));
    mdr.getAllele().push_back(scnXml::ParasiteAllele("resistant", 0.4, 0.9));
    scnXml::ParasiteLocus hrp2("hrp2");
    hrp2.getAllele().push_back(scnXml::ParasiteAllele("present", 0.75, 1.0));
    scnXml::ParasiteAllele deleted("deleted", 0.25, 1.0);
    deleted.setHrp2_deletion(true);
    hrp2.getAllele().push_back(deleted);
    scnXml::ParasiteGenetics genetics("tracking");
    genetics.getLocus().push_back(mdr);
    genetics.getLocus().push_back(hrp2);

    CHECK(to_config(genetics) ==
          OM::config::ParasiteGenetics{
              .sampling_mode = "tracking",
              .loci = {{.name = "mdr",
                        .alleles = {{.name = "sensitive", .initial_frequency = 0.6, .fitness = 1.0},
                                    {.name = "resistant", .initial_frequency = 0.4, .fitness = 0.9}}},
                       {.name = "hrp2",
                        .alleles =
                            {{.name = "present", .initial_frequency = 0.75, .fitness = 1.0},
                             {.name = "deleted", .initial_frequency = 0.25, .fitness = 1.0, .hrp2_deletion = true}}}},
          });
}

namespace {

OM::config::HypnozoiteReleaseDistribution release_days(double mean, double cv, double latent_relapse) {
    OM::config::HypnozoiteReleaseDistribution value;
    value.distr = "lognormal";
    value.mean = mean;
    value.cv = cv;
    value.latent_relapse = latent_relapse;
    return value;
}

scnXml::HypnozoiteReleaseDistribution xml_release_days(double mean, double cv, double latent_relapse) {
    scnXml::HypnozoiteReleaseDistribution value(mean, latent_relapse);
    value.setDistr("lognormal");
    value.setCV(cv);
    return value;
}

}

TEST_CASE("XML vivax parameters keep each field and the second release only if given", "[config][xml]") {
    const scnXml::HypnozoiteRelease release(scnXml::NumberHypnozoites(5, 0.8), xml_release_days(60, 0.4, 15));
    const scnXml::ClinicalEvents events(scnXml::ProbVivaxEvent(0.1, 0.2), scnXml::ProbVivaxEvent(0.3, 0.4),
                                        scnXml::ProbVivaxEvent(0.5, 0.6), scnXml::DoubleValue(0.07), "A2j");
    scnXml::Vivax vivax(scnXml::DoubleValue(0.9), release, scnXml::DoubleValue(5.5),
                        scnXml::WeibullSample(10, 1.5, "weibull"), events);

    const OM::config::Vivax expected{
        .prob_blood_stage_infectious_to_mosq = 0.9,
        .hypnozoite_release = {.max_number_hypnozoites = 5,
                               .base_number_hypnozoites = 0.8,
                               .first_release_days = release_days(60, 0.4, 15)},
        .blood_stage_protection_latency = 5.5,
        .blood_stage_length_days = {.scale = 10, .shape = 1.5},
        .clinical_events = {.p_primary_infection = {.a = 0.1, .b = 0.2},
                            .p_relapse_one = {.a = 0.3, .b = 0.4},
                            .p_relapse_two_plus = {.a = 0.5, .b = 0.6},
                            .p_event_is_severe = 0.07,
                            .vivax_clin_option = "A2j"},
    };
    CHECK(to_config(vivax) == expected);

    vivax.getHypnozoiteRelease().setSecondReleaseDays(xml_release_days(300, 0.5, 20));
    vivax.getHypnozoiteRelease().setPSecondRelease(0.4);
    OM::config::Vivax with_second = expected;
    with_second.hypnozoite_release.second_release_days = release_days(300, 0.5, 20);
    with_second.hypnozoite_release.p_second_release = 0.4;
    CHECK(to_config(vivax) == with_second);
}

TEST_CASE("XML human weight keeps its age groups and multiplicative standard deviation", "[config][xml]") {
    scnXml::Weight weight(0.14);
    weight.getGroup().push_back(scnXml::Group(13.9, 0.0));
    weight.getGroup().push_back(scnXml::Group(18.8, 0.25));
    OM::config::HumanWeight expected;
    expected.groups = {{.lower_bound = 0.0, .value = 13.9}, {.lower_bound = 0.25, .value = 18.8}};
    expected.mult_std_dev = 0.14;
    CHECK(to_config(weight) == expected);
}

TEST_CASE("an XML model translates its seed, and its name, parameters and options only if given, in order",
          "[config][xml]") {
    scnXml::Clinical clinical("5d");
    scnXml::Human human{scnXml::AgeGroupValues()};
    scnXml::Model model(clinical, human, scnXml::ComputationParameters(1));
    CHECK(OM::io::xml::model_setup_config(model, QuietLoad) == OM::config::ModelSetup{.iseed = 1});

    model.setModelName(scnXml::ModelName("base"));
    scnXml::Parameters parameters(5, "3t");
    parameters.getParameter().push_back(scnXml::Parameter(31, 2.5));
    parameters.getParameter().push_back(scnXml::Parameter(1, 0.05));
    model.setParameters(parameters);
    scnXml::OptionSet options;
    options.getOption().push_back(scnXml::Option("MAX_DENS_CORRECTION"));
    scnXml::Option off("INNATE_MAX_DENS");
    off.setValue(false);
    options.getOption().push_back(off);
    model.setModelOptions(options);

    const OM::config::ModelSetup expected{
        .name = "base",
        .parameters =
            OM::config::ModelParameters{.interval = 5,
                                        .latent_p = in_steps(3),
                                        .values = {{.number = 31, .value = 2.5}, {.number = 1, .value = 0.05}}},
        .options = {{.name = "MAX_DENS_CORRECTION", .value = true}, {.name = "INNATE_MAX_DENS", .value = false}},
        .iseed = 1,
    };
    CHECK(OM::io::xml::model_setup_config(model, QuietLoad) == expected);
}

TEST_CASE("XML demography keeps the population size, maximum age and age groups in order", "[config][xml]") {
    scnXml::DemogAgeGroup age_group(0.0);
    age_group.getGroup().push_back(scnXml::DemogGroupBounds(3.47, 1.0));
    age_group.getGroup().push_back(scnXml::DemogGroupBounds(12.1, 5.0));
    const scnXml::Demography demography(age_group, "test", 137, 50.5);
    const OM::config::Demography expected{
        .pop_size = 137,
        .maximum_age_years = 50.5,
        .age_groups = {{.upper_bound = 1.0, .pop_percent = 3.47}, {.upper_bound = 5.0, .pop_percent = 12.1}},
    };
    CHECK(to_config(demography) == expected);
}

TEST_CASE("XML monitoring without its optional parts keeps the defaults and leaves them empty", "[config][xml]") {
    scnXml::Surveys surveys;
    surveys.getSurveyTime().push_back(scnXml::SurveyTime("1t"));
    scnXml::MonAgeGroup age_group(0.0);
    age_group.getGroup().push_back(scnXml::MonGroupBounds(99.0));
    const scnXml::Monitoring monitoring(scnXml::MonitoringOptions(), surveys, age_group, "test");
    const OM::config::Monitoring expected{
        .surveys = {.times = {{.time = in_steps(1)}}},
        .age_groups = {.upper_bounds = {99.0}},
    };
    CHECK(to_config(monitoring, QuietLoad) == expected);
}

TEST_CASE("XML monitoring keeps every option, survey, age group and sub-population in order", "[config][xml]") {
    scnXml::Continuous continuous("5d");
    continuous.setDuringInit(true);
    continuous.getOption().push_back(scnXml::Option("input EIR"));
    scnXml::Option hosts("hosts");
    hosts.setValue(false);
    continuous.getOption().push_back(hosts);

    scnXml::MonitoringOptions options;
    options.setOnlyNewEpisode(true);
    scnXml::MonitoringOption n_host("nHost");
    n_host.setOutputNumber(7);
    n_host.setByAge(false);
    n_host.setByCohort(true);
    options.getOption().push_back(n_host);
    scnXml::MonitoringOption vector_nv("Vector_Nv");
    vector_nv.setValue(false);
    vector_nv.setBySpecies(true);
    vector_nv.setByGenotype(false);
    vector_nv.setByDrugType(true);
    options.getOption().push_back(vector_nv);

    scnXml::Surveys surveys;
    surveys.setDetectionLimit(40);
    surveys.getSurveyTime().push_back(scnXml::SurveyTime(" 365t "));
    scnXml::SurveyTime repeated("2000-01-01");
    repeated.setReported(false);
    repeated.setRepeatStep("1y");
    repeated.setRepeatEnd("2005-01-01");
    surveys.getSurveyTime().push_back(repeated);

    scnXml::MonAgeGroup age_group(0.5);
    age_group.getGroup().push_back(scnXml::MonGroupBounds(5.0));
    age_group.getGroup().push_back(scnXml::MonGroupBounds(1.0));

    scnXml::Cohorts cohorts;
    cohorts.getSubPop().push_back(scnXml::CohortSubPop("ITN", 2));
    cohorts.getSubPop().push_back(scnXml::CohortSubPop("cohort", 4294967297LL));

    scnXml::Monitoring monitoring(options, surveys, age_group, "test");
    monitoring.setStartDate("1990-07-01");
    monitoring.setContinuous(continuous);
    monitoring.setCohorts(cohorts);

    const OM::config::Monitoring expected{
        .start_date = OM::config::Date{.year = 1990, .month = 7, .day = 1},
        .continuous = OM::config::Continuous{.period = in_days(5),
                                             .during_init = true,
                                             .options = {{.name = "input EIR"}, {.name = "hosts", .value = false}}},
        .survey_options = {.only_new_episode = true,
                           .options = {{.name = "nHost", .output_number = 7, .by_age = false, .by_cohort = true},
                                       {.name = "Vector_Nv",
                                        .value = false,
                                        .by_species = true,
                                        .by_genotype = false,
                                        .by_drug_type = true}}},
        .surveys = {.times = {{.time = in_steps(365)},
                              {.time = OM::config::Date{.year = 2000, .month = 1, .day = 1},
                               .reported = false,
                               .repeat_step = in_years(1),
                               .repeat_end = OM::config::Date{.year = 2005, .month = 1, .day = 1}}},
                    .diagnostic = {.detection_limit = 40}},
        .age_groups = {.lower_bound = 0.5, .upper_bounds = {5.0, 1.0}},
        .cohorts =
            std::vector<OM::config::CohortSubPop>{{.id = "ITN", .number = 2}, {.id = "cohort", .number = 4294967297LL}},
    };
    CHECK(to_config(monitoring, QuietLoad) == expected);
}

TEST_CASE("an XML human component keeps its id and kind, and its subPopRemoval only if given", "[config][xml]") {
    scnXml::HumanInterventionComponent recruitment("cohort");
    recruitment.setRecruitmentOnly(scnXml::RecruitmentOnly());
    CHECK(to_config(recruitment, QuietLoad) ==
          OM::config::HumanComponent{.id = "cohort", .kind = OM::config::RecruitmentOnly{}});

    scnXml::SubPopRemoval removal;
    removal.setOnFirstInfection(true);
    removal.setAfterYears(0.5);
    recruitment.setSubPopRemoval(removal);
    CHECK(to_config(recruitment, QuietLoad).sub_pop_removal ==
          OM::config::SubPopRemoval{.on_first_infection = true, .after_years = 0.5});

    scnXml::HumanInterventionComponent clear("clear");
    clear.setClearImmunity(scnXml::ClearImmunity());
    CHECK(std::holds_alternative<OM::config::ClearImmunity>(to_config(clear, QuietLoad).kind));

    CHECK(
        std::holds_alternative<std::monostate>(to_config(scnXml::HumanInterventionComponent("empty"), QuietLoad).kind));
}

TEST_CASE("XML screen, treatment and decision-tree components keep their content", "[config][xml]") {
    scnXml::Screen screen("RDT");
    screen.getPositive().push_back(scnXml::Component("MDA"));
    screen.getPositive().push_back(scnXml::Component("ITN"));
    screen.getNegative().push_back(scnXml::Component("IRS"));
    scnXml::HumanInterventionComponent screening("screen");
    screening.setScreen(screen);
    CHECK(to_config(screening, QuietLoad).kind ==
          OM::config::HumanComponent::Kind{
              OM::config::Screen{.diagnostic = "RDT", .positive = {"MDA", "ITN"}, .negative = {"IRS"}}});

    scnXml::HumanInterventionComponent simple("simple");
    simple.setTreatSimple(scnXml::DTTreatSimple("0", "-1t"));
    CHECK(to_config(simple, QuietLoad).kind ==
          OM::config::HumanComponent::Kind{
              dt::TreatSimple{.duration_liver = OM::config::Duration{}, .duration_blood = in_steps(-1)}});

    scnXml::DTTreatPKPD pkpd_elt("sched", "dose");
    pkpd_elt.setDelay_h(12.0);
    scnXml::HumanInterventionComponent pkpd("pkpd");
    pkpd.setTreatPKPD(pkpd_elt);
    CHECK(to_config(pkpd, QuietLoad).kind ==
          OM::config::HumanComponent::Kind{dt::TreatPkpd{.schedule = "sched", .dosage = "dose", .delay_h = 12.0}});

    scnXml::HumanInterventionComponent tree("tree");
    tree.setDecisionTree(xml_treat_failure());
    CHECK(to_config(tree, QuietLoad).kind == OM::config::HumanComponent::Kind{treat_failure()});
}

TEST_CASE("XML PEV, BSV and TBV components keep their kind, efficacies and phenotypes in order", "[config][xml]") {
    scnXml::VaccineDescription description(scnXml::DecayFunction("exponential"), scnXml::DoubleValue(10.0));
    description.getInitialEfficacy().push_back(scnXml::DoubleValue(0.5));
    description.getInitialEfficacy().push_back(scnXml::DoubleValue(0.7));
    scnXml::VaccinePhenotype resistant;
    resistant.setName("resistant");
    resistant.getRestriction().push_back(scnXml::PhenotypeRestriction("x", "a"));
    resistant.getRestriction().push_back(scnXml::PhenotypeRestriction("y", "b"));
    resistant.getInitialEfficacy().push_back(scnXml::DoubleValue(0.1));
    scnXml::VaccinePhenotype unnamed;
    unnamed.getInitialEfficacy().push_back(scnXml::DoubleValue(0.9));
    unnamed.getInitialEfficacy().push_back(scnXml::DoubleValue(0.8));
    description.getPhenotype().push_back(resistant);
    description.getPhenotype().push_back(unnamed);
    const OM::config::Vaccine expected{
        .decay = {.function = "exponential"},
        .efficacy_b = 10.0,
        .initial_efficacy = {0.5, 0.7},
        .phenotypes = {{.name = "resistant",
                        .restrictions = {{.on_locus = "x", .to_allele = "a"}, {.on_locus = "y", .to_allele = "b"}},
                        .initial_efficacy = {0.1}},
                       {.initial_efficacy = {0.9, 0.8}}},
    };
    CHECK(to_config(description, QuietLoad) == expected);

    scnXml::HumanInterventionComponent pev("pev");
    pev.setPEV(description);
    scnXml::HumanInterventionComponent bsv("bsv");
    bsv.setBSV(description);
    scnXml::HumanInterventionComponent tbv("tbv");
    tbv.setTBV(description);
    CHECK(to_config(pev, QuietLoad).kind == OM::config::HumanComponent::Kind{OM::config::Pev{expected}});
    CHECK(to_config(bsv, QuietLoad).kind == OM::config::HumanComponent::Kind{OM::config::Bsv{expected}});
    CHECK(to_config(tbv, QuietLoad).kind == OM::config::HumanComponent::Kind{OM::config::Tbv{expected}});
}

namespace {

scnXml::ITNKillingEffect xml_itn_killing(double base) { return {0.5, 0.1, 0.2, 0.3, 0.4, base}; }

OM::config::ItnKillingEffect itn_killing(double base) {
    return {.base_factor = base,
            .hole_factor = 0.2,
            .insecticide_factor = 0.5,
            .interaction_factor = 0.3,
            .hole_scaling_factor = 0.4,
            .insecticide_scaling_factor = 0.1};
}

OM::config::ItnEffectLogit itn_logit(double base) {
    return {.base_factor = base, .hole_factor = 0.2, .insecticide_factor = 0.5, .interaction_factor = 0.3};
}

}

TEST_CASE("an XML ITN keeps each anopheles' deterrency, killing and fecundity choices", "[config][xml]") {
    scnXml::ITNDescription itn(scnXml::SampledValueLN(0.9), scnXml::SampledValueLN(0.7), scnXml::DoubleValue(0.4),
                               scnXml::SampledValueN(70.0), scnXml::DecayFunction("exponential"),
                               scnXml::DecayFunction("smooth-compact"));
    scnXml::AnophelesParams1 single("gambiae");
    single.setDeterrency(scnXml::ITNDeterrency(0.67, 0.1, 0.5, 1.5, 0.2));
    single.setPreprandialKillingEffect(xml_itn_killing(0.09));
    single.setPostprandialKillingEffect(xml_itn_killing(0.1));
    scnXml::AnophelesParams1 two_stage("funestus");
    two_stage.setPropActive(0.0);
    two_stage.setHoleIndexMax(scnXml::DoubleValue(145200.0));
    scnXml::TwoStageDeterrency deterrency;
    deterrency.setEnteringLogit(scnXml::ITNEnteringDeterrencyLogit(4.0, -2.9));
    deterrency.setAttacking(xml_itn_killing(0.8));
    two_stage.setTwoStageDeterrency(deterrency);
    two_stage.setPreprandialKillingEffectLogit(scnXml::ITNEffectLogit(-3.0, 0.5, 0.2, 0.3));
    two_stage.setPostprandialKillingEffectLogit(scnXml::ITNEffectLogit(-3.8, 0.5, 0.2, 0.3));
    two_stage.setFecundityReduction(xml_itn_killing(0.05));
    itn.getAnophelesParams().push_back(single);
    itn.getAnophelesParams().push_back(two_stage);

    const OM::config::Itn expected{
        .hole_rate = to_config(scnXml::SampledValueLN(0.9)),
        .rip_rate = to_config(scnXml::SampledValueLN(0.7)),
        .rip_factor = 0.4,
        .initial_insecticide = to_config(scnXml::SampledValueN(70.0)),
        .insecticide_decay = {.function = "exponential"},
        .attrition_of_nets = {.function = "smooth-compact"},
        .anopheles_params = {{.mosquito = "gambiae",
                              .deterrency = OM::config::ItnDeterrency{.hole_factor = 0.5,
                                                                      .insecticide_factor = 0.67,
                                                                      .interaction_factor = 1.5,
                                                                      .hole_scaling_factor = 0.2,
                                                                      .insecticide_scaling_factor = 0.1},
                              .preprandial_killing_effect = itn_killing(0.09),
                              .postprandial_killing_effect = itn_killing(0.1)},
                             {.mosquito = "funestus",
                              .prop_active = 0.0,
                              .hole_index_max = 145200.0,
                              .deterrency =
                                  OM::config::ItnTwoStageDeterrency{
                                      .entering = OM::config::ItnEnteringDeterrencyLogit{.base_factor = 4.0,
                                                                                         .insecticide_factor = -2.9},
                                      .attacking = itn_killing(0.8)},
                              .preprandial_killing_effect = itn_logit(-3.0),
                              .postprandial_killing_effect = itn_logit(-3.8),
                              .fecundity_reduction = itn_killing(0.05)}},
    };
    CHECK(to_config(itn, QuietLoad) == expected);

    itn.setUsage(scnXml::DoubleValue(0.8));
    itn.getAnophelesParams()[1].getTwoStageDeterrency()->setEntering(scnXml::IRSDeterrency(0.15, 0.27));
    itn.getAnophelesParams()[1].getTwoStageDeterrency()->getEnteringLogit().reset();
    itn.getAnophelesParams()[1].getTwoStageDeterrency()->getAttacking().reset();
    itn.getAnophelesParams()[1].getTwoStageDeterrency()->setAttackingLogit(
        scnXml::ITNEffectLogit(-0.75, 0.5, 0.2, 0.3));
    itn.getAnophelesParams()[1].getFecundityReduction().reset();
    itn.getAnophelesParams()[1].setFecundityReductionLogit(scnXml::ITNEffectLogit(-2.0, 0.5, 0.2, 0.3));
    OM::config::Itn changed = expected;
    changed.usage = 0.8;
    changed.anopheles_params[1].deterrency = OM::config::ItnTwoStageDeterrency{
        .entering = OM::config::IrsDeterrency{.insecticide_factor = 0.15, .insecticide_scaling_factor = 0.27},
        .attacking = itn_logit(-0.75)};
    changed.anopheles_params[1].fecundity_reduction = itn_logit(-2.0);
    CHECK(to_config(itn, QuietLoad) == changed);

    itn.getAnophelesParams()[1].getFecundityReductionLogit().reset();
    changed.anopheles_params[1].fecundity_reduction.reset();
    CHECK(to_config(itn, QuietLoad) == changed);
}

TEST_CASE("an XML IRS keeps its factors, propActive and fecundity reduction only if given", "[config][xml]") {
    scnXml::IRSDescription irs(scnXml::SampledValueN(118.0), scnXml::DecayFunction("exponential"));
    scnXml::AnophelesParams2 gambiae(scnXml::IRSDeterrency(0.12, 0.05), scnXml::IRSKillingEffect(0.25, 0.008, 0.01),
                                     scnXml::IRSKillingEffect(0.5, 0.006, 0.02), "gambiae");
    scnXml::AnophelesParams2 funestus = gambiae;
    funestus.setMosquito("funestus");
    funestus.setPropActive(0.0);
    funestus.setFecundityReduction(scnXml::IRSKillingEffect(0.3, 0.004, 0.03));
    irs.getAnophelesParams().push_back(gambiae);
    irs.getAnophelesParams().push_back(funestus);
    irs.setUsage(scnXml::DoubleValue(0.5));

    const OM::config::IrsAnopheles gambiae_config{
        .mosquito = "gambiae",
        .deterrency = {.insecticide_factor = 0.12, .insecticide_scaling_factor = 0.05},
        .preprandial_killing_effect = {.base_factor = 0.01,
                                       .insecticide_factor = 0.25,
                                       .insecticide_scaling_factor = 0.008},
        .postprandial_killing_effect = {.base_factor = 0.02,
                                        .insecticide_factor = 0.5,
                                        .insecticide_scaling_factor = 0.006},
    };
    OM::config::IrsAnopheles funestus_config = gambiae_config;
    funestus_config.mosquito = "funestus";
    funestus_config.prop_active = 0.0;
    funestus_config.fecundity_reduction = OM::config::IrsKillingEffect{
        .base_factor = 0.03, .insecticide_factor = 0.3, .insecticide_scaling_factor = 0.004};
    CHECK(to_config(irs, QuietLoad) == OM::config::Irs{.usage = 0.5,
                                                       .initial_insecticide = to_config(scnXml::SampledValueN(118.0)),
                                                       .insecticide_decay = {.function = "exponential"},
                                                       .anopheles_params = {gambiae_config, funestus_config}});
}

TEST_CASE("an XML GVI keeps only the effects given and the propActive default", "[config][xml]") {
    scnXml::GVIDescription gvi(scnXml::DecayFunction("step"));
    scnXml::AnophelesParams11 gambiae("gambiae");
    gambiae.setDeterrency(scnXml::DoubleValue(0.77));
    gambiae.setPostprandialKillingEffect(scnXml::DoubleValue(0.05));
    scnXml::AnophelesParams11 funestus("funestus");
    funestus.setPropActive(0.0);
    funestus.setPreprandialKillingEffect(scnXml::DoubleValue(0.2));
    funestus.setFecundityReduction(scnXml::DoubleValue(0.3));
    gvi.getAnophelesParams().push_back(gambiae);
    gvi.getAnophelesParams().push_back(funestus);
    CHECK(to_config(gvi, QuietLoad) ==
          OM::config::Gvi{
              .decay = {.function = "step"},
              .anopheles_params = {{.mosquito = "gambiae", .deterrency = 0.77, .postprandial_killing_effect = 0.05},
                                   {.mosquito = "funestus",
                                    .prop_active = 0.0,
                                    .preprandial_killing_effect = 0.2,
                                    .fecundity_reduction = 0.3}}});

    gvi.setUsage(scnXml::DoubleValue(0.5));
    CHECK(to_config(gvi, QuietLoad).usage == 0.5);
}

TEST_CASE("an XML human deployment keeps its components, conditions and deployment lists in order", "[config][xml]") {
    scnXml::Deployment deployment;
    deployment.getComponent().push_back(scnXml::Component("ITN"));
    deployment.getComponent().push_back(scnXml::Component("cohort"));
    scnXml::Condition above("nTreatments1", true);
    above.setMinValue(80.0);
    scnXml::Condition below("nHost", false);
    below.setMaxValue(5.0);
    deployment.getCondition().push_back(above);
    deployment.getCondition().push_back(below);

    scnXml::ContinuousDeployment newborns(0.8, 0.0833);
    newborns.setBegin("5t");
    newborns.setEnd("2001-01-01");
    newborns.setVaccMinPrevDoses(1);
    newborns.setVaccMaxCumDoses(3);
    scnXml::RestrictToSubPop sub_pop("cohort");
    sub_pop.setComplement(true);
    scnXml::ContinuousList continuous;
    continuous.setRestrictToSubPop(sub_pop);
    continuous.getDeploy().push_back(newborns);
    continuous.getDeploy().push_back(scnXml::ContinuousDeployment(0.5, 1.0));
    deployment.getContinuous().push_back(continuous);

    scnXml::MassDeployment repeated(0.6, "1y");
    repeated.setRepeatStep("73t");
    repeated.setRepeatEnd("10y");
    repeated.setMinAge(0.5);
    repeated.setMaxAge(5.0);
    repeated.setMinAvailability(10);
    repeated.setMaxAvailability(90);
    repeated.setCoverageCorr(0.3);
    repeated.setCoverageVar(0.02);
    scnXml::MassListWithCum timed;
    timed.setCumulativeCoverage(scnXml::CumulativeCoverage("ITN"));
    timed.getDeploy().push_back(repeated);
    timed.getDeploy().push_back(scnXml::MassDeployment(0.2, "40t"));
    deployment.getTimed().push_back(timed);
    deployment.getTimed().push_back(scnXml::MassListWithCum());

    scnXml::HumanInterventions human;
    human.getComponent().push_back(scnXml::HumanInterventionComponent("cohort"));
    human.getDeployment().push_back(deployment);

    OM::config::ContinuousDeployment expected_newborns;
    expected_newborns.coverage = 0.8;
    expected_newborns.vacc_min_prev_doses = 1;
    expected_newborns.vacc_max_cum_doses = 3;
    expected_newborns.target_age_yrs = 0.0833;
    expected_newborns.begin = in_steps(5);
    expected_newborns.end = OM::config::Date{.year = 2001, .month = 1, .day = 1};
    OM::config::ContinuousDeployment expected_ones;
    expected_ones.coverage = 0.5;
    expected_ones.target_age_yrs = 1.0;

    OM::config::MassDeployment expected_repeated;
    expected_repeated.coverage = 0.6;
    expected_repeated.min_availability = 10;
    expected_repeated.max_availability = 90;
    expected_repeated.coverage_corr = 0.3;
    expected_repeated.coverage_var = 0.02;
    expected_repeated.time = in_years(1);
    expected_repeated.min_age = 0.5;
    expected_repeated.max_age = 5.0;
    expected_repeated.repeat_step = in_steps(73);
    expected_repeated.repeat_end = in_years(10);
    OM::config::MassDeployment expected_once;
    expected_once.coverage = 0.2;
    expected_once.time = in_steps(40);

    const OM::config::HumanInterventions expected{
        .components = {{.id = "cohort"}},
        .deployments = {{
            .components = {"ITN", "cohort"},
            .conditions = {{.measure = "nTreatments1", .min_value = 80.0, .initial_state = true},
                           {.measure = "nHost", .max_value = 5.0, .initial_state = false}},
            .continuous = {{.restrict_to_sub_pop = OM::config::RestrictToSubPop{.id = "cohort", .complement = true},
                            .deploy = {expected_newborns, expected_ones}}},
            .timed = {{.cumulative_coverage_component = "ITN", .deploy = {expected_repeated, expected_once}}, {}},
        }},
    };
    CHECK(to_config(human, QuietLoad) == expected);
}

TEST_CASE("XML imported infections keep the period default and their rates in order", "[config][xml]") {
    scnXml::ImportedInfections::TimedType timed;
    timed.getRate().push_back(scnXml::Rate(5.0, "0t"));
    timed.getRate().push_back(scnXml::Rate(0.5, "1y"));
    OM::config::ImportedInfections expected{
        .rates = {{.time = in_steps(0), .value = 5.0}, {.time = in_years(1), .value = 0.5}}};
    CHECK(to_config(scnXml::ImportedInfections(timed), QuietLoad) == expected);

    timed.setPeriod("2y");
    expected.period = in_years(2);
    CHECK(to_config(scnXml::ImportedInfections(timed), QuietLoad) == expected);
}

TEST_CASE("XML non-human hosts keep their species and their deploys in order", "[config][xml]") {
    scnXml::Description3 description;
    description.getAnopheles().push_back(scnXml::NonHumanHostsVectorSpecies(
        scnXml::DoubleValue(1.0), scnXml::DoubleValue(0.95), scnXml::DoubleValue(0.9), scnXml::DoubleValue(0.99),
        scnXml::DoubleValue(1.1), "gambiae"));
    description.getAnopheles().push_back(
        scnXml::NonHumanHostsVectorSpecies(scnXml::DoubleValue(0.5), scnXml::DoubleValue(0.4), scnXml::DoubleValue(0.3),
                                           scnXml::DoubleValue(0.2), scnXml::DoubleValue(0.1), "funestus"));
    scnXml::NonHumanHosts2 hosts(description, "cattle");
    OM::config::NonHumanHosts expected{
        .name = "cattle",
        .anopheles = {{.mosquito = "gambiae",
                       .mosq_relative_availability_human = 1.0,
                       .mosq_prob_biting = 0.95,
                       .mosq_prob_find_rest_site = 0.9,
                       .mosq_prob_resting = 0.99,
                       .host_fecundity_factor = 1.1},
                      {.mosquito = "funestus",
                       .mosq_relative_availability_human = 0.5,
                       .mosq_prob_biting = 0.4,
                       .mosq_prob_find_rest_site = 0.3,
                       .mosq_prob_resting = 0.2,
                       .host_fecundity_factor = 0.1}},
    };
    CHECK(to_config(hosts, QuietLoad) == expected);

    hosts.setTimed(scnXml::Timed1());
    CHECK(to_config(hosts, QuietLoad) == expected);

    hosts.getTimed().get().getDeploy().push_back(scnXml::Deploy2("10t", "1y"));
    hosts.getTimed().get().getDeploy().push_back(scnXml::Deploy2("20t", "2y"));
    expected.timed = {{.time = in_steps(10), .lifespan = in_years(1)}, {.time = in_steps(20), .lifespan = in_years(2)}};
    CHECK(to_config(hosts, QuietLoad) == expected);
}

TEST_CASE("an XML non-human-hosts modification keeps only the effects given and its deploys only if timed",
          "[config][xml]") {
    scnXml::NonHumanHostsSpeciesIntervention gambiae("gambiae");
    gambiae.setAvailabilityReduction(scnXml::AvailabilityReduction(0.1));
    gambiae.setPostprandialKillingEffect(scnXml::PostprandialKillingEffect(0.3));
    gambiae.setFecundityReduction(scnXml::FecundityReduction(0.5));
    scnXml::NonHumanHostsSpeciesIntervention funestus("funestus");
    funestus.setPreprandialKillingEffect(scnXml::PreprandialKillingEffect(0.2));
    funestus.setRestingKillingEffect(scnXml::RestingKillingEffect(0.4));
    scnXml::Description2 description;
    description.getAnopheles().push_back(gambiae);
    description.getAnopheles().push_back(funestus);
    scnXml::NonHumanHostsIntervention modification(scnXml::DecayFunction("step"), description, "spraying", "cattle");

    OM::config::NonHumanHostsModification expected{
        .non_human_hosts_name = "cattle",
        .decay = {.function = "step"},
        .anopheles = {{.mosquito = "gambiae",
                       .availability_reduction = 0.1,
                       .postprandial_killing_effect = 0.3,
                       .fecundity_reduction = 0.5},
                      {.mosquito = "funestus", .preprandial_killing_effect = 0.2, .resting_killing_effect = 0.4}},
    };
    CHECK(to_config(modification, QuietLoad) == expected);

    scnXml::TimedBaseList timed;
    timed.getDeploy().push_back(scnXml::TimedBase("10t"));
    timed.getDeploy().push_back(scnXml::TimedBase("5t"));
    modification.setTimed(timed);
    expected.timed = std::vector<OM::config::TimePoint>{in_steps(10), in_steps(5)};
    CHECK(to_config(modification, QuietLoad) == expected);
}

TEST_CASE("an XML vector trap intervention keeps its deploys in order", "[config][xml]") {
    scnXml::VectorTrap trap;
    trap.getDescription().push_back(
        scnXml::Description1(scnXml::DoubleValue(1.0), scnXml::DecayFunction("constant"), "gambiae"));
    OM::config::VectorTrapIntervention expected{.trap = to_config(trap, QuietLoad)};
    CHECK(OM::io::xml::vector_trap_intervention(trap, QuietLoad) == expected);

    scnXml::VectorTrap::TimedType timed;
    timed.getDeploy().push_back(scnXml::Deploy1("10t", 0.5, "1y"));
    timed.getDeploy().push_back(scnXml::Deploy1("5t", 2.0, "90d"));
    trap.setTimed(timed);
    expected.timed = {{.time = in_steps(10), .ratio_to_humans = 0.5, .lifespan = in_years(1)},
                      {.time = in_steps(5), .ratio_to_humans = 2.0, .lifespan = in_days(90)}};
    CHECK(OM::io::xml::vector_trap_intervention(trap, QuietLoad) == expected);
}

TEST_CASE("XML interventions keep each list in order, and the vector lists and imported infections only if given",
          "[config][xml]") {
    scnXml::Interventions interventions("test");
    CHECK(to_config(interventions, QuietLoad) == OM::config::Interventions{});

    scnXml::ChangeEIR change_eir;
    change_eir.getTimedDeployment().push_back(scnXml::TimedDeployment1(10, "20t"));
    change_eir.getTimedDeployment().push_back(scnXml::TimedDeployment1(8, "10t"));
    interventions.setChangeEIR(change_eir);
    scnXml::UninfectVectors uninfect;
    uninfect.getTimedDeployment().push_back(scnXml::TimedDeployment2("7t"));
    uninfect.getTimedDeployment().push_back(scnXml::TimedDeployment2("3t"));
    interventions.setUninfectVectors(uninfect);
    interventions.setInsertR_0Case(scnXml::InsertR_0Case());

    scnXml::VectorIntervention untimed(scnXml::Description(), "untimed");
    scnXml::VectorIntervention larviciding(scnXml::Description(), "larviciding");
    scnXml::TimedBaseList timed;
    timed.getDeploy().push_back(scnXml::TimedBase("4t"));
    larviciding.setTimed(timed);
    scnXml::VectorPop vector_pop;
    vector_pop.getIntervention().push_back(untimed);
    vector_pop.getIntervention().push_back(larviciding);
    interventions.setVectorPop(vector_pop);
    interventions.setNonHumanHostsModifications(scnXml::NonHumanHostsModifications());

    const OM::config::Interventions translated = to_config(interventions, QuietLoad);
    CHECK(translated.change_eir ==
          std::vector<OM::config::TimedChangeEir>{{.time = in_steps(20), .eir = {.eip_duration = 10}},
                                                  {.time = in_steps(10), .eir = {.eip_duration = 8}}});
    CHECK(translated.uninfect_vectors == std::vector<OM::config::TimePoint>{in_steps(7), in_steps(3)});
    CHECK(translated.insert_r0_case);
    CHECK(translated.vector_pop ==
          std::vector<OM::config::VectorPopIntervention>{
              {.intervention = {.name = "untimed"}},
              {.intervention = {.name = "larviciding"}, .timed = std::vector<OM::config::TimePoint>{in_steps(4)}}});
    CHECK(translated.non_human_hosts_modifications == std::vector<OM::config::NonHumanHostsModification>{});
    CHECK_FALSE(translated.add_non_human_hosts.has_value());
    CHECK_FALSE(translated.vector_trap.has_value());
    CHECK_FALSE(translated.imported_infections.has_value());
    CHECK(translated.change_hs.empty());
}

TEST_CASE("an XML scenario translates each part with its own translator, and the optional parts only if given",
          "[config][xml]") {
    scnXml::DemogAgeGroup demography_age_group(0.0);
    demography_age_group.getGroup().push_back(scnXml::DemogGroupBounds(3.47, 1.0));
    const scnXml::Demography demography(demography_age_group, "test", 137, 50.5);

    scnXml::Surveys surveys;
    surveys.getSurveyTime().push_back(scnXml::SurveyTime("1t"));
    scnXml::MonAgeGroup monitoring_age_group(0.0);
    monitoring_age_group.getGroup().push_back(scnXml::MonGroupBounds(99.0));
    const scnXml::Monitoring monitoring(scnXml::MonitoringOptions(), surveys, monitoring_age_group, "test");

    const scnXml::Interventions interventions("test");
    scnXml::HealthSystem health_system(xml_age_groups(0.1), xml_age_groups(0.02));
    health_system.setDecisionTree5Day(scnXml::HSDT5Day(
        scnXml::DoubleValue(0.04), scnXml::DoubleValue(0.01), scnXml::DoubleValue(0.05), scnXml::DoubleValue(0.48),
        xml_no_treatment(), xml_treat_failure(), scnXml::DoubleValue(0.99), xml_treatment("liver")));

    scnXml::NonVector non_vector(10);
    non_vector.getEIRDaily().push_back(scnXml::EIRDaily(0.5));
    scnXml::Entomology entomology("forced", "forced");
    entomology.setNonVector(non_vector);

    scnXml::Human human{xml_age_groups(0.7)};
    scnXml::Model model(scnXml::Clinical("5d"), human, scnXml::ComputationParameters(17));
    model.setModelName(scnXml::ModelName("base"));

    scnXml::Scenario scenario(demography, monitoring, interventions, health_system, entomology, model, 50, "test");
    const OM::config::Scenario minimal = to_config(scenario, QuietLoad);
    {
        const CapturedLog log;
        to_config(scenario, QuietLoad);
        CHECK(log.messages.empty());
        to_config(scenario, LoudLoad);
        CHECK(log.texts() ==
              std::vector<std::string>{"Deprecation warning: time specified via duration \"1t\" where a date could be "
                                       "used; recommended to use a date (e.g. 2011-12-20)",
                                       "Deprecation warning: specification of the diagnostic used by the Neonatal "
                                       "Mortality model is recommended (model/clinical/neonatalMortality)"});
    }
    {
        scnXml::Scenario deprecated(scenario);
        scnXml::Parameters parameters(5, "3t");
        parameters.getParameter().push_back(scnXml::Parameter(29, 1.0));
        parameters.getParameter().push_back(scnXml::Parameter(1, 0.05));
        deprecated.getModel().setParameters(parameters);
        scnXml::OptionSet model_options;
        model_options.getOption().push_back(scnXml::Option("INCLUDES_PK_PD"));
        model_options.getOption().push_back(scnXml::Option("MAX_DENS_CORRECTION"));
        deprecated.getModel().setModelOptions(model_options);
        deprecated.getModel().getClinical().setNeonatalMortality(scnXml::Clinical::NeonatalMortalityType("RDT"));
        deprecated.getMonitoring().getSurveys().setDetectionLimit(40);
        const CapturedLog log;
        to_config(deprecated, QuietLoad);
        CHECK(log.messages.empty());
        to_config(deprecated, LoudLoad);
        CHECK(log.texts() ==
              std::vector<std::string>{"Deprecation warning: time specified via duration \"1t\" where a date could be "
                                       "used; recommended to use a date (e.g. 2011-12-20)",
                                       "Deprecation warning: <parameter> index29 is no longer used",
                                       "Deprecation warning: model option INCLUDES_PK_PD is no longer used",
                                       "Deprecation warning: monitoring/surveys: specification of \"diagnostic\" is "
                                       "suggested over \"detectionLimit\""});
    }
    CHECK(minimal.model_setup == OM::io::xml::model_setup_config(model, QuietLoad));
    CHECK(minimal.model_setup.iseed == 17);
    CHECK(minimal.demography == to_config(demography));
    CHECK(minimal.entomology == to_config(entomology));
    CHECK(minimal.monitoring == to_config(monitoring, QuietLoad));
    CHECK(minimal.availability_to_mosquitoes == to_config(xml_age_groups(0.7)));
    CHECK(minimal.clinical == to_config(scnXml::Clinical("5d"), QuietLoad));
    CHECK(minimal.within_host == OM::io::xml::within_host_config(scenario));
    CHECK(minimal.health_system == to_config(health_system, QuietLoad));
    CHECK(minimal.interventions == to_config(interventions, QuietLoad));
    CHECK_FALSE(minimal.analysis_no.has_value());
    CHECK_FALSE(minimal.parasite_genetics.has_value());
    CHECK(minimal.diagnostics.empty());

    scenario.setAnalysisNo(42);
    const scnXml::ParasiteGenetics genetics("tracking");
    scenario.setParasiteGenetics(genetics);
    scnXml::Diagnostic microscopy("microscopy");
    microscopy.setDeterministic(scnXml::Deterministic(40));
    scnXml::Diagnostics diagnostics;
    diagnostics.getDiagnostic().push_back(microscopy);
    scenario.setDiagnostics(diagnostics);
    const OM::config::Scenario full = to_config(scenario, QuietLoad);
    CHECK(full.analysis_no == 42);
    CHECK(full.parasite_genetics == to_config(genetics));
    CHECK(full.diagnostics == to_config(diagnostics));
}
