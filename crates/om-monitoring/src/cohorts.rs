//! Survey dates, age-group brackets, cohort bitmasks, and cross-crate host context types
//! (`model/mon/init.cpp`, `model/mon/Monitoring.cpp`).

use std::collections::BTreeMap;

use om_core::unit_parse::{read_date, read_duration};
use om_core::{DefaultUnit, SIM_FUTURE, SimClock, SimTime};
use om_schema::demog_mon::Monitoring;
use serde::{Deserialize, Serialize};

use crate::error::MonError;

/// Maximum `<subPop number="..."/>` identifier allowed in `<cohorts>` (`1 << 21`).
pub const MAX_COHORT_NUMBER: i64 = 1 << 21;

///Strongly-typed intervention/sub-population component identifier (`OM::interventions::ComponentId`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
pub struct ComponentId(pub u32);

impl ComponentId {
    /// Sentinel representing the entire human population (`ComponentId_wholePop`).
    pub const WHOLE_POP: Self = Self(u32::MAX);
}

/// Intervention deployment pathway for `record_deploy` (`OM::mon::Deploy::Method`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum DeployMethod {
    /// Timed mass deployment (`Deploy::TIMED`).
    Timed,
    /// Continuous age-based / EPI deployment (`Deploy::CTS`).
    Cts,
    /// Case-management triggered deployment (`Deploy::TREAT`).
    Treat,
}

/// First-event sub-population removal trigger (`SubPopRemove::RemoveAtCode`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum SubPopRemoveKind {
    /// Remove from sub-population on first clinical malaria bout (`onFirstBout`).
    OnFirstBout = 0,
    /// Remove from sub-population on first malaria treatment (`onFirstTreatment`).
    OnFirstTreatment = 1,
    /// Remove from sub-population on first new infection (`onFirstInfection`).
    OnFirstInfection = 2,
}

/// Lightweight per-human monitoring coordinates passed to `record_host_stat` / `record_host_event`.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct HostMonCtx {
    /// Current index into `MonAgeGroups` (`0..=K`, where `K` is the overflow bin).
    pub age_group: usize,
    /// Bitmask of active `<cohorts><subPop>` memberships.
    pub cohort_set: u32,
}

/// Single survey time point (`OM::mon::internal::SurveyDate`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct SurveyDate {
    /// Date of survey relative to calendar origin (`clock.interv_date()`).
    pub date: SimTime,
    /// 0-based reported survey index, or `None` if `reported="false"`.
    pub num: Option<usize>,
}

impl SurveyDate {
    /// Returns `true` if this survey writes rows to `output.txt`/`output.bin`.
    #[inline]
    #[must_use]
    pub const fn is_reported(self) -> bool {
        self.num.is_some()
    }
}

/// Monitoring age-group upper bounds with trailing `SIM_FUTURE` overflow bin (`K + 1` bins).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct MonAgeGroups {
    upper_bounds: Vec<SimTime>,
}

impl MonAgeGroups {
    /// Builds monitoring age brackets from `<monitoring><ageGroup>` (`initAgeGroups`).
    pub fn new(clock: &SimClock, monitoring: &Monitoring) -> Result<Self, MonError> {
        let lb = monitoring.age_group.lowerbound;
        if lb.is_nan() || lb > 0.0 {
            return Err(MonError::Scenario(
                "Expected survey age-group lowerbound of 0".into(),
            ));
        }
        let mut upper_bounds = Vec::with_capacity(monitoring.age_group.upperbounds.len() + 1);
        for &ub in &monitoring.age_group.upperbounds {
            upper_bounds.push(clock.from_years_d(ub));
        }
        upper_bounds.push(SIM_FUTURE);
        Ok(Self { upper_bounds })
    }

    /// Total allocated bins including the `SIM_FUTURE` overflow bin (`K + 1`).
    #[inline]
    #[must_use]
    pub fn len(&self) -> usize {
        self.upper_bounds.len()
    }

    /// Returns `true` if uninitialised.
    #[inline]
    #[must_use]
    pub fn is_empty(&self) -> bool {
        self.upper_bounds.is_empty()
    }

    /// Monotonically advances a host's `index` while `age >= upper_bounds[index]` (`updateAgeGroup`).
    #[inline]
    pub fn update_age_group(&self, index: &mut usize, age: SimTime) {
        while age >= self.upper_bounds[*index] {
            *index += 1;
        }
    }
}

/// Registry mapping `<cohorts><subPop>` components to bit positions and output group offsets.
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct CohortRegistry {
    n_cohorts: usize,
    sub_pop_numbers: Vec<u32>,
    sub_pop_ids: Vec<(ComponentId, u32)>,
}

impl CohortRegistry {
    /// Creates an unpopulated registry with `n_cohorts = 1 << M` (`1` when `<cohorts>` is absent).
    #[must_use]
    pub fn with_count(num_sub_pops: usize) -> Self {
        Self {
            n_cohorts: 1usize << num_sub_pops,
            sub_pop_numbers: Vec::new(),
            sub_pop_ids: Vec::new(),
        }
    }

