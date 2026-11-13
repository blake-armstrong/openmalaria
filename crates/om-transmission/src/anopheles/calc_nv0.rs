//! Exact periodic mosquito emergence solver (`model/Transmission/Anopheles/CalcNvO.cpp`).

use om_rng::cdf::choose;

use crate::error::TransmissionError;

#[derive(Clone)]
struct DenseMat {
    rows: usize,
    cols: usize,
    data: Vec<f64>,
}

impl DenseMat {
    fn zeros(rows: usize, cols: usize) -> Self {
        Self {
            rows,
            cols,
            data: vec![0.0; rows * cols],
        }
    }

    fn identity(n: usize) -> Self {
        let mut m = Self::zeros(n, n);
        for i in 0..n {
            m.set(i, i, 1.0);
        }
        m
    }

    #[inline]
    fn get(&self, r: usize, c: usize) -> f64 {
        self.data[r * self.cols + c]
    }

    #[inline]
    fn set(&mut self, r: usize, c: usize, v: f64) {
        self.data[r * self.cols + c] = v;
    }

    fn mul_into(&self, rhs: &Self, out: &mut Self) {
        debug_assert_eq!(self.cols, rhs.rows);
        debug_assert_eq!(out.rows, self.rows);
        debug_assert_eq!(out.cols, rhs.cols);
        out.data.fill(0.0);
        for i in 0..self.rows {
            let row_off = i * self.cols;
            let out_off = i * rhs.cols;
            for k in 0..self.cols {
                let a = self.data[row_off + k];
                if a == 0.0 {
                    continue;
                }
                let rhs_off = k * rhs.cols;
                for j in 0..rhs.cols {
                    out.data[out_off + j] += a * rhs.data[rhs_off + j];
                }
            }
        }
    }

    fn inf_norm(&self) -> f64 {
        let mut best = 0.0_f64;
        for r in 0..self.rows {
            let off = r * self.cols;
            let s: f64 = self.data[off..off + self.cols].iter().map(|x| x.abs()).sum();
            best = best.max(s);
        }
        best
    }
}

/// Checks `rho(a) < 1.0` via Gelfand's spectral radius bound `||A^{2^k}||_inf < 1`.
fn spectral_radius_less_than_one(a: &DenseMat) -> bool {
    if a.inf_norm() < 1.0 {
        return true;
    }
    let mut cur = a.clone();
    let mut nxt = DenseMat::zeros(a.rows, a.cols);
    for _ in 0..10 {
        cur.mul_into(&cur, &mut nxt);
        std::mem::swap(&mut cur, &mut nxt);
        let norm = cur.inf_norm();
        if norm < 1.0 {
            return true;
        }
        if !norm.is_finite() || norm > 1e100 {
            return false;
        }
    }
    false
}

/// Partial-pivoting LU factorization `P * A = L * U`, solving `A * X = B` for multiple RHS columns.
fn lu_solve_multi(a: &DenseMat, b: &DenseMat) -> Result<DenseMat, TransmissionError> {
    let n = a.rows;
    let nrhs = b.cols;
    let mut lu = a.clone();
    let mut piv: Vec<usize> = (0..n).collect();

    for k in 0..n {
        let mut max_row = k;
        let mut max_val = lu.get(k, k).abs();
        for i in (k + 1)..n {
            let v = lu.get(i, k).abs();
            if v > max_val {
                max_val = v;
                max_row = i;
            }
        }
        if max_val == 0.0 || !max_val.is_finite() {
            return Err(TransmissionError::VectorFitting(
                "Singular matrix in CalcNvO LU solver".into(),
            ));
        }
        if max_row != k {
            piv.swap(k, max_row);
            for j in 0..n {
                let tmp = lu.get(k, j);
                lu.set(k, j, lu.get(max_row, j));
                lu.set(max_row, j, tmp);
            }
        }
        let diag = lu.get(k, k);
        for i in (k + 1)..n {
            let factor = lu.get(i, k) / diag;
            lu.set(i, k, factor);
            for j in (k + 1)..n {
                let updated = lu.get(i, j) - factor * lu.get(k, j);
                lu.set(i, j, updated);
            }
        }
    }

    let mut x = DenseMat::zeros(n, nrhs);
    for (r, &pr) in piv.iter().enumerate().take(n) {
        for c in 0..nrhs {
            x.set(r, c, b.get(pr, c));
        }
    }
    for i in 0..n {
        for k in 0..i {
            let lik = lu.get(i, k);
            if lik != 0.0 {
                for c in 0..nrhs {
                    x.set(i, c, x.get(i, c) - lik * x.get(k, c));
                }
            }
        }
    }
    for i in (0..n).rev() {
        let diag = lu.get(i, i);
        for c in 0..nrhs {
            let mut sum = x.get(i, c);
            for k in (i + 1)..n {
                sum -= lu.get(i, k) * x.get(k, c);
            }
            x.set(i, c, sum / diag);
        }
    }
    Ok(x)
}

