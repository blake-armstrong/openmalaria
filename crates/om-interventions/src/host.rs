//! Split-borrow per-human view (`IntervHostCore`, `IntervHost`) and cohort membership operations
//! (`model/Host/Human.cpp:124-174`).

use std::collections::BTreeMap;

use om_clinical::{ClinicalState, Episode};
use om_core::{SimClock, SimTime};
use om_monitoring::{
    CohortRegistry, ComponentId, HostMonCtx, Measure, MonitoringState, SubPopRemoveKind,
};
use om_rng::LocalRng;
use om_transmission::PerHostState;
use om_within_host::{PerHumanVaccine, WithinHostState};
use serde::{Deserialize, Serialize};

/// Component IDs configured for removal on `OnFirstBout`, `OnFirstTreatment`, or `OnFirstInfection`
/// (`interventions::removeAtIds[SubPopRemove::NUM]`).
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct RemoveAtIds {
    /// Indexed by `SubPopRemoveKind as usize` (`0..3`).
    pub lists: [Vec<ComponentId>; 3],
}

impl RemoveAtIds {
    /// Creates empty removal lists.
    #[must_use]
    pub const fn new() -> Self {
        Self {
            lists: [Vec::new(), Vec::new(), Vec::new()],
        }
    }

    /// Appends `id` to the removal list for `kind`.
    pub fn push(&mut self, kind: SubPopRemoveKind, id: ComponentId) {
        self.lists[kind as usize].push(id);
    }

    /// Returns the registered components for `kind`.
    #[inline]
    #[must_use]
    pub fn get(&self, kind: SubPopRemoveKind) -> &[ComponentId] {
        &self.lists[kind as usize]
    }
}

/// Split-borrow view of a human's cohort, clinical, vaccine, and transmission fields,
/// disjoint from `rng` and `within_host` so clinical decision trees can deploy nested interventions
/// without interior mutability (`RefCell`) or borrow conflicts.
pub struct IntervHostCore<'a> {
    /// Date of birth in days.
    pub dob: SimTime,
    /// Index of next continuous deployment to inspect (`Human::nextCtsDist`).
    pub next_cts_dist: &'a mut u32,
    /// Current monitoring age-group index (`Human::monitoringAgeGroup`).
    pub age_group: usize,
    /// Active monitoring `<cohorts>` bitmask (`Human::cohortSet`).
    pub cohort_set: &'a mut u32,
    /// Sub-population memberships mapped to expiry `SimTime` (`Human::subPopExp`).
    pub sub_pop_exp: &'a mut BTreeMap<ComponentId, SimTime>,
    /// Per-human vaccine state (`Human::vaccine`).
    pub vaccine: &'a mut PerHumanVaccine,
    /// Per-human mosquito availability and vector intervention state (`Human::perHostTransmission`).
    pub per_host: &'a mut PerHostState,
    /// Per-human clinical state (`Human::clinicalModel`).
    pub clinical: &'a mut ClinicalState,
}

