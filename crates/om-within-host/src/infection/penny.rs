//! Circulating and sequestered asexual dynamics `PennyInfection` (`PennyInfection.cpp`).

use crate::infection::{InfectionBase, InfectionOrigin, mod_usize};
use om_core::{ModelOptions, OptionCode, SimTime};
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};

const DELTA_C: usize = 7;
const DELTA_V: usize = 6;

const BETA_N: f64 = 0.5198;
const PSI_N: f64 = 0.0946;
const KAPPA_N: f64 = 2.9506;
const SIGMA_EPSILON: f64 = 1.4217;

const BETA_C: f64 = 0.1872;
const PSI_C: f64 = 0.2224;
const KAPPA_C: f64 = 1.9535;
const RHO_C: f64 = 0.1292;

const BETA_V: f64 = 0.0427;
const KAPPA_V: f64 = 4.1529;
const RHO_V: f64 = 2.5482;
const LAMBDA_V: f64 = 4.2119;
const PROB_LAMBDA_V: f64 = 1.0 / LAMBDA_V;

const MU_Y: f64 = 3.9700;
const SIGMA_Y: f64 = 1.3436;
const A_Y: f64 = 8.7305;
const B_Y: f64 = 0.4547;

const MU_X: f64 = 1.9969;
const SIGMA_X: f64 = 0.7424;
const A_X: f64 = 7.2350;
const B_X: f64 = 0.2760;

const MU_TN: f64 = 7.5872;
const SIGMA_TN: f64 = 2.8977;
const A_TN: f64 = 6.8558;
const B_TN: f64 = 1.1067;

const MU_TC: f64 = 5.5573;
const SIGMA_TC: f64 = 0.4068;
const A_TC: f64 = 186.6233;
const B_TC: f64 = 0.0297;

const MU_TV: f64 = 6.12898;
const SIGMA_TV: f64 = 1.3768;
const A_TV: f64 = 19.8167;
const B_TV: f64 = 0.3093;

const M_REP: f64 = 16.0;
const OMEGA: f64 = 0.00025;

/// Scenario-level options for `PennyInfection` (`PennyInfection::init`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct PennyConfig {
    pub immune_threshold_gamma: bool,
    pub update_density_gamma: bool,
    pub exp_neg_rho_c: f64,
    pub exp_neg_rho_v: f64,
}

impl PennyConfig {
    /// Initializes `PennyConfig` from `ModelOptions`.
    #[must_use]
    pub fn new(options: &ModelOptions) -> Self {
        Self {
            immune_threshold_gamma: options.get(OptionCode::ImmuneThresholdGamma),
            update_density_gamma: options.get(OptionCode::UpdateDensityGamma),
            exp_neg_rho_c: (-RHO_C).exp(),
            exp_neg_rho_v: (-RHO_V).exp(),
        }
    }
}

/// Circulating/sequestered daily *P. falciparum* clone (`OM::WithinHost::PennyInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PennyInfection {
    pub base: InfectionBase,
    pub cir_densities: [f64; DELTA_C],
    pub seq_densities: [f64; DELTA_V],
    pub threshold_n: f64,
    pub threshold_v: f64,
    pub threshold_c: f64,
    pub variant_specific_summation: f64,
    pub clonal_summation: f64,
}

