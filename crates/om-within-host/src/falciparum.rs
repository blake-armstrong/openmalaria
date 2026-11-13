//! Shared *Plasmodium falciparum* within-host immunity, gametocyte lag, and treatment base (`WHFalciparum.cpp`).

use crate::diagnostics::Diagnostic;
use crate::error::WithinHostError;
use crate::genotypes::GenotypeRegistry;
use crate::infection::InfectionOrigin;
use crate::pathogenesis::{PathogenesisConfig, PathogenesisModel, StatePair};
use om_core::unit_parse::{DefaultUnit, read_short_duration};
use om_core::{ModelOptions, Parameter, Parameters, SimClock, SimTime, mod_nn};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_rng::cdf::ugaussian_p;
use om_rng::{OmRng, RngCore};
use om_schema::scenario::ModelSpec;
use serde::{Deserialize, Serialize};

const PTM_BETA1: f64 = 1.0;
const PTM_BETA2: f64 = 0.46;
const PTM_BETA3: f64 = 0.17;
const PTM_TAU: f64 = 0.066;
const PTM_MU: f64 = -8.1;

/// Scenario-level shared *P. falciparum* parameters (`WHFalciparum::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct FalciparumConfig {
    pub sigma_i: f64,
    pub imm_penalty_22: f64,
    pub imm_effector_remain: f64,
    pub asex_imm_remain: f64,
    pub inv_cumulative_y_star: f64,
    pub inv_cumulative_h_star: f64,
    pub alpha_m: f64,
    pub decay_m: f64,
    pub y_lag_len: usize,
    pub latent_p: SimTime,
    pub pathogenesis: PathogenesisConfig,
    pub report_infections_by_genotype: bool,
}

impl FalciparumConfig {
    /// Initializes *P. falciparum* immunity, gametocyte lag, `latentP`, and pathogenesis parameters.
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        model: &ModelSpec,
        mon: &MonitoringState,
    ) -> Result<Self, WithinHostError> {
        let sigma_i = parameters.try_get(Parameter::SigmaISq)?.sqrt();
        let imm_penalty_22 = 1.0 - parameters.try_get(Parameter::ImmunityPenalty)?.exp();
        let imm_effector_remain = (-parameters.try_get(Parameter::ImmuneEffectorDecay)?).exp();
        let asex_imm_remain = (-parameters.try_get(Parameter::AsexualImmunityDecay)?).exp();
        let inv_cumulative_y_star = 1.0 / parameters.try_get(Parameter::CumulativeYStar)?;
        let inv_cumulative_h_star = 1.0 / parameters.try_get(Parameter::CumulativeHStar)?;
        let alpha_m = 1.0 - (-parameters.try_get(Parameter::NegLogOneMinusAlphaM)?).exp();
        let decay_m = parameters.try_get(Parameter::DecayM)?;
        let y_lag_len = (clock.in_steps(20) + 1) as usize;

        let pathogenesis =
            PathogenesisConfig::new(parameters, options, clock, &model.clinical, false)?;

        let latent_p = if let Some(ref pblock) = model.parameters {
            read_short_duration(clock, &pblock.latentp, DefaultUnit::None).map_err(|e| {
                WithinHostError::Scenario(format!("model/parameters/latentP: {e}"))
            })?
        } else {
            read_short_duration(clock, "15d", DefaultUnit::Days)?
        };

        let report_infections_by_genotype = mon.is_used(Measure::NInfectByGenotype)
            || mon.is_used(Measure::NPatentByGenotype)
            || mon.is_used(Measure::LogDensByGenotype);

        Ok(Self {
            sigma_i,
            imm_penalty_22,
            imm_effector_remain,
            asex_imm_remain,
            inv_cumulative_y_star,
            inv_cumulative_h_star,
            alpha_m,
            decay_m,
            y_lag_len,
            latent_p,
            pathogenesis,
            report_infections_by_genotype,
        })
    }
}

