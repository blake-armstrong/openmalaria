/* This file is part of mcdnsa.
 * 
 * Copyright (C) 2005,2006,2007,2008 Swiss Tropical Institute
 * 
 * mcdnsa is free software; you can redistribute it and/or modify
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

/* Entomology model coordinator: Nakul Chitnis. */

#include "components/transmission/anopheles/CalcNvO.h"
#include "components/transmission/anopheles/CalcNvODetail.h"

#include "core/util/errors.h"
#include "core/util/logging.h"

#include <Eigen/Eigenvalues>
#include <Eigen/LU>
#include <gsl/gsl_errno.h>
#include <gsl/gsl_multiroots.h>
#include <gsl/gsl_sf.h>

#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

namespace calc_nvo {
namespace {

std::size_t to_size(int n) { return static_cast<std::size_t>(n); }

struct GslVectorFree {
    void operator()(gsl_vector* v) const { gsl_vector_free(v); }
};
struct MultirootSolverFree {
    void operator()(gsl_multiroot_fsolver* s) const { gsl_multiroot_fsolver_free(s); }
};

struct SvDiffParams {
    const std::vector<Matrix>* upsilon;
    const Matrix* inv1_xtp;
    const Eigen::Ref<const Vector>* sv_from_eir;
    int mt;
};

/* CalcPSTS() calculates probabilities of surviving the extrinsic
 * incubation period (or part of). The returned variables are the sums
 * to $k_+$ and $k_{l+}$ (including the binomial coefficients and 
 * probabilities in (2.3c) of the paper. 
 *
 * Currently, this returns scalar values because neither $P_A$, nor
 * $P_{df}$, depend on the phase of the period.
 *
 * Note that sumklplus here is defined as sumlv in MATLAB.
 * 
 * sumkplusPtr and sumklplus are OUT parameters.
 * All other parameters are IN parameter.
 */
void calc_psts(double& sumkplus, std::vector<double>& sumklplus, int thetas, int tau, double pa, double pdf) {
    const int kplus = thetas / tau - 1; // $k_+$ in model.

    // Evaluate sumkplus
    sumkplus = 0.;
    for (int j = 0; j <= kplus; j++) {
        const double tempbin = gsl_sf_choose(thetas - (j + 1) * tau + j, j); // binomial
        const double temppap = pow(pa, thetas - (j + 1) * tau);
        const double temppdfp = pow(pdf, j);
        const double temp = tempbin * temppap * temppdfp;
        sumkplus = sumkplus + temp;
    }

    // Evaluate sumklplus
    for (int l = 1; l <= tau - 1; l++) {
        const int klplus = (thetas + l) / tau - 2; // $k_{l+}$ in model.
        sumklplus[to_size(l - 1)] = 0;

        for (int j = 0; j <= klplus; j++) {
            const double tempbin = gsl_sf_choose(thetas + l - (j + 2) * tau + j, j); // binomial
            const double temppap = pow(pa, thetas + l - (j + 2) * tau);
            const double temppdfp = pow(pdf, j + 1);
            const double temp = tempbin * temppap * temppdfp;
            sumklplus[to_size(l - 1)] = sumklplus[to_size(l - 1)] + temp;
        }
    }
}

Vector calc_x0p(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0, const Matrix& inv1_xtp) {
    const Eigen::Index eta = inv1_xtp.rows();
    Matrix tail = Matrix::Identity(eta, eta);
    Vector forcing = Vector::Zero(eta);
    for (Eigen::Index i = nv0.size() - 1; i >= 0; --i) {
        forcing += tail.col(0) * nv0(i);
        tail = tail * upsilon[static_cast<std::size_t>(i)];
    }
    return inv1_xtp * forcing;
}

std::vector<Vector> propagate_orbit(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0,
                                    Vector x0p) {
    std::vector<Vector> xp;
    xp.reserve(upsilon.size());
    xp.push_back(std::move(x0p));
    for (std::size_t t = 1; t < upsilon.size(); ++t) {
        Vector next = upsilon[t - 1] * xp[t - 1];
        next(0) += nv0(static_cast<Eigen::Index>(t - 1));
        xp.push_back(std::move(next));
    }
    return xp;
}

int calc_sv_diff_rf(const gsl_vector* x, void* p, gsl_vector* f) {
    if (x->stride != 1 || f->stride != 1) {
        return GSL_EINVAL;
    }
    const auto& params = *static_cast<const SvDiffParams*>(p);
    const Eigen::Map<const Vector> nv0(x->data, static_cast<Eigen::Index>(x->size));
    Eigen::Map<Vector>(f->data, static_cast<Eigen::Index>(f->size)) =
        calc_sv_diff(*params.upsilon, nv0, *params.sv_from_eir, *params.inv1_xtp, params.mt);
    return GSL_SUCCESS;
}

}

/* CalcUpsilon returns thetap
 * matrices assuming there is only one host of humans..
 * Each matrix is Upsilon(t).
 *
 * $Upsilon(t)$ is the evolution of the mosquito population over one
 * time step. There are three main system variables:
 * $N_v$: The total number of host-seeking mosquitoes.
 * $O_v$: The number of infected host-seeking mosquitoes.
 * $S_v$: The number of infectious host-seeking mosquitoes.
 *
 * As the difference equations go back more than one time step, 
 * the size of the system is larger than 3.
 * For $N_v$ and $O_v$, we need to go back mt steps.
 * For $S_v$ we need to go back tau steps.
 * So the size of the system, eta = 2 mt + tau.
 * The first column of Upsilon(t) (indexed by 0 in C) corresponds to
 * $N_v(t)$ - as it depends on the other paramters at previous times.
 * The (mt+1)^th column of Upsilon(t) (indexed by mt in C) corresponds to
 * $O_v(t)$ - as it depends on the other paramters at previous times.
 * The (2mt+1)^th column of Upsilon(t) (indexed by 2mt in C) corresponds to
 * $S_v(t)$ - as it depends on the other paramters at previous times.
 * All other columns have 1 in the subdiagonal.
 *
 * For now, we write this code assuming that the parameters where we
 * are ignoring dependence on host type, or phase of the period, (and
 * have defined as doubles) will remove doubles. We do not code for
 * generality. If we make changes to these data types later, we will
 * change the code then. We code this, as is, to make it easier now, 
 * as we do not know what parameters we will change. It should 
 * hopefully, not be too difficult to change the code later (and
 * create a new general CalcUpsilon). Let's hope....
 *
 * 
 * All parameters are IN parameters.
 */
std::vector<Matrix> calc_upsilon(int thetap, int eta, int mt, int tau, int thetas, const Hosts& hosts,
                                 const Eigen::Ref<const RowMajorMatrix>& kvi) {

    // $P_{dif}$: Probability that a mosquito finds a host on a given
    // night and then completes the feeding cycle and gets infected.
    std::vector<double> pdif(to_size(thetap));

    // $P_{duf}$: Probability that a mosquito finds a host on a given
    // night and then completes the feeding cycle and does not get infected.
    std::vector<double> pduf(to_size(thetap));

    // PA = exp(- (sum_i alpha_i N_i + mu_vA) * theta_d)
    // (computed in the same "sum then exp" style as the original code)
    double temp = 0.0;
    for (int i = 0; i < hosts.n; i++)
        temp += hosts.alphai[to_size(i)] * hosts.ni[to_size(i)];

    const double pa = exp(-(temp + hosts.muv_a) * hosts.thetad);

    // $P_{df}$: Probability that a mosquito finds a host on a given
    // night and then completes the feeding cycle.
    double pdf = 0.0;

    // Pdf = sum_i PAi_i * PBi_i * PCi_i * PDi_i * PEi
    for (int i = 0; i < hosts.n; i++) {
        const auto h = to_size(i);
        const double p_ai_i = (1.0 - pa) * (hosts.alphai[h] * hosts.ni[h]) / (temp + hosts.muv_a);
        pdf += p_ai_i * hosts.p_bi[h] * hosts.p_ci[h] * hosts.p_di[h] * hosts.p_ei[h];
    }

    // Precompute weights w[i] (independent of k)
    std::vector<double> w(to_size(hosts.n));
    const double denom = (temp + hosts.muv_a);

    for (int i = 0; i < hosts.n; ++i) {
        const auto h = to_size(i);
        const double p_ai_i = (1.0 - pa) * (hosts.alphai[h] * hosts.ni[h]) / denom;
        w[h] = p_ai_i * hosts.p_bi[h] * hosts.p_ci[h] * hosts.p_di[h] * hosts.p_ei[h];
    }

    // Evaluate Pdif and Pduf.
    // Pdif(k) = sum_i [ w_i * Kvi(k,i) ]
    // Pduf(k) = Pdf - Pdif(k)
    for (int k = 0; k < thetap; ++k) {
        double pdif_k = 0.0;

        // If only human groups can have non-zero Kvi, iterate only them:
        for (int i = 0; i < hosts.m; ++i) {
            pdif_k += w[to_size(i)] * kvi(k, i);
        }
        // If you want fully general (allow Kvi for any host), use i < n.

        if (pdif_k < 0.0)
            pdif_k = 0.0;
        if (pdif_k > pdf)
            pdif_k = pdf;

        pdif[to_size(k)] = pdif_k;
        pduf[to_size(k)] = pdf - pdif_k;
    }

    // The probability of a mosquito surviving the extrinsic incubation
    // period.
    // This is the sum of j from 0 to k_+ in (2.3c).
    double sumkplus = 0;

    // This is an array of the sums from 0 to k_{l+} in (2.3c).
    // Note that sumklplus here is defined as sumlv in MATLAB.
    std::vector<double> sumklplus(to_size(tau - 1));

    // Calculate probabilities of mosquito surviving the extrinsic
    // incubation period.
    // These currently do not depend on the phase of the period.
    calc_psts(sumkplus, sumklplus, thetas, tau, pa, pdf);

    // We start creating the matrices now.
    // Refer to Section 2.1 of JBD Paper for how this matrix is created.
    const Eigen::Index sv_row = 2 * static_cast<Eigen::Index>(mt);
    std::vector<Matrix> upsilon(to_size(thetap), Matrix::Zero(eta, eta));
    for (int k = 0; k < thetap; k++) {
        Matrix& u = upsilon[to_size(k)];

        for (int i = 0; i < eta; i++) {
            // Set 1's along the subdiagonal of all rows except the three
            // rows for the the main system variables.
            if (!((i == 0) || (i == mt) || (i == (2 * mt)))) {
                u(i, i - 1) = 1.0;
            }
        }
        // for $N_v$.
        u(0, 0) = pa;
        temp = pdf + u(0, tau - 1);
        u(0, tau - 1) = temp;

        // for $O_v$.
        // We add thetap to i, to ensure that it's positive.
        // % is the mod function.
        temp = pdif[to_size((k + thetap - tau) % thetap)];
        u(mt, tau - 1) = temp;
        u(mt, mt) = pa;
        temp = pduf[to_size((k + thetap - tau) % thetap)] + u(mt, mt + tau - 1);
        u(mt, mt + tau - 1) = temp;

        // for $S_v$.
        temp = pdif[to_size((k + thetap - thetas) % thetap)] * sumkplus;
        u(sv_row, thetas - 1) = temp;
        u(sv_row, mt + thetas - 1) = -temp;
        for (int l = 1; l <= tau - 1; l++) {
            temp = pdif[to_size((k + thetap - thetas - l) % thetap)] * sumklplus[to_size(l - 1)];
            u(sv_row, thetas + l - 1) = temp;
            u(sv_row, mt + thetas + l - 1) = -temp;
        }
        u(sv_row, sv_row) = pa;
        temp = pdf + u(sv_row, sv_row + tau - 1);
        u(sv_row, sv_row + tau - 1) = temp;
    }
    return upsilon;
}

/* FuncX() calculates X(t,s).
 *
 * Note that we have to be careful with indices here. 
 * Cushing (1995) has indices starting at 0 and ending at $\theta_p -1$.
 * In our notes, and in MATLAB, the indices start at 1 and end at $\theta_p$.
 *
 *       X(t,s) = \Upsilon(t-1)*...*Upsilon(s) for t \geq s+1
 *              = I                            for t = s.
 *
 * Here, FuncX() is defined for s>=0 and t>=1.
 * 
 * All parameters are IN parameters.
 */
Matrix func_x(const std::vector<Matrix>& upsilon, int t, int s, int eta) {
    Matrix x = Matrix::Identity(eta, eta);
    for (int i = s; i < t; i++) {
        x = upsilon[to_size(i)] * x;
    }
    return x;
}

/* CalcSpectralRadius() calculates the spectral radius of a given matrix.
 *
 * Given an n by n, real, nonsymmetric matrix, A, 
 * this routine calcultes its spectral radius,
 * that is, the eigenvalue with the largest absolute value.
 * 
 * A, n, and fntestentopar are IN parameters.
 */
double calc_spectral_radius(const Matrix& a) {
    const Eigen::EigenSolver<Matrix> solver(a, false);
    if (solver.info() != Eigen::Success) {
        throw TRACED_EXCEPTION("maximum iterations reached without finding all eigenvalues", ::OM::util::error::GSL);
    }
    return solver.eigenvalues().cwiseAbs().maxCoeff();
}

/* CalcInv1minusA() calculates the inverse of (I-A) where A is a 
 * given matrix.
 *
 * Given an n by n, real matrix, A, 
 * this routine calcultes the inverse of (I-A) where I is the 
 * n by n identity matrix.
 * 
 * A, n, and fntestentopar are IN parameters.
 */
Matrix calc_inv1minus_a(const Matrix& a) {
    const Eigen::PartialPivLU<Matrix> lu(Matrix::Identity(a.rows(), a.cols()) - a);
    if ((lu.matrixLU().diagonal().array() == 0.0).any()) {
        throw TRACED_EXCEPTION("matrix is singular", ::OM::util::error::GSL);
    }
    return lu.inverse();
}

std::vector<Vector> calc_xp(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0,
                            const Matrix& inv1_xtp) {
    return propagate_orbit(upsilon, nv0, calc_x0p(upsilon, nv0, inv1_xtp));
}

std::vector<Vector> calc_xp_pre_performance_patch(const std::vector<Matrix>& upsilon,
                                                  const Eigen::Ref<const Vector>& nv0, const Matrix& inv1_xtp) {
    const auto thetap = static_cast<int>(upsilon.size());
    const auto eta = static_cast<int>(inv1_xtp.rows());
    Vector forcing = Vector::Zero(eta);
    for (int i = 0; i < thetap; ++i) {
        forcing += func_x(upsilon, thetap, i + 1, eta).col(0) * nv0(i);
    }
    return propagate_orbit(upsilon, nv0, inv1_xtp * forcing);
}

Vector calc_sv_diff(const std::vector<Matrix>& upsilon, const Eigen::Ref<const Vector>& nv0,
                    const Eigen::Ref<const Vector>& sv_from_eir, const Matrix& inv1_xtp, int mt) {
    const std::vector<Vector> xp = calc_xp(upsilon, nv0, inv1_xtp);
    const Eigen::Index index_sv = 2 * static_cast<Eigen::Index>(mt);
    Vector sv_diff(sv_from_eir.size());
    for (Eigen::Index i = 0; i < sv_from_eir.size(); ++i) {
        sv_diff(i) = xp[static_cast<std::size_t>(i)](index_sv) - sv_from_eir(i);
    }
    return sv_diff;
}

/* CalcSvJacobian builds the analytic Jacobian J for the map Nv0 -> Sv.
 *
 * J is a thetap x thetap matrix where:
 *   J(t,s) = d Sv(t) / d Nv0(s)
 * and Sv(t) is extracted from the periodic orbit state xp[t] at indexSv = 2*mt.
 *
 * This exploits linearity of the periodic-orbit construction:
 *  - Lambda[s] = e0 * Nv0(s)
 *  - x0 = (I - Xtp)^{-1} * sum_s X(thetap, s+1) * Lambda[s]
 *  - xp recursion: xp[t] = Upsilon[t-1] * xp[t-1] + Lambda[t-1]
 */
Matrix calc_sv_jacobian(const std::vector<Matrix>& upsilon, const Matrix& inv1_xtp, int mt) {
    const auto thetap = static_cast<Eigen::Index>(upsilon.size());
    const Eigen::Index eta = inv1_xtp.rows();
    const Eigen::Index index_sv = 2 * static_cast<Eigen::Index>(mt);

    Matrix j(thetap, thetap);

    // D(t) is eta x thetap: D(t)[:,s] = d xp(t)[*] / d Nv0(s)
    Matrix dcur(eta, thetap);
    Matrix dnext(eta, thetap);

    // 1) Build D(0): derivative of x0p wrt each Nv0(s).
    //    We mirror CalcXP's backward tail product so that tail at step s is
    //    exactly the X(thetap, s+1) used in the forcing sum.
    Matrix tail = Matrix::Identity(eta, eta);
    for (Eigen::Index s = thetap - 1; s >= 0; --s) {
        dcur.col(s).noalias() = inv1_xtp * tail.col(0);
        tail = tail * upsilon[static_cast<std::size_t>(s)];
    }
    j.row(0) = dcur.row(index_sv);

    // 2) Forward sensitivity recursion matching CalcXP:
    //      xp[t] = Upsilon[t-1] * xp[t-1] + Lambda[t-1]
    //    with Lambda[t-1] = e0 * Nv0(t-1)
    for (Eigen::Index t = 1; t < thetap; ++t) {
        dnext.noalias() = upsilon[static_cast<std::size_t>(t - 1)] * dcur;
        dnext(0, t - 1) += 1.0;
        j.row(t) = dnext.row(index_sv);
        dcur.swap(dnext);
    }
    return j;
}

int solve_nv0_rootfind(Eigen::Ref<Vector> nv0, const Eigen::Ref<const Vector>& sv_from_eir,
                       const std::vector<Matrix>& upsilon, const Matrix& inv1_xtp, int mt) {
    constexpr double EpsAbsRf = 1e-7;
    constexpr std::size_t MaxIterRf = 1000;
    const auto thetap = static_cast<std::size_t>(nv0.size());

    SvDiffParams params{.upsilon = &upsilon, .inv1_xtp = &inv1_xtp, .sv_from_eir = &sv_from_eir, .mt = mt};
    gsl_multiroot_function frootfind{.f = &calc_sv_diff_rf, .n = thetap, .params = &params};

    const std::unique_ptr<gsl_vector, GslVectorFree> xrootfind(gsl_vector_alloc(thetap));
    Eigen::Map<Vector>(xrootfind->data, nv0.size()) = nv0;

    const std::unique_ptr<gsl_multiroot_fsolver, MultirootSolverFree> srootfind(
        gsl_multiroot_fsolver_alloc(gsl_multiroot_fsolver_hybrids, thetap));

    int status = gsl_multiroot_fsolver_set(srootfind.get(), &frootfind, xrootfind.get());
    std::size_t iter = 0;
    if (status == GSL_SUCCESS) {
        for (;;) {
            ++iter;
            status = gsl_multiroot_fsolver_iterate(srootfind.get());
            if (status != GSL_SUCCESS) {
                break;
            }
            status = gsl_multiroot_test_residual(srootfind->f, EpsAbsRf);
            if (status != GSL_CONTINUE || iter >= MaxIterRf) {
                break;
            }
        }
    }

    nv0 = Eigen::Map<const Vector>(srootfind->x->data, nv0.size());

    if (status == GSL_CONTINUE) {
        status = GSL_EMAXITER;
    }
    if (status != GSL_SUCCESS) {
        OM::logging::info("root finding failed: {}", gsl_strerror(status));
    }
    return status;
}

Vector solve_nv0_linear(const Eigen::Ref<const Vector>& sv_from_eir, const std::vector<Matrix>& upsilon,
                        const Matrix& inv1_xtp, int mt) {
    return calc_sv_jacobian(upsilon, inv1_xtp, mt).partialPivLu().solve(sv_from_eir);
}

}

