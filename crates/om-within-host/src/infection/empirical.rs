//! Auto-regressive daily `EmpiricalInfection` (`EmpiricalInfection.cpp` + `autoRegressionParameters.csv`).

use crate::error::WithinHostError;
use crate::infection::{InfectionBase, InfectionOrigin};
use om_core::SimTime;
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};
use std::path::Path;

/// Maximum patent duration in days (`_maximumDurationInDays = 418`).
pub const MAX_DURATION_DAYS: usize = 418;
const EI_MAX_SAMPLES: usize = 10;
const EXPECTED_HEADER: &str = "day,mub1,sigb1,mub2,sigb2,mub3,sigb3";
const DEFAULT_AUTOREG_CSV: &str = include_str!("../../../../test/autoRegressionParameters.csv");

/// Shared auto-regression parameters (`EmpiricalInfection::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct EmpiricalConfig {
    pub max_amplification_per_cycle: f64,
    pub sub_patent_limit: f64,
    pub alpha1: f64,
    pub alpha2: f64,
    pub alpha3: f64,
    pub mu1: f64,
    pub mu2: f64,
    pub mu3: f64,
    pub sigma0_res: f64,
    pub sigmat_res: f64,
    pub inflation_mean: f64,
    pub inflation_variance: f64,
    pub extinction_level: f64,
    pub overall_multiplier: f64,
    pub mu_beta1: Vec<f64>,
    pub sigma_beta1: Vec<f64>,
    pub mu_beta2: Vec<f64>,
    pub sigma_beta2: Vec<f64>,
    pub mu_beta3: Vec<f64>,
    pub sigma_beta3: Vec<f64>,
}

impl EmpiricalConfig {
    /// Loads `autoRegressionParameters.csv` (from `resource_dir`, cwd, or built-in embedded fallback).
    pub fn new(resource_dir: Option<&Path>) -> Result<Self, WithinHostError> {
        let csv_owned;
        let csv_text: &str = if let Some(dir) = resource_dir {
            let p = dir.join("autoRegressionParameters.csv");
            csv_owned = std::fs::read_to_string(&p)
                .map_err(|_| WithinHostError::Resource(format!("file not found: {}", p.display())))?;
            &csv_owned
        } else if Path::new("autoRegressionParameters.csv").is_file() {
            csv_owned = std::fs::read_to_string("autoRegressionParameters.csv").map_err(|_| {
                WithinHostError::Resource("file not found: autoRegressionParameters.csv".into())
            })?;
            &csv_owned
        } else {
            DEFAULT_AUTOREG_CSV
        };

        let mut lines = csv_text.lines();
        let header = lines.next().unwrap_or("").trim_end_matches('\r');
        if header != EXPECTED_HEADER {
            return Err(WithinHostError::Resource(
                "autoRegressionParameters.csv does not have expected header line".into(),
            ));
        }

        let mut mu_beta1 = vec![0.0; MAX_DURATION_DAYS];
        let mut sigma_beta1 = vec![0.0; MAX_DURATION_DAYS];
        let mut mu_beta2 = vec![0.0; MAX_DURATION_DAYS];
        let mut sigma_beta2 = vec![0.0; MAX_DURATION_DAYS];
        let mut mu_beta3 = vec![0.0; MAX_DURATION_DAYS];
        let mut sigma_beta3 = vec![0.0; MAX_DURATION_DAYS];

        for raw_line in lines {
            let line = raw_line.trim_end_matches('\r');
            if line.is_empty() {
                continue;
            }
            let mut cols = line.split(',');
            let day: isize = cols
                .next()
                .and_then(|s| s.trim().parse().ok())
                .ok_or_else(|| WithinHostError::Resource("EmpiricalInfection::init(): invalid day".into()))?;
            if day < 0 || (day as usize) >= MAX_DURATION_DAYS {
                return Err(WithinHostError::Resource(
                    "EmpiricalInfection::init(): invalid day".into(),
                ));
            }
            let d = day as usize;
            let mut next_f64 = || -> Result<f64, WithinHostError> {
                cols.next()
                    .and_then(|s| s.trim().parse().ok())
                    .ok_or_else(|| {
                        WithinHostError::Resource(
                            "EmpiricalInfection::init(): invalid float column".into(),
                        )
                    })
            };
            mu_beta1[d] = next_f64()?;
            sigma_beta1[d] = next_f64()?;
            mu_beta2[d] = next_f64()?;
            sigma_beta2[d] = next_f64()?;
            mu_beta3[d] = next_f64()?;
            sigma_beta3[d] = next_f64()?;
        }

        let overall_multiplier = 0.697581;
        Ok(Self {
            max_amplification_per_cycle: 1000.0,
            sub_patent_limit: 10.0 / overall_multiplier,
            alpha1: 0.2647,
            alpha2: 2.976,
            alpha3: 0.9181,
            mu1: 6.08e-04,
            mu2: 0.624,
            mu3: 0.3064,
            sigma0_res: 0.9998,
            sigmat_res: 0.002528,
            inflation_mean: 1.09635,
            inflation_variance: 0.172029,
            extinction_level: 0.0100976,
            overall_multiplier,
            mu_beta1,
            sigma_beta1,
            mu_beta2,
            sigma_beta2,
            mu_beta3,
            sigma_beta3,
        })
    }

