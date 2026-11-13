//! Error types and schema-to-core bridge helpers for `om-within-host` and downstream crates.

use om_core::{
    AgeGroupInterpolator, CoreError, InterpKind, ModelName, ModelOptions, Parameters, SimClock,
    SimTime,
};
use om_schema::Scenario;
use om_schema::common::AgeGroupValues;
use thiserror::Error;

/// Errors returned by `om-within-host` initialization and runtime evaluation.
#[derive(Debug, Error)]
pub enum WithinHostError {
    /// Core utility, unit-parsing, or interpolation error.
    #[error(transparent)]
    Core(#[from] om_core::CoreError),

    /// PK/PD pharmacology error.
    #[error(transparent)]
    PkPd(#[from] om_pkpd::PkPdError),

    /// Monitoring configuration error.
    #[error(transparent)]
    Monitoring(#[from] om_monitoring::MonError),

    /// XML scenario configuration error.
    #[error("scenario error: {0}")]
    Scenario(String),

    /// External CSV resource loading or parsing error.
    #[error("resource error: {0}")]
    Resource(String),

    /// Numerical instability (e.g. non-finite EIR or density).
    #[error("numerical error: {0}")]
    Numerical(String),

    /// Unimplemented legacy feature combination.
    #[error("unimplemented feature: {0}")]
    Unimplemented(String),
}

/// Converts a schema [`AgeGroupValues`] table into a core [`AgeGroupInterpolator`].
pub fn age_interp_from_schema(
    agv: &AgeGroupValues,
    clock: &SimClock,
    elt_name: &str,
) -> Result<AgeGroupInterpolator, CoreError> {
    let kind = InterpKind::from_xml(agv.interpolation.as_deref())?;
    let pairs: Vec<(f64, f64)> = agv.groups.iter().map(|g| (g.lowerbound, g.value)).collect();
    AgeGroupInterpolator::from_groups(&pairs, kind, clock.max_human_age(), elt_name)
}

/// Builds validated [`ModelOptions`] from a [`Scenario`] and `interval`.
pub fn options_from_scenario(scn: &Scenario, interval: SimTime) -> Result<ModelOptions, CoreError> {
    let model_name = ModelName::from_xml(scn.model.model_name.as_deref())?;
    let entries = scn
        .model
        .model_options
        .as_deref()
        .unwrap_or(&[])
        .iter()
        .map(|o| (o.name.as_str(), o.value));
    ModelOptions::from_xml_entries(model_name, entries, interval)
}

/// Builds validated [`Parameters`] from a [`Scenario`].
pub fn params_from_scenario(scn: &Scenario) -> Result<Parameters, CoreError> {
    let model_name = ModelName::from_xml(scn.model.model_name.as_deref())?;
    let entries = scn
        .model
        .parameters
        .as_ref()
        .map(|b| b.entries.as_slice())
        .unwrap_or(&[])
        .iter()
        .map(|e| (e.number, e.value));
    Parameters::from_xml_entries(model_name, entries)
}
