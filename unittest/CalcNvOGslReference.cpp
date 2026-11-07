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

#include "core/util/errors.h"

#include <gsl/gsl_blas.h>
#include <gsl/gsl_complex_math.h>
#include <gsl/gsl_eigen.h>
#include <gsl/gsl_errno.h>
#include <gsl/gsl_linalg.h>
#include <gsl/gsl_matrix.h>
#include <gsl/gsl_multiroots.h>
#include <gsl/gsl_permutation.h>
#include <gsl/gsl_sf.h>
#include <gsl/gsl_vector.h>

#include <cmath>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace calc_nvo_gsl_reference {
namespace {

struct VectorFree {
    void operator()(gsl_vector* v) const { gsl_vector_free(v); }
};
struct MatrixFree {
    void operator()(gsl_matrix* m) const { gsl_matrix_free(m); }
};
struct ComplexVectorFree {
    void operator()(gsl_vector_complex* v) const { gsl_vector_complex_free(v); }
};
struct PermutationFree {
    void operator()(gsl_permutation* p) const { gsl_permutation_free(p); }
};
struct EigenWorkspaceFree {
    void operator()(gsl_eigen_nonsymm_workspace* w) const { gsl_eigen_nonsymm_free(w); }
};
struct MultirootSolverFree {
    void operator()(gsl_multiroot_fsolver* s) const { gsl_multiroot_fsolver_free(s); }
};

using VectorPtr = std::unique_ptr<gsl_vector, VectorFree>;
using MatrixPtr = std::unique_ptr<gsl_matrix, MatrixFree>;

std::size_t to_size(int n) { return static_cast<std::size_t>(n); }

VectorPtr new_vector(int n) { return VectorPtr(gsl_vector_calloc(to_size(n))); }

MatrixPtr new_matrix(int rows, int cols) { return MatrixPtr(gsl_matrix_calloc(to_size(rows), to_size(cols))); }

struct SvDiffParams {
    const gsl_vector* sv_from_eir;
    const std::vector<MatrixPtr>* upsilon;
    const gsl_matrix* inv1_xtp;
    int eta;
    int mt;
    int thetap;
};

void func_x(gsl_matrix* x, const std::vector<MatrixPtr>& upsilon, int t, int s, int eta) {
    const MatrixPtr temp = new_matrix(eta, eta);
    gsl_matrix_set_identity(x);
    for (int i = s; i < t; i++) {
        gsl_blas_dgemm(CblasNoTrans, CblasNoTrans, 1.0, upsilon[to_size(i)].get(), x, 0.0, temp.get());
        gsl_matrix_memcpy(x, temp.get());
    }
}

void calc_psts(double& sumkplus, std::vector<double>& sumklplus, int thetas, int tau, double pa, double pdf) {
    const int kplus = thetas / tau - 1;
    sumkplus = 0.;
    for (int j = 0; j <= kplus; j++) {
        const double tempbin = gsl_sf_choose(thetas - (j + 1) * tau + j, j);
        const double temppap = pow(pa, thetas - (j + 1) * tau);
        const double temppdfp = pow(pdf, j);
        const double temp = tempbin * temppap * temppdfp;
        sumkplus = sumkplus + temp;
    }
    for (int l = 1; l <= tau - 1; l++) {
        const int klplus = (thetas + l) / tau - 2;
        sumklplus[to_size(l - 1)] = 0;
        for (int j = 0; j <= klplus; j++) {
            const double tempbin = gsl_sf_choose(thetas + l - (j + 2) * tau + j, j);
            const double temppap = pow(pa, thetas + l - (j + 2) * tau);
            const double temppdfp = pow(pdf, j + 1);
            const double temp = tempbin * temppap * temppdfp;
            sumklplus[to_size(l - 1)] = sumklplus[to_size(l - 1)] + temp;
        }
    }
}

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

void calc_upsilon(std::vector<MatrixPtr>& upsilon, int thetap, int eta, int mt, int tau, int thetas, const Hosts& h,
                  const gsl_matrix* kvi) {
    const VectorPtr pdif = new_vector(thetap);
    const VectorPtr pduf = new_vector(thetap);

    double temp = 0.0;
    for (int i = 0; i < h.n; i++)
        temp += h.alphai[to_size(i)] * h.ni[to_size(i)];

    const double pa = exp(-(temp + h.muv_a) * h.thetad);

    double pdf = 0.0;
    for (int i = 0; i < h.n; i++) {
        const auto k = to_size(i);
        const double p_ai_i = (1.0 - pa) * (h.alphai[k] * h.ni[k]) / (temp + h.muv_a);
        pdf += p_ai_i * h.p_bi[k] * h.p_ci[k] * h.p_di[k] * h.p_ei[k];
    }

    std::vector<double> w(to_size(h.n));
    const double denom = (temp + h.muv_a);
    for (int i = 0; i < h.n; ++i) {
        const auto k = to_size(i);
        const double p_ai_i = (1.0 - pa) * (h.alphai[k] * h.ni[k]) / denom;
        w[k] = p_ai_i * h.p_bi[k] * h.p_ci[k] * h.p_di[k] * h.p_ei[k];
    }

    for (int k = 0; k < thetap; ++k) {
        double pdif_k = 0.0;
        for (int i = 0; i < h.m; ++i) {
            pdif_k += w[to_size(i)] * gsl_matrix_get(kvi, to_size(k), to_size(i));
        }
        if (pdif_k < 0.0)
            pdif_k = 0.0;
        if (pdif_k > pdf)
            pdif_k = pdf;
        gsl_vector_set(pdif.get(), to_size(k), pdif_k);
        gsl_vector_set(pduf.get(), to_size(k), pdf - pdif_k);
    }

    double sumkplus = 0;
    std::vector<double> sumklplus(to_size(tau - 1));
    calc_psts(sumkplus, sumklplus, thetas, tau, pa, pdf);

    for (int k = 0; k < thetap; k++) {
        upsilon[to_size(k)] = new_matrix(eta, eta);
        gsl_matrix* u = upsilon[to_size(k)].get();
        for (int i = 0; i < eta; i++) {
            if (!((i == 0) || (i == mt) || (i == (2 * mt)))) {
                gsl_matrix_set(u, to_size(i), to_size(i - 1), 1.0);
            }
        }
        gsl_matrix_set(u, 0, 0, pa);
        temp = pdf + gsl_matrix_get(u, 0, to_size(tau - 1));
        gsl_matrix_set(u, 0, to_size(tau - 1), temp);

        temp = gsl_vector_get(pdif.get(), to_size((k + thetap - tau) % thetap));
        gsl_matrix_set(u, to_size(mt), to_size(tau - 1), temp);
        gsl_matrix_set(u, to_size(mt), to_size(mt), pa);
        temp = gsl_vector_get(pduf.get(), to_size((k + thetap - tau) % thetap)) +
               gsl_matrix_get(u, to_size(mt), to_size(mt + tau - 1));
        gsl_matrix_set(u, to_size(mt), to_size(mt + tau - 1), temp);

        temp = gsl_vector_get(pdif.get(), to_size((k + thetap - thetas) % thetap)) * sumkplus;
        gsl_matrix_set(u, to_size(2 * mt), to_size(thetas - 1), temp);
        gsl_matrix_set(u, to_size(2 * mt), to_size(mt + thetas - 1), -temp);
        for (int l = 1; l <= tau - 1; l++) {
            temp = gsl_vector_get(pdif.get(), to_size((k + thetap - thetas - l) % thetap)) * sumklplus[to_size(l - 1)];
            gsl_matrix_set(u, to_size(2 * mt), to_size(thetas + l - 1), temp);
            gsl_matrix_set(u, to_size(2 * mt), to_size(mt + thetas + l - 1), -temp);
        }
        gsl_matrix_set(u, to_size(2 * mt), to_size(2 * mt), pa);
        temp = pdf + gsl_matrix_get(u, to_size(2 * mt), to_size(2 * mt + tau - 1));
        gsl_matrix_set(u, to_size(2 * mt), to_size(2 * mt + tau - 1), temp);
    }
}

double calc_spectral_radius(const gsl_matrix* a, int n) {
    const VectorPtr abseval = new_vector(n);
    const MatrixPtr b = new_matrix(n, n);
    const std::unique_ptr<gsl_vector_complex, ComplexVectorFree> eval(gsl_vector_complex_calloc(to_size(n)));
    const std::unique_ptr<gsl_eigen_nonsymm_workspace, EigenWorkspaceFree> w(gsl_eigen_nonsymm_alloc(to_size(n)));

    gsl_matrix_memcpy(b.get(), a);
    gsl_eigen_nonsymm(b.get(), eval.get(), w.get());
    for (int i = 0; i < n; i++) {
        const gsl_complex ztemp = gsl_vector_complex_get(eval.get(), to_size(i));
        gsl_vector_set(abseval.get(), to_size(i), gsl_complex_abs(ztemp));
    }
    return gsl_vector_max(abseval.get());
}

void calc_inv1minus_a(gsl_matrix* inv1_a, const gsl_matrix* a, int n) {
    const MatrixPtr b = new_matrix(n, n);
    const std::unique_ptr<gsl_permutation, PermutationFree> p(gsl_permutation_alloc(to_size(n)));
    gsl_matrix_set_identity(b.get());
    gsl_matrix_sub(b.get(), a);
    int signum = 0;
    gsl_linalg_LU_decomp(b.get(), p.get(), &signum);
    gsl_linalg_LU_invert(b.get(), p.get(), inv1_a);
}

void calc_sv_jacobian(gsl_matrix* j, const std::vector<MatrixPtr>& upsilon, const gsl_matrix* inv1_xtp, int eta, int mt,
                      int thetap) {
    const auto index_sv = to_size(2 * mt);
    MatrixPtr dcur = new_matrix(eta, thetap);
    MatrixPtr dnext = new_matrix(eta, thetap);
    const MatrixPtr tail = new_matrix(eta, eta);
    const MatrixPtr mmul = new_matrix(eta, eta);
    const VectorPtr col0 = new_vector(eta);
    const VectorPtr tmp = new_vector(eta);

    gsl_matrix_set_identity(tail.get());
    for (int s = thetap - 1; s >= 0; --s) {
        for (int r = 0; r < eta; ++r) {
            gsl_vector_set(col0.get(), to_size(r), gsl_matrix_get(tail.get(), to_size(r), 0));
        }
        gsl_blas_dgemv(CblasNoTrans, 1.0, inv1_xtp, col0.get(), 0.0, tmp.get());
        gsl_vector_view dcol = gsl_matrix_column(dcur.get(), to_size(s));
        gsl_vector_memcpy(&dcol.vector, tmp.get());
        gsl_blas_dgemm(CblasNoTrans, CblasNoTrans, 1.0, tail.get(), upsilon[to_size(s)].get(), 0.0, mmul.get());
        gsl_matrix_memcpy(tail.get(), mmul.get());
    }
    for (int s = 0; s < thetap; ++s) {
        gsl_matrix_set(j, 0, to_size(s), gsl_matrix_get(dcur.get(), index_sv, to_size(s)));
    }
    for (int t = 1; t < thetap; ++t) {
        gsl_blas_dgemm(CblasNoTrans, CblasNoTrans, 1.0, upsilon[to_size(t - 1)].get(), dcur.get(), 0.0, dnext.get());
        gsl_matrix_set(dnext.get(), 0, to_size(t - 1), gsl_matrix_get(dnext.get(), 0, to_size(t - 1)) + 1.0);
        for (int s = 0; s < thetap; ++s) {
            gsl_matrix_set(j, to_size(t), to_size(s), gsl_matrix_get(dnext.get(), index_sv, to_size(s)));
        }
        std::swap(dcur, dnext);
    }
}

std::vector<double> to_row_major(const gsl_matrix* a) {
    std::vector<double> out;
    out.reserve(a->size1 * a->size2);
    for (std::size_t r = 0; r < a->size1; ++r) {
        for (std::size_t c = 0; c < a->size2; ++c) {
            out.push_back(gsl_matrix_get(a, r, c));
        }
    }
    return out;
}

std::vector<VectorPtr> calc_lambda(const gsl_vector* nv0, int eta, int thetap) {
    std::vector<VectorPtr> lambda(to_size(thetap));
    for (int t = 0; t < thetap; ++t) {
        lambda[to_size(t)] = new_vector(eta);
        gsl_vector_set(lambda[to_size(t)].get(), 0, gsl_vector_get(nv0, to_size(t)));
    }
    return lambda;
}

std::vector<VectorPtr> calc_xp(const std::vector<MatrixPtr>& upsilon, const std::vector<VectorPtr>& lambda,
                               const gsl_matrix* inv1_xtp, int eta, int thetap) {
    const VectorPtr vtemp = new_vector(eta);
    const MatrixPtr mtemp = new_matrix(eta, eta);
    const MatrixPtr tail = new_matrix(eta, eta);
    const MatrixPtr mmul = new_matrix(eta, eta);
    const VectorPtr x0p = new_vector(eta);

    gsl_matrix_set_identity(tail.get());
    gsl_vector_set_zero(vtemp.get());
    for (int i = thetap - 1; i >= 0; --i) {
        gsl_blas_dgemv(CblasNoTrans, 1.0, tail.get(), lambda[to_size(i)].get(), 1.0, vtemp.get());
        gsl_blas_dgemm(CblasNoTrans, CblasNoTrans, 1.0, tail.get(), upsilon[to_size(i)].get(), 0.0, mmul.get());
        gsl_matrix_memcpy(tail.get(), mmul.get());
    }
    gsl_blas_dgemv(CblasNoTrans, 1.0, inv1_xtp, vtemp.get(), 0.0, x0p.get());

    std::vector<VectorPtr> xp(to_size(thetap));
    xp[0] = new_vector(eta);
    func_x(mtemp.get(), upsilon, 0, 0, eta);
    gsl_blas_dgemv(CblasNoTrans, 1.0, mtemp.get(), x0p.get(), 1.0, xp[0].get());

    for (int t = 1; t < thetap; ++t) {
        const auto k = to_size(t);
        xp[k] = new_vector(eta);
        gsl_blas_dgemv(CblasNoTrans, 1.0, upsilon[k - 1].get(), xp[k - 1].get(), 1.0, xp[k].get());
        gsl_vector_add(xp[k].get(), lambda[k - 1].get());
    }
    return xp;
}

void calc_sv_diff(gsl_vector* sv_diff, const SvDiffParams& params, const gsl_vector* nv0) {
    const std::vector<VectorPtr> lambda = calc_lambda(nv0, params.eta, params.thetap);
    const std::vector<VectorPtr> xp = calc_xp(*params.upsilon, lambda, params.inv1_xtp, params.eta, params.thetap);
    const auto index_sv = to_size(2 * params.mt);
    for (int i = 0; i < params.thetap; ++i) {
        gsl_vector_set(sv_diff, to_size(i), gsl_vector_get(xp[to_size(i)].get(), index_sv));
    }
    gsl_vector_sub(sv_diff, params.sv_from_eir);
}

int calc_sv_diff_rf(const gsl_vector* x, void* p, gsl_vector* f) {
    calc_sv_diff(f, *static_cast<const SvDiffParams*>(p), x);
    return GSL_SUCCESS;
}

void solve_nv0_rootfind(gsl_vector* nv0, const SvDiffParams& params) {
    constexpr double EpsAbsRf = 1e-7;
    constexpr std::size_t MaxIterRf = 1000;

    SvDiffParams pararootfind = params;
    gsl_multiroot_function frootfind;
    frootfind.f = &calc_sv_diff_rf;
    frootfind.n = to_size(params.thetap);
    frootfind.params = &pararootfind;

    const VectorPtr xrootfind(gsl_vector_alloc(to_size(params.thetap)));
    gsl_vector_memcpy(xrootfind.get(), nv0);

    const std::unique_ptr<gsl_multiroot_fsolver, MultirootSolverFree> srootfind(
        gsl_multiroot_fsolver_alloc(gsl_multiroot_fsolver_hybrids, to_size(params.thetap)));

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
    gsl_vector_memcpy(nv0, srootfind->x);
}

}

