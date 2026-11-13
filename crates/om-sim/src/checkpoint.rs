//! Deterministic gzip-compressed `bincode` checkpoint persistence (`model/checkpoint.cpp`).

use std::fs::File;
use std::io::{BufReader, BufWriter, Read, Write};
use std::path::Path;

use flate2::Compression;
use flate2::read::GzDecoder;
use flate2::write::GzEncoder;
use om_clinical::{InfantMortality, NeonatalMortality};
use om_core::{SimClock, SimTime};
use om_interventions::InterventionManager;
use om_monitoring::{ContinuousReporter, MonitoringState};
use om_rng::MasterRng;
use om_transmission::TransmissionModel;
use om_within_host::GenotypeRegistry;
use serde::{Deserialize, Serialize};

use crate::error::SimError;
use crate::population::Population;

const CHECKPOINT_MAGIC: &[u8; 8] = b"OMRSCHK1";
const NUM_CHECKPOINTS: usize = 2;

/// Complete mutable simulation state snapshot persisted across checkpoints (`model/checkpoint.cpp`).
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct CheckpointSnapshot {
    pub clock: SimClock,
    pub end_time: SimTime,
    pub est_end_time: SimTime,
    pub human_warmup_length: SimTime,
    pub master_rng: MasterRng,
    pub neonatal: NeonatalMortality,
    pub cts_new_infections: i64,
    pub infant_mortality: InfantMortality,
    pub genotypes: GenotypeRegistry,
    pub continuous: ContinuousReporter,
    pub mon: MonitoringState,
    pub transmission: TransmissionModel,
    pub population: Population,
    pub interventions: InterventionManager,
}

impl CheckpointSnapshot {
    /// Encodes this snapshot as gzip-compressed `bincode` bytes prefixed with `OMRSCHK1`.
    pub fn to_gzip_bytes(&self) -> Result<Vec<u8>, SimError> {
        let mut gz = GzEncoder::new(Vec::new(), Compression::default());
        gz.write_all(CHECKPOINT_MAGIC)
            .map_err(|e| SimError::Checkpoint(e.to_string()))?;
        bincode::serde::encode_into_std_write(self, &mut gz, bincode::config::standard())
            .map_err(|e| SimError::Checkpoint(format!("bincode serialize failed: {e}")))?;
        gz.finish()
            .map_err(|e| SimError::Checkpoint(e.to_string()))
    }

    /// Decodes a snapshot from gzip-compressed `bincode` bytes, validating the `OMRSCHK1` header.
    pub fn from_gzip_bytes(bytes: &[u8]) -> Result<Self, SimError> {
        let mut gz = GzDecoder::new(bytes);
        Self::read_from_decoder(&mut gz)
    }

    fn read_from_decoder<R: Read>(reader: &mut R) -> Result<Self, SimError> {
        let mut magic = [0u8; 8];
        reader
            .read_exact(&mut magic)
            .map_err(|e| SimError::Checkpoint(format!("failed reading checkpoint header: {e}")))?;
        if &magic != CHECKPOINT_MAGIC {
            return Err(SimError::Checkpoint(
                "invalid checkpoint magic header (expected OMRSCHK1)".into(),
            ));
        }
        let snap: Self =
            bincode::serde::decode_from_std_read(&mut *reader, bincode::config::standard())
                .map_err(|e| SimError::Checkpoint(format!("bincode deserialize failed: {e}")))?;
        let mut trailing = [0u8; 1];
        let extra = reader
            .read(&mut trailing)
            .map_err(|e| SimError::Checkpoint(e.to_string()))?;
        if extra != 0 {
            return Err(SimError::Checkpoint(
                "checkpoint stream has trailing unread bytes".into(),
            ));
        }
        Ok(snap)
    }

    /// Writes `<base_path>{0|1}.gz` and updates the `<base_path>` slot index sentinel file
    /// (`writeCheckpoint` in `model/checkpoint.cpp:134-170`).
    pub fn write_atomic(
        &self,
        base_path: &Path,
        started_from_checkpoint: bool,
    ) -> Result<usize, SimError> {
        let (old_num, new_num) = if started_from_checkpoint {
            let old = read_checkpoint_slot(base_path)?;
            (old, (old + 1) % NUM_CHECKPOINTS)
        } else {
            (0, 0)
        };

        let gz_path = slot_gz_path(base_path, new_num);
        {
            let file = File::create(&gz_path).map_err(|e| {
                SimError::Checkpoint(format!("unable to create {}: {e}", gz_path.display()))
            })?;
            let mut gz = GzEncoder::new(BufWriter::new(file), Compression::default());
            gz.write_all(CHECKPOINT_MAGIC)
                .map_err(|e| SimError::Checkpoint(e.to_string()))?;
            bincode::serde::encode_into_std_write(self, &mut gz, bincode::config::standard())
                .map_err(|e| SimError::Checkpoint(format!("bincode serialize failed: {e}")))?;
            gz.finish()
                .map_err(|e| SimError::Checkpoint(e.to_string()))?;
        }

        std::fs::write(base_path, new_num.to_string()).map_err(|e| {
            SimError::Checkpoint(format!(
                "error writing checkpoint index file \"{}\": {e}",
                base_path.display()
            ))
        })?;

        if old_num != new_num {
            let old_gz = slot_gz_path(base_path, old_num);
            let _ = File::create(old_gz);
        }
        Ok(new_num)
    }

    /// Reads the latest `<base_path>{slot}.gz` snapshot indicated by `<base_path>`
    /// (`readCheckpoint` in `model/checkpoint.cpp:172-187`).
    pub fn read_atomic(base_path: &Path) -> Result<Self, SimError> {
        let slot = read_checkpoint_slot(base_path)?;
        let gz_path = slot_gz_path(base_path, slot);
        let file = File::open(&gz_path).map_err(|e| {
            SimError::Checkpoint(format!("unable to read {}: {e}", gz_path.display()))
        })?;
        let mut gz = GzDecoder::new(BufReader::new(file));
        Self::read_from_decoder(&mut gz)
    }
}

fn read_checkpoint_slot(base_path: &Path) -> Result<usize, SimError> {
    let raw = std::fs::read_to_string(base_path).map_err(|e| {
        SimError::Checkpoint(format!(
            "error reading from file \"{}\": {e}",
            base_path.display()
        ))
    })?;
    raw.trim().parse::<usize>().map_err(|e| {
        SimError::Checkpoint(format!(
            "invalid slot index in \"{}\": {e}",
            base_path.display()
        ))
    })
}

fn slot_gz_path(base_path: &Path, slot: usize) -> std::path::PathBuf {
    let mut os = base_path.as_os_str().to_os_string();
    os.push(format!("{slot}.gz"));
    std::path::PathBuf::from(os)
}
