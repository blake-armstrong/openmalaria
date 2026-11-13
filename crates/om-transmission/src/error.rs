//! Error types and species index validation for `om-transmission`.

use std::collections::BTreeMap;
use thiserror::Error;

/// Errors raised during transmission model configuration, initialization, or stepping.
#[derive(Debug, Error)]
pub enum TransmissionError {
    /// Underlying core clock, parameter, decay, or solver error.
    #[error(transparent)]
    Core(#[from] om_core::CoreError),

    /// Schema validation error.
    #[error(transparent)]
    Schema(#[from] om_schema::SchemaError),

    /// Monitoring error.
    #[error(transparent)]
    Monitoring(#[from] om_monitoring::MonError),

    /// Within-host error.
    #[error(transparent)]
    WithinHost(#[from] om_within_host::WithinHostError),

    /// Invalid XML scenario configuration (`xml_scenario_error`).
    #[error("scenario error: {0}")]
    Scenario(String),

    /// Numerical or GSL-equivalent solver failure.
    #[error("numerical error: {0}")]
    Numerical(String),

    /// Vector emergence fitting failed to converge within iteration limit.
    #[error("vector fitting error: {0}")]
    VectorFitting(String),

    /// Vector warmup validation error (e.g. negative periodic emergence or spectral radius >= 1).
    #[error("vector warmup error: {0}")]
    VectorWarmup(String),

    /// `initialKappa` became non-finite or zero when dynamic transmission requires positive infectiousness.
    #[error("initial kappa error: {0}")]
    InitialKappa(String),
}

/// Validates and maps per-species intervention entries onto `0..species_index.len()` (`SpeciesIndexChecker`).
pub fn map_by_species<T, U, F>(
    interv_name: &str,
    species_index: &BTreeMap<String, usize>,
    entries: impl IntoIterator<Item = (String, T)>,
    mut convert: F,
) -> Result<Vec<U>, TransmissionError>
where
    F: FnMut(usize, T) -> Result<U, TransmissionError>,
{
    let n = species_index.len();
    let mut slots: Vec<Option<U>> = (0..n).map(|_| None).collect();

    for (mosq, item) in entries {
        let Some(&idx) = species_index.get(&mosq) else {
            return Err(TransmissionError::Scenario(format!(
                "In '{interv_name}': mosquito species '{mosq}' not found in entomology"
            )));
        };
        if slots[idx].is_some() {
            return Err(TransmissionError::Scenario(format!(
                "In '{interv_name}': mosquito species '{mosq}' specified more than once"
            )));
        }
        slots[idx] = Some(convert(idx, item)?);
    }

    for (name, &idx) in species_index {
        if slots[idx].is_none() {
            return Err(TransmissionError::Scenario(format!(
                "In '{interv_name}': missing description for mosquito species '{name}'"
            )));
        }
    }

    Ok(slots.into_iter().map(|opt| opt.expect("checked")).collect())
}
