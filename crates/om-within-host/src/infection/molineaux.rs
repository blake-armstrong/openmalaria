//! 50-variant mechanistic within-host `MolineauxInfection` (`MolineauxInfection.cpp`).

use crate::error::WithinHostError;
use crate::infection::{InfectionBase, InfectionOrigin, mod_usize};
use om_core::{ModelOptions, OptionCode, Parameter, Parameters, SimTime, mod_nn};
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};

/// Number of antigenic variants per infection clone (`MolineauxInfection::v = 50`).
pub const NUM_VARIANTS: usize = 50;
/// Number of 2-day lag slots (`MolineauxInfection::taus = 4`, spanning 8 days).
pub const NUM_TAUS: usize = 4;

const SIGMA: f64 = 0.02;
const BETA: f64 = 0.01;
const SWITCH_FRAC_S: f64 = 0.02;
const GEOM_Q: f64 = 0.3;
const MU_M: f64 = 16.0;
const SIGMA_M: f64 = 10.4;
const SHAPE_M: f64 = 2.4;
const SCALE_M: f64 = 6.8;
const K_C: f64 = 0.2;
const K_M: f64 = 0.04;
const INV_PV_STAR: f64 = 1.0 / 30.0;
const CAP_C: f64 = 1.0;
const BLOOD_VOL_PER_KG: f64 = 7e4;
const INITIAL_DENS: f64 = 0.1;
const ELIM_PARASITES: f64 = 50.0;

/// 35 Malaria Therapy patient `(duration_days, first_local_max_density)` pairs (`MolineauxInfection.cpp:114`).
const CASE_SPECIFIC_DATA: [(f64, f64); 35] = [
    (216.0, 18600.0),
    (198.0, 13080.0),
    (206.0, 45720.0),
    (366.0, 23760.0),
    (230.0, 60840.0),
    (172.0, 6000.0),
    (100.0, 2340.0),
    (236.0, 31440.0),
    (236.0, 453600.0),
    (120.0, 4240.0),
    (176.0, 195840.0),
    (178.0, 60120.0),
    (36.0, 8720.0),
    (44.0, 8000.0),
    (242.0, 395280.0),
    (70.0, 28320.0),
    (292.0, 200160.0),
    (248.0, 59320.0),
    (98.0, 66480.0),
    (176.0, 61200.0),
    (234.0, 169920.0),
    (226.0, 46800.0),
    (270.0, 19260.0),
    (278.0, 86040.0),
    (212.0, 110160.0),
    (264.0, 43200.0),
    (364.0, 133920.0),
    (184.0, 222480.0),
    (160.0, 21420.0),
    (220.0, 74160.0),
    (132.0, 210960.0),
    (176.0, 89280.0),
    (208.0, 105840.0),
    (330.0, 21600.0),
    (404.0, 156240.0),
];

/// Scenario-level configuration for `MolineauxInfection` (`MolineauxInfection::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct MolineauxConfig {
    pub multi_factor_gamma: bool,
    pub pairwise_p_star_sample: bool,
    pub first_local_maximum_gamma: bool,
    pub mean_duration_gamma: bool,
    pub mean_shape_first_local_max: f64,
    pub sd_scale_first_local_max: f64,
    pub mean_shape_diff_pos_days: f64,
    pub sd_scale_diff_pos_days: f64,
    pub q_pow: Vec<f64>,
    pub sigma_decay: f64,
}

