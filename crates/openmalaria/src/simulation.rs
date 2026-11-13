//! Ergonomic `Simulation`, `SimulationBuilder`, and top-level helper functions wrapping `om-sim`.

use std::path::{Path, PathBuf};

use om_monitoring::OutputFormat;
use om_schema::{Scenario, SchemaError};
use om_sim::{
    CheckpointSnapshot, SimError, SimulationConfig, SimulationEngine, SimulationOutput,
};
use thiserror::Error;

/// Unified error returned by the `openmalaria` safe Rust library facade.
#[derive(Debug, Error)]
pub enum OpenMalariaError {
    #[error(transparent)]
    Schema(#[from] SchemaError),
    #[error(transparent)]
    Sim(#[from] SimError),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

/// Fluent builder for configuring and constructing a [`Simulation`] instance.
#[derive(Clone, Debug)]
pub struct SimulationBuilder {
    scenario: Scenario,
    cfg: SimulationConfig,
}

impl SimulationBuilder {
    /// Starts configuring a [`Simulation`] from an in-memory [`Scenario`].
    #[must_use]
    pub fn new(scenario: Scenario) -> Self {
        Self {
            scenario,
            cfg: SimulationConfig::default(),
        }
    }

    /// Sets the directory searched for auxiliary CSV resources (`densities.csv`, etc.).
    #[must_use]
    pub fn with_resource_dir(mut self, dir: impl Into<PathBuf>) -> Self {
        self.cfg.resource_dir = Some(dir.into());
        self
    }

    /// Enables or disables step-by-step verbose stdout logging.
    #[must_use]
    pub const fn with_verbose(mut self, verbose: bool) -> Self {
        self.cfg.verbose = verbose;
        self
    }

    /// Enables or disables percentage progress reporting on stderr.
    #[must_use]
    pub const fn with_progress(mut self, progress: bool) -> Self {
        self.cfg.progress = progress;
        self
    }

    /// Validates the scenario and constructs a ready-to-run [`Simulation`].
    pub fn build(self) -> Result<Simulation, OpenMalariaError> {
        Simulation::with_config(self.scenario, self.cfg)
    }
}

/// Instance-owned, thread-safe OpenMalaria simulation handle.
///
/// Wraps [`SimulationEngine`] with ergonomic phase-stepping, in-memory checkpointing,
/// and zero process-wide mutable static state.
pub struct Simulation {
    engine: SimulationEngine,
}

impl Simulation {
    /// Constructs a [`Simulation`] with default [`SimulationConfig`].
    pub fn new(scenario: Scenario) -> Result<Self, OpenMalariaError> {
        Self::with_config(scenario, SimulationConfig::default())
    }

    /// Constructs a [`Simulation`] with explicit [`SimulationConfig`].
    pub fn with_config(scenario: Scenario, cfg: SimulationConfig) -> Result<Self, OpenMalariaError> {
        Ok(Self {
            engine: SimulationEngine::from_scenario(scenario, cfg)?,
        })
    }

    /// Creates a [`SimulationBuilder`] for `scenario`.
    #[must_use]
    pub fn builder(scenario: Scenario) -> SimulationBuilder {
        SimulationBuilder::new(scenario)
    }

    /// Borrows the underlying [`SimulationEngine`].
    #[inline]
    #[must_use]
    pub const fn engine(&self) -> &SimulationEngine {
        &self.engine
    }

    /// Mutably borrows the underlying [`SimulationEngine`].
    #[inline]
    pub fn engine_mut(&mut self) -> &mut SimulationEngine {
        &mut self.engine
    }

    /// Current intervention-period day (`sim::intervTime()`).
    #[inline]
    #[must_use]
    pub const fn interv_days(&self) -> i32 {
        self.engine.interv_days()
    }

    /// Current internal simulation day (`sim::now()`).
    #[inline]
    #[must_use]
    pub const fn now_days(&self) -> i32 {
        self.engine.now_days()
    }

    /// Current live human population count.
    #[inline]
    #[must_use]
    pub fn population_size(&self) -> usize {
        self.engine.population_size()
    }

    /// Latest human-to-mosquito infectiousness `kappa`.
    #[inline]
    #[must_use]
    pub fn current_kappa(&self) -> f64 {
        self.engine.current_kappa()
    }

    /// Creates initial humans and runs the one-lifespan immunological warmup.
    pub fn run_warmup(&mut self) -> Result<(), OpenMalariaError> {
        Ok(self.engine.run_warmup()?)
    }

    /// Runs `initIterate()` EIR calibration loops until convergence.
    pub fn calibrate_eir(&mut self) -> Result<(), OpenMalariaError> {
        Ok(self.engine.calibrate_eir()?)
    }

    /// Resets intervention-phase counters and activates survey monitoring.
    pub fn begin_main_phase(&mut self) {
        self.engine.begin_main_phase();
    }

    /// Runs warmup, EIR calibration, and transitions into the main phase.
    pub fn warmup_and_calibrate(&mut self) -> Result<(), OpenMalariaError> {
        Ok(self.engine.warmup_and_calibrate()?)
    }

    /// Advances the active phase by one timestep, returning `false` once `now_days() >= end_time`.
    pub fn step(&mut self) -> Result<bool, OpenMalariaError> {
        Ok(self.engine.step()?)
    }

    /// Runs the remaining main intervention phase, flushes clinical episodes, and returns [`SimulationOutput`].
    pub fn run_main_phase(&mut self) -> Result<SimulationOutput, OpenMalariaError> {
        Ok(self.engine.run_main_phase()?)
    }

    /// Flushes remaining clinical episodes and collects [`SimulationOutput`] after manual `step()` loops.
    pub fn finish(&mut self) -> Result<SimulationOutput, OpenMalariaError> {
        Ok(self.engine.finish()?)
    }

    /// Executes the full simulation end-to-end (warmup + calibration + main phase).
    pub fn run(&mut self) -> Result<SimulationOutput, OpenMalariaError> {
        Ok(self.engine.run()?)
    }

    /// Serializes the current simulation state into deterministic gzip-compressed checkpoint bytes.
    pub fn to_checkpoint_bytes(&self) -> Result<Vec<u8>, OpenMalariaError> {
        Ok(self.engine.snapshot().to_gzip_bytes()?)
    }

    /// Restores simulation state from deterministic gzip-compressed checkpoint bytes.
    pub fn restore_checkpoint_bytes(&mut self, bytes: &[u8]) -> Result<(), OpenMalariaError> {
        let snap = CheckpointSnapshot::from_gzip_bytes(bytes)?;
        Ok(self.engine.restore_snapshot(snap)?)
    }

    /// Writes atomic dual-slot `<base_path>` + `<base_path>{0|1}.gz` checkpoint files.
    pub fn save_checkpoint_file(
        &self,
        base_path: &Path,
        started_from_checkpoint: bool,
    ) -> Result<usize, OpenMalariaError> {
        Ok(self
            .engine
            .snapshot()
            .write_atomic(base_path, started_from_checkpoint)?)
    }

    /// Restores simulation state from `<base_path>` + `<base_path>{slot}.gz`.
    pub fn restore_checkpoint_file(&mut self, base_path: &Path) -> Result<(), OpenMalariaError> {
        let snap = CheckpointSnapshot::read_atomic(base_path)?;
        Ok(self.engine.restore_snapshot(snap)?)
    }

    /// Writes `output.txt` / `output.bin` (optional `.gz`) and `ctsout.txt` to disk.
    pub fn write_output_files(
        &self,
        output_path: &Path,
        output_format: OutputFormat,
        compress_output: bool,
        ctsout_path: &Path,
        compress_cts: bool,
    ) -> Result<(), OpenMalariaError> {
        Ok(self.engine.write_output_files(
            output_path,
            output_format,
            compress_output,
            ctsout_path,
            compress_cts,
        )?)
    }
}

/// Validates a scenario XML string and initializes all sub-models without running warmup.
pub fn validate_scenario_xml(
    xml: &str,
    resource_dir: Option<&Path>,
) -> Result<Option<String>, OpenMalariaError> {
    let scenario = Scenario::from_xml_str(xml)?;
    let warning = scenario.validate()?;
    let cfg = SimulationConfig {
        resource_dir: resource_dir.map(Path::to_path_buf),
        ..SimulationConfig::default()
    };
    let _ = SimulationEngine::from_scenario(scenario, cfg)?;
    Ok(warning)
}

/// Validates a scenario XML file on disk and initializes all sub-models without running warmup.
pub fn validate_scenario_file(
    path: impl AsRef<Path>,
    resource_dir: Option<&Path>,
) -> Result<Option<String>, OpenMalariaError> {
    let xml = std::fs::read_to_string(path)?;
    validate_scenario_xml(&xml, resource_dir)
}

/// Parses and executes a scenario XML string end-to-end.
pub fn run_scenario_xml(
    xml: &str,
    resource_dir: Option<&Path>,
) -> Result<SimulationOutput, OpenMalariaError> {
    let scenario = Scenario::from_xml_str(xml)?;
    let cfg = SimulationConfig {
        resource_dir: resource_dir.map(Path::to_path_buf),
        ..SimulationConfig::default()
    };
    Simulation::with_config(scenario, cfg)?.run()
}

/// Loads and executes a scenario XML file from disk end-to-end.
pub fn run_scenario_file(
    path: impl AsRef<Path>,
    resource_dir: Option<&Path>,
) -> Result<SimulationOutput, OpenMalariaError> {
    let scenario = Scenario::from_xml_file(path)?;
    let cfg = SimulationConfig {
        resource_dir: resource_dir.map(Path::to_path_buf),
        ..SimulationConfig::default()
    };
    Simulation::with_config(scenario, cfg)?.run()
}

/// Runs multiple [`Scenario`]s in parallel across a Rayon thread pool.
pub fn run_batch(
    scenarios: &[Scenario],
    cfg: &SimulationConfig,
    n_threads: Option<usize>,
) -> Result<Vec<SimulationOutput>, OpenMalariaError> {
    Ok(om_sim::run_batch(scenarios, cfg, n_threads)?)
}

/// Runs `base_scenario` across `seeds` in parallel on a Rayon thread pool.
pub fn run_seed_sweep(
    base_scenario: &Scenario,
    seeds: &[i32],
    cfg: &SimulationConfig,
    n_threads: Option<usize>,
) -> Result<Vec<(i32, SimulationOutput)>, OpenMalariaError> {
    Ok(om_sim::run_seed_sweep(base_scenario, seeds, cfg, n_threads)?)
}