fn calc_psts(thetas: usize, tau: usize, p_a: f64, p_df: f64) -> (f64, Vec<f64>) {
    let kplus = thetas / tau - 1;
    let mut sumkplus = 0.0;
    for j in 0..=kplus {
        let n_bin = (thetas - (j + 1) * tau + j) as u32;
        sumkplus += choose(n_bin, j as u32)
            * p_a.powi((thetas - (j + 1) * tau) as i32)
            * p_df.powi(j as i32);
    }
    let mut sumklplus = vec![0.0; tau.saturating_sub(1)];
    for l in 1..tau {
        let klplus = ((thetas + l) as isize) / (tau as isize) - 2;
        if klplus >= 0 {
            for j in 0..=(klplus as usize) {
                let n_bin = (thetas + l - (j + 2) * tau + j) as u32;
                sumklplus[l - 1] += choose(n_bin, j as u32)
                    * p_a.powi((thetas + l - (j + 2) * tau) as i32)
                    * p_df.powi((j + 1) as i32);
            }
        }
    }
    (sumkplus, sumklplus)
}

/// Inputs to [`calc_init_mosq_emerge_rate`] (`CalcInitMosqEmergeRate` in `CalcNvO.cpp`).
pub struct CalcNv0Params<'a> {
    pub thetap: usize,
    pub tau: usize,
    pub thetas: usize,
    pub n_hosts: usize,
    pub n_mal_hosts: usize,
    pub n_i: &'a [f64],
    pub alpha_i: &'a [f64],
    pub mu_va: f64,
    pub theta_d: f64,
    pub p_bi: &'a [f64],
    pub p_ci: &'a [f64],
    pub p_di: &'a [f64],
    pub p_ei: &'a [f64],
    pub kvi_init: &'a [f64],
    pub sv_init: &'a [f64],
}