impl MolineauxConfig {
    /// Initializes Molineaux parameters and `q^(i+1)` lookup table.
    pub fn new(parameters: &Parameters, options: &ModelOptions) -> Result<Self, WithinHostError> {
        let multi_factor_gamma = options.get(OptionCode::ParasiteReplicationGamma);
        let pairwise_p_star_sample = options.get(OptionCode::MolineauxPairwiseSample);

        let mut first_local_maximum_gamma = false;
        let mut mean_duration_gamma = false;
        let mut mean_shape_first_local_max = f64::NAN;
        let mut sd_scale_first_local_max = f64::NAN;
        let mut mean_shape_diff_pos_days = f64::NAN;
        let mut sd_scale_diff_pos_days = f64::NAN;

        if !pairwise_p_star_sample {
            mean_shape_first_local_max = parameters.try_get(Parameter::MeanLocalMaxDensity)?;
            sd_scale_first_local_max = parameters.try_get(Parameter::SdLocalMaxDensity)?;
            mean_shape_diff_pos_days = parameters.try_get(Parameter::MeanDiffPosDays)?;
            sd_scale_diff_pos_days = parameters.try_get(Parameter::SdDiffPosDays)?;

            if options.get(OptionCode::FirstLocalMaximumGamma) {
                first_local_maximum_gamma = true;
                // Replicates exact C++ sequential assignment in MolineauxInfection.cpp:181-182
                mean_shape_first_local_max =
                    mean_shape_first_local_max.powi(2) / sd_scale_first_local_max.powi(2);
                sd_scale_first_local_max =
                    sd_scale_first_local_max.powi(2) / mean_shape_first_local_max;
            }
            if options.get(OptionCode::MeanDurationGamma) {
                mean_duration_gamma = true;
                mean_shape_diff_pos_days =
                    mean_shape_diff_pos_days.powi(2) / sd_scale_diff_pos_days.powi(2);
                sd_scale_diff_pos_days =
                    sd_scale_diff_pos_days.powi(2) / mean_shape_diff_pos_days;
            }
        }

        let q_pow = (0..NUM_VARIANTS)
            .map(|i| GEOM_Q.powi((i + 1) as i32))
            .collect();

        Ok(Self {
            multi_factor_gamma,
            pairwise_p_star_sample,
            first_local_maximum_gamma,
            mean_duration_gamma,
            mean_shape_first_local_max,
            sd_scale_first_local_max,
            mean_shape_diff_pos_days,
            sd_scale_diff_pos_days,
            q_pow,
            sigma_decay: (-2.0 * SIGMA).exp(),
        })
    }
}

/// Per-variant state stored in `f32` to match `MolineauxInfection::Variant` precision.
#[derive(Clone, Copy, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct MolineauxVariant {
    pub pi1: f32,
    pub pi2: f32,
    pub si_summation: f32,
    pub lagged_pi: [f32; NUM_TAUS],
}

/// Single 50-variant `MolineauxInfection` clone (`OM::WithinHost::MolineauxInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct MolineauxInfection {
    pub base: InfectionBase,
    pub mi: Vec<f32>,
    pub sm_summation: f32,
    pub lagged_pc: [f32; NUM_TAUS],
    pub pc_star: f32,
    pub pm_star: f32,
    pub variants: Vec<MolineauxVariant>,
}

