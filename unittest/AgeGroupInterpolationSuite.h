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

#ifndef Hmod_AgeGroupInterpolationSuite
#define Hmod_AgeGroupInterpolationSuite

#include <cxxtest/TestSuite.h>
#include "UnittestUtil.h"
#include "ExtraAsserts.h"
#include "core/util/AgeGroupInterpolation.h"
#include "core/config/age_group_values.h"

using util::AgeGroupInterpolator;

class AgeGroupInterpolationSuite : public CxxTest::TestSuite {
public:
    AgeGroupInterpolationSuite() {
        // Set maximum age to 90 years:
        UnittestUtil::initTime(5);
        for (size_t i = 0; i < dataLen; ++i) {
            age_groups.groups.push_back({.lower_bound = stdLbounds[i], .value = stdValues[i]});
        }
    }
    ~AgeGroupInterpolationSuite() {}

    void setUp() {}
    void tearDown() {}

    void testDummy() {
        AgeGroupInterpolator o;
        bool thrown = false;
        try {
            o.eval(5.7);
        } catch (const std::exception&) {
            thrown = true;
        }
        TS_ASSERT(thrown);
    }

    void testPiecewiseConst() {
        age_groups.interpolation = "none";
        AgeGroupInterpolator o;
        o.set(age_groups, "testPiecewiseConst", UnittestUtil::clock());
        for (size_t i = 0; i < testLen; ++i) {
            TS_ASSERT_APPROX(o.eval(testAges[i]), piecewiseConstValues[i]);
        }
    }

    void testLinearInterp() {
        age_groups.interpolation = "linear";
        AgeGroupInterpolator o;
        o.set(age_groups, "testLinearInterp", UnittestUtil::clock());
        for (size_t i = 0; i < testLen; ++i) {
            TS_ASSERT_APPROX(o.eval(testAges[i]), linearInterpValues[i]);
        }
    }

    void test_samples_are_of_the_values_as_set() {
        age_groups.interpolation = "linear";
        AgeGroupInterpolator o;
        o.set(age_groups, "testSamples", UnittestUtil::clock());
        const std::vector<std::pair<double, double>> as_set = o.samples(UnittestUtil::clock());
        o.scale(2.0);
        TS_ASSERT_EQUALS(o.name(), "testSamples");
        TS_ASSERT(o.samples(UnittestUtil::clock()) == as_set);
        TS_ASSERT_EQUALS(as_set.front().first, 0.0);
        TS_ASSERT_APPROX(as_set.front().second, o.eval(0.0) / 2.0);
        TS_ASSERT_LESS_THAN(as_set.back().first, Sim::in_years(UnittestUtil::clock().max_human_age()));
    }

private:
    static const size_t dataLen = 5;
    static const size_t testLen = 8;
    static const double stdLbounds[dataLen];
    static const double stdValues[dataLen];
    static const double testAges[testLen];
    static const double piecewiseConstValues[testLen];
    static const double linearInterpValues[testLen];
    OM::config::AgeGroupValues age_groups;
};

const double AgeGroupInterpolationSuite::stdLbounds[] = {0, 5, 10, 15, 60};
const double AgeGroupInterpolationSuite::stdValues[] = {6.08, 3.81, 2.62, 4.05, 5.41};
const double AgeGroupInterpolationSuite::testAges[] = {
    // various ages, designed to test limits, boundary points and interpolation
    15.2, 18.09, 7.0, 2.5, 0.0, 20.0, 900.0, 62.0};
const double AgeGroupInterpolationSuite::piecewiseConstValues[] = {
    4.0499999999999998, 4.0499999999999998, 3.8100000000000001, 6.0800000000000001,
    6.0800000000000001, 4.0499999999999998, 5.4100000000000001, 5.4100000000000001};
const double AgeGroupInterpolationSuite::linearInterpValues[] = {
    2.7744400000000002, 2.9397479999999998, 4.0369999999999999, 6.0800000000000001,
    6.0800000000000001, 3.0489999999999999, 5.4100000000000001, 4.938533333333333};

#endif
