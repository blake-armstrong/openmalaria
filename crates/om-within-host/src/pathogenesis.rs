//! Pyrogenic threshold, Mueller, and predetermined pathogenesis presentation models (`Pathogenesis/`).

use crate::error::{WithinHostError, age_interp_from_schema};
use om_core::{AgeGroupInterpolator, ModelOptions, OptionCode, Parameter, Parameters, SimClock};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_rng::{OmRng, RngCore};
use om_schema::health_system::ClinicalSpec;
use serde::{Deserialize, Serialize};

/// Bitmask flags representing pathogenesis and clinical event outcomes (`Pathogenesis::State`).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct PathogenesisState(pub u32);

impl PathogenesisState {
    pub const NONE: Self = Self(0);
    pub const SICK: Self = Self(0x1);
    pub const STATE_NMF: Self = Self(0x1);
    pub const MALARIA: Self = Self(0x2);
    pub const STATE_MALARIA: Self = Self(0x1 | 0x2);
    pub const COINFECTION: Self = Self(0x4);
    pub const SEVERE: Self = Self(0x8);
    pub const SECOND_CASE: Self = Self(0x10);
    pub const COMPLICATED: Self = Self(0x20);
    pub const STATE_COINFECTION: Self = Self(0x1 | 0x2 | 0x20 | 0x4);
    pub const STATE_SEVERE: Self = Self(0x1 | 0x2 | 0x20 | 0x8);
    pub const MORBIDITY_MASK: Self = Self(0x7F);
    pub const EVENT_IN_HOSPITAL: Self = Self(0x400);
    pub const DIRECT_DEATH: Self = Self(0x1000);
    pub const SEQUELAE: Self = Self(0x2000);
    pub const RECOVERY: Self = Self(0x4000);
    pub const EVENT_FIRST_DAY: Self = Self(0x8000);
    pub const RUN_CM_TREE: Self = Self(0x10000);

    /// Bitwise OR of two pathogenesis states.
    #[inline]
    #[must_use]
    pub const fn union(self, other: Self) -> Self {
        Self(self.0 | other.0)
    }

    /// Clears all bits present in `mask` (`self & !mask`).
    #[inline]
    #[must_use]
    pub const fn without(self, mask: Self) -> Self {
        Self(self.0 & !mask.0)
    }

    /// True if all bits of `mask` are present in `self`.
    #[inline]
    #[must_use]
    pub const fn contains(self, mask: Self) -> bool {
        (self.0 & mask.0) == mask.0
    }

    /// True if any bit of `mask` is present in `self`.
    #[inline]
    #[must_use]
    pub const fn intersects(self, mask: Self) -> bool {
        (self.0 & mask.0) != 0
    }
}

impl std::ops::BitOr for PathogenesisState {
    type Output = Self;
    #[inline]
    fn bitor(self, rhs: Self) -> Self::Output {
        self.union(rhs)
    }
}

impl std::ops::BitOrAssign for PathogenesisState {
    #[inline]
    fn bitor_assign(&mut self, rhs: Self) {
        self.0 |= rhs.0;
    }
}

/// Morbidity state and indirect-mortality flag returned by [`PathogenesisModel::determine_state`].
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct StatePair {
    pub state: PathogenesisState,
    pub indirect_mortality: bool,
}

/// Active presentation model variant (`Submodels.h`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum PathogenesisKind {
    /// Dynamic 11-substep Euler pyrogenic threshold (`PyrogenPathogenesis`).
    Pyrogen,
    /// Deterministic threshold step function (`PredetPathogenesis`).
    Predetermined,
    /// Power-law presentation rate (`MuellerPathogenesis`).
    Mueller,
}

/// Scenario-level pathogenesis parameters (`PathogenesisModel::init` + `Submodels.cpp`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PathogenesisConfig {
    pub kind: PathogenesisKind,
    pub indir_risk_co_factor: f64,
    pub severe_mal_threshold: f64,
    pub comorb_intercept: f64,
    pub inv_crit_age_comorb: f64,
    pub nmf_incidence: Option<AgeGroupInterpolator>,
    pub init_pyro_thres: f64,
    pub y_star_2_13: f64,
    pub y_star_1_26: f64,
    pub pyro_a: f64,
    pub pyro_b: f64,
    pub mueller_rate_multiplier: f64,
    pub mueller_density_exponent: f64,
}

