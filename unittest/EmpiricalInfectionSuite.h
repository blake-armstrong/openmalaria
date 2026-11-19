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

#ifndef Hmod_EmpiricalInfectionSuite
#define Hmod_EmpiricalInfectionSuite

#include <cxxtest/TestSuite.h>
#include "UnittestUtil.h"
#include "ExtraAsserts.h"
#include "components/infection/EmpiricalInfection.h"
#include "components/within_host/CommonWithinHost.h"
#include "core/util/random.h"
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>

using namespace OM::WithinHost;

const bool dump_emprical = false;

class EmpiricalInfectionSuite : public CxxTest::TestSuite {
public:
    static OM::config::ResourceFile file(const std::string& path) {
        std::ifstream stream(path);
        std::ostringstream text;
        text << stream.rdbuf();
        return {.path = path, .text = text.str()};
    }

    EmpiricalInfectionSuite() : m_rng(0, 0) {}

    void setUp() {
        m_rng.seed(3978236241, 721347520444481703);
        UnittestUtil::initTime(1);
        params = EmpiricalInfectionParams(file("autoRegressionParameters.csv"));
        // pkpdID (1st value) isn't important since we're not using drug model here:
        infection =
            new EmpiricalInfection(params, UnittestUtil::clock().now_or_ts0(), UnittestUtil::infection_latent_p(),
                                   m_rng, 0xFFFFFFFF, InfectionOrigin::Indigenous, 1);
        for (SimTime d = UnittestUtil::clock().ts1(), end = UnittestUtil::clock().ts1() + Sim::from_days(15); d < end;
             d = d + Sim::one_day()) {
            // blood stage starts 15 days after creation
            UnittestUtil::incrTime(Sim::one_day());
            infection->update(m_rng, 1.0, d, std::numeric_limits<double>::quiet_NaN());
        }
    }
    void tearDown() { delete infection; }

    void testNewInf() { TS_ASSERT_APPROX(infection->get_density(), 0.00000000000000000); }

    // Parasite growth is stochastic, so there's not a lot we can test, except for reproducability
    void testUpdatedInf() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 11.209717);
    }
    void testUpdated2Inf() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 0.63470257);
    }
    void testUpdated3Inf() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 3.1082018);
    }
    void testUpdated4Inf() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 0.34730828);
    }
    void testUpdatedInf1() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 11.209717);
    }

    void testUpdatedReducedInf() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 0.1, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        // This is, as expected, 1/10th of that in testUpdated2Inf
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 0.063470257);
    }
    void testUpdatedReducedInf2() {
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 0.1, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        UnittestUtil::incrTime(UnittestUtil::clock().one_ts());
        infection->update(m_rng, 1.0, UnittestUtil::clock().ts1(), std::numeric_limits<double>::quiet_NaN());
        // This is completely different due to stochasitic effects
        if (dump_emprical)
            std::cout << std::setprecision(8) << infection->get_density() << std::endl;
        TS_ASSERT_APPROX(infection->get_density(), 0.28751462);
    }

private:
    EmpiricalInfectionParams params;
    CommonInfection* infection;
    LocalRng m_rng;
};

#endif