/// Shared per-human *P. falciparum* state (`OM::WithinHost::WHFalciparum`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct WHFalciparumBase {
    pub innate_imm_surv_fact: f64,
    pub cumulative_h: f64,
    pub cumulative_y: f64,
    pub cumulative_y_lag: f64,
    pub total_density: f64,
    pub hrp2_density: f64,
    pub time_step_max_density: f64,
    pub y_lag_i: Vec<f64>,
    pub y_lag_l: Vec<f64>,
    pub pathogenesis: PathogenesisModel,
    pub treat_expiry_liver: SimTime,
    pub treat_expiry_blood: SimTime,
    pub num_infs: i32,
}

impl WHFalciparumBase {
    /// Samples `_innateImmSurvFact = exp(-gauss(0, sigma_i))` and allocates gametocyte lag buffers.
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &FalciparumConfig,
        n_genotypes: usize,
        comorbidity_factor: f64,
    ) -> Self {
        let innate_imm_surv_fact = (-rng.gauss(0.0, cfg.sigma_i)).exp();
        let buf_len = cfg.y_lag_len * n_genotypes;
        Self {
            innate_imm_surv_fact,
            cumulative_h: 0.0,
            cumulative_y: 0.0,
            cumulative_y_lag: 0.0,
            total_density: 0.0,
            hrp2_density: 0.0,
            time_step_max_density: 0.0,
            y_lag_i: vec![0.0; buf_len],
            y_lag_l: vec![0.0; buf_len],
            pathogenesis: PathogenesisModel::new(&cfg.pathogenesis, comorbidity_factor),
            treat_expiry_liver: 0,
            treat_expiry_blood: 0,
            num_infs: 0,
        }
    }

    /// Acquired and maternal blood-stage survival factor `min(dY * dH * dA, 1.0)` (`immunitySurvivalFactor`).
    pub fn immunity_survival_factor(
        &self,
        cfg: &FalciparumConfig,
        age_in_years: f64,
        cumulative_exposure_j: f64,
    ) -> Result<f64, WithinHostError> {
        if age_in_years.is_nan()
            || cumulative_exposure_j.is_nan()
            || self.cumulative_h.is_nan()
            || self.cumulative_y.is_nan()
        {
            return Err(WithinHostError::Numerical(
                "nan in immunitySurvivalFactor".into(),
            ));
        }
        let mut dy = 1.0;
        let mut dh = 1.0;
        if self.cumulative_h > 1.0 {
            dh = 1.0 / (1.0 + (self.cumulative_h - 1.0) * cfg.inv_cumulative_h_star);
            dy = 1.0
                / (1.0 + (self.cumulative_y - cumulative_exposure_j) * cfg.inv_cumulative_y_star);
        }
        let da = 1.0 - cfg.alpha_m * (-cfg.decay_m * age_in_years).exp();
        Ok((dy * dh * da).min(1.0))
    }

    /// Decays `cumulative_h` and `cumulative_y` at the start of an update (`updateImmuneStatus`).
    pub fn update_immune_status(&mut self, cfg: &FalciparumConfig) {
        if cfg.imm_effector_remain < 1.0 {
            self.cumulative_h *= cfg.imm_effector_remain;
            self.cumulative_y *= cfg.imm_effector_remain;
        }
        if cfg.asex_imm_remain < 1.0 {
            self.cumulative_h *= cfg.asex_imm_remain
                / (1.0 + self.cumulative_h * (1.0 - cfg.asex_imm_remain) * cfg.inv_cumulative_h_star);
            self.cumulative_y *= cfg.asex_imm_remain
                / (1.0 + self.cumulative_y * (1.0 - cfg.asex_imm_remain) * cfg.inv_cumulative_y_star);
        }
        self.cumulative_y_lag = self.cumulative_y;
    }

    /// Stores current genotype densities into the circular gametocyte lag arrays (`y_lag_i`, `y_lag_l`).
    pub fn record_y_lag<I>(
        &mut self,
        cfg: &FalciparumConfig,
        clock: &SimClock,
        n_genotypes: usize,
        infections: I,
    ) where
        I: IntoIterator<Item = (InfectionOrigin, u32, f64)>,
    {
        let slot = clock.modulo_steps(clock.ts1(), cfg.y_lag_len as i32) as usize;
        let offset = slot * n_genotypes;
        for g in 0..n_genotypes {
            self.y_lag_i[offset + g] = 0.0;
            self.y_lag_l[offset + g] = 0.0;
        }
        for (origin, g, dens) in infections {
            let idx = offset + (g as usize);
            if origin == InfectionOrigin::Imported {
                self.y_lag_i[idx] += dens;
            } else {
                self.y_lag_l[idx] += dens;
            }
        }
    }

    /// Gametocyte infectiousness to mosquitoes (`WHFalciparum::probTransmissionToMosquito`).
    pub fn prob_transmission_to_mosquito(
        &self,
        cfg: &FalciparumConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
        prob_trans_genotype_i: &mut [f64],
        prob_trans_genotype_l: &mut [f64],
    ) -> f64 {
        let n = genotypes.n();
        let y_len = cfg.y_lag_len as i32;
        let d10 = mod_nn(y_len + clock.in_steps(clock.ts1() - 10), y_len) as usize;
        let d15 = mod_nn(y_len + clock.in_steps(clock.ts1() - 15), y_len) as usize;
        let d20 = mod_nn(y_len + clock.in_steps(clock.ts1() - 20), y_len) as usize;

        let compute_lag = |buf: &[f64], out_g: &mut [f64]| -> f64 {
            let (mut s10, mut s15, mut s20) = (0.0, 0.0, 0.0);
            for (g, out_slot) in out_g.iter_mut().enumerate().take(n) {
                let y10 = buf[d10 * n + g];
                let y15 = buf[d15 * n + g];
                let y20 = buf[d20 * n + g];
                s10 += y10;
                s15 += y15;
                s20 += y20;
                *out_slot = PTM_BETA1 * y10 + PTM_BETA2 * y15 + PTM_BETA3 * y20;
            }
            PTM_BETA1 * s10 + PTM_BETA2 * s15 + PTM_BETA3 * s20
        };

        let mut y_lag_g_i = vec![0.0; n];
        let mut y_lag_g_l = vec![0.0; n];
        let sum_i = compute_lag(&self.y_lag_i, &mut y_lag_g_i);
        let sum_l = compute_lag(&self.y_lag_l, &mut y_lag_g_l);
        let y_lag_sum = sum_i + sum_l;
        if y_lag_sum < 0.001 {
            return 0.0;
        }

        let ptm_tau_prime = 1.0 / (1.0 / PTM_TAU).sqrt();
        let zval = (y_lag_sum.ln() + PTM_MU) * ptm_tau_prime;
        let pone = ugaussian_p(zval);
        let p_transmit = (pone * pone).clamp(0.0, 1.0);
        if p_transmit <= 0.0 {
            return p_transmit;
        }
        for g in 0..n {
            prob_trans_genotype_i[g] = p_transmit * y_lag_g_i[g] / y_lag_sum;
            prob_trans_genotype_l[g] = p_transmit * y_lag_g_l[g] / y_lag_sum;
        }
        p_transmit
    }

    /// Evaluates a diagnostic against `total_density` and `hrp2_density`.
    #[inline]
    pub fn diagnostic_result<R: RngCore>(&self, rng: &mut OmRng<R>, diagnostic: &Diagnostic) -> bool {
        diagnostic.is_positive(rng, self.total_density, self.hrp2_density)
    }

    /// Evaluates pathogenesis morbidity and indirect mortality (`WHFalciparum::determineMorbidity`).
    pub fn determine_morbidity<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &FalciparumConfig,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        age_years: f64,
        is_doomed: bool,
    ) -> StatePair {
        self.pathogenesis.determine_state(
            rng,
            &cfg.pathogenesis,
            mon,
            host,
            age_years,
            self.time_step_max_density,
            self.total_density,
            is_doomed,
        )
    }
}
