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

#ifndef HMOD_CALC_NVO_DETAIL
#define HMOD_CALC_NVO_DETAIL

#include <Eigen/Core>

#include <span>
#include <vector>

namespace calc_nvo {

using Matrix = Eigen::MatrixXd;
using Vector = Eigen::VectorXd;
using RowMajorMatrix = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;

struct Hosts {
    int n;
    int m;
    std::span<const double> ni;
    std::span<const double> alphai;
    double muv_a;
    double thetad;
    std::span<const double> p_bi;
    std::span<const double> p_ci;
    std::span<const double> p_di;
    std::span<const double> p_ei;
};

std::vector<Matrix> calc_upsilon(int thetap, int eta, int mt, int tau, int thetas, const Hosts& hosts,
                                 const Eigen::Ref<const RowMajorMatrix>& kvi);

Matrix func_x(const std::vector<Matrix>& upsilon, int t, int s, int eta);

double calc_spectral_radius(const Matrix& a);

Matrix calc_inv1minus_a(const Matrix& a);

std::vector<Vector> calc_xp(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0,
                            const Matrix& inv1_xtp);

std::vector<Vector> calc_xp_pre_performance_patch(const std::vector<Matrix>& upsilon,
                                                  const Eigen::Ref<const Vector>& nv0, const Matrix& inv1_xtp);

Vector calc_sv_diff(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0,
                    const Eigen::Ref<const Vector>& sv_from_eir, const Matrix& inv1_xtp, int mt);

Matrix calc_sv_jacobian(const std::vector<Matrix>& upsilon, const Matrix& inv1_xtp, int mt);

int solve_nv0_rootfind(Eigen::Ref<Vector> nv0, const Eigen::Ref<const Vector>& sv_from_eir,
                       const std::vector<Matrix>& upsilon, const Matrix& inv1_xtp, int mt);

Vector solve_nv0_linear(const Eigen::Ref<const Vector>& sv_from_eir, const std::vector<Matrix>& upsilon,
                        const Matrix& inv1_xtp, int mt);

}

#endif
