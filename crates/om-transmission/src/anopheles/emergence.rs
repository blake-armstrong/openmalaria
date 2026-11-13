//! Mosquito emergence rate estimators (`EmergenceRateAdaptiveFitter` and `EmergenceRateSolver`,
//! `model/Transmission/Anopheles/EmergenceRateEstimator.h`).

use std::f64::consts::PI;

use om_core::fourier::exp_idft;
use om_core::{DAYS_IN_YEAR, SimClock, mod_nn};
use serde::{Deserialize, Serialize};

use crate::anopheles::AnophelesModel;
use crate::anopheles::calc_nv0::{CalcNv0Params, calc_init_mosq_emerge_rate};
use crate::error::TransmissionError;

/// Finds rotation offset minimizing L2 norm via `f32` `sqrtf` (`findAngle` in `EmergenceRateEstimator.h`).
fn find_angle(
    eir_rotate_angle: f64,
    fs_coeffic: &[f64],
    sim: &[f64],
) -> Result<f64, TransmissionError> {
    let mut temp = vec![0.0_f64; sim.len()];
    let delta = 2.0 * PI / 365.0;
    let mut min_val = f64::INFINITY;
    let mut min_angle = 0.0;
    let mut angle = -PI;
    while angle < PI {
        exp_idft(&mut temp, fs_coeffic, eir_rotate_angle + angle)?;
        let mut sum = 0.0_f64;
        for i in 0..(DAYS_IN_YEAR as usize) {
            let v = (temp[i] - sim[i]).abs();
            sum += v * v;
        }
        let norm = f64::from((sum as f32).sqrt());
        if norm < min_val {
            min_val = norm;
            min_angle = angle;
        }
        angle += delta;
    }
    Ok(min_angle)
}

/// Polymorphic emergence rate estimator (`EmergenceRateEstimator` hierarchy replacement).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum EmergenceEstimator {
    /// Iterative scale-and-phase Fourier fitter (`EmergenceRateAdaptiveFitter`).
    AdaptiveFitter {
        scale_factor: f64,
        shift_angle: f64,
        rotated: bool,
        scaled: bool,
    },
    /// One-shot exact periodic solver (`EmergenceRateSolver` when `USE_EXACT_NV0_SOLVER` is enabled).
    ExactSolver { population_size: usize },
}

impl EmergenceEstimator {
    /// Constructs an `AdaptiveFitter` initialized from `model`'s `eir_rotate_angle` and `eip_duration`.
    #[must_use]
    pub fn new_adaptive(model: &AnophelesModel) -> Self {
        let shift_angle = model.eir_rotate_angle
            - f64::from(model.mosq.eip_duration + 10) / 365.0 * 2.0 * PI;
        Self::AdaptiveFitter {
            scale_factor: 1.0,
            shift_angle,
            rotated: false,
            scaled: false,
        }
    }

    /// Constructs an `ExactSolver`.
    #[must_use]
    pub const fn new_exact(population_size: usize) -> Self {
        Self::ExactSolver { population_size }
    }

