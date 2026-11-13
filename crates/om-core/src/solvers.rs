//! Pure-Rust numerical solvers replacing GSL `nmsimplex`, `qag`, and `secant`/`bisection`.
#![allow(clippy::excessive_precision)]

use crate::error::CoreError;

/// 2D Nelder-Mead simplex minimizer matching `gsl_multimin_fminimizer_nmsimplex` (`multimin/simplex.c`).
pub fn nmsimplex_2d<F>(
    mut f: F,
    initial: [f64; 2],
    step: [f64; 2],
    tol_size: f64,
    max_iters: usize,
) -> Result<[f64; 2], CoreError>
where
    F: FnMut(f64, f64) -> f64,
{
    let mut x = [
        initial,
        [initial[0] + step[0], initial[1]],
        [initial[0], initial[1] + step[1]],
    ];
    let mut y = [f(x[0][0], x[0][1]), f(x[1][0], x[1][1]), f(x[2][0], x[2][1])];

    let simplex_size = |pts: &[[f64; 2]; 3]| -> f64 {
        let cx = (pts[0][0] + pts[1][0] + pts[2][0]) / 3.0;
        let cy = (pts[0][1] + pts[1][1] + pts[2][1]) / 3.0;
        pts.iter()
            .map(|p| (p[0] - cx).hypot(p[1] - cy))
            .sum::<f64>()
            / 3.0
    };

    for _ in 0..max_iters {
        let mut lo = 0;
        let mut hi = 0;
        for i in 1..3 {
            if y[i] < y[lo] {
                lo = i;
            }
            if y[i] > y[hi] {
                hi = i;
            }
        }
        let s_hi = (0..3).find(|&i| i != lo && i != hi).unwrap_or(lo);

        // Centroid of the 2 non-highest points (`n = 2`).
        let mut bar = [0.0; 2];
        for (i, pt) in x.iter().enumerate() {
            if i != hi {
                bar[0] += 0.5 * pt[0];
                bar[1] += 0.5 * pt[1];
            }
        }

        // Reflection: x_r = 2 * bar - x[hi]
        let xr = [2.0 * bar[0] - x[hi][0], 2.0 * bar[1] - x[hi][1]];
        let yr = f(xr[0], xr[1]);
        if !yr.is_finite() {
            return Err(CoreError::Numerical("nmsimplex: non-finite evaluation".into()));
        }

        if yr < y[lo] {
            // Expansion: x_e = 2 * x_r - bar = 3 * bar - 2 * x[hi]
            let xe = [2.0 * xr[0] - bar[0], 2.0 * xr[1] - bar[1]];
            let ye = f(xe[0], xe[1]);
            if ye < yr {
                x[hi] = xe;
                y[hi] = ye;
            } else {
                x[hi] = xr;
                y[hi] = yr;
            }
        } else if yr < y[s_hi] {
            x[hi] = xr;
            y[hi] = yr;
        } else {
            if yr < y[hi] {
                x[hi] = xr;
                y[hi] = yr;
            }
            let xc = [0.5 * (bar[0] + x[hi][0]), 0.5 * (bar[1] + x[hi][1])];
            let yc = f(xc[0], xc[1]);
            if yc < y[hi] {
                x[hi] = xc;
                y[hi] = yc;
            } else {
                let best = x[lo];
                for i in 0..3 {
                    if i != lo {
                        x[i] = [0.5 * (x[i][0] + best[0]), 0.5 * (x[i][1] + best[1])];
                        y[i] = f(x[i][0], x[i][1]);
                    }
                }
            }
        }

        if simplex_size(&x) < tol_size {
            let best_idx = (0..3)
                .min_by(|&a, &b| y[a].total_cmp(&y[b]))
                .unwrap_or(0);
            return Ok(x[best_idx]);
        }
    }

    let best_idx = (0..3)
        .min_by(|&a, &b| y[a].total_cmp(&y[b]))
        .unwrap_or(0);
    Ok(x[best_idx])
}

