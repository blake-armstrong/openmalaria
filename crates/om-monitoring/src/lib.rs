//! Survey measures, multi-dimensional stores, deployment conditions, continuous time-series,
//! and `output.txt` / `OMOUTBIN` v2 `output.bin` / `.gz` writers for OpenMalaria Schema v50.
//!
//! Replaces all global mutable state in `model/mon/*` (`OutMeasures.h`, `Monitoring.*`,
//! `init.cpp`, `Continuous.cpp`) with instance-owned, `serde`-serializable structs.
//!
//! # Examples
//! ```
//! use om_core::SimClock;
//! use om_monitoring::{HostMonCtx, Measure, MonitoringState, find_out_measure};
//! use om_schema::Scenario;
//!
//! let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
//! let scenario = Scenario::from_xml_file(path).unwrap();
//! let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
//! let mut mon = MonitoringState::new(&mut clock, &scenario, 1, false).unwrap();
//! mon.init_main_sim();
//! mon.record_host_stat(Measure::NHost, HostMonCtx { age_group: 0, cohort_set: 0 }, 1.0, 0, 0, 0);
//! assert_eq!(find_out_measure("nHost").unwrap().out_id, 0);
//! assert_eq!(mon.survey_sum(Measure::NHost, 0), 1.0);
//! ```
#![forbid(unsafe_code)]

pub mod cohorts;
pub mod continuous;
pub mod error;
pub mod measures;
pub mod state;
pub mod stores;
pub mod writers;

pub use cohorts::{
    CohortRegistry, ComponentId, DeployMethod, HostMonCtx, MAX_COHORT_NUMBER, MonAgeGroups,
    SubPopRemoveKind, SurveyDate, read_survey_dates,
};
pub use continuous::{
    CTS_DEMOG_AGE_GROUPS, ContinuousColumns, ContinuousReporter, ContinuousSource, CtsMetric,
    CtsValue,
};
pub use error::MonError;
pub use measures::{
    MEASURE_DEFS, Measure, OutMeasure, dim, find_out_measure, is_obsolete_measure,
    is_valid_condition,
};
pub use stores::{Condition, MeasureStore, MonitoringState, ReportVec};
pub use writers::{OutputFormat, SurveyColumns, format_cpp_g6};