impl PathogenesisConfig {
    /// Initializes pathogenesis parameters (`nmf_only = true` for Vivax).
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        clinical: &ClinicalSpec,
        nmf_only: bool,
    ) -> Result<Self, WithinHostError> {
        let nmf_incidence = if options.get(OptionCode::NonMalariaFevers) {
            let nmf_spec = clinical.non_malaria_fevers.as_ref().ok_or_else(|| {
                WithinHostError::Scenario(
                    "NonMalariaFevers element of model->clinical required".into(),
                )
            })?;
            Some(age_interp_from_schema(&nmf_spec.incidence, clock, "incidence")?)
        } else {
            None
        };

        if nmf_only {
            return Ok(Self {
                kind: PathogenesisKind::Pyrogen,
                indir_risk_co_factor: 0.0,
                severe_mal_threshold: 0.0,
                comorb_intercept: 0.0,
                inv_crit_age_comorb: 0.0,
                nmf_incidence,
                init_pyro_thres: 0.0,
                y_star_2_13: 0.0,
                y_star_1_26: 0.0,
                pyro_a: 0.0,
                pyro_b: 0.0,
                mueller_rate_multiplier: 0.0,
                mueller_density_exponent: 0.0,
            });
        }

        let indir_risk_co_factor =
            1.0 - (-parameters.try_get(Parameter::IndirectRiskCofactor)?).exp();
        let severe_mal_threshold = parameters.try_get(Parameter::SevereMalariaThreshold)? + 1.0;
        let comorb_intercept =
            1.0 - (-parameters.try_get(Parameter::ComorbidityIntercept)?).exp();
        let inv_crit_age_comorb = 1.0 / parameters.try_get(Parameter::CriticalAgeForComorbidity)?;

        let kind = if options.get(OptionCode::PredeterminedEpisodes) {
            PathogenesisKind::Predetermined
        } else if options.get(OptionCode::MuellerPresentationModel) {
            PathogenesisKind::Mueller
        } else {
            PathogenesisKind::Pyrogen
        };

        let mut init_pyro_thres = 0.0;
        let mut y_star_2_13 = 0.0;
        let mut y_star_1_26 = 0.0;
        let mut pyro_a = 0.0;
        let mut pyro_b = 0.0;
        let mut mueller_rate_multiplier = 0.0;
        let mut mueller_density_exponent = 0.0;

        if kind == PathogenesisKind::Mueller {
            mueller_rate_multiplier =
                parameters.try_get(Parameter::MuellerRateMultiplier)? * clock.years_per_step();
            mueller_density_exponent = parameters.try_get(Parameter::MuellerDensityExponent)?;
        } else {
            init_pyro_thres = parameters.try_get(Parameter::YStar0)?;
            let delt = 1.0 / 11.0;
            let smu_y = -(0.5f64.ln())
                / ((clock.steps_per_year() as f64)
                    * parameters.try_get(Parameter::YStarHalfLife)?);
            pyro_b = -smu_y * delt;
            y_star_2_13 = parameters.try_get(Parameter::YStarSq)?;
            pyro_a = parameters.try_get(Parameter::Alpha)? * f64::from(clock.one_ts()) * delt;
            y_star_1_26 = parameters.try_get(Parameter::YStar1)?;
        }

        Ok(Self {
            kind,
            indir_risk_co_factor,
            severe_mal_threshold,
            comorb_intercept,
            inv_crit_age_comorb,
            nmf_incidence,
            init_pyro_thres,
            y_star_2_13,
            y_star_1_26,
            pyro_a,
            pyro_b,
            mueller_rate_multiplier,
            mueller_density_exponent,
        })
    }

    /// Samples a Non-Malaria Fever event when `NON_MALARIA_FEVERS` is enabled (`sampleNMF`).
    pub fn sample_nmf<R: RngCore>(&self, rng: &mut OmRng<R>, age_years: f64) -> PathogenesisState {
        if let Some(ref interp) = self.nmf_incidence
            && rng.bernoulli(interp.eval(age_years))
        {
            return PathogenesisState::STATE_NMF;
        }
        PathogenesisState::NONE
    }
}