    /// Number of cohort combinations (`2^M`).
    #[inline]
    #[must_use]
    pub const fn n_cohorts(&self) -> usize {
        self.n_cohorts
    }

    /// Resolves `<cohorts><subPop>` IDs once `InterventionManager` components are registered (`initCohorts`).
    pub fn init_cohorts<F>(&mut self, monitoring: &Monitoring, mut resolve: F) -> Result<(), MonError>
    where
        F: FnMut(&str) -> Result<ComponentId, MonError>,
    {
        self.sub_pop_numbers.clear();
        self.sub_pop_ids.clear();
        for (idx, sp) in monitoring.cohorts.iter().enumerate() {
            let comp_id = resolve(&sp.id)?;
            if self.sub_pop_ids.iter().any(|&(c, _)| c == comp_id) {
                return Err(MonError::Scenario(format!(
                    "cohort specification uses sub-population \"{}\" more than once",
                    sp.id
                )));
            }
            if sp.number < 1
                || sp.number > MAX_COHORT_NUMBER
                || !(sp.number as u32).is_power_of_two()
            {
                return Err(MonError::Scenario(format!(
                    "cohort specification assigns sub-population \"{}\" a number which is not a power of 2 between 1 and {}",
                    sp.id, MAX_COHORT_NUMBER
                )));
            }
            self.sub_pop_ids.push((comp_id, idx as u32));
            self.sub_pop_numbers.push(sp.number as u32);
        }
        Ok(())
    }

    /// Updates a host's `cohort_set` bitmask when joining or leaving `sub_pop` (`updateCohortSet`).
    #[inline]
    #[must_use]
    pub fn update_cohort_set(&self, old: u32, sub_pop: ComponentId, is_member: bool) -> u32 {
        let Some(&(_, bit_idx)) = self.sub_pop_ids.iter().find(|&&(c, _)| c == sub_pop) else {
            return old;
        };
        let mask = 1u32 << bit_idx;
        (old & !mask) | if is_member { mask } else { 0 }
    }

    /// Computes the output cohort prefix (`sum` of `<subPop number="..."/>` for active bits).
    #[inline]
    #[must_use]
    pub fn cohort_set_output_id(&self, cohort_set: u32) -> u32 {
        let mut out_num = 0u32;
        for (i, &num) in self.sub_pop_numbers.iter().enumerate() {
            if (cohort_set & (1u32 << i)) != 0 {
                out_num += num;
            }
        }
        out_num
    }
}

/// Parses, expands, deduplicates, and sorts `<surveys><surveyTime>` entries (`readSurveyDates`).
///
/// Returns `(survey_dates, n_reported_surveys, final_survey_date, last_survey_unreported_warning)`.
pub fn read_survey_dates(
    clock: &SimClock,
    monitoring: &Monitoring,
) -> Result<(Vec<SurveyDate>, usize, SimTime, bool), MonError> {
    let mut surveys: BTreeMap<SimTime, bool> = BTreeMap::new();
    let mut add_survey = |date: SimTime, reporting: bool| {
        if reporting {
            surveys.insert(date, true);
        } else {
            surveys.entry(date).or_insert(false);
        }
    };

    for surv in &monitoring.surveys.survey_times {
        let trimmed = surv.time.trim();
        let mut cur = read_date(clock, trimmed, DefaultUnit::Steps)
            .map_err(|e| MonError::Scenario(format!("surveyTime: {e}")))?;
        let reporting = surv.reported;
        if surv.repeat_step.is_some() != surv.repeat_end.is_some() {
            return Err(MonError::Scenario(
                "surveyTime: use of repeatStep or repeatEnd without other".into(),
            ));
        }
        if let (Some(step_str), Some(end_str)) = (&surv.repeat_step, &surv.repeat_end) {
            let step = read_duration(clock, step_str, DefaultUnit::None)
                .map_err(|e| MonError::Scenario(format!("surveyTime: {e}")))?;
            if step < clock.one_ts() {
                return Err(MonError::Scenario(
                    "surveyTime: repeatStep must be >= 1".into(),
                ));
            }
            let end = read_date(clock, end_str, DefaultUnit::None)
                .map_err(|e| MonError::Scenario(format!("surveyTime: {e}")))?;
            while cur < end {
                add_survey(cur, reporting);
                cur += step;
            }
        } else {
            add_survey(cur, reporting);
        }
    }

    if surveys.is_empty() {
        return Err(MonError::Scenario(
            "Scenario defines no surveys; at least one is required.".into(),
        ));
    }

    let mut survey_dates = Vec::with_capacity(surveys.len());
    let mut n_surveys = 0usize;
    for (date, reporting) in surveys {
        let num = if reporting {
            let cur = n_surveys;
            n_surveys += 1;
            Some(cur)
        } else {
            None
        };
        survey_dates.push(SurveyDate { date, num });
    }

    let final_date = survey_dates.last().expect("non-empty").date;
    let warn_unreported = !survey_dates.last().expect("non-empty").is_reported();
    Ok((survey_dates, n_surveys, final_date, warn_unreported))
}
