//! Struct-of-Arrays (SoA) OpenMalaria simulation engine, stationary demography,
//! warmup/calibration/intervention lifecycle phases, checkpointing, and Rayon batch runner.
//!
//! Replaces `model/main.cpp`, `model/sim.cpp`, `model/PopulationAgeStructure.cpp`,
//! `model/Population.cpp`, `model/Host/Human.cpp`, and `model/checkpoint.cpp` with 100% Safe Rust
//! (`#![forbid(unsafe_code)]`) and zero process-wide mutable static state.
//!
//! # Examples
//! ```
//! use om_schema::Scenario;
//! use om_sim::{SimulationConfig, SimulationEngine};
//!
//! let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
//! let scenario = Scenario::from_xml_file(path).unwrap().with_pop_size(50);
//! let cfg = SimulationConfig {
//!     resource_dir: Some(concat!(env!("CARGO_MANIFEST_DIR"), "/../../test").into()),
//!     ..SimulationConfig::default()
//! };
//! let mut engine = SimulationEngine::from_scenario(scenario, cfg).unwrap();
//! let output = engine.run().unwrap();
//! assert!(!output.surveys.values.is_empty());
//! ```
#![forbid(unsafe_code)]

pub mod batch;
pub mod checkpoint;
pub mod cts_bridge;
pub mod demography;
pub mod engine;
pub mod engine_step;
pub mod error;
pub mod human;
pub mod inspect;
pub mod population;
pub mod population_soa;

pub use batch::{run_batch, run_seed_sweep};
pub use checkpoint::CheckpointSnapshot;
pub use demography::AgeStructure;
pub use engine::{SimulationConfig, SimulationEngine, SimulationOutput};
pub use error::SimError;
pub use human::{HostStepScratch, Human, HumanHet, het_sample};
pub use population::Population;
pub use population_soa::SoaTransmissionScratch;
