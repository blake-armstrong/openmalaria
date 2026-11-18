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

#include "components/host/PopulationAgeStructure.h"
#include "core/Global.h"
#include "core/util/errors.h"

#include <cmath>
#include <gsl_vector_double.h>
#include <gsl/gsl_multimin.h>
#include <fstream>

namespace OM {
using namespace OM::util;

namespace {

struct DemographyFit {
    explicit DemographyFit(const config::Demography& demography);

    double set_demo_parameters(double param1, double param2);
    void calc_cum_age_prop(std::vector<double>& cum_age_prop, const TimeSettings& clock) const;

    std::vector<double> age_group_bounds;
    std::vector<double> age_group_percent;
    double mu0 = 0.0;
    double mu1 = 0.0;
    double alpha0 = 0.0;
    double alpha1 = 0.0;
    static constexpr double Rho = 0.0;
};

double w_calc_rss(const gsl_vector* v, void* params) {
    const double x = gsl_vector_get(v, 0);
    const double y = gsl_vector_get(v, 1);

    return static_cast<DemographyFit*>(params)->set_demo_parameters(x, y);
}

void minimize_calc_rss(DemographyFit& fit, double param1, double param2) {
    gsl_vector* step_size = gsl_vector_alloc(2);
    gsl_vector_set_all(step_size, 0.1);

    gsl_vector* initial_values = gsl_vector_alloc(2);
    gsl_vector_set(initial_values, 0, param1);
    gsl_vector_set(initial_values, 1, param2);

    gsl_multimin_function minex_func;
    minex_func.f = &w_calc_rss;
    minex_func.params = &fit;
    minex_func.n = 2;

    const gsl_multimin_fminimizer_type* t = gsl_multimin_fminimizer_nmsimplex;
    gsl_multimin_fminimizer* minimizer = gsl_multimin_fminimizer_alloc(t, 2);
    gsl_multimin_fminimizer_set(minimizer, &minex_func, initial_values, step_size);

    for (size_t iter = 0; iter < 100; ++iter) {
        if (gsl_multimin_fminimizer_iterate(minimizer))
            throw TRACED_EXCEPTION("gsl_multimin_fminimizer_iterate failed", util::error::GSL);

        const double size = gsl_multimin_fminimizer_size(minimizer);
        const int status = gsl_multimin_test_size(size, 1e-2);
        if (status == GSL_SUCCESS)
            break;
    }
    // Call again to set final value.
    w_calc_rss(minimizer->x, &fit);

    gsl_vector_free(initial_values);
    gsl_vector_free(step_size);
    gsl_multimin_fminimizer_free(minimizer);
}

DemographyFit::DemographyFit(const config::Demography& demography) {
    // mu1, alpha1: These are estimated here
    // mu0, alpha0: These are fixed alpha0=4.0, mu0 calculated from the other parameters
    // rho - population growth rate (input)

    //Get lower and upper age bounds for age groups and cumulative precentage of population from field data
    double sumperc = 0.0;
    const std::vector<config::DemographyAgeGroup>& group = demography.age_groups;

    const size_t ngroups = group.size() + 1;
    age_group_bounds.resize(ngroups + 1, 0);
    age_group_percent.resize(ngroups, 0);

    //Add age group for first month of life
    age_group_bounds[0] = 0.0;
    age_group_bounds[1] = 1.0 / 12.0;
    age_group_percent[0] = 0.0;
    for (size_t i = 1; i < ngroups; i++) {
        age_group_bounds[i + 1] = group[i - 1].upper_bound;
        age_group_percent[i] = group[i - 1].pop_percent;
        sumperc += age_group_percent[i];
    }
    sumperc = 100.0 / sumperc; // multiplier to get percentages
    for (size_t i = 0; i < ngroups; i++) {
        age_group_percent[i] = age_group_percent[i] * sumperc;
    }

    /* NOTE: unused --- why?
    double tol = 0.00000000001;
    int maxcal = 500000;
    int npar = 2;
    int iw = 3; */
    const double p1 = 0.371626412;
    const double p2 = 0.841209593;
    // returns "double rss":
    minimize_calc_rss(*this, p1, p2);
}

double DemographyFit::set_demo_parameters(double param1, double param2) {
    const double imr = 0.1;
    const double m_inf = -log(1 - imr);

    mu1 = exp(param1) / 100;
    alpha1 = exp(param2) / 100;
    alpha0 = 4.0;
    mu0 = (m_inf - mu1 * (exp(alpha1 * 0.5) - 1) * alpha0) / (alpha1 * (1 - exp(-alpha0 * 0.5)));

    const size_t ngroups = age_group_percent.size();
    double sumpred = 0.0;
    std::vector<double> m(ngroups, 0);
    std::vector<double> pred(ngroups, 0);

    for (size_t i = 0; i < ngroups - 1; i++) {
        const double midpt = (age_group_bounds[i + 1] + age_group_bounds[i]) * 0.5;
        const double m1 = mu0 * (1.0 - exp(-alpha0 * midpt)) / alpha0;
        const double m2 = mu1 * (exp(alpha1 * midpt) - 1.0) / alpha1;
        m[i] = m1 + m2;
        pred[i] = (age_group_bounds[i + 1] - age_group_bounds[i]) * exp(-Rho * midpt - m[i]);
        sumpred += pred[i];
    }
    for (size_t i = 0; i < ngroups - 1; i++) {
        pred[i] = pred[i] / sumpred * 100.0;
    }
    const double l_inf = exp(-Rho * 0.5 - m[1]);
    const double m_nn = -log(1.0 - 0.4 * (1 - exp(-m[1])));
    const double l1 = 1.0 / 12.0 * exp(-Rho / 24.0 - m_nn);
    const double perc_inf = age_group_percent[0] + age_group_percent[1];
    age_group_percent[0] = perc_inf * l1 / l_inf;
    age_group_percent[1] = perc_inf - age_group_percent[0];

    double result = 0.0;
    for (size_t i = 0; i < ngroups - 1; i++) {
        const double residual = log(pred[i]) - log(age_group_percent[i]);
        result += residual * residual;
    }
    return result;
}

void DemographyFit::calc_cum_age_prop(std::vector<double>& cum_age_prop, const TimeSettings& clock) const {
    cum_age_prop[0] = 0.0;
    for (size_t j = 1; j < cum_age_prop.size(); ++j) {
        const SimTime age = clock.from_ts(static_cast<int>(cum_age_prop.size() - j - 1));
        const double age_years = Sim::in_years(age);
        const double m1s = (mu0 * (1.0 - exp(-alpha0 * age_years)) / alpha0);
        const double m2s = (mu1 * (exp(alpha1 * age_years) - 1.0) / alpha1);
        const double ms = m1s + m2s;
        double predperc = exp(-Rho * age_years - ms);
        if (age >= clock.max_human_age()) {
            predperc = 0.0;
        }
        cum_age_prop[j] = cum_age_prop[j - 1] + predperc;
    }
    const double total_cum_pc = cum_age_prop[cum_age_prop.size() - 1];
    for (size_t j = 1; j < cum_age_prop.size(); ++j) {
        //Scale using the total cumAgeProp
        cum_age_prop[j] = cum_age_prop[j] / total_cum_pc;
    }
}

}

AgeStructure::AgeStructure(const config::Demography& demography, const TimeSettings& clock) {
    // this number of cells are needed:
    cum_age_prop.resize(clock.in_steps(clock.max_human_age()) + 1);

    const DemographyFit fit(demography);
    fit.calc_cum_age_prop(cum_age_prop, clock);
}

int AgeStructure::target_cum_pop(size_t age_steps, int target_pop) const {
    const size_t index = cum_age_prop.size() - 1 - age_steps;
    return static_cast<int>(floor(cum_age_prop[index] * target_pop + 0.5));
}

}