impl IntervHostCore<'_> {
    /// Host age in days at `time` (`Human::age`).
    #[inline]
    #[must_use]
    pub const fn age(&self, time: SimTime) -> SimTime {
        time - self.dob
    }

    /// Current `HostMonCtx` (`age_group`, `cohort_set`).
    #[inline]
    #[must_use]
    pub const fn host_mon_ctx(&self) -> HostMonCtx {
        HostMonCtx {
            age_group: self.age_group,
            cohort_set: *self.cohort_set,
        }
    }

    /// Returns `true` if `id` is present in `sub_pop_exp` and `expiry >= clock.now_or_ts0()` (`Human::isInSubPop`).
    #[inline]
    #[must_use]
    pub fn is_in_sub_pop(&self, clock: &SimClock, id: ComponentId) -> bool {
        self.sub_pop_exp
            .get(&id)
            .is_some_and(|&exp| exp >= clock.now_or_ts0())
    }

    /// Enrolls the host in sub-population `id` for `duration` days and updates `cohort_set` (`Human::addToCohort`).
    #[inline]
    pub fn add_to_cohort(
        &mut self,
        clock: &SimClock,
        cohorts: &CohortRegistry,
        id: ComponentId,
        duration: SimTime,
    ) {
        if duration <= 0 {
            return;
        }
        self.sub_pop_exp
            .insert(id, clock.now_or_ts1().saturating_add(duration));
        *self.cohort_set = cohorts.update_cohort_set(*self.cohort_set, id, true);
    }

    /// Removes `id` from `sub_pop_exp` without updating `cohort_set` (`Human::removeFromCohort` on ITN disposal).
    #[inline]
    pub fn remove_from_cohort(&mut self, id: ComponentId) {
        self.sub_pop_exp.remove(&id);
    }

    /// Removes sub-populations triggered by `onFirstBout`, `onFirstTreatment`, or `onFirstInfection`,
    /// flushing buffered clinical reports and recording `nSubPopRemovalFirstEvent` BEFORE updating `cohort_set`
    /// (`Human::removeFirstEvent` in `Human.cpp:136-157`).
    pub fn remove_first_event(
        &mut self,
        clock: &SimClock,
        remove_at: &RemoveAtIds,
        reason: SubPopRemoveKind,
        mon: &mut MonitoringState,
    ) {
        let now_or_ts0 = clock.now_or_ts0();
        for &cid in remove_at.get(reason) {
            if let Some(&exp) = self.sub_pop_exp.get(&cid) {
                if exp >= now_or_ts0 {
                    self.clinical.flush_reports(mon);
                    mon.record_host_event(
                        Measure::NSubPopRemovalFirstEvent,
                        self.host_mon_ctx(),
                        1.0,
                        None,
                    );
                }
                *self.cohort_set = mon.cohorts.update_cohort_set(*self.cohort_set, cid, false);
                self.sub_pop_exp.remove(&cid);
            }
        }
    }

    /// Variant of [`Self::remove_first_event`] taking an explicit `latest_report: &mut Episode`
    /// during active `ClinicalState::update` execution.
    pub fn remove_first_event_episode(
        &mut self,
        latest_report: &mut Episode,
        clock: &SimClock,
        remove_at: &RemoveAtIds,
        reason: SubPopRemoveKind,
        mon: &mut MonitoringState,
    ) {
        let now_or_ts0 = clock.now_or_ts0();
        for &cid in remove_at.get(reason) {
            if let Some(&exp) = self.sub_pop_exp.get(&cid) {
                if exp >= now_or_ts0 {
                    latest_report.flush(mon);
                    mon.record_host_event(
                        Measure::NSubPopRemovalFirstEvent,
                        self.host_mon_ctx(),
                        1.0,
                        None,
                    );
                }
                *self.cohort_set = mon.cohorts.update_cohort_set(*self.cohort_set, cid, false);
                self.sub_pop_exp.remove(&cid);
            }
        }
    }

    /// Purges expired sub-population memberships (`exp < clock.ts0()`), recording `nSubPopRemovalTooOld`
    /// BEFORE updating `cohort_set` (`Human::updateCohortSet` in `Human.cpp:159-174`).
    pub fn update_cohort_set(&mut self, clock: &SimClock, mon: &mut MonitoringState) {
        let ts0 = clock.ts0();
        let expired: Vec<ComponentId> = self
            .sub_pop_exp
            .iter()
            .filter_map(|(&cid, &exp)| (exp < ts0).then_some(cid))
            .collect();
        for cid in expired {
            mon.record_host_event(
                Measure::NSubPopRemovalTooOld,
                self.host_mon_ctx(),
                1.0,
                None,
            );
            *self.cohort_set = mon.cohorts.update_cohort_set(*self.cohort_set, cid, false);
            self.sub_pop_exp.remove(&cid);
        }
    }
}

/// Complete mutable per-human borrow combining [`IntervHostCore`] with `rng` and `within_host`.
pub struct IntervHost<'a> {
    /// Cohort, clinical, vaccine, and transmission fields.
    pub core: IntervHostCore<'a>,
    /// Per-human Xoshiro256+ RNG.
    pub rng: &'a mut LocalRng,
    /// Per-human within-host parasite state.
    pub within_host: &'a mut WithinHostState,
}