/* calcInitMosqEmergeRate() calculates the mosquito emergence rate given
 * all other parameters.
 *
 * We use a periodic version of the model described in "A Periodically-Forced 
 * Mathematical Model for the Dynamics of Malaria in Mosquitoes" 
 * https://doi.org/10.1007/s11538-011-9710-0
 *
 * The entomological model has a number of input parameters, including the
 * mosquito emergence rate, $N_{v0}$, and a number of output parameters, 
 * including the entomological inoculation rate, $\Xi_i$. The model produces
 * equations for $\Xi_i$ as a function of $N_{v0}$ and the other parameters.
 * However, in this function, we assume that all parameters, except $N_{v0}$ 
 * are known, and $\Xi_i$ is known. We then use these parameters, with $\Xi_i$ 
 * to calculate $N_{v0}$. The equations for $\Xi_i$ are linear in terms of 
 * $N_{v0}$ so there is a unique solution for $N_{v0}$. 
 *
 * This routine first shows the existence of a unique globally asymptotically 
 * stable periodic orbit for the system of equations describing the periodically
 * forced entomological model (for a given set of parameter values, including the
 * mosquito emergence rate). It then compares the number of infectious host-seeking
 * mosquitoes for this periodic orbit to the the number of infectious host-seeking
 * mosquitoes that would result in the given EIR. The routine then calculates
 * the emergence rate that matches the given EIR using a root-finding algorithm.
 * 
 * However, the equations are non-linear, so we use a root-finding algorithm 
 * to calculate $N_{v0}$.
 *
 * This function has a dummy return of 0.
 * 
 * mosqEmergeRateVector is an OUT parameter.
 * All other parameters are IN parameters.
 */
