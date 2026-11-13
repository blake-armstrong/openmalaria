//! Deterministic and stochastic malaria diagnostics (`Diagnostic.cpp`).

use crate::error::WithinHostError;
use om_core::{ModelOptions, OptionCode, Parameter, Parameters};
use om_rng::{OmRng, RngCore};
use om_schema::Scenario;
use om_schema::scenario::{DiagnosticBody, DiagnosticSpec};
use serde::{Deserialize, Serialize};
use std::collections::HashMap;

/// Single malaria diagnostic test (`OM::WithinHost::Diagnostic`).
///
/// # Examples
/// ```
/// use om_rng::{LocalRng, MasterRng};
/// use om_within_host::Diagnostic;
///
/// let mut master = MasterRng::new(1, 0);
/// let mut rng = LocalRng::from_master(&mut master);
/// let det = Diagnostic::deterministic(40.0);
/// assert!(det.is_positive(&mut rng, 40.0, 40.0));
/// assert!(!det.is_positive(&mut rng, 39.9, 39.9));
/// ```
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct Diagnostic {
    /// Threshold `minDensity` (when `specificity` is `NaN`) or `dens_50` (stochastic).
    pub dens_lim: f64,
    /// Specificity in `[0, 1]`, or `NaN` for deterministic threshold tests.
    pub specificity: f64,
    /// True when `mechanism == "HRP2"`, evaluating `dens_hrp2` instead of `dens_total`.
    pub uses_hrp2: bool,
}

impl Diagnostic {
    /// Creates a deterministic microscopy-like diagnostic with threshold `min_dens` (`uses_hrp2 = false`).
    #[must_use]
    pub const fn deterministic(min_dens: f64) -> Self {
        Self {
            dens_lim: min_dens,
            specificity: f64::NAN,
            uses_hrp2: false,
        }
    }

    /// Constructs a `Diagnostic` from an XML `<diagnostic>` element (`Diagnostic::Diagnostic`).
    pub fn from_spec(
        parameters: &Parameters,
        options: &ModelOptions,
        spec: &DiagnosticSpec,
    ) -> Result<Self, WithinHostError> {
        if options.get(OptionCode::VivaxSimpleModel) {
            return Ok(Self {
                dens_lim: f64::NAN,
                specificity: f64::NAN,
                uses_hrp2: false,
            });
        }
        let mut dens_lim: f64;
        let mut specificity = f64::NAN;
        match spec.body {
            DiagnosticBody::Deterministic { min_density } => {
                dens_lim = min_density;
            }
            DiagnosticBody::Stochastic {
                dens_50,
                specificity: spec_val,
            } => {
                dens_lim = dens_50;
                if dens_lim != 0.0 {
                    if !(0.0..=1.0).contains(&spec_val) {
                        return Err(WithinHostError::Scenario(format!(
                            "diagnostics/diagnostic({}): specificity must be in range [0,1]",
                            spec.name
                        )));
                    }
                    specificity = spec_val;
                }
            }
        }
        if dens_lim < 0.0 {
            return Err(WithinHostError::Scenario(format!(
                "diagnostics/diagnostic({}): must have density >= 0",
                spec.name
            )));
        }

        match spec.units.as_deref() {
            None => {
                if options.get(OptionCode::GarkiDensityBias) {
                    return Err(WithinHostError::Scenario(
                        "diagnostics/diagnostic(*)/units: must specify this attribute when GARKI_DENSITY_BIAS is set"
                            .into(),
                    ));
                }
                dens_lim *= parameters.try_get(Parameter::DensityBiasNonGarki)?;
            }
            Some("Other") => {
                dens_lim *= parameters.try_get(Parameter::DensityBiasNonGarki)?;
            }
            Some("Garki") => {
                dens_lim *= parameters.try_get(Parameter::DensityBiasGarki)?;
            }
            Some("Malariatherapy") => {}
            Some(other) => {
                return Err(WithinHostError::Scenario(format!(
                    "diagnostics/diagnostic({}): invalid units \"{other}\"",
                    spec.name
                )));
            }
        }

        Ok(Self {
            dens_lim,
            specificity,
            uses_hrp2: spec.mechanism == "HRP2",
        })
    }

