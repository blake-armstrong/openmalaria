//! Pre-erythrocytic susceptibility and infection incidence (`InfectionIncidenceModel.cpp`).

use crate::error::WithinHostError;
use crate::vaccine_state::{PerHumanVaccine, VaccineKind, VaccineRegistry};
use om_core::{ModelOptions, OptionCode, Parameter, Parameters, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};

/// Maximum concurrent infections per human (`WHInterface::MAX_INFECTIONS = 21`).
pub const MAX_INFECTIONS: i32 = 21;

/// Variant of the infection incidence mass-action model.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum IncidenceModelKind {
    /// Standard Phase A saturation curve (`AJTMH 75(suppl 2) p.12 eq. 5`).
    Base,
    /// Divides `one_ts` by `relative_availability_het` (`HeterogeneityWorkaroundII`).
    HetWorkaround,
    /// Gamma-Poisson negative binomial mass action (`NegBinomMAII`).
    NegBinom,
    /// Lognormal-Poisson mass action (`LogNormalMAII`).
    LogNormal,
}

/// Shared configuration for [`InfectionIncidenceState`] (`InfectionIncidenceModel::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct IncidenceConfig {
    pub kind: IncidenceModelKind,
    pub baseline_avail_shape_param: f64,
    pub baseline_avail_offset: f64,
    pub inf_rate_shape_param: f64,
    pub inf_rate_offset: f64,
    pub gamma_p: f64,
    pub s_inf: f64,
    pub s_imm: f64,
    pub e_star_inv: f64,
    pub x_star_p_inv: f64,
    pub opt_no_pre_erythrocytic: bool,
    pub opt_vaccine_genotype: bool,
}

impl IncidenceConfig {
    /// Initializes infection incidence constants from `Parameters` and `ModelOptions`.
    pub fn new(parameters: &Parameters, options: &ModelOptions) -> Result<Self, WithinHostError> {
        let baseline_avail_shape_param = parameters.try_get(Parameter::BaselineAvailabilityShape)?;
        let baseline_avail_offset = 0.5 * baseline_avail_shape_param.powi(2);

        let gamma_p = parameters.try_get(Parameter::GammaP)?;
        let s_inf = 1.0 - (-parameters.try_get(Parameter::NegLogOneMinusSinf)?).exp();
        let s_imm = parameters.try_get(Parameter::Simm)?;
        let e_star_inv = 1.0 / parameters.try_get(Parameter::EStar)?;
        let x_star_p_inv = 1.0 / parameters.try_get(Parameter::XStarP)?;

        let r_square_gamma = 0.649;
        let opt_no_pre_erythrocytic = options.get(OptionCode::NoPreErythrocytic);
        let opt_vaccine_genotype = options.get(OptionCode::VaccineGenotype);

        let mut inf_rate_shape_param = 0.0;
        let mut inf_rate_offset = 0.0;
        let kind = if options.get(OptionCode::NegativeBinomialMassAction) {
            inf_rate_shape_param = ((baseline_avail_shape_param + 1.0)
                / (r_square_gamma * baseline_avail_shape_param - 1.0))
                .max(0.0);
            IncidenceModelKind::NegBinom
        } else if options.get(OptionCode::LognormalMassAction) {
            let r_square_lognormal = (1.0f64 + r_square_gamma).ln();
            let inside = r_square_lognormal - 1.86 * baseline_avail_shape_param.powi(2);
            let raw = inside.sqrt();
            if raw.is_nan() {
                return Err(WithinHostError::Scenario(
                    "bad parameter 16 (BASELINE_AVAILABILITY_SHAPE)".into(),
                ));
            }
            inf_rate_shape_param = raw.max(0.0);
            inf_rate_offset = 0.5 * inf_rate_shape_param.powi(2);
            IncidenceModelKind::LogNormal
        } else if options.get(OptionCode::TransHet)
            || options.get(OptionCode::ComorbTransHet)
            || options.get(OptionCode::TransTreatHet)
            || options.get(OptionCode::TripleHet)
        {
            IncidenceModelKind::HetWorkaround
        } else {
            IncidenceModelKind::Base
        };

        Ok(Self {
            kind,
            baseline_avail_shape_param,
            baseline_avail_offset,
            inf_rate_shape_param,
            inf_rate_offset,
            gamma_p,
            s_inf,
            s_imm,
            e_star_inv,
            x_star_p_inv,
            opt_no_pre_erythrocytic,
            opt_vaccine_genotype,
        })
    }

    /// Samples birth availability factor (`InfectionIncidenceModel::getAvailabilityFactor`).
    pub fn sample_availability_factor<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        base_availability: f64,
    ) -> Result<f64, WithinHostError> {
        match self.kind {
            IncidenceModelKind::Base | IncidenceModelKind::HetWorkaround => Ok(base_availability),
            IncidenceModelKind::NegBinom => Ok(rng.gamma(
                self.baseline_avail_shape_param,
                base_availability / self.baseline_avail_shape_param,
            )),
            IncidenceModelKind::LogNormal => {
                if (base_availability - 1.0).abs() > 0.0 {
                    return Err(WithinHostError::Scenario(
                        "LogNormalMAII::getAvailabilityFactor requires baseAvailability == 1.0"
                            .into(),
                    ));
                }
                Ok(rng.log_normal(
                    base_availability.ln() - self.baseline_avail_offset,
                    self.baseline_avail_shape_param,
                ))
            }
        }
    }
}

