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

// Unittest for the EventScheduler case management

#ifndef Hmod_CMDecisionTreeSuite
#define Hmod_CMDecisionTreeSuite

#include <cxxtest/TestSuite.h>
#include "components/clinical/CMDecisionTree.h"
#include "core/util/random.h"
#include "UnittestUtil.h"
#include "WHMock.h"
#include "time_values.h"
#include <limits>

using namespace OM::Clinical;
using namespace OM::WithinHost;
using OM::config::DecisionTree;
using UnitTest::WHMock;
namespace dt = OM::config::dt;

class CMDecisionTreeSuite : public CxxTest::TestSuite {
public:
    CMDecisionTreeSuite() {}
    ~CMDecisionTreeSuite() {}

    void setUp() {
        // Note: cannot create whm in constructor, since it uses random number
        // generator which is initialized after constructor runs.
        UnittestUtil::initTime(5);
        UnittestUtil::setDiagnostics();

        UnittestUtil::EmpiricalWHM_setup();

        human.reset(UnittestUtil::createHuman(UnittestUtil::clock().now_or_ts0()).release());

        ETS_ASSERT(human.get() != 0);
        whm = dynamic_cast<WHMock*>(UnittestUtil::setHumanWH(
            *human, std::unique_ptr<WithinHost::WHInterface>(new WHMock(UnittestUtil::pk_pd_params()))));
        ETS_ASSERT(whm != 0);

        hd = std::make_unique<CMHostData>(*human, human->clinical_rng, 21 /* any real age will do for most tests */,
                                          Episode::None);

        // could seed random-number-generator, but shouldn't affect outcomes
        UnittestUtil::PkPdSuiteSetup();
    }
    void tearDown() {
        human.reset();
        whm = nullptr;
        UnittestUtil::pk_pd_params() = pk_pd::PkPdParams();
    }

    /* Runs the decision tree N times
     * returns the proportion of these runs where the output was any treatment
     */
    double prop_treatments_n_reps(int reps, const DecisionTree& dt) {
        Clinical::DecisionTreeLibrary library(unittest_options::diagnostics, UnittestUtil::pk_pd_params(),
                                              unittest_options::clinical.health_system_memory,
                                              unittest_options::intervention_manager, UnittestUtil::clock(),
                                              unittest_options::command_line);
        const CMDecisionTree& cmdt = library.create(dt, true);

        whm->nTreatments = 0;
        int secondCounter = 0;
        for (int i = 0; i < reps; ++i) {
            secondCounter += (cmdt.exec(*hd).treated ? 1 : 0);
        }
        TS_ASSERT_EQUALS(whm->nTreatments, secondCounter);
        return static_cast<double>(whm->nTreatments) / static_cast<double>(reps);
    }