    /// Estimates `model.mosq_emerge_rate`; returns `true` if another 5-year iteration is required.
    pub fn estimate(
        &mut self,
        model: &mut AnophelesModel,
        lagged_kappa: &[f64],
        mean_avail: f64,
    ) -> Result<bool, TransmissionError> {
        match self {
            Self::AdaptiveFitter {
                scale_factor,
                shift_angle,
                rotated,
                scaled,
            } => {
                let mut avg_annual_sv = vec![0.0_f64; DAYS_IN_YEAR as usize];
                for i in SimClock::from_years_i(4)..SimClock::from_years_i(5) {
                    avg_annual_sv[mod_nn(i, DAYS_IN_YEAR) as usize] =
                        model.quinquennial_s_v[i as usize];
                }
                let sum_forced: f64 = model.forced_s_v.iter().sum();
                let sum_sim: f64 = avg_annual_sv.iter().sum();
                let factor = sum_forced / sum_sim;

                if !(factor > 1e-6 && factor < 1e6) {
                    let sum_5yr: f64 = model.quinquennial_s_v.iter().sum();
                    if factor > 1e6 && sum_5yr < 1e-3 {
                        return Err(TransmissionError::VectorFitting(
                            "Simulated S_v is approx 0 before interventions".into(),
                        ));
                    }
                    if sum_forced == 0.0 {
                        return Ok(false);
                    }
                    return Err(TransmissionError::VectorFitting(format!(
                        "factor out of bounds: {factor}"
                    )));
                }

                const LIMIT: f64 = 0.1;
                if (factor - 1.0).abs() > LIMIT {
                    *scaled = false;
                    let factor_diff = *scale_factor * factor - *scale_factor;
                    *scale_factor += factor_diff;
                } else {
                    *scaled = true;
                }

                let r_angle = find_angle(model.eir_rotate_angle, &model.fs_coeffic, &avg_annual_sv)?;
                *shift_angle += r_angle;
                *rotated = true;

                exp_idft(&mut model.mosq_emerge_rate, &model.fs_coeffic, -*shift_angle)?;
                let mult = *scale_factor * model.init_sv_from_eir * model.init_nv0_from_sv;
                for v in &mut model.mosq_emerge_rate {
                    *v *= mult;
                }
                model.scale(factor);

                Ok(!(*scaled && *rotated))
            }
            Self::ExactSolver { population_size } => {
                let thetap = DAYS_IN_YEAR as usize;
                let mut n_i = vec![*population_size as f64];
                let mut alpha_i = vec![model.init_avail * mean_avail];
                let mut p_bi = vec![model.mosq.prob_biting];
                let mut p_ci = vec![model.mosq.prob_find_rest_site];
                let mut p_di = vec![model.mosq.prob_resting];
                let mut p_ei = vec![model.mosq.prob_ovipositing];

                for nhh in model.nhh_instances.values() {
                    n_i.push(1.0);
                    alpha_i.push(nhh.avail_i);
                    p_bi.push(nhh.p_b_i);
                    p_ci.push(nhh.p_c_i);
                    p_di.push(nhh.p_d_i);
                    p_ei.push(model.mosq.prob_ovipositing);
                }

                let n_hosts = n_i.len();
                let mut human_kappa = vec![0.0_f64; thetap];
                for i in 0..lagged_kappa.len() {
                    let start = i * 5;
                    if start >= thetap {
                        break;
                    }
                    let end = (start + 5).min(thetap);
                    let v0 = lagged_kappa[i];
                    let v1 = lagged_kappa[(i + 1) % lagged_kappa.len()];
                    for (offset, slot) in human_kappa[start..end].iter_mut().enumerate() {
                        let t = (offset as f64) / 5.0;
                        *slot = (1.0 - t) * v0 + t * v1;
                    }
                }

                let mut kvi_init = vec![0.0_f64; thetap * n_hosts];
                for (k, &hk) in human_kappa.iter().enumerate() {
                    kvi_init[k * n_hosts] = hk;
                }

                let params = CalcNv0Params {
                    thetap,
                    tau: model.mosq.rest_duration as usize,
                    thetas: model.mosq.eip_duration as usize,
                    n_hosts,
                    n_mal_hosts: 1,
                    n_i: &n_i,
                    alpha_i: &alpha_i,
                    mu_va: model.mosq.seeking_death_rate,
                    theta_d: model.mosq.seeking_duration,
                    p_bi: &p_bi,
                    p_ci: &p_ci,
                    p_di: &p_di,
                    p_ei: &p_ei,
                    kvi_init: &kvi_init,
                    sv_init: &model.forced_s_v,
                };
                calc_init_mosq_emerge_rate(&params, &mut model.mosq_emerge_rate)?;
                Ok(false)
            }
        }
    }
}
