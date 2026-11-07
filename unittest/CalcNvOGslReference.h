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

#ifndef HMOD_UNITTEST_CALC_NVO_GSL_REFERENCE
#define HMOD_UNITTEST_CALC_NVO_GSL_REFERENCE

#include <vector>

namespace calc_nvo_gsl_reference {

struct Intermediates {
    int eta = 0;
    std::vector<double> xtp;
    std::vector<double> inv1_xtp;
    std::vector<double> jacobian;
    double spectral_radius = 0.0;
};

Intermediates intermediates(int thetap, int tau, int thetas, int n, int m, const std::vector<double>& ni,
                            const std::vector<double>& alphai, double muv_a, double thetad,
                            const std::vector<double>& p_bi, const std::vector<double>& p_ci,
                            const std::vector<double>& p_di, const std::vector<double>& p_ei,
                            const std::vector<double>& kvi_init);

double calc_init_mosq_emerge_rate(std::vector<double>& mosq_emerge_rate_vector, int thetap, int tau, int thetas, int n,
                                  int m, const std::vector<double>& ni, const std::vector<double>& alphai, double muv_a,
                                  double thetad, const std::vector<double>& p_bi, const std::vector<double>& p_ci,
                                  const std::vector<double>& p_di, const std::vector<double>& p_ei,
                                  const std::vector<double>& kvi_init, const std::vector<double>& sv_init);

}

#endif
