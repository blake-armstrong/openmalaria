//! Malaria transmission models (`NonVectorModel`, Chitnis `VectorModel`, `AnophelesModel`,
//! `SimpleMPD`, periodic `CalcNvO` emergence solver, and per-host `ITN`/`IRS`/`GVI` effects)
//! for OpenMalaria Schema v50.
//!
//! Replaces `model/Transmission/*` and `model/interventions/{ITN,IRS,GVI}.*` with 100% Safe Rust
//! (`#![forbid(unsafe_code)]`), instance-owned configurations, and zero global mutable state.
//!
//! # Examples
//! ```
//! use om_core::{ModelName, ModelOptions, SimClock};
//! use om_rng::MasterRng;
//! use om_schema::Scenario;
//! use om_transmission::{PerHostConfig, TransmissionModel};
//!
//! let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
//! let scenario = Scenario::from_xml_file(path).unwrap();
//! let clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
//! let opts = ModelOptions::from_xml_entries(ModelName::Base, [], clock.one_ts()).unwrap();
//! let mut ph_cfg = PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
//! let mut master = MasterRng::new(1, 0);
//! let tm = TransmissionModel::new(
//!     &scenario.entomology,
//!     scenario.demography.pop_size as usize,
//!     &clock,
//!     &mut ph_cfg,
//!     &opts,
//!     &mut master,
//! )
//! .unwrap();
//! assert!(tm.base().annual_eir > 0.0);
//! ```
#![forbid(unsafe_code)]

pub mod anopheles;
pub mod base;
pub mod error;
pub mod irs;
pub mod irs_gvi;
pub mod itn;
pub mod itn_curves;
pub mod model;
pub mod non_vector;
pub mod per_host;
pub mod vector;
pub mod vector_interventions;

pub use anopheles::calc_nv0::{CalcNv0Params, calc_init_mosq_emerge_rate};
pub use anopheles::emergence::EmergenceEstimator;
pub use anopheles::mpd::SimpleMpdState;
pub use anopheles::{
    AnophelesModel, MosquitoParams, Nhh, NhhParams, SimpleDecayingValue, TrapData, TrapParams,
    VecStat,
};
pub use base::{SimulationMode, TransmissionBase};
pub use error::{TransmissionError, map_by_species};
pub use irs_gvi::{
    GviAnopheles, GviComponentParams, HumanGvi, HumanIrs, HumanVectorInterv, IrsAnopheles,
    IrsComponentParams, IrsSurvivalFactor, VectorIntervConfig,
};
pub use itn::{
    HumanItn, ItnAnopheles, ItnComponentParams, ItnRelativeAttractiveness, ItnSurvivalFactor,
};
pub use model::TransmissionModel;
pub use non_vector::{NonVectorModel, average_eir};
pub use per_host::{PerHostAnophParams, PerHostConfig, PerHostState};
pub use vector::VectorModel;
