//! Empirical 5-day Phase A `DescriptiveInfection` (`DescriptiveInfection.cpp` + `densities.csv`).

use crate::error::WithinHostError;
use crate::infection::{InfectionBase, InfectionOrigin};
use om_core::{ModelOptions, OptionCode, Parameter, Parameters, SimClock, SimTime};
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};
use std::path::Path;

/// Maximum duration index in `densities.csv` (`maxDurationTS = 83`).
pub const MAX_DURATION_TS: usize = 83;
/// Matrix dimension (`numDurations = 84`).
pub const NUM_DURATIONS: usize = 84;
/// Per-infection density cap (`maxDens = 2_000_000.0`).
pub const MAX_DENS: f64 = 2_000_000.0;

const DEFAULT_DENSITIES_CSV: &str = include_str!("../../../../test/densities.csv");

/// Scenario-level configuration and `84 x 84` empirical density matrix (`DescriptiveInfection::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DescriptiveConfig {
    pub mean_log_parasite_count: Vec<f64>,
    pub sigma0_sq: f64,
    pub x_nu_star: f64,
    pub bugfix_max_dens: bool,
    pub bugfix_innate_max_dens: bool,
}

impl DescriptiveConfig {
    /// Initializes `DescriptiveConfig` from parameters, options, and `densities.csv`.
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        resource_dir: Option<&Path>,
    ) -> Result<Self, WithinHostError> {
        if clock.one_ts() != 5 {
            return Err(WithinHostError::Scenario(
                "DescriptiveInfection only supports using an interval of 5".into(),
            ));
        }
        let csv_owned;
        let csv_text: &str = if let Some(dir) = resource_dir {
            let p = dir.join("densities.csv");
            csv_owned = std::fs::read_to_string(&p)
                .map_err(|_| WithinHostError::Resource(format!("Cannot read {}", p.display())))?;
            &csv_owned
        } else if Path::new("densities.csv").is_file() {
            csv_owned = std::fs::read_to_string("densities.csv")
                .map_err(|_| WithinHostError::Resource("Cannot read densities.csv".into()))?;
            &csv_owned
        } else {
            DEFAULT_DENSITIES_CSV
        };

        let mut matrix = vec![0.0f64; NUM_DURATIONS * NUM_DURATIONS];
        let mut lines = csv_text.lines();
        let _header = lines.next();
        for raw_line in lines {
            let line = raw_line.trim_end_matches('\r');
            if line.is_empty() {
                continue;
            }
            let mut parts = line.split(',');
            let i: usize = parts
                .next()
                .and_then(|s| s.trim().parse().ok())
                .ok_or_else(|| WithinHostError::Resource("error in data file: densities.csv".into()))?;
            let j: usize = parts
                .next()
                .and_then(|s| s.trim().parse().ok())
                .ok_or_else(|| WithinHostError::Resource("error in data file: densities.csv".into()))?;
            let mean_log_dens: f64 = parts
                .next()
                .and_then(|s| s.trim().parse().ok())
                .ok_or_else(|| WithinHostError::Resource("error in data file: densities.csv".into()))?;
            if !(1..=NUM_DURATIONS).contains(&i) || !(1..=NUM_DURATIONS).contains(&j) {
                return Err(WithinHostError::Resource(
                    "error in data file: densities.csv".into(),
                ));
            }
            matrix[(i - 1) * NUM_DURATIONS + (j - 1)] = mean_log_dens;
            if j != i {
                matrix[(j - 1) * NUM_DURATIONS + (i - 1)] = 0.0;
            }
        }

        Ok(Self {
            mean_log_parasite_count: matrix,
            sigma0_sq: parameters.try_get(Parameter::Sigma0Sq)?,
            x_nu_star: parameters.try_get(Parameter::XNuStar)?,
            bugfix_max_dens: options.get(OptionCode::MaxDensCorrection),
            bugfix_innate_max_dens: options.get(OptionCode::InnateMaxDens),
        })
    }

    #[inline]
    fn lookup(&self, i: usize, j: usize) -> f64 {
        self.mean_log_parasite_count[i * NUM_DURATIONS + j]
    }
}

/// Single empirical 5-day *P. falciparum* infection (`OM::WithinHost::DescriptiveInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DescriptiveInfection {
    pub base: InfectionBase,
    pub duration: SimTime,
}

impl DescriptiveInfection {
    /// Samples `m_duration` using the exact legacy Malariatherapy constants (`DescriptiveInfection.cpp:130`).
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        one_ts: SimTime,
        start_date: SimTime,
        genotype: u32,
        origin: InfectionOrigin,
    ) -> Self {
        #[allow(clippy::excessive_precision)]
        const DUR_MEAN: f64 = 5.1300001144409179688;
        #[allow(clippy::excessive_precision)]
        const DUR_SIGMA: f64 = 0.80000001192092895508;

        let dur = rng.log_normal(DUR_MEAN, DUR_SIGMA);
        let duration = ((1.0 + dur) as i32) - one_ts;
        Self {
            base: InfectionBase::new(start_date, genotype, origin),
            duration,
        }
    }

    /// True once `ts0 > start_date + duration` (`DescriptiveInfection::expired`).
    #[inline]
    #[must_use]
    pub const fn expired(&self, ts0: SimTime) -> bool {
        ts0 > self.base.start_date + self.duration
    }

    /// Evaluates current density and updates `time_step_max_density` (`determineDensities`).
    #[allow(clippy::too_many_arguments)]
    pub fn determine_densities<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &DescriptiveConfig,
        clock: &SimClock,
        latent_p: SimTime,
        cumulative_h: f64,
        time_step_max_density: &mut f64,
        imm_surv_fact: f64,
        innate_imm_surv_fact: f64,
        bsv_factor: f64,
    ) {
        let inf_age_days = clock.ts0() - self.base.start_date - latent_p;
        if inf_age_days < 0 {
            self.base.density = 0.0;
            if cfg.bugfix_max_dens {
                *time_step_max_density = 0.0;
            }
        } else {
            *time_step_max_density = 0.0;
            let inf_age = (clock.in_steps(inf_age_days) as usize).min(MAX_DURATION_TS);
            let inf_dur = (clock.in_steps(self.duration).max(0) as usize).min(MAX_DURATION_TS);
            self.base.density = cfg.lookup(inf_age, inf_dur).max(0.0) * imm_surv_fact;

            let varlog = cfg.sigma0_sq / (1.0 + (cumulative_h / cfg.x_nu_star));
            let stdlog = varlog.sqrt();
            if stdlog > 0.000_000_1 {
                let meanlog = self.base.density - stdlog * stdlog / 2.0;
                self.base.density = rng.log_normal(meanlog, stdlog);
                *time_step_max_density = rng.max_multi_log_normal(
                    self.base.density,
                    clock.one_ts() - 1,
                    meanlog,
                    stdlog,
                );
            }
            self.base.density = self.base.density.min(MAX_DENS);
            *time_step_max_density = (*time_step_max_density).min(MAX_DENS);

            self.base.density *= innate_imm_surv_fact;
            self.base.density *= bsv_factor;
            self.base.cumulative_exposure_j += f64::from(clock.one_ts()) * self.base.density;
        }

        if cfg.bugfix_innate_max_dens {
            *time_step_max_density *= innate_imm_surv_fact;
        }
        *time_step_max_density *= bsv_factor;
    }
}
