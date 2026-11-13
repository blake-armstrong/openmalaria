//! Safe, modular, library-first Rust API for **OpenMalaria (Schema v50)** individual-based
//! malaria epidemiology simulations.
//!
//! Every simulation crate in this workspace enforces `#![forbid(unsafe_code)]` and encapsulates
//! all configuration, PRNG streams, clocks, populations, and monitoring stores inside
//! instance-owned structs — enabling concurrent multi-seed sweeps via Rayon and stateful
//! Python bindings via `PyO3`.
//!
//! # Examples
//! ```
//! use openmalaria::{Scenario, Simulation};
//!
//! let scenario_path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
//! let resource_dir = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test");
//! let scenario = Scenario::from_xml_file(scenario_path)
//!     .unwrap()
//!     .with_seed(7)
//!     .with_pop_size(50);
//!
//! let mut sim = Simulation::builder(scenario)
//!     .with_resource_dir(resource_dir)
//!     .build()
//!     .unwrap();
//! let output = sim.run().unwrap();
//! assert!(!output.surveys.values.is_empty());
//! ```
#![forbid(unsafe_code)]

pub mod cli;
pub mod cli_runner;
pub mod simulation;

pub use {
    om_clinical as clinical, om_core as core, om_interventions as interventions,
    om_monitoring as monitoring, om_pkpd as pkpd, om_rng as rng, om_schema as schema,
    om_sim as sim, om_transmission as transmission, om_within_host as within_host,
};

pub use cli::{CliArgs, CliError, CliOutcome, InspectionKind, resolve_output_name};
pub use cli_runner::execute_cli;
pub use om_core::{ModelName, ModelOptions, OptionCode, Parameter, Parameters, SimClock, SimTime};
pub use om_monitoring::{ContinuousColumns, Measure, OutputFormat, SurveyColumns};
pub use om_schema::{SCHEMA_VERSION, Scenario, SchemaError};
pub use om_sim::{CheckpointSnapshot, SimError, SimulationConfig, SimulationEngine, SimulationOutput};
pub use simulation::{
    OpenMalariaError, Simulation, SimulationBuilder, run_batch, run_scenario_file,
    run_scenario_xml, run_seed_sweep, validate_scenario_file, validate_scenario_xml,
};
