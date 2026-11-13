//! Clinical episode state machine and mortality doom codes (`Episode.h`, `Episode.cpp`, `ClinicalModel.h`).

use om_core::{SIM_NEVER, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_within_host::{InfectionOrigin, PathogenesisState};
use serde::{Deserialize, Serialize};

/// Alias for [`PathogenesisState`] matching `OM::Clinical::Episode::State`.
pub type EpisodeState = PathogenesisState;

/// Mortality countdown and cause-of-death codes (`ClinicalModel::doomed` in `ClinicalModel.h:138`).
pub mod doomed {
    /// Countdown threshold at or below which an indirect death occurs (`-35`, i.e., 6 steps after `-5`).
    pub const DOOMED_EXPIRED: i32 = -35;
    /// Countdown value one 5-day step before expiry (`-30`), counted by `InfantMortality`.
    pub const DOOMED_NEXT_TS: i32 = -30;
    /// Initial countdown marker (`-1` in header; runtime sets `-sim::oneTS()`).
    pub const DOOMED_START_TIMER: i32 = -1;
    /// Healthy / non-doomed status (`0`). Codes `< 0` are counting down; codes `> 0` are dead.
    pub const NOT_DOOMED: i32 = 0;
    /// Reached `sim::maxHumanAge()` (`1`).
    pub const DOOMED_TOO_OLD: i32 = 1;
    /// Direct death from severe/complicated malaria or NMF (`4`).
    pub const DOOMED_COMPLICATED: i32 = 4;
    /// Newborn death due to maternal malaria infection (`6`).
    pub const DOOMED_NEONATAL: i32 = 6;
    /// Indirect malaria death after 30-day countdown (`7`).
    pub const DOOMED_INDIRECT: i32 = 7;
}

/// Pending clinical episode accumulator over `healthSystemMemory` (`OM::Clinical::Episode`).
///
/// Note: Unlike C++, [`Episode`] does **not** report inside `Drop`; callers must invoke
/// [`Episode::flush`] explicitly when a human dies or exits the population.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Episode {
    pub time: SimTime,
    pub survey_period: Option<usize>,
    pub age_group: usize,
    pub cohort_set: u32,
    pub state: EpisodeState,
    pub infection_type: InfectionOrigin,
    pub health_system_memory_fix: bool,
}

impl Episode {
    /// Creates an empty `Episode` (`time = SIM_NEVER`).
    #[must_use]
    pub const fn new(health_system_memory_fix: bool) -> Self {
        Self {
            time: SIM_NEVER,
            survey_period: None,
            age_group: 0,
            cohort_set: 0,
            state: EpisodeState::NONE,
            infection_type: InfectionOrigin::Indigenous,
            health_system_memory_fix,
        }
    }

    /// Flushes any pending episode report and resets `time = SIM_NEVER` (`Episode::flush`).
    pub fn flush(&mut self, mon: &mut MonitoringState) {
        self.report(mon);
        self.time = SIM_NEVER;
    }

    /// Updates or rolls over the active episode (`Episode::update` in `Episode.cpp:42`).
    pub fn update(
        &mut self,
        mon: &mut MonitoringState,
        ts0: SimTime,
        hs_memory: SimTime,
        host: HostMonCtx,
        infection_origin: InfectionOrigin,
        new_state: EpisodeState,
    ) {
        let to_report = if self.health_system_memory_fix {
            self.time.saturating_add(hs_memory) <= ts0
        } else {
            self.time.saturating_add(hs_memory) < ts0
        };

        if to_report {
            self.infection_type = infection_origin;
            self.report(mon);
            self.time = ts0;
            self.survey_period = mon.event_survey_number();
            self.age_group = host.age_group;
            self.cohort_set = host.cohort_set;
            self.state = new_state;
        } else {
            self.state |= new_state;
        }
    }

    /// Emits buffered severity and outcome counters for a completed episode (`Episode::report`).
    pub fn report(&self, mon: &mut MonitoringState) {
        if self.time < 0 {
            return;
        }
        let (sp, ag, cs) = (self.survey_period, self.age_group, self.cohort_set);

        if self.state.contains(EpisodeState::MALARIA) {
            if self.state.intersects(EpisodeState::COMPLICATED) {
                mon.record_event_at(Measure::NSevere, sp, ag, cs);
                if self.state.intersects(EpisodeState::SEVERE) {
                    mon.record_event_at(Measure::NSevereWithoutComorbidities, sp, ag, cs);
                }
            } else {
                mon.record_event_at(Measure::NUncomp, sp, ag, cs);
                let origin_m = match self.infection_type {
                    InfectionOrigin::Indigenous => Measure::NUncompIndigenous,
                    InfectionOrigin::Introduced => Measure::NUncompIntroduced,
                    InfectionOrigin::Imported => Measure::NUncompImported,
                };
                mon.record_event_at(origin_m, sp, ag, cs);
            }

            if self.state.intersects(EpisodeState::EVENT_IN_HOSPITAL) {
                if self.state.intersects(EpisodeState::DIRECT_DEATH) {
                    mon.record_event_at(Measure::NDirDeaths, sp, ag, cs);
                    mon.record_event_at(Measure::NHospitalDeaths, sp, ag, cs);
                    if self.state.intersects(EpisodeState::EVENT_FIRST_DAY) {
                        mon.record_event_at(Measure::ClinicalFirstDayDeaths, sp, ag, cs);
                        mon.record_event_at(Measure::ClinicalHospitalFirstDayDeaths, sp, ag, cs);
                    }
                } else if self.state.intersects(EpisodeState::SEQUELAE) {
                    mon.record_event_at(Measure::NSeq, sp, ag, cs);
                    mon.record_event_at(Measure::NHospitalSeqs, sp, ag, cs);
                } else if self.state.intersects(EpisodeState::RECOVERY) {
                    mon.record_event_at(Measure::NHospitalRecovs, sp, ag, cs);
                }
            } else if self.state.intersects(EpisodeState::DIRECT_DEATH) {
                mon.record_event_at(Measure::NDirDeaths, sp, ag, cs);
                if self.state.intersects(EpisodeState::EVENT_FIRST_DAY) {
                    mon.record_event_at(Measure::ClinicalFirstDayDeaths, sp, ag, cs);
                }
            } else if self.state.intersects(EpisodeState::SEQUELAE) {
                mon.record_event_at(Measure::NSeq, sp, ag, cs);
            }
        } else if self.state.intersects(EpisodeState::SICK) {
            mon.record_event_at(Measure::NNmFever, sp, ag, cs);
            if self.state.intersects(EpisodeState::DIRECT_DEATH) {
                mon.record_event_at(Measure::NNmfDeaths, sp, ag, cs);
            }
        }
    }
}