    void testRandomP() {
        // random decision
        // option (a) is to treat, option (b) is to do nothing
        const DecisionTree r2{.node = dt::Random{.outcomes = {{.p = 0.9, .tree = treat_pkpd("sched1")},
                                                              {.p = 0.1, .tree = no_action()}}}};
        const DecisionTree r3{.node = dt::Random{.outcomes = {{.p = 0.7, .tree = treat_pkpd("sched1")},
                                                              {.p = 0.3, .tree = no_action()}}}};
        const DecisionTree tree{.node = dt::Random{.outcomes = {{.p = 0.5, .tree = r2}, {.p = 0.5, .tree = r3}}}};

        const int N = 10000;
        const double LIM = .02;

        // test that dt.exec chooses to treat 80% and no action 20% of the time:
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, tree), 0.8, LIM);
    }

    void testUC2Test() {
        const DecisionTree tree{.node = dt::CaseType{.first_line = treat_pkpd("sched1"), .second_line = no_action()}};

        using Underlying = std::underlying_type_t<Pathogenesis::State>;
        hd->pg_state = static_cast<Episode::State>(static_cast<Underlying>(Pathogenesis::StateMalaria));
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);

        hd->pg_state =
            static_cast<Episode::State>(static_cast<Underlying>(Pathogenesis::StateMalaria) | Episode::SecondCase);

        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 0);
    }

    void testParasiteTest() {
        const DecisionTree dt_mic{
            .node =
                dt::Diagnostic{.diagnostic = "microscopy", .positive = treat_pkpd("sched1"), .negative = no_action()}};
        const DecisionTree dt_rdt{
            .node = dt::Diagnostic{.diagnostic = "RDT", .positive = treat_pkpd("sched1"), .negative = no_action()}};

        hd->pg_state = static_cast<Episode::State>(Pathogenesis::StateMalaria);
        const int N = 20000;
        const double LIM = .02;

        whm->totalDensity = 0.0; // no parasites (so we test specificity)
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_mic), 1 - 0.75, LIM);
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_rdt), 1 - 0.942, LIM);

        whm->totalDensity = 80.0; // a few parasites
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_mic), 0.96815, LIM);
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_rdt), 0.90599, LIM);

        whm->totalDensity = 2000.0; // lots of parasites
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_mic), 0.99867, LIM);
        TS_ASSERT_DELTA(prop_treatments_n_reps(N, dt_rdt), 0.99584, LIM);
    }

    void testAgeSwitch() {
        const DecisionTree tree{.node = dt::Age{.groups = {{.lower_bound = 0.0, .tree = treat_pkpd("sched1")},
                                                           {.lower_bound = 2.5, .tree = no_action()},
                                                           {.lower_bound = 50.0, .tree = treat_pkpd("sched1")}}}};

        hd->age_years = 1;
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);
        hd->age_years = 2.5;
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 0);
        hd->age_years = 50;
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);
        hd->age_years = 1e6; // there is no upper bound, so this should work!
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);
    }

    void testSimpleTreat() {
        TS_ASSERT_EQUALS(whm->lastTimeLiver, Sim::never());
        TS_ASSERT_EQUALS(whm->lastTimeBlood, Sim::never());

        // 0 time steps liver, 1 blood (using 1 day TS)
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, treat_simple(in_steps(0), in_steps(1))), 1);
        TS_ASSERT_EQUALS(whm->lastTimeLiver, 0);
        TS_ASSERT_EQUALS(whm->lastTimeBlood, 1 * 5);

        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, treat_simple(in_days(15), in_steps(-1))), 1);
        TS_ASSERT_EQUALS(whm->lastTimeLiver, 3 * 5);
        TS_ASSERT_EQUALS(whm->lastTimeBlood, -1 * 5);
    }

    double run_and_get_mg_prescribed(const DecisionTree& tree, double age) {
        hd->age_years = age;
        UnittestUtil::clearMedicateQueue(whm->pkpd);
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);
        return UnittestUtil::getPrescribedMg(whm->pkpd);
    }

    void testDosing() {
        const DecisionTree dt1 = treat_pkpd("sched1");

        // Test our dosing table. Set with a multiplier of 1 below 5 and 5 from 5.
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt1, 0), 6, 1e-8);
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt1, 4.9), 6, 1e-8);
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt1, 5), 30, 1e-8);
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt1, 99), 30, 1e-8);

        const DecisionTree dt2 = treat_pkpd("sched2");

        // Test our dosing table. Set with a multiplier of 1 below 5 and 5 from 5.
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt2, 0), 7, 1e-8);
        TS_ASSERT_DELTA(run_and_get_mg_prescribed(dt2, 99), 35, 1e-8);
    }

    std::vector<double> run_and_get_times_prescribed(const DecisionTree& tree) {
        UnittestUtil::clearMedicateQueue(whm->pkpd);
        TS_ASSERT_EQUALS(prop_treatments_n_reps(1, tree), 1);
        return UnittestUtil::get_prescribed_times(whm->pkpd);
    }

    void test_treat_pkpd_delays_every_dose_by_delay_h() {
        const std::vector<double> undelayed = run_and_get_times_prescribed(treat_pkpd("sched1"));
        const DecisionTree delayed{
            .node = std::vector<dt::TreatPkpd>{{.schedule = "sched1", .dosage = "dosage1", .delay_h = 36.0}}};
        const std::vector<double> times = run_and_get_times_prescribed(delayed);
        TS_ASSERT(!undelayed.empty());
        TS_ASSERT_EQUALS(times.size(), undelayed.size());
        for (size_t i = 0; i < times.size() && i < undelayed.size(); ++i)
            TS_ASSERT_DELTA(times[i], undelayed[i] + 1.5, 1e-12);
    }

    void test_library_keeps_uncomplicated_nodes_with_different_memory() {
        Clinical::DecisionTreeLibrary library = make_library();
        TS_ASSERT_EQUALS(&library.create(uncomplicated(in_steps(1)), true),
                         &library.create(uncomplicated(in_steps(1)), true));
        TS_ASSERT_DIFFERS(&library.create(uncomplicated(in_steps(0)), true),
                          &library.create(uncomplicated(in_steps(1)), true));
    }

    void test_library_keeps_treat_simple_nodes_with_different_durations() {
        Clinical::DecisionTreeLibrary library = make_library();
        TS_ASSERT_EQUALS(&library.create(treat_simple(in_steps(0), in_steps(1)), true),
                         &library.create(treat_simple(in_steps(0), in_steps(1)), true));
        TS_ASSERT_DIFFERS(&library.create(treat_simple(in_steps(1), in_steps(1)), true),
                          &library.create(treat_simple(in_steps(0), in_steps(1)), true));
        TS_ASSERT_DIFFERS(&library.create(treat_simple(in_steps(0), in_steps(5)), true),
                          &library.create(treat_simple(in_steps(0), in_steps(1)), true));
    }

    void test_case_type_under_severe_only_in_uncomplicated_trees() {
        const DecisionTree tree{.node = dt::Severe{.positive = case_type(), .negative = no_action()}};
        Clinical::DecisionTreeLibrary library = make_library();
        TS_ASSERT_THROWS_NOTHING(library.create(tree, true));
        bool rejected = false;
        try {
            library.create(tree, false);
        } catch (const util::XmlScenarioError&) {
            rejected = true;
        }
        TS_ASSERT(rejected);
    }

    void test_multiple_reports_a_screening_by_any_child() {
        const DecisionTree screening{
            .node = dt::Multiple{
                .diagnostic = {{.diagnostic = "microscopy", .positive = no_action(), .negative = no_action()}}}};
        const DecisionTree treatment{
            .node = dt::Multiple{.treat_simple = {{.duration_liver = in_steps(0), .duration_blood = in_steps(1)}}}};

        whm->totalDensity = 0.0;
        Clinical::DecisionTreeLibrary library = make_library();
        TS_ASSERT(library.create(screening, true).exec(*hd).screened);
        TS_ASSERT(!library.create(treatment, true).exec(*hd).screened);
    }

    void test_empty_tree_is_unterminated() {
        Clinical::DecisionTreeLibrary library = make_library();
        for (const DecisionTree& tree : {DecisionTree{}, DecisionTree{.node = std::vector<dt::Deploy>{}},
                                         DecisionTree{.node = std::vector<dt::Report>{}}}) {
            bool rejected = false;
            try {
                library.create(tree, true);
            } catch (const util::XmlScenarioError&) {
                rejected = true;
            }
            TS_ASSERT(rejected);
        }
    }

private:
    static Clinical::DecisionTreeLibrary make_library() {
        return {unittest_options::diagnostics,          UnittestUtil::pk_pd_params(), UnittestUtil::clock().from_ts(5),
                unittest_options::intervention_manager, UnittestUtil::clock(),        unittest_options::command_line};
    }

    static DecisionTree no_action() { return {.node = dt::NoTreatment{}}; }

    static DecisionTree treat_pkpd(const std::string& schedule) {
        return {.node = std::vector<dt::TreatPkpd>{{.schedule = schedule, .dosage = "dosage1"}}};
    }

    static DecisionTree case_type() {
        return {.node = dt::CaseType{.first_line = no_action(), .second_line = no_action()}};
    }

    static DecisionTree uncomplicated(config::Duration memory) {
        return {.node = dt::Uncomplicated{.memory = memory, .positive = no_action(), .negative = no_action()}};
    }

    static DecisionTree treat_simple(config::Duration liver, config::Duration blood) {
        return {.node = std::vector<dt::TreatSimple>{{.duration_liver = liver, .duration_blood = blood}}};
    }

    std::unique_ptr<Host::Human> human;
    WHMock* whm;
    std::unique_ptr<CMHostData> hd;
};

#endif
