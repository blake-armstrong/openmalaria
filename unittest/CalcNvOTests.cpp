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

#include "CalcNvOGslReference.h"

#include "components/transmission/anopheles/CalcNvO.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstddef>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::WithinULP;

constexpr int DaysInYear = 365;
constexpr std::size_t HalfYear = DaysInYear / 2;
constexpr double ProbBiting = 0.95;
constexpr double ProbFindRestSite = 0.95;
constexpr double ProbResting = 0.99;
constexpr double ProbOvipositing = 0.88;
constexpr double MeanHumanKappa = 0.0224;
constexpr double GuessPerSv = 5.3;

struct NvoCase {
    std::string name;
    int tau = 3;
    int thetas = 11;
    std::vector<double> ni{150.0, 1.0};
    std::vector<double> alphai{0.0041184, 0.11628};
    int m = 1;
    double muv_a = 0.23622;
    double thetad = 0.33;
    double prob_ovipositing = ProbOvipositing;
    double sv_mean = 1.34;
    double sv_log_amplitude = 0.9;
    double kvi_amplitude = 0.45;
    double sv_step_ratio = 1.0;
    std::string error_prefix;
};

struct NvoInputs {
    std::vector<double> nv0;
    int n = 0;
    std::vector<double> p_bi, p_ci, p_di, p_ei, kvi, sv;
};

NvoInputs make_inputs(const NvoCase& c) {
    NvoInputs in;
    in.n = static_cast<int>(c.ni.size());
    const auto n = static_cast<std::size_t>(in.n);
    in.p_bi.assign(n, ProbBiting);
    in.p_ci.assign(n, ProbFindRestSite);
    in.p_di.assign(n, ProbResting);
    in.p_ei.assign(n, c.prob_ovipositing);
    in.kvi.assign(n * DaysInYear, 0.0);
    in.sv.resize(DaysInYear);
    in.nv0.resize(DaysInYear);
    for (std::size_t k = 0; k < DaysInYear; ++k) {
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(k) / DaysInYear;
        for (std::size_t i = 0; std::cmp_less(i, c.m); ++i) {
            in.kvi[k * n + i] = MeanHumanKappa * (1.0 + c.kvi_amplitude * std::cos(phase + 1.0));
        }
        const double step = k < HalfYear ? 1.0 : c.sv_step_ratio;
        in.sv[k] = step * c.sv_mean * std::exp(c.sv_log_amplitude * std::cos(phase));
        in.nv0[k] = GuessPerSv * in.sv[k];
    }
    return in;
}

std::vector<NvoCase> grid() {
    std::vector<NvoCase> cases;
    cases.push_back({.name = "ExactNv0 gambiae"});
    cases.push_back({.name = "ExactNv0 funestus", .alphai = {0.011586, 0.045077}, .muv_a = 0.64649, .sv_mean = 0.204});
    cases.push_back({.name = "flat Sv", .sv_log_amplitude = 0.0});
    cases.push_back({.name = "mild Sv seasonality", .sv_log_amplitude = 0.4});
    cases.push_back({.name = "constant Kvi", .kvi_amplitude = 0.0});
    cases.push_back({.name = "humans only", .ni = {150.0}, .alphai = {0.0041184}});
    cases.push_back(
        {.name = "two human groups and animals", .ni = {100.0, 50.0, 1.0}, .alphai = {0.004, 0.006, 0.1}, .m = 2});
    cases.push_back({.name = "tau 2, thetas 10", .tau = 2, .thetas = 10});
    cases.push_back({.name = "tau 4, thetas 10", .tau = 4, .thetas = 10});
    cases.push_back({.name = "tau 3, thetas 12", .thetas = 12});
    cases.push_back({.name = "steep Sv", .sv_log_amplitude = 3.0});
    cases.push_back({.name = "unstable orbit",
                     .alphai = {0.1, 0.5},
                     .prob_ovipositing = 3.0,
                     .error_prefix = "Spectral radius of Xtp >= 1.0"});
    cases.push_back({.name = "Sv drops a hundredfold",
                     .sv_step_ratio = 0.01,
                     .error_prefix = "The exact emergence solver produced negative emergence rates"});
    return cases;
}

struct Outcome {
    std::vector<double> nv0;
    std::string error;
};

template <class Solver> Outcome run(Solver solver, const NvoCase& c) {
    NvoInputs in = make_inputs(c);
    Outcome out;
    try {
        solver(in.nv0, DaysInYear, c.tau, c.thetas, in.n, c.m, c.ni, c.alphai, c.muv_a, c.thetad, in.p_bi, in.p_ci,
               in.p_di, in.p_ei, in.kvi, in.sv);
    } catch (const OM::util::BaseException& e) {
        out.error = e.what();
    }
    out.nv0 = in.nv0;
    return out;
}

Outcome run_production(const NvoCase& c) { return run(&calc_init_mosq_emerge_rate, c); }

Outcome run_reference(const NvoCase& c) { return run(&calc_nvo_gsl_reference::calc_init_mosq_emerge_rate, c); }

TEST_CASE("calc_init_mosq_emerge_rate matches the GSL reference", "[M5][transmission][anopheles]") {
    for (const NvoCase& c : grid()) {
        CAPTURE(c.name);
        const Outcome expected = run_reference(c);
        const Outcome actual = run_production(c);
        CHECK(expected.error.empty() == c.error_prefix.empty());
        CHECK(expected.error.starts_with(c.error_prefix));
        CHECK(actual.error == expected.error);
        REQUIRE(actual.nv0.size() == expected.nv0.size());
        for (std::size_t k = 0; k < expected.nv0.size(); ++k) {
            CAPTURE(k);
            CHECK_THAT(actual.nv0[k], WithinULP(expected.nv0[k], 0));
        }
    }
}

}