/// Computes the exact 365-day periodic emergence rate `N_{v0}(t)` matching `sv_init` (`CalcNvO.cpp`).
pub fn calc_init_mosq_emerge_rate(
    p: &CalcNv0Params<'_>,
    nv0_out: &mut [f64],
) -> Result<(), TransmissionError> {
    let thetap = p.thetap;
    let mt = p.thetas + p.tau - 1;
    let eta = 2 * mt + p.tau;

    let sum_alpha_n: f64 = (0..p.n_hosts).map(|i| p.alpha_i[i] * p.n_i[i]).sum();
    let denom = sum_alpha_n + p.mu_va;
    let p_a = (-denom * p.theta_d).exp();

    let mut w = vec![0.0_f64; p.n_hosts];
    let mut p_df = 0.0_f64;
    for (i, w_i) in w.iter_mut().enumerate().take(p.n_hosts) {
        let p_ai = (1.0 - p_a) * (p.alpha_i[i] * p.n_i[i]) / denom;
        *w_i = p_ai * p.p_bi[i] * p.p_ci[i] * p.p_di[i] * p.p_ei[i];
        p_df += *w_i;
    }

    let mut p_dif = vec![0.0_f64; thetap];
    let mut p_duf = vec![0.0_f64; thetap];
    for k in 0..thetap {
        let mut pdif_k = 0.0;
        for (i, &w_i) in w.iter().enumerate().take(p.n_mal_hosts) {
            pdif_k += w_i * p.kvi_init[k * p.n_hosts + i];
        }
        pdif_k = pdif_k.clamp(0.0, p_df);
        p_dif[k] = pdif_k;
        p_duf[k] = p_df - pdif_k;
    }

    let (sumkplus, sumklplus) = calc_psts(p.thetas, p.tau, p_a, p_df);

    let mut upsilon = Vec::with_capacity(thetap);
    for k in 0..thetap {
        let mut u = DenseMat::zeros(eta, eta);
        for i in 0..eta {
            if i != 0 && i != mt && i != 2 * mt {
                u.set(i, i - 1, 1.0);
            }
        }
        u.set(0, 0, p_a);
        u.set(0, p.tau - 1, p_df + u.get(0, p.tau - 1));

        let k_tau = (k + thetap - p.tau) % thetap;
        u.set(mt, p.tau - 1, p_dif[k_tau]);
        u.set(mt, mt, p_a);
        u.set(mt, mt + p.tau - 1, p_duf[k_tau] + u.get(mt, mt + p.tau - 1));

        let k_ts = (k + thetap - p.thetas) % thetap;
        let t0 = p_dif[k_ts] * sumkplus;
        u.set(2 * mt, p.thetas - 1, t0);
        u.set(2 * mt, mt + p.thetas - 1, -t0);
        for l in 1..p.tau {
            let k_tsl = (k + thetap - p.thetas - l) % thetap;
            let tl = p_dif[k_tsl] * sumklplus[l - 1];
            u.set(2 * mt, p.thetas + l - 1, tl);
            u.set(2 * mt, mt + p.thetas + l - 1, -tl);
        }
        u.set(2 * mt, 2 * mt, p_a);
        u.set(2 * mt, 2 * mt + p.tau - 1, p_df + u.get(2 * mt, 2 * mt + p.tau - 1));
        upsilon.push(u);
    }

    // Xtp = Upsilon[thetap - 1] * ... * Upsilon[0]
    let mut xtp = DenseMat::identity(eta);
    let mut scratch = DenseMat::zeros(eta, eta);
    for u in &upsilon {
        u.mul_into(&xtp, &mut scratch);
        std::mem::swap(&mut xtp, &mut scratch);
    }

    if !spectral_radius_less_than_one(&xtp) {
        return Err(TransmissionError::VectorFitting(
            "Spectral radius of Xtp >= 1.0: no stable periodic orbit exists".into(),
        ));
    }

    // inv1Xtp = (I - Xtp)^{-1}
    let mut i_minus_xtp = DenseMat::identity(eta);
    for idx in 0..i_minus_xtp.data.len() {
        i_minus_xtp.data[idx] -= xtp.data[idx];
    }
    let inv_1_xtp = lu_solve_multi(&i_minus_xtp, &DenseMat::identity(eta))?;

    // Analytic Jacobian J (thetap x thetap) from CalcSvJacobian
    let index_sv = 2 * mt;
    let mut j_mat = DenseMat::zeros(thetap, thetap);
    let mut d_cur = DenseMat::zeros(eta, thetap);
    let mut d_next = DenseMat::zeros(eta, thetap);
    let mut tail = DenseMat::identity(eta);

    for s in (0..thetap).rev() {
        for r in 0..eta {
            let mut acc = 0.0;
            for c in 0..eta {
                acc += inv_1_xtp.get(r, c) * tail.get(c, 0);
            }
            d_cur.set(r, s, acc);
        }
        tail.mul_into(&upsilon[s], &mut scratch);
        std::mem::swap(&mut tail, &mut scratch);
    }
    for s in 0..thetap {
        j_mat.set(0, s, d_cur.get(index_sv, s));
    }
    for t in 1..thetap {
        upsilon[t - 1].mul_into(&d_cur, &mut d_next);
        d_next.set(0, t - 1, d_next.get(0, t - 1) + 1.0);
        for s in 0..thetap {
            j_mat.set(t, s, d_next.get(index_sv, s));
        }
        std::mem::swap(&mut d_cur, &mut d_next);
    }

    let mut rhs = DenseMat::zeros(thetap, 1);
    rhs.data.copy_from_slice(&p.sv_init[..thetap]);
    let sol = lu_solve_multi(&j_mat, &rhs)?;
    nv0_out[..thetap].copy_from_slice(&sol.data);

    if nv0_out[..thetap].iter().any(|&v| v < 0.0 || !v.is_finite()) {
        return Err(TransmissionError::VectorFitting(
            "The exact emergence solver produced negative emergence rates.".into(),
        ));
    }
    Ok(())
}
