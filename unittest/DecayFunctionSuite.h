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

#ifndef Hmod_DecayFunctionSuite
#define Hmod_DecayFunctionSuite

#include <cxxtest/TestSuite.h>
#include "UnittestUtil.h"
#include "ExtraAsserts.h"
#include "core/config/decay_function.h"
#include "core/util/DecayFunction.h"
#include "time_values.h"

using ::OM::util::DecayFunction;

class DecayFunctionSuite : public CxxTest::TestSuite {
public:
    DecayFunctionSuite() : m_rng(0, 0), df_elt{.l = in_years(10), .k = 1.6} {}

    void setUp() {
        m_rng.seed(0, 721347520444481703);
        UnittestUtil::initTime(5);
    }

    void testBad() {
        df_elt.function = "unknown";
        std::string errMsg = "decay function DecayFunctionSuite of type unknown unrecognized";
        std::string message;
        try {
            df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                            unittest_options::command_line);
        } catch (const std::runtime_error& e) {
            message = e.what();
        }
        TS_ASSERT_EQUALS(message, errMsg);
    }

    void testConstant() {
        df_elt.function = "constant";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        // Second test: with an appropriately sampled helper value, we should get the results we want
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(10)), 1.0);
        // Third test: time of decay (age plus now) should always be in the future
        TS_ASSERT_EQUALS(df->sample_age_of_decay(m_rng), Sim::future());
    }

    void testStep() {
        df_elt.function = "step";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.0);
        TS_ASSERT_EQUALS(df->sample_age_of_decay(m_rng), Sim::from_years_i(10));
    }

    void testLinear() {
        df_elt.function = "linear";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 0.4);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.0);
    }

    void testExponential() {
        df_elt.function = "exponential";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 0.65975394736842108);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.25);
    }

    void testWeibull() {
        df_elt.function = "weibull";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 0.73631084210526321);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.122306);
    }

    void testHill() {
        df_elt.function = "hill";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 0.6936673684210527);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.24805074736842106);
    }

    void testSmoothCompact() {
        df_elt.function = "smooth-compact";
        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 1.0);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(6)), 0.40656965789473687);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.0);
    }

    void testEmax() {
        df_elt.function = "emax";
        df_elt.emax = 0.8;
        df_elt.ic50 = 1.0;
        df_elt.slope = 1.0;
        df_elt.initial_concentration = 2.0;
        df_elt.decay.clear();
        df_elt.decay.push_back({.function = "exponential", .l = in_years(10)});

        df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                        unittest_options::command_line);
        std::unique_ptr<DecayFunction> dHet = df->het_sample(m_rng);
        TS_ASSERT_APPROX(dHet->eval(Sim::zero()), 0.5333333333333333);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(10)), 0.4);
        TS_ASSERT_APPROX(dHet->eval(Sim::from_years_i(20)), 0.26666666666666666);
    }

    void testEmaxBadIC50() {
        df_elt.function = "emax";
        df_elt.emax = 0.8;
        df_elt.ic50 = -1.0;
        df_elt.slope = 0.5;
        df_elt.initial_concentration = 2.0;
        df_elt.decay.clear();
        df_elt.decay.push_back({.function = "constant"});

        std::string errMsg = "Emax function: IC50 must be > 0, got -1.000000";
        std::string message;
        try {
            df = DecayFunction::make_object(df_elt, "DecayFunctionSuite", UnittestUtil::clock(),
                                            unittest_options::command_line);
        } catch (const std::runtime_error& e) {
            message = e.what();
        }
        TS_ASSERT_EQUALS(message, errMsg);
    }

private:
    LocalRng m_rng;
    OM::config::DecayFunction df_elt;
    std::unique_ptr<DecayFunction> df;
};

#endif