double calc_init_mosq_emerge_rate(std::vector<double>& mosq_emerge_rate_vector, int thetap, int tau, int thetas, int n,
                                  int m, const std::vector<double>& ni, const std::vector<double>& alphai, double muv_a,
                                  double thetad, const std::vector<double>& p_bi, const std::vector<double>& p_ci,
                                  const std::vector<double>& p_di, const std::vector<double>& p_ei,
                                  const std::vector<double>& kvi_init, const std::vector<double>& sv_init) {
    gsl_vector_view nv0_view = gsl_vector_view_array(mosq_emerge_rate_vector.data(), to_size(thetap));
    gsl_vector* nv0 = &nv0_view.vector;
    const gsl_matrix_const_view kvi_view = gsl_matrix_const_view_array(kvi_init.data(), to_size(thetap), to_size(n));
    const gsl_vector_const_view sv_view = gsl_vector_const_view_array(sv_init.data(), to_size(thetap));

    const int mt = thetas + tau - 1;
    const int eta = 2 * mt + tau;

    std::vector<MatrixPtr> upsilon(to_size(thetap));
    const Hosts hosts{.n = n,
                      .m = m,
                      .ni = ni,
                      .alphai = alphai,
                      .muv_a = muv_a,
                      .thetad = thetad,
                      .p_bi = p_bi,
                      .p_ci = p_ci,
                      .p_di = p_di,
                      .p_ei = p_ei};
    calc_upsilon(upsilon, thetap, eta, mt, tau, thetas, hosts, &kvi_view.matrix);

    const MatrixPtr xtp = new_matrix(eta, eta);
    func_x(xtp.get(), upsilon, thetap, 0, eta);
    if (calc_spectral_radius(xtp.get(), eta) >= 1.0) {
        throw ::OM::util::BaseException("Spectral radius of Xtp >= 1.0: no stable periodic orbit exists",
                                        ::OM::util::error::VectorFitting);
    }

    const MatrixPtr inv1_xtp = new_matrix(eta, eta);
    calc_inv1minus_a(inv1_xtp.get(), xtp.get(), eta);

    solve_nv0_rootfind(nv0, SvDiffParams{.sv_from_eir = &sv_view.vector,
                                         .upsilon = &upsilon,
                                         .inv1_xtp = inv1_xtp.get(),
                                         .eta = eta,
                                         .mt = mt,
                                         .thetap = thetap});

    for (int i = 0; i < thetap; ++i) {
        if (gsl_vector_get(nv0, to_size(i)) < 0.0) {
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
    }
    return 0.0;
}

Intermediates intermediates(int thetap, int tau, int thetas, int n, int m, const std::vector<double>& ni,
                            const std::vector<double>& alphai, double muv_a, double thetad,
                            const std::vector<double>& p_bi, const std::vector<double>& p_ci,
                            const std::vector<double>& p_di, const std::vector<double>& p_ei,
                            const std::vector<double>& kvi_init) {
    const gsl_matrix_const_view kvi_view = gsl_matrix_const_view_array(kvi_init.data(), to_size(thetap), to_size(n));
    const int mt = thetas + tau - 1;
    const int eta = 2 * mt + tau;

    std::vector<MatrixPtr> upsilon(to_size(thetap));
    const Hosts hosts{.n = n,
                      .m = m,
                      .ni = ni,
                      .alphai = alphai,
                      .muv_a = muv_a,
                      .thetad = thetad,
                      .p_bi = p_bi,
                      .p_ci = p_ci,
                      .p_di = p_di,
                      .p_ei = p_ei};
    calc_upsilon(upsilon, thetap, eta, mt, tau, thetas, hosts, &kvi_view.matrix);

    const MatrixPtr xtp = new_matrix(eta, eta);
    func_x(xtp.get(), upsilon, thetap, 0, eta);
    const MatrixPtr inv1_xtp = new_matrix(eta, eta);
    calc_inv1minus_a(inv1_xtp.get(), xtp.get(), eta);
    const MatrixPtr jacobian = new_matrix(thetap, thetap);
    calc_sv_jacobian(jacobian.get(), upsilon, inv1_xtp.get(), eta, mt, thetap);

    Intermediates out;
    out.eta = eta;
    out.xtp = to_row_major(xtp.get());
    out.inv1_xtp = to_row_major(inv1_xtp.get());
    out.jacobian = to_row_major(jacobian.get());
    out.spectral_radius = calc_spectral_radius(xtp.get(), eta);
    return out;
}

}