/// Per-human pathogenesis state (`PathogenesisModel` + `PyrogenPathogenesis`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct PathogenesisModel {
    pub comorbidity_factor: f64,
    pub pyrogen_thres: f64,
}

impl PathogenesisModel {
    /// Creates a per-human pathogenesis model initialized from `cfg` and `comorbidity_factor`.
    #[must_use]
    pub const fn new(cfg: &PathogenesisConfig, comorbidity_factor: f64) -> Self {
        Self {
            comorbidity_factor,
            pyrogen_thres: cfg.init_pyro_thres,
        }
    }

    fn update_pyrogen_thres(&mut self, cfg: &PathogenesisConfig, total_density: f64) {
        for _ in 0..11 {
            self.pyrogen_thres += total_density * cfg.pyro_a
                / ((cfg.y_star_1_26 + total_density) * (cfg.y_star_2_13 + self.pyrogen_thres))
                + cfg.pyro_b * self.pyrogen_thres;
        }
    }

    fn get_p_episode(
        &mut self,
        cfg: &PathogenesisConfig,
        time_step_max_density: f64,
        total_density: f64,
    ) -> f64 {
        match cfg.kind {
            PathogenesisKind::Mueller => {
                let inc = cfg.mueller_rate_multiplier
                    * total_density.powf(cfg.mueller_density_exponent);
                1.0 - (-inc).exp()
            }
            PathogenesisKind::Pyrogen => {
                self.update_pyrogen_thres(cfg, total_density);
                time_step_max_density / (time_step_max_density + self.pyrogen_thres)
            }
            PathogenesisKind::Predetermined => {
                self.update_pyrogen_thres(cfg, total_density);
                if time_step_max_density > self.pyrogen_thres {
                    1.0
                } else {
                    0.0
                }
            }
        }
    }

    /// Evaluates clinical morbidity and indirect mortality for the current time step (`determineState`).
    #[allow(clippy::too_many_arguments)]
    pub fn determine_state<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &PathogenesisConfig,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        age_years: f64,
        time_step_max_density: f64,
        end_density: f64,
        is_doomed: bool,
    ) -> StatePair {
        let p_malaria_fever = self.get_p_episode(cfg, time_step_max_density, end_density);
        let mut result = StatePair::default();
        if rng.bernoulli(p_malaria_fever) {
            let pr_severe =
                time_step_max_density / (time_step_max_density + cfg.severe_mal_threshold);
            let comorb_factor =
                self.comorbidity_factor / (1.0 + age_years * cfg.inv_crit_age_comorb);
            let p_coinfection = cfg.comorb_intercept * comorb_factor;

            let ex_severe = pr_severe + (1.0 - pr_severe) * p_coinfection;
            mon.record_host_stat(Measure::ExpectedSevere, *host, ex_severe, 0, 0, 0);
            mon.record_host_stat(
                Measure::ExpectedSevereWithoutComorbidities,
                *host,
                pr_severe,
                0,
                0,
                0,
            );

            if rng.bernoulli(pr_severe) {
                result.state = PathogenesisState::STATE_SEVERE;
            } else if rng.bernoulli(p_coinfection) {
                result.state = PathogenesisState::STATE_COINFECTION;
            } else {
                result.state = PathogenesisState::STATE_MALARIA;
            }

            let indirect_risk = cfg.indir_risk_co_factor * comorb_factor;
            if !is_doomed {
                mon.record_host_stat(Measure::ExpectedIndirectDeaths, *host, indirect_risk, 0, 0, 0);
            }
            if rng.bernoulli(indirect_risk) {
                result.indirect_mortality = true;
            }
        } else {
            result.state = cfg.sample_nmf(rng, age_years);
        }
        result
    }

    /// Summarizes `sumPyrogenThresh` and `sumLogPyrogenThres` when using Pyrogen/Predetermined models.
    pub fn summarize(&self, cfg: &PathogenesisConfig, mon: &mut MonitoringState, host: &HostMonCtx) {
        if cfg.kind != PathogenesisKind::Mueller {
            mon.record_host_stat(Measure::SumPyrogenThresh, *host, self.pyrogen_thres, 0, 0, 0);
            mon.record_host_stat(
                Measure::SumLogPyrogenThres,
                *host,
                (self.pyrogen_thres + 1.0).ln(),
                0,
                0,
                0,
            );
        }
    }
}