impl PennyInfection {
    /// Samples immune thresholds satisfying `threshold_N > threshold_C && threshold_N > threshold_V`.
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &PennyConfig,
        start_date: SimTime,
        genotype: u32,
        origin: InfectionOrigin,
    ) -> Self {
        let (threshold_n, threshold_c, threshold_v) = loop {
            let (tn, tc, tv) = if cfg.immune_threshold_gamma {
                (
                    rng.gamma(A_TN, B_TN).exp(),
                    rng.gamma(A_TC, B_TC).exp(),
                    rng.gamma(A_TV, B_TV).exp(),
                )
            } else {
                (
                    rng.gauss(MU_TN, SIGMA_TN).exp(),
                    rng.gauss(MU_TC, SIGMA_TC).exp(),
                    rng.gauss(MU_TV, SIGMA_TV).exp(),
                )
            };
            if tn > tc && tn > tv {
                break (tn, tc, tv);
            }
        };

        Self {
            base: InfectionBase::new(start_date, genotype, origin),
            cir_densities: [0.0; DELTA_C],
            seq_densities: [0.0; DELTA_V],
            threshold_n,
            threshold_v,
            threshold_c,
            variant_specific_summation: 0.0,
            clonal_summation: 0.0,
        }
    }

    fn clonal_sum(&mut self, cfg: &PennyConfig, age_days: i32) -> f64 {
        let idx = mod_usize(age_days, DELTA_C as i32);
        self.clonal_summation = self.clonal_summation * cfg.exp_neg_rho_c + self.cir_densities[idx];
        self.clonal_summation
    }

    fn variant_sum<R: RngCore>(&mut self, rng: &mut OmRng<R>, cfg: &PennyConfig, age_days: i32) -> f64 {
        if rng.bernoulli(PROB_LAMBDA_V) {
            self.variant_specific_summation = 0.0;
            self.seq_densities = [0.0; DELTA_V];
        }
        let idx = mod_usize(age_days, DELTA_V as i32);
        self.variant_specific_summation =
            self.variant_specific_summation * cfg.exp_neg_rho_v + self.seq_densities[idx];
        self.variant_specific_summation
    }

    /// Updates circulating and sequestered densities for post-latent day `bs_age` (`updateDensity`).
    pub fn update_density<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &PennyConfig,
        survival_factor: f64,
        bs_age: SimTime,
    ) -> bool {
        let age_days = bs_age;
        if bs_age == 0 {
            let today_c = mod_usize(age_days, DELTA_C as i32);
            self.cir_densities[today_c] = if cfg.update_density_gamma {
                rng.gamma(A_Y, B_Y).exp()
            } else {
                rng.gauss(MU_Y, SIGMA_Y).exp()
            };
            self.base.density = self.cir_densities[today_c];

            let today_v = mod_usize(age_days, DELTA_V as i32);
            self.seq_densities[today_v] = if cfg.update_density_gamma {
                rng.gamma(A_X, B_X).exp()
            } else {
                rng.gauss(MU_X, SIGMA_X).exp()
            };
        } else {
            let yesterday_v = mod_usize(age_days - 1, DELTA_V as i32);
            let seq_yesterday = self.seq_densities[yesterday_v];

            let yesterday_c = mod_usize(age_days - 1, DELTA_C as i32);
            let cir_yesterday = self.cir_densities[yesterday_c];
            let base_n_pow = (cir_yesterday / self.threshold_n).powf(KAPPA_N);
            let r_nx = (1.0 - BETA_N) / (1.0 + base_n_pow) + BETA_N;
            let r_ny = (1.0 - PSI_N) / (1.0 + base_n_pow) + PSI_N;

            let base_c_pow = (self.clonal_sum(cfg, age_days) / self.threshold_c).powf(KAPPA_C);
            let r_cx = (1.0 - BETA_C) / (1.0 + base_c_pow) + BETA_C;
            let r_cy = (1.0 - PSI_C) / (1.0 + base_c_pow) + PSI_C;

            let base_v_pow =
                (self.variant_sum(rng, cfg, age_days) / self.threshold_v).powf(KAPPA_V);
            let r_vx = (1.0 - BETA_V) / (1.0 + base_v_pow) + BETA_V;

            let mut cir_new = seq_yesterday * M_REP * r_vx * r_cx * r_nx;
            let mut seq_new = cir_yesterday * r_cy * r_ny;

            if cir_new < OMEGA {
                cir_new = 0.0;
            } else {
                if cfg.update_density_gamma {
                    let log_c = cir_new.ln();
                    let sig2 = SIGMA_EPSILON * SIGMA_EPSILON;
                    let a_cir = (log_c * log_c) / sig2;
                    let b_cir = sig2 / log_c;
                    cir_new = rng.gamma(a_cir, b_cir).exp() * survival_factor;
                } else {
                    cir_new = rng.gauss(cir_new.ln(), SIGMA_EPSILON).exp() * survival_factor;
                }
                if cir_new < OMEGA {
                    cir_new = 0.0;
                }
            }

            seq_new *= survival_factor;
            if seq_new < OMEGA {
                if cir_new == 0.0 {
                    return true;
                }
                seq_new = 0.0;
            }

            let today_c = mod_usize(age_days, DELTA_C as i32);
            self.cir_densities[today_c] = cir_new;
            self.base.density = cir_new;

            let today_v = mod_usize(age_days, DELTA_V as i32);
            self.seq_densities[today_v] = seq_new;
        }

        self.base.cumulative_exposure_j += self.base.density;
        false
    }
}
