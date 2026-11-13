//! Clinical episodes, 5-day `ImmediateOutcomes`/`DecisionTree5Day`, daily `EventScheduler`,
//! recursive `CmDecisionTree`, Kaplan-Meier `InfantMortality`, and maternal `NeonatalMortality`.
//!
//! Replaces `model/Clinical/` and `model/Host/NeonatalMortality.cpp` with 100% Safe Rust
//! (`#![forbid(unsafe_code)]`), explicit episode flushing, and zero global mutable state.
//!
//! # Examples
//! ```
//! use om_clinical::{Episode, EpisodeState};
//!
//! let ep = Episode::new(true);
//! assert_eq!(ep.state, EpisodeState::NONE);
//! ```
#![forbid(unsafe_code)]

pub mod cm_5day;
pub mod episode;
pub mod error;
pub mod es_state;
pub mod event_scheduler;
pub mod immediate_outcomes;
pub mod model;
pub mod mortality;
pub mod tree;
mod tree_exec;
pub mod triggered;

pub use cm_5day::Cm5DayCommonConfig;
pub use episode::{Episode, EpisodeState, doomed};
pub use error::{
    ClinicalError, ClinicalHostOps, ComponentResolver, NoopClinicalHostOps,
    empty_component_resolver,
};
pub use es_state::EventSchedulerState;
pub use event_scheduler::EventSchedulerConfig;
pub use immediate_outcomes::{DecisionTree5DayConfig, ImmediateOutcomesConfig};
pub use model::{
    ClinicalConfig, ClinicalState, ClinicalVariantConfig, ClinicalVariantState,
};
pub use mortality::{InfantMortality, NeonatalMortality};
pub use tree::{CmDecisionTree, CmDtOut, PkPdTreatInfo};
pub use triggered::{
    ResolvedSimpleTreatment, TriggeredDeployments, TriggeredSubList, resolve_and_sort_components,
};