double calc_init_mosq_emerge_rate(
    std::vector<double>& mosq_emerge_rate_vector, // output vector
    int thetap,                                   // $\theta_p$: daysInYear
    int tau,                                      // $\tau$: mosqRestDuration
    int thetas,                                   // $\theta_s$: EIPDuration
    int n,                                        // $n$: nHostTypes
    int m,                                        // $m$: nMalHostTypes
    const std::vector<double>& ni,                // $N_i$: popSize (length n)
    const std::vector<double>& alphai,            // $\alpha_i$: hostAvailabilityRate	(length n)
    double muv_a,                                 // $\mu_{vA}: mosqSeekingDeathRate
    double thetad,                                // $\theta_d$: mosqSeekingDuration
    const std::vector<double>& p_bi,              // $P_{B_i}$: mosqProbBiting (length n)
    const std::vector<double>& p_ci,              // $P_{C_i}$: mosqProbFindRestSite (length n)
    const std::vector<double>& p_di,              // $P_{D_i}$: mosqProbResting (length n)
    const std::vector<double>& p_ei,              // $P_{E_i}$: mosqProbOvipositing -- assumed not affected by nhh
    const std::vector<double>& kvi_init,          // Kvi (size n * thetap)
    const std::vector<double>& sv_init            // Sv (length n)
) {
    /* Note that from here on we use the notation from "A Mathematical Model for the
	 * Dynamics of Malaria in Mosquitoes Feeding on a Heterogeneous Host Population",
	 * and "A Periodically-Forced Mathematical Model for the Dynamics of Malaria in 
	 * Mosquitoes" https://doi.org/10.1007/s11538-011-9710-0
	 *
	 * While, this may not be the easiest notation to read for someone not familiar
	 * with the model, it will be easier to go directly from the equations in the paper
	 * to the equations, as they will be written in the code. Since the equations are not
	 * obvious in any case, anyone who wants to go through this code, will need to go 
	 * through the paper, so I think that will be ok.
	 *
	 * There are also a number of variables defined that are difficult to describe
	 * physically which we use in intermediate equations. We try to give names that
	 * we use in the papers referenced above. 
	 *
	 */

    // $N_{v0}$: mosqEmergeRate
    Eigen::Map<calc_nvo::Vector> nv0(mosq_emerge_rate_vector.data(), thetap);

    const Eigen::Map<const calc_nvo::RowMajorMatrix> kvi(kvi_init.data(), thetap, n);

    // The number of infectious mosquitoes over every day of the cycle.
    // calculated from the EIR data.
    // $S_v$ (from EIR).
    const Eigen::Map<const calc_nvo::Vector> sv_from_eir(sv_init.data(), thetap);

    // Parameters that help to describe the order of the system.
    // It is the maximum number of time steps we go back for $N_v$ and $O_v$.
    const int mt = thetas + tau - 1;
    const int eta = 2 * mt + tau; // $\eta$: The order of the system.

    // The set of thetap matrices that determine the dynamics of the system
    // from one step to the next.
    // $\Upsilon(t)$ (over all time , $t \in [1, \theta_p]$).
    const calc_nvo::Hosts hosts{.n = n,
                                .m = m,
                                .ni = ni,
                                .alphai = alphai,
                                .muv_a = muv_a,
                                .thetad = thetad,
                                .p_bi = p_bi,
                                .p_ci = p_ci,
                                .p_di = p_di,
                                .p_ei = p_ei};
    const std::vector<calc_nvo::Matrix> upsilon = calc_nvo::calc_upsilon(thetap, eta, mt, tau, thetas, hosts, kvi);

    // $X_{\theta_p}$.
    // The product of all the evolution matrices.
    // $X_{\theta_p} = X(\theta_p+1,1)$.
    // Refer to Cushing (1995) and the paper for the periodic entomological model
    // for more information.
    const calc_nvo::Matrix xtp = calc_nvo::func_x(upsilon, thetap, 0, eta);

    // We should now find the spectral radius of Xtp and show that it's less than 1.
    const double sr_xtp = calc_nvo::calc_spectral_radius(xtp);

    // If the spectral radius of Xtp is greater than or equal to 1, then
    // we are not guaranteed the existence of a unique globally asymptotically
    // stable periodic orbit; thus it does not make sense to try to match the EIR
    // for this periodic orbit.
    //
    // For this model, all the eigenvalues should be in the unit circle. However,
    // as we cannot show that analytically, we need to check it numerically.
    if (sr_xtp >= 1.0) {
        throw ::OM::util::BaseException("Spectral radius of Xtp >= 1.0: no stable periodic orbit exists",
                                        ::OM::util::error::VectorFitting);
    }

    // $(\mathbb{I}-X_{\theta_p})^{-1}$.
    // The inverse of the identity matrix minus Xtp.
    const calc_nvo::Matrix inv1_xtp = calc_nvo::calc_inv1minus_a(xtp);

    calc_nvo::solve_nv0_rootfind(nv0, sv_from_eir, upsilon, inv1_xtp, mt);

    if ((nv0.array() < 0.0).any()) {
        throw ::OM::util::BaseException(
            "The exact emergence solver produced negative emergence rates. "
            "With the current mosquito mortality/survival parameters, the requested EIR likely "
            "falls faster than the infectious mosquito population can decline biologically; "
            "matching it exactly would require negative emergence. "
            "Recommended action: smooth the EIR seasonality. "
            "Alternatively, remove <option name=\"USE_EXACT_NV0_SOLVER\" value=\"true\"/> "
            "to use the legacy adaptive fitter. This may allow the simulation to run, "
            "but be aware that the simulated EIR may deviate more from the input EIR.",
            ::OM::util::error::VectorFitting);
    }

    return 0.0;
}
