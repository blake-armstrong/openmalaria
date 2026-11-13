//! Per-human `EventSchedulerState` daily clinical progression (`EventScheduler.cpp`).

use crate::episode::{Episode, EpisodeState, doomed};
use crate::error::{ClinicalError, ClinicalHostOps};
use crate::event_scheduler::EventSchedulerConfig;
use om_core::{AgeGroupInterpolator, SIM_NEVER, SimClock, SimTime};
use om_monitoring::{Measure, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_within_host::{StatePair, WithinHostConfig, WithinHostState};
use serde::{Deserialize, Serialize};

/// Per-human `ClinicalEventScheduler` state (`EventScheduler.h:119-135`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct EventSchedulerState {
    pub pg_state: EpisodeState,
    pub case_start_time: SimTime,
    pub time_of_recovery: SimTime,
    pub time_last_treatment: SimTime,
    pub previous_density: f64,
}

impl EventSchedulerState {
    /// Creates a healthy `EventSchedulerState` (`tSF` must equal `1.0`).
    pub fn new(t_sf: f64) -> Result<Self, ClinicalError> {
        if (t_sf - 1.0).abs() > 0.0 {
            return Err(ClinicalError::Scenario(
                "treatment seeking heterogeneity not supported".into(),
            ));
        }
        Ok(Self {
            pg_state: EpisodeState::NONE,
            case_start_time: SIM_NEVER,
            time_of_recovery: SIM_NEVER,
            time_last_treatment: SIM_NEVER,
            previous_density: f64::NAN,
        })
    }

