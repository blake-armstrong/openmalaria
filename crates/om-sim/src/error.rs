//! Unified error type for `om-sim`.

use om_clinical::ClinicalError;
use om_core::CoreError;
use om_interventions::IntervError;
use om_monitoring::MonError;
use om_pkpd::PkPdError;
use om_schema::SchemaError;
use om_transmission::TransmissionError;
use om_within_host::WithinHostError;
use thiserror::Error;

/// Top-level error returned by the OpenMalaria simulation engine (`om-sim`).
#[derive(Debug, Error)]
pub enum SimError {
    /// XML parsing or Schema v50 validation error.
    #[error(transparent)]
    Schema(#[from] SchemaError),
    /// Core clock, parameter, option, or numerical solver error.
    #[error(transparent)]
    Core(#[from] CoreError),
    /// Pharmacology / PK/PD configuration or integration error.
    #[error(transparent)]
    PkPd(#[from] PkPdError),
    /// Survey or continuous monitoring error.
    #[error(transparent)]
    Monitoring(#[from] MonError),
    /// Within-host parasite, diagnostic, genotype, or incidence error.
    #[error(transparent)]
    WithinHost(#[from] WithinHostError),
    /// Clinical case-management or mortality error.
    #[error(transparent)]
    Clinical(#[from] ClinicalError),
    /// Vector or non-vector transmission error.
    #[error(transparent)]
    Transmission(#[from] TransmissionError),
    /// Human, vector, or system intervention error.
    #[error(transparent)]
    Intervention(#[from] IntervError),
    /// Checkpoint persistence or corruption error.
    #[error("checkpoint error: {0}")]
    Checkpoint(String),
    /// Filesystem I/O error.
    #[error("I/O error: {0}")]
    Io(String),
}

impl From<std::io::Error> for SimError {
    fn from(err: std::io::Error) -> Self {
        Self::Io(err.to_string())
    }
}
