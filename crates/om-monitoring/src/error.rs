//! Error types for OpenMalaria survey and continuous monitoring (`om-monitoring`).

use om_core::CoreError;
use thiserror::Error;

/// Errors raised while configuring, recording, checkpointing, or writing monitoring outputs.
#[derive(Debug, Error)]
pub enum MonError {
    /// Invalid `<monitoring>` or deployment `<condition>` configuration in scenario XML.
    #[error("{0}")]
    Scenario(String),

    /// Duration or date parsing failure from `om-core`.
    #[error(transparent)]
    Core(#[from] CoreError),

    /// Checkpoint state mismatch while restoring monitoring buffers.
    #[error("Checkpoint error: {0}")]
    Checkpoint(String),

    /// I/O error while writing `output.txt`, `output.bin`, `.gz`, or `ctsout.txt`.
    #[error("I/O error: {0}")]
    Io(String),
}