fn gk15_panel<F: FnMut(f64) -> f64>(f: &mut F, a: f64, b: f64) -> (f64, f64) {
    // Exact 21-digit Kronrod-15 / Gauss-7 nodes & weights (`gsl/integration/qk15.c`).
    const XGK: [f64; 8] = [
        0.991455371120812639207,
        0.949107912342758524526,
        0.864864423359769072790,
        0.741531185599394439864,
        0.586087235467691130294,
        0.405845151377397166906,
        0.207784955007898467601,
        0.0,
    ];
    const WGK: [f64; 8] = [
        0.0229353220105292249637,
        0.0630920926299785532907,
        0.104790010322250183840,
        0.140653259715525918745,
        0.169004726639267902827,
        0.190350578064785409913,
        0.204432940075298892414,
        0.209482141084727828013,
    ];
    const WG: [f64; 4] = [
        0.129484966168869693270,
        0.279705391489276667901,
        0.381830050505118944950,
        0.417959183673469387755,
    ];

    let center = 0.5 * (a + b);
    let half = 0.5 * (b - a);
    let abs_half = half.abs();
    let f_center = f(center);

    let mut res_gauss = WG[3] * f_center;
    let mut res_kronrod = WGK[7] * f_center;
    let mut res_abs = WGK[7] * f_center.abs();
    let mut fv1 = [0.0; 7];
    let mut fv2 = [0.0; 7];

    for j in 0..7 {
        let absc = half * XGK[j];
        let fval1 = f(center - absc);
        let fval2 = f(center + absc);
        let fsum = fval1 + fval2;
        fv1[j] = fval1;
        fv2[j] = fval2;
        res_kronrod += WGK[j] * fsum;
        res_abs += WGK[j] * (fval1.abs() + fval2.abs());
        if j % 2 == 1 {
            res_gauss += WG[j / 2] * fsum;
        }
    }

    let mean = 0.5 * res_kronrod;
    let mut res_asc = WGK[7] * (f_center - mean).abs();
    for j in 0..7 {
        res_asc += WGK[j] * ((fv1[j] - mean).abs() + (fv2[j] - mean).abs());
    }

    let result = res_kronrod * half;
    res_abs *= abs_half;
    res_asc *= abs_half;
    let mut err = ((res_kronrod - res_gauss) * half).abs();

    // GSL `rescale_error` (`gsl/integration/err.c`).
    if res_asc != 0.0 && err != 0.0 {
        let scale = (200.0 * err / res_asc).powf(1.5);
        if scale < 1.0 {
            err = res_asc * scale;
        } else {
            err = res_asc;
        }
    }
    if res_abs > f64::MIN_POSITIVE / (50.0 * f64::EPSILON) {
        let min_err = 50.0 * f64::EPSILON * res_abs;
        if min_err > err {
            err = min_err;
        }
    }
    (result, err)
}

/// Adaptive Gauss-Kronrod quadrature matching `gsl_integration_qag` (`PK/PD` drug kill factors).
pub fn qag_integrate<F>(
    mut f: F,
    a: f64,
    b: f64,
    eps_abs: f64,
    eps_rel: f64,
    max_subintervals: usize,
) -> Result<f64, CoreError>
where
    F: FnMut(f64) -> f64,
{
    if a == b {
        return Ok(0.0);
    }
    let (r0, e0) = gk15_panel(&mut f, a, b);
    if !r0.is_finite() {
        return Err(CoreError::Numerical(
            "calculateFactor: non-finite integrand in qag".into(),
        ));
    }
    if e0 <= eps_abs.max(eps_rel * r0.abs()) {
        return Ok(r0);
    }

    let mut panels = Vec::with_capacity(max_subintervals.min(64));
    panels.push((a, b, r0, e0));
    let mut total_res = r0;
    let mut total_err = e0;

    while panels.len() < max_subintervals {
        let worst_idx = panels
            .iter()
            .enumerate()
            .max_by(|(_, x), (_, y)| x.3.total_cmp(&y.3))
            .map_or(0, |(idx, _)| idx);
        let (pa, pb, pr, pe) = panels.swap_remove(worst_idx);
        let mid = 0.5 * (pa + pb);
        let (r1, e1) = gk15_panel(&mut f, pa, mid);
        let (r2, e2) = gk15_panel(&mut f, mid, pb);
        if !r1.is_finite() || !r2.is_finite() {
            return Err(CoreError::Numerical(
                "calculateFactor: non-finite integrand in qag".into(),
            ));
        }

        total_res += (r1 + r2) - pr;
        total_err += (e1 + e2) - pe;
        panels.push((pa, mid, r1, e1));
        panels.push((mid, pb, r2, e2));

        if total_err <= eps_abs.max(eps_rel * total_res.abs()) {
            return Ok(total_res);
        }
    }
    Err(CoreError::Numerical(
        "calculateFactor: error from gsl_integration_qag (max subdivisions)".into(),
    ))
}

/// 1D Secant solver matching `gsl_root_fdfsolver_secant` + `gsl_root_test_delta` (`roots/secant.c`).
pub fn secant_root<FDF>(
    mut fdf: FDF,
    x_init: f64,
    eps_abs: f64,
    eps_rel: f64,
    max_iters: usize,
) -> Result<f64, CoreError>
where
    FDF: FnMut(f64) -> (f64, f64),
{
    let mut x = x_init;
    let (mut fx, mut dfx) = fdf(x);
    for _ in 0..max_iters {
        let x_prev = x;
        let f_prev = fx;
        if dfx == 0.0 || !dfx.is_finite() {
            return Err(CoreError::Numerical("secant derivative is zero".into()));
        }
        let x_new = x - fx / dfx;
        let (f_new, _) = fdf(x_new);
        x = x_new;
        fx = f_new;
        if (x - x_prev).abs() <= eps_abs + eps_rel * x.abs() {
            return Ok(x);
        }
        let dx = x - x_prev;
        if dx != 0.0 {
            dfx = (fx - f_prev) / dx;
        }
    }
    Ok(x)
}