    /// Evaluates whether the test is positive (`Diagnostic::isPositive`).
    pub fn is_positive<R: RngCore>(&self, rng: &mut OmRng<R>, mut dens: f64, dens_hrp2: f64) -> bool {
        if self.uses_hrp2 {
            debug_assert!(!dens_hrp2.is_nan());
            dens = dens_hrp2;
        }
        if self.specificity.is_nan() {
            dens >= self.dens_lim
        } else {
            let p_positive = 1.0 + self.specificity * (dens / (dens + self.dens_lim) - 1.0);
            rng.bernoulli(p_positive)
        }
    }

    /// Returns true if zero parasite density can still produce a positive result.
    #[inline]
    #[must_use]
    pub fn allows_false_positives(&self) -> bool {
        if self.specificity.is_nan() {
            self.dens_lim <= 0.0
        } else {
            self.specificity < 1.0
        }
    }
}

/// Registry of named diagnostics plus the survey monitoring diagnostic (`diagnostics::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DiagnosticRegistry {
    named: HashMap<String, Diagnostic>,
    monitoring: Diagnostic,
}

impl DiagnosticRegistry {
    /// Initializes all named diagnostics and resolves `monitoring/surveys` diagnostic.
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        scenario: &Scenario,
    ) -> Result<Self, WithinHostError> {
        let mut named = HashMap::with_capacity(scenario.diagnostics.len());
        for spec in &scenario.diagnostics {
            let diag = Diagnostic::from_spec(parameters, options, spec)?;
            if named.insert(spec.name.clone(), diag).is_some() {
                return Err(WithinHostError::Scenario(format!(
                    "diagnostic with this name already set: {}",
                    spec.name
                )));
            }
        }

        let surveys = &scenario.monitoring.surveys;
        let monitoring = if options.get(OptionCode::VivaxSimpleModel) {
            Diagnostic::deterministic(f64::NAN)
        } else if let Some(det_lim) = surveys.detection_limit {
            if surveys.diagnostic.is_some() {
                return Err(WithinHostError::Scenario(
                    "monitoring/surveys: do not specify both detectionLimit and diagnostic".into(),
                ));
            }
            let bias = if options.get(OptionCode::GarkiDensityBias) {
                parameters.try_get(Parameter::DensityBiasGarki)?
            } else {
                parameters.try_get(Parameter::DensityBiasNonGarki)?
            };
            Diagnostic::deterministic(det_lim * bias)
        } else if let Some(ref diag_name) = surveys.diagnostic {
            if options.get(OptionCode::GarkiDensityBias) {
                return Err(WithinHostError::Scenario(
                    "Use of GARKI_DENSITY_BIAS is not appropriate when monitoring/surveys/diagnostic is used."
                        .into(),
                ));
            }
            *named.get(diag_name).ok_or_else(|| {
                WithinHostError::Scenario(format!("diagnostic not found: {diag_name}"))
            })?
        } else {
            return Err(WithinHostError::Scenario(
                "monitoring/surveys: require either detectionLimit or diagnostic".into(),
            ));
        };

        if monitoring.uses_hrp2 {
            return Err(WithinHostError::Scenario(
                "the diagnostic used for monitoring may not use HRP2 as its mechanism".into(),
            ));
        }

        Ok(Self { named, monitoring })
    }

    /// Looks up a named diagnostic (`diagnostics::get`).
    pub fn get(&self, name: &str) -> Result<&Diagnostic, WithinHostError> {
        self.named
            .get(name)
            .ok_or_else(|| WithinHostError::Scenario(format!("diagnostic not found: {name}")))
    }

    /// Returns the active monitoring survey diagnostic (`diagnostics::monitoringDiagnostic`).
    #[inline]
    #[must_use]
    pub const fn monitoring_diagnostic(&self) -> &Diagnostic {
        &self.monitoring
    }
}
