//! Human, vector, and system malaria interventions (`InterventionManager`, `ImportedInfections`,
//! `HumanIntervention`, timed/cumulative/continuous deployments, Gaussian copula correlated
//! coverage, and sub-population cohort tracking) for OpenMalaria Schema v50.
//!
//! Replaces `model/interventions/*` and `model/Host/ImportedInfections.h` with 100% Safe Rust
//! (`#![forbid(unsafe_code)]`), instance-owned state, and zero process-wide mutable statics.
//!
//! # Examples
//! ```
//! use om_core::SimClock;
//! use om_interventions::InterventionManager;
//! use om_monitoring::MonitoringState;
//! use om_pkpd::DrugRegistry;
//! use om_rng::MasterRng;
//! use om_schema::Scenario;
//! use om_transmission::{PerHostConfig, TransmissionModel};
//! use om_within_host::{
//!     DiagnosticRegistry, GenotypeRegistry, VaccineRegistry, options_from_scenario,
//!     params_from_scenario,
//! };
//!
//! let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario2ITNs.xml");
//! let scenario = Scenario::from_xml_file(path).unwrap();
//! let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
//! let opts = options_from_scenario(&scenario, clock.one_ts()).unwrap();
//! let params = params_from_scenario(&scenario).unwrap();
//! let diags = DiagnosticRegistry::new(&params, &opts, &scenario).unwrap();
//! let drugs = DrugRegistry::from_scenario(&scenario).unwrap();
//! let genotypes = GenotypeRegistry::new(&scenario).unwrap();
//! let mut mon = MonitoringState::new(&mut clock, &scenario, genotypes.n(), false).unwrap();
//! let mut ph_cfg = PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
//! let mut vacc_reg = VaccineRegistry::new();
//! let mut master = MasterRng::new(1, 0);
//! let mut tm = TransmissionModel::new(
//!     &scenario.entomology,
//!     scenario.demography.pop_size as usize,
//!     &clock,
//!     &mut ph_cfg,
//!     &opts,
//!     &mut master,
//! )
//! .unwrap();
//! let mgr = InterventionManager::new(
//!     &scenario,
//!     &clock,
//!     &opts,
//!     &diags,
//!     &drugs,
//!     &genotypes,
//!     &mut ph_cfg,
//!     &mut vacc_reg,
//!     &mut tm,
//!     &mut mon,
//! )
//! .unwrap();
//! assert_eq!(mgr.components.len(), 6);
//! ```
#![forbid(unsafe_code)]

pub mod bridge;
pub mod components;
pub mod deployments;
pub mod error;
mod format;
pub mod host;
pub mod imported;
pub mod manager;
mod parse;
mod parse_vector;
pub mod timed;

pub use bridge::{IntervClinicalBridge, IntervExecCtx, deploy_component_slice};
pub use components::{
    ComponentType, HumanComponentAction, HumanComponentDef, HumanIntervention, VectorIntervKind,
};
pub use deployments::{ContinuousHumanDeployment, HumanDeploymentBase};
pub use error::IntervError;
pub use host::{IntervHost, IntervHostCore, RemoveAtIds};
pub use imported::{ImportedInfections, ImportedRateEntry};
pub use manager::InterventionManager;
pub use timed::{TimedDeployment, TimedDeploymentKind, TimedHumanDeployment};