impl MolineauxInfection {
    /// Samples 50 variant multiplication factors `mi` and critical thresholds `Pc*`, `Pm*`.
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &MolineauxConfig,
        start_date: SimTime,
        genotype: u32,
        origin: InfectionOrigin,
    ) -> Self {
        let mut mi = Vec::with_capacity(NUM_VARIANTS);
        for _ in 0..NUM_VARIANTS {
            let val = loop {
                let sample = if cfg.multi_factor_gamma {
                    rng.gamma(SHAPE_M, SCALE_M) as f32
                } else {
                    rng.gauss(MU_M, SIGMA_M) as f32
                };
                if sample >= 1.0 {
                    break sample;
                }
            };
            mi.push(val);
        }

        let (pc_star, pm_star) = if cfg.pairwise_p_star_sample {
            let patient = rng.uniform(35) as usize;
            let (dur, max_d) = CASE_SPECIFIC_DATA[patient];
            ((K_C * max_d) as f32, (K_M * dur) as f32)
        } else {
            let exp_max = if cfg.first_local_maximum_gamma {
                rng.gamma(cfg.mean_shape_first_local_max, cfg.sd_scale_first_local_max)
            } else {
                rng.gauss(cfg.mean_shape_first_local_max, cfg.sd_scale_first_local_max)
            };
            let pc = (K_C * 10.0f64.powf(exp_max)) as f32;

            let exp_dur = if cfg.mean_duration_gamma {
                rng.gamma(cfg.mean_shape_diff_pos_days, cfg.sd_scale_diff_pos_days)
            } else {
                rng.gauss(cfg.mean_shape_diff_pos_days, cfg.sd_scale_diff_pos_days)
            };
            let pm = (K_M * 10.0f64.powf(exp_dur)) as f32;
            (pc, pm)
        };

        Self {
            base: InfectionBase::new(start_date, genotype, origin),
            mi,
            sm_summation: 0.0,
            lagged_pc: [0.0; NUM_TAUS],
            pc_star,
            pm_star,
            variants: Vec::new(),
        }
    }

    /// Updates asexual density for post-latent day `age_bs` (`MolineauxInfection::updateDensity`).
    pub fn update_density(
        &mut self,
        cfg: &MolineauxConfig,
        survival_factor: f64,
        age_bs: SimTime,
        body_mass: f64,
    ) -> bool {
        let blood_volume = BLOOD_VOL_PER_KG * body_mass;
        let elim_dens = ELIM_PARASITES / blood_volume;

        let mut pi = [0.0f64; NUM_VARIANTS];
        if age_bs == 0 {
            self.variants.resize(1, MolineauxVariant::default());
            pi[0] = INITIAL_DENS;
            self.base.density = INITIAL_DENS;
        } else {
            let mut sum = 0.0;
            for (i, var) in self.variants.iter_mut().enumerate() {
                let new_p = survival_factor * f64::from(var.pi1);
                pi[i] = new_p;
                var.pi1 = (survival_factor * f64::from(var.pi2)) as f32;
                sum += new_p;
            }
            self.base.density = sum;
        }

        self.base.cumulative_exposure_j += self.base.density;
        if self.base.density <= elim_dens {
            return true;
        }
        if mod_nn(age_bs, 2) != 0 {
            return false;
        }

        let base_c = self.base.density / f64::from(self.pc_star);
        let sc = 1.0 / (1.0 + base_c * base_c * base_c);

        let tau = mod_usize(age_bs / 2, NUM_TAUS as i32);
        self.sm_summation += self.lagged_pc[tau];
        self.lagged_pc[tau] = (if self.base.density < CAP_C {
            self.base.density
        } else {
            CAP_C
        }) as f32;

        let sm = (1.0 - BETA) / (1.0 + f64::from(self.sm_summation / self.pm_star)) + BETA;

        let mut si = [1.0f64; NUM_VARIANTS];
        let mut sum_qj_sj = 0.0;
        for i in 0..NUM_VARIANTS {
            if i < self.variants.len() {
                let v = &mut self.variants[i];
                v.si_summation =
                    (f64::from(v.si_summation) * cfg.sigma_decay + f64::from(v.lagged_pi[tau]))
                        as f32;
                v.lagged_pi[tau] = pi[i] as f32;
                let base_v = f64::from(v.si_summation) * INV_PV_STAR;
                si[i] = 1.0 / (1.0 + base_v * base_v * base_v);
            }
            sum_qj_sj += cfg.q_pow[i] * si[i];
        }

        for i in 0..NUM_VARIANTS {
            let p_i = if si[i] >= 0.1 {
                cfg.q_pow[i] * si[i] / sum_qj_sj
            } else {
                0.0
            };
            let growth_factor = f64::from(self.mi[i]) * si[i] * sc * sm;
            if i < self.variants.len() {
                let mut pi_prime =
                    ((1.0 - SWITCH_FRAC_S) * pi[i] + SWITCH_FRAC_S * p_i * self.base.density)
                        * growth_factor;
                if pi_prime < elim_dens {
                    pi_prime = 0.0;
                }
                self.variants[i].pi1 = (pi[i] * pi_prime).sqrt() as f32;
                self.variants[i].pi2 = pi_prime as f32;
            } else {
                let pi_prime = (SWITCH_FRAC_S * p_i * self.base.density) * growth_factor;
                if pi_prime >= elim_dens {
                    self.variants.resize(i + 1, MolineauxVariant::default());
                    self.variants[i].pi2 = pi_prime as f32;
                }
            }
        }
        false
    }
}
