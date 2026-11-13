//! Within-host malaria infection dynamics, parasite genetics, diagnostics, vaccine state,
//! pathogenesis presentation models, and pre-erythrocytic incidence for OpenMalaria Schema v50.
//!
//! Replaces `model/Host/WithinHost/` and `model/Host/InfectionIncidenceModel.cpp` with
//! 100% Safe Rust (`#![forbid(unsafe_code)]`), instance-owned configurations, and concrete
//! `enum` dispatch (`WithinHostState`, `CommonInfection`) with zero global mutable state.
//!
//! # Examples
//! ```
//! use om_rng::{LocalRng, MasterRng};
//! use om_within_host::{Diagnostic, GenotypeRegistry};
//!
//! let mut master = MasterRng::new(42, 0);
//! let mut rng = LocalRng::from_master(&mut master);
//! let reg = GenotypeRegistry::single();
//! assert_eq!(reg.sample_genotype(&mut rng, &[]), 0);
//!
//! let diag = Diagnostic::deterministic(100.0);
//! assert!(diag.is_positive(&mut rng, 150.0, 150.0));
//! ```
#![forbid(unsafe_code)]

pub mod common_wh;
pub mod diagnostics;
pub mod error;
pub mod falciparum;
pub mod falciparum_models;
pub mod genotypes;
pub mod incidence;
pub mod infection;
pub mod model;
pub mod model_ops;
pub mod pathogenesis;
pub mod treatments;
pub mod vaccine_state;
pub mod vivax;
pub mod vivax_config;

pub use common_wh::{CommonWhConfig, CommonWithinHost};
pub use diagnostics::{Diagnostic, DiagnosticRegistry};
pub use error::{
    WithinHostError, age_interp_from_schema, options_from_scenario, params_from_scenario,
};
pub use falciparum::{FalciparumConfig, WHFalciparumBase};
pub use falciparum_models::{DescriptiveWhConfig, DescriptiveWithinHost};
pub use genotypes::{GenotypeInfo, GenotypeRegistry, SampleMode, UNKNOWN_ALLELE};
pub use incidence::{
    IncidenceConfig, IncidenceModelKind, InfectionIncidenceState, MAX_INFECTIONS,
};
pub use infection::{
    CommonInfection, CommonInfectionConfig, DescriptiveConfig, DescriptiveInfection,
    DummyInfection, EmpiricalConfig, EmpiricalInfection, InfectionBase, InfectionOrigin,
    MolineauxConfig, MolineauxInfection, PennyConfig, PennyInfection, get_infection_origin,
};
pub use model::{WithinHostConfig, WithinHostState};
pub use pathogenesis::{
    PathogenesisConfig, PathogenesisKind, PathogenesisModel, PathogenesisState, StatePair,
};
pub use treatments::{ClearStage, SimpleTreatment, SimpleTreatmentRegistry, TreatmentId};
pub use vaccine_state::{
    PerEffectPerHumanVaccine, PerHumanVaccine, VaccineComponentDef, VaccineKind, VaccineLimits,
    VaccineRegistry,
};
pub use vivax::WHVivax;
pub use vivax_config::{HypnozoiteReleaseSampler, VivaxBrood, VivaxConfig, VivaxHsParams};