    /// Steps daily event scheduling, decision-tree execution, and survival (`doClinicalUpdate`).
    #[allow(clippy::too_many_arguments)]
    pub fn do_clinical_update(
        &mut self,
        cfg: &EventSchedulerConfig,
        hs_memory: SimTime,
        indirect_mort_bugfix: bool,
        cfr_curve: &AgeGroupInterpolator,
        seq_curve: &AgeGroupInterpolator,
        latest_report: &mut Episode,
        doomed_val: &mut i32,
        ops: &mut dyn ClinicalHostOps,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        age_years: f64,
        age_now_or_ts1: SimTime,
        pg: StatePair,
    ) -> Result<(), ClinicalError> {
        let ts0 = clock.ts0();
        let new_state = pg.state;

        if ts0 == self.time_of_recovery {
            let host = ops.host_mon_ctx();
            let origin = wh.infection_origin();
            if self.pg_state.intersects(EpisodeState::DIRECT_DEATH) {
                *doomed_val = doomed::DOOMED_COMPLICATED;
                latest_report.update(mon, ts0, hs_memory, host, origin, self.pg_state);
            } else {
                if self.pg_state.intersects(EpisodeState::COMPLICATED) {
                    let p_seq = seq_curve.eval(age_years);
                    mon.record_host_stat(Measure::ExpectedSequelae, host, p_seq, 0, 0, 0);
                    if rng.uniform_01() < p_seq {
                        self.pg_state |= EpisodeState::SEQUELAE;
                    } else {
                        self.pg_state |= EpisodeState::RECOVERY;
                    }
                } else {
                    self.pg_state |= EpisodeState::RECOVERY;
                }
                latest_report.update(mon, ts0, hs_memory, host, origin, self.pg_state);
                self.pg_state = EpisodeState::NONE;
                ops.set_outside_transmission(false);
            }
        }

        let mut indirect_mortality = indirect_mort_bugfix && pg.indirect_mortality;
        if new_state.intersects(EpisodeState::SICK) {
            if new_state.intersects(EpisodeState::COMPLICATED) {
                if !self.pg_state.intersects(EpisodeState::COMPLICATED) {
                    self.pg_state = self.pg_state | new_state | EpisodeState::RUN_CM_TREE;
                    indirect_mortality = pg.indirect_mortality;
                    self.case_start_time = ts0;
                }
            } else if !self.pg_state.intersects(EpisodeState::SICK) && self.case_start_time < ts0 {
                self.pg_state = self.pg_state | new_state | EpisodeState::RUN_CM_TREE;
                indirect_mortality = pg.indirect_mortality;
                let u = rng.uniform_01();
                let delay = cfg
                    .cum_daily_pr_imm_ucts
                    .iter()
                    .position(|&cp| u < cp)
                    .unwrap_or(cfg.cum_daily_pr_imm_ucts.len() - 1) as i32;
                self.case_start_time = ts0 + delay;
            }
            if indirect_mortality && *doomed_val == doomed::NOT_DOOMED {
                *doomed_val = -clock.one_ts();
            }
        }

        if self.case_start_time == ts0 && self.pg_state.intersects(EpisodeState::RUN_CM_TREE) {
            self.pg_state = self.pg_state.without(EpisodeState::RUN_CM_TREE);
            if self.time_last_treatment.saturating_add(hs_memory) > ts0 {
                self.pg_state |= EpisodeState::SECOND_CASE;
            }
            let tree = if self.pg_state.intersects(EpisodeState::COMPLICATED) {
                &cfg.complicated
            } else {
                &cfg.uncomplicated
            };
            let aux_out = tree.exec(
                ops,
                rng,
                wh,
                wh_cfg,
                clock,
                drugs,
                mon,
                age_years,
                age_now_or_ts1,
                self.pg_state,
                latest_report.time,
            )?;
            let host = ops.host_mon_ctx();
            if aux_out.treated {
                self.time_last_treatment = ts0;
                let m = if self.pg_state.intersects(EpisodeState::COMPLICATED) {
                    Measure::NTreatments3
                } else if self.pg_state.intersects(EpisodeState::SECOND_CASE) {
                    Measure::NTreatments2
                } else {
                    Measure::NTreatments1
                };
                mon.record_host_event(m, host, 1.0, None);
            }
            if aux_out.screened {
                mon.record_host_event(Measure::NTreatDiagnostics, host, 1.0, None);
            }
            self.pg_state |= EpisodeState::EVENT_IN_HOSPITAL;

            if self.pg_state.intersects(EpisodeState::COMPLICATED)
                && !self.pg_state.intersects(EpisodeState::DIRECT_DEATH)
            {
                let p_death = cfr_curve.eval(age_years);
                mon.record_host_stat(Measure::ExpectedDirectDeaths, host, p_death, 0, 0, 0);
                mon.record_host_stat(Measure::ExpectedHospitalDeaths, host, p_death, 0, 0, 0);
                if rng.uniform_01() < p_death {
                    self.pg_state =
                        self.pg_state | EpisodeState::DIRECT_DEATH | EpisodeState::EVENT_FIRST_DAY;
                }
                self.previous_density = wh.total_density_safe();
            }

            if cfg.opt_non_malaria_fevers
                && self.pg_state.intersects(EpisodeState::SICK)
                && !self.pg_state.intersects(EpisodeState::COMPLICATED)
            {
                let p_need = if self.pg_state.intersects(EpisodeState::MALARIA) {
                    cfg.mf_need_antibiotic.as_ref().unwrap().eval(age_years)
                } else {
                    cfg.nmf_need_antibiotic.as_ref().unwrap().eval(age_years)
                };
                let need_treat = rng.bernoulli(p_need);
                let _ = rng.uniform_01() < 0.0; // EventScheduler.cpp:336 always draws uniform_01() against pTreatment=0.0!
                if need_treat {
                    let p_death = cfg.severe_nmf_mortality.as_ref().unwrap().eval(age_years);
                    if rng.uniform_01() < p_death {
                        self.pg_state |= EpisodeState::DIRECT_DEATH;
                    }
                }
            }
        } else if self.pg_state.intersects(EpisodeState::COMPLICATED)
            && !self.pg_state.intersects(EpisodeState::DIRECT_DEATH)
            && ts0 < self.time_of_recovery + cfg.extra_days_at_risk
        {
            let cur_dens = wh.total_density_safe();
            if cur_dens > 0.0 {
                let ratio = cur_dens / self.previous_density;
                let p_death = 1.0 - (cfg.neg_v * ratio).exp();
                let host = ops.host_mon_ctx();
                mon.record_host_stat(Measure::ExpectedDirectDeaths, host, p_death, 0, 0, 0);
                if self.pg_state.intersects(EpisodeState::EVENT_IN_HOSPITAL) {
                    mon.record_host_stat(Measure::ExpectedHospitalDeaths, host, p_death, 0, 0, 0);
                }
                if rng.uniform_01() < p_death {
                    self.pg_state |= EpisodeState::DIRECT_DEATH;
                    self.time_of_recovery += cfg.extra_days_at_risk;
                }
            }
            self.previous_density = cur_dens;
        }

        if self.case_start_time == ts0 {
            if self.pg_state.intersects(EpisodeState::EVENT_IN_HOSPITAL) {
                ops.set_outside_transmission(true);
            }
            if self.pg_state.intersects(EpisodeState::COMPLICATED) {
                self.time_of_recovery = ts0 + cfg.complicated_case_duration;
                if self.pg_state.intersects(EpisodeState::DIRECT_DEATH) {
                    self.time_of_recovery += cfg.extra_days_at_risk;
                }
            } else {
                self.time_of_recovery = ts0 + cfg.uncomplicated_case_duration;
            }
        }

        if self.time_last_treatment == ts0 {
            ops.remove_first_event(latest_report, SubPopRemoveKind::OnFirstTreatment, mon);
        }
        if self.pg_state.intersects(EpisodeState::SICK) {
            ops.remove_first_event(latest_report, SubPopRemoveKind::OnFirstBout, mon);
        }
        Ok(())
    }
}