/// Per-human pre-erythrocytic immunity and expected infection incidence (`InfectionIncidenceModel`).
#[derive(Clone, Copy, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct InfectionIncidenceState {
    pub p_infected: f64,
    pub cumulative_eir_a: f64,
}

impl InfectionIncidenceState {
    /// Creates a naive newborn incidence state (`p_infected = 0.0, cumulative_eir_a = 0.0`).
    #[must_use]
    pub const fn new() -> Self {
        Self {
            p_infected: 0.0,
            cumulative_eir_a: 0.0,
        }
    }

    /// Pre-erythrocytic susceptibility `S_2(i, t)` (`InfectionIncidenceModel::susceptibility`).
    #[inline]
    #[must_use]
    pub fn susceptibility(&self, cfg: &IncidenceConfig) -> f64 {
        if cfg.opt_no_pre_erythrocytic {
            0.702
        } else {
            cfg.s_imm
                + (1.0 - cfg.s_imm)
                    / (1.0 + (self.cumulative_eir_a * cfg.x_star_p_inv).powf(cfg.gamma_p))
        }
    }

    /// Computes expected new infections for `effective_eir` and updates `cumulative_eir_a` and `p_infected`.
    #[allow(clippy::too_many_arguments)]
    pub fn expected_num_new_infections<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &IncidenceConfig,
        effective_eir: f64,
        relative_availability_het: f64,
        one_ts: SimTime,
        ts1: SimTime,
        vaccine: &PerHumanVaccine,
        vaccine_registry: &VaccineRegistry,
    ) -> Result<f64, WithinHostError> {
        if !effective_eir.is_finite() {
            return Err(WithinHostError::Numerical(format!(
                "effectiveEIR is not finite: {effective_eir}"
            )));
        }

        let susc = self.susceptibility(cfg);
        let mut expected = match cfg.kind {
            IncidenceModelKind::Base => {
                (cfg.s_inf
                    + (1.0 - cfg.s_inf) / (1.0 + effective_eir / f64::from(one_ts) * cfg.e_star_inv))
                    * susc
                    * effective_eir
            }
            IncidenceModelKind::HetWorkaround => {
                (cfg.s_inf
                    + (1.0 - cfg.s_inf)
                        / (1.0
                            + effective_eir / (f64::from(one_ts) * relative_availability_het)
                                * cfg.e_star_inv))
                    * susc
                    * effective_eir
            }
            IncidenceModelKind::NegBinom => rng.gamma(
                cfg.inf_rate_shape_param,
                effectiveEIR_mul(effective_eir, susc) / cfg.inf_rate_shape_param,
            ),
            IncidenceModelKind::LogNormal => {
                if effective_eir < 1e-10 {
                    0.0
                } else {
                    let meanlog = (effective_eir * susc).ln() - cfg.inf_rate_offset;
                    rng.log_normal(meanlog, cfg.inf_rate_shape_param)
                }
            }
        };

        if !cfg.opt_vaccine_genotype {
            expected *= vaccine.get_factor(vaccine_registry, VaccineKind::Pev, 0, ts1);
        }

        self.cumulative_eir_a += effective_eir;
        self.p_infected = (1.0 - (-expected).exp() * (1.0 - self.p_infected)).clamp(0.0, 1.0);
        Ok(expected)
    }

    /// Samples Poisson number of new infections clamped to [`MAX_INFECTIONS`] (`numNewInfections`).
    pub fn sample_num_new_infections<R: RngCore>(
        rng: &mut OmRng<R>,
        expected_num_infections: f64,
    ) -> Result<i32, WithinHostError> {
        if expected_num_infections.is_nan() {
            return Err(WithinHostError::Numerical("numNewInfections: NaN".into()));
        }
        if expected_num_infections.is_infinite() {
            return Err(WithinHostError::Numerical("numNewInfections: inf".into()));
        }
        if expected_num_infections > 0.000_000_1 {
            return Ok(rng.poisson(expected_num_infections).min(MAX_INFECTIONS));
        }
        Ok(0)
    }

    /// Reports `Measure::NExpectd` during survey summarization.
    pub fn summarize(&self, mon: &mut MonitoringState, host: &HostMonCtx) {
        mon.record_host_stat(Measure::NExpectd, *host, self.p_infected, 0, 0, 0);
    }

    /// Records `nNewInfections*` measures (`InfectionIncidenceModel::reportNumNewInfections`).
    pub fn report_num_new_infections(
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        new_i: i32,
        new_l: i32,
    ) -> i32 {
        let total = new_i + new_l;
        mon.record_host_event(Measure::NNewInfections, *host, f64::from(total), None);
        mon.record_host_event(
            Measure::NNewInfectionsIntroduced,
            *host,
            f64::from(new_i),
            None,
        );
        mon.record_host_event(
            Measure::NNewInfectionsIndigenous,
            *host,
            f64::from(new_l),
            None,
        );
        total
    }
}

#[inline]
#[allow(non_snake_case)]
fn effectiveEIR_mul(a: f64, b: f64) -> f64 {
    a * b
}