    #[inline]
    fn sigma_noise(&self, age_days: usize) -> f64 {
        self.sigma0_res + self.sigmat_res * (age_days as f64)
    }

    #[inline]
    fn inflated_density<R: RngCore>(&self, rng: &mut OmRng<R>, non_inflated_log: f64) -> f64 {
        let inflated_log = self.inflation_mean.ln()
            + rng.gauss(non_inflated_log, self.inflation_variance.sqrt());
        inflated_log.exp()
    }

    fn sample_sub_patent_value<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        alpha: f64,
        mu: f64,
        upper_bound: f64,
    ) -> f64 {
        let beta = alpha * (1.0 - mu) / mu;
        let non_inflated = upper_bound + rng.beta(alpha, beta).ln();
        let mut inflated;
        let mut tries = 0;
        loop {
            inflated = self.inflated_density(rng, non_inflated);
            tries += 1;
            if inflated <= upper_bound || tries >= 10 {
                break;
            }
        }
        if inflated > upper_bound {
            upper_bound
        } else {
            inflated
        }
    }
}

/// Auto-regressive daily *P. falciparum* clone (`OM::WithinHost::EmpiricalInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct EmpiricalInfection {
    pub base: InfectionBase,
    pub lagged_log_densities: [f64; 3],
    pub patent_growth_rate_multiplier: f64,
}

impl EmpiricalInfection {
    /// Samples the 3 pre-patent lagged log-densities (`EmpiricalInfection::EmpiricalInfection`).
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &EmpiricalConfig,
        start_date: SimTime,
        genotype: u32,
        origin: InfectionOrigin,
        growth_rate_multiplier: f64,
    ) -> Self {
        let upper = cfg.sub_patent_limit.ln();
        let mut l0 = cfg.sample_sub_patent_value(rng, cfg.alpha1, cfg.mu1, upper);
        let l1 = cfg.sample_sub_patent_value(rng, cfg.alpha2, cfg.mu2, upper);
        let l2 = cfg.sample_sub_patent_value(rng, cfg.alpha3, cfg.mu3, upper);
        l0 += growth_rate_multiplier.ln();
        Self {
            base: InfectionBase::new(start_date, genotype, origin),
            lagged_log_densities: [l0, l1, l2],
            patent_growth_rate_multiplier: growth_rate_multiplier,
        }
    }

    /// Updates density for post-latent blood-stage age `bs_age` (`EmpiricalInfection::updateDensity`).
    pub fn update_density<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &EmpiricalConfig,
        survival_factor: f64,
        bs_age: SimTime,
    ) -> bool {
        let l = self.lagged_log_densities;
        if (bs_age as usize) >= MAX_DURATION_DAYS || l[0].is_nan() || l[0] <= -999_999.9 {
            return true;
        }
        let age_days = bs_age as usize;
        let upper_limit_log =
            (cfg.max_amplification_per_cycle * l[1].exp() / cfg.inflation_mean).ln();
        let mut amp_per_cycle = f64::NAN;
        let mut local_density = f64::NAN;

        for _ in 0..EI_MAX_SAMPLES {
            let mut log_density = f64::NAN;
            for _ in 0..EI_MAX_SAMPLES {
                let b1 = rng.gauss(cfg.mu_beta1[age_days], cfg.sigma_beta1[age_days]);
                let b2 = rng.gauss(cfg.mu_beta2[age_days], cfg.sigma_beta2[age_days]);
                let b3 = rng.gauss(cfg.mu_beta3[age_days], cfg.sigma_beta3[age_days]);
                let expected = b1 * (l[0] + l[1] + l[2]) / 3.0
                    + b2 * (l[2] - l[0]) / 2.0
                    + b3 * (l[2] + l[0] - 2.0 * l[1]) / 4.0;
                log_density = rng.gauss(expected, cfg.sigma_noise(age_days))
                    + self.patent_growth_rate_multiplier.ln();
                if log_density <= upper_limit_log {
                    break;
                }
            }
            if log_density.is_nan() || log_density > upper_limit_log {
                log_density = upper_limit_log;
            }

            local_density = cfg.inflated_density(rng, log_density) * survival_factor;
            if age_days == 0 && local_density < cfg.sub_patent_limit {
                local_density = 0.0;
            }
            amp_per_cycle = local_density / l[1].exp();
            if local_density >= 0.0 && amp_per_cycle <= cfg.max_amplification_per_cycle {
                break;
            }
        }
        if !(local_density >= 0.0 && amp_per_cycle <= cfg.max_amplification_per_cycle) {
            local_density = cfg.max_amplification_per_cycle * l[1].exp();
        }

        self.lagged_log_densities[2] = self.lagged_log_densities[1];
        self.lagged_log_densities[1] = self.lagged_log_densities[0];
        self.lagged_log_densities[0] = local_density.ln();

        self.base.density = local_density;
        self.base.cumulative_exposure_j += self.base.density;

        self.base.density.is_nan() || self.base.density <= cfg.extinction_level
    }
}
