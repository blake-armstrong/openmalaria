//! Error types for human, vector, and system intervention parsing and execution.

use thiserror::Error;

/// Errors returned by `om-interventions` configuration and runtime deployment.
#[derive(Debug, Error)]
pub enum IntervError {
    /// Core utility or unit-parsing error.
    #[error(transparent)]
    Core(#[from] om_core::CoreError),

    /// Random number generator domain error.
    #[error(transparent)]
    Rng(#[from] om_rng::RngError),

    /// Monitoring or cohort registry error.
    #[error(transparent)]
    Monitoring(#[from] om_monitoring::MonError),

    /// Pharmacology schedule or dosage error.
    #[error(transparent)]
    PkPd(#[from] om_pkpd::PkPdError),

    /// Within-host model or vaccine configuration error.
    #[error(transparent)]
    WithinHost(#[from] om_within_host::WithinHostError),

    /// Clinical decision-tree or health-system error.
    #[error(transparent)]
    Clinical(#[from] om_clinical::ClinicalError),

    /// Transmission or vector intervention error.
    #[error(transparent)]
    Transmission(#[from] om_transmission::TransmissionError),

    /// Scenario XML validation or runtime configuration error.
    #[error("scenario error: {0}")]
    Scenario(String),
}
