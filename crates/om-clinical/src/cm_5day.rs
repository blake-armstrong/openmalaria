//! 5-day `CM5DayCommon` clinical step execution (`CM5DayCommon.cpp`, `ImmediateOutcomes.cpp`,
//! `DecisionTree5Day.cpp`).

use crate::episode::{Episode, EpisodeState, doomed};
use crate::error::{ClinicalError, ClinicalHostOps};
use crate::immediate_outcomes::{DecisionTree5DayConfig, ImmediateOutcomesConfig};
use crate::triggered::ResolvedSimpleTreatment;
use om_core::{AgeGroupInterpolator, SimClock, SimTime};
use om_monitoring::{Measure, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_within_host::{DiagnosticRegistry, StatePair, WithinHostConfig, WithinHostState};
use serde::{Deserialize, Serialize};

const REGIMEN_MEASURES: [Measure; 2] = [Measure::NTreatments1, Measure::NTreatments2];

/// Shared 5-day case-management configuration (`CM5DayCommon`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Cm5DayCommonConfig {
    pub access_uc_any: [f64; 2],
    pub access_uc_self_treat: [f64; 2],
    pub access_severe: f64,
    pub cure_rate_severe: f64,
    pub treatment_severe: ResolvedSimpleTreatment,
    pub cfr_pf_use_hospital: bool,
}

impl Cm5DayCommonConfig {
    pub(crate) fn validate_access(
        uc_off_1: f64,
        uc_off_2: f64,
        uc_self_1: f64,
        severe: f64,
    ) -> Result<([f64; 2], [f64; 2]), ClinicalError> {
        let self_treat = [uc_self_1, 0.0];
        // Replicates exact C++ formula in ImmediateOutcomes.cpp:106 & DecisionTree5Day.cpp:49:
        // accessUCAny[SecondLine] = accessUCOfficial1 + accessUCSelfTreat[SecondLine]
        let any = [uc_off_1 + self_treat[0], uc_off_1 + self_treat[1]];
        if uc_off_1 < 0.0
            || self_treat[0] < 0.0
            || any[0] > 1.0
            || uc_off_2 < 0.0
            || any[1] > 1.0
            || !(0.0..=1.0).contains(&severe)
        {
            return Err(ClinicalError::Scenario(
                "healthSystem: pSeekOfficialCareUncomplicated1 and pSelfTreatUncomplicated must be at least 0 and their sum must be at most 1, and pSeekOfficialCareUncomplicated2 and pSeekOfficialCareSevere must be in range [0,1]"
                    .into(),
            ));
        }
        Ok((any, self_treat))
    }
}

/// Shared 5-day clinical update (`CM5DayCommon::doClinicalUpdate`).
#[allow(clippy::too_many_arguments)]
pub fn run_cm_5day_update(
    is_imm: Option<&ImmediateOutcomesConfig>,
    is_dt5: Option<&DecisionTree5DayConfig>,
    hs_memory: SimTime,
    indirect_mort_bugfix: bool,
    odds_ratio_threshold: f64,
    cfr_curve: &AgeGroupInterpolator,
    seq_curve: &AgeGroupInterpolator,
    treatment_seeking_factor: f64,
    latest_report: &mut Episode,
    t_last_treatment: &mut SimTime,
    doomed_val: &mut i32,
    ops: &mut dyn ClinicalHostOps,
    rng: &mut LocalRng,
    wh: &mut WithinHostState,
    wh_cfg: &WithinHostConfig,
    clock: &SimClock,
    diags: &DiagnosticRegistry,
    drugs: &DrugRegistry,
    mon: &mut MonitoringState,
    age_years: f64,
    age_ts0: SimTime,
    age_now_or_ts1: SimTime,
    pg: StatePair,
) -> Result<(), ClinicalError> {
    let common = is_imm.map_or_else(|| &is_dt5.unwrap().common, |c| &c.common);
    let pg_state = pg.state;

    if pg_state.intersects(EpisodeState::MALARIA) {
        if pg_state.intersects(EpisodeState::COMPLICATED) {
            severe_malaria_5day(
                common,
                hs_memory,
                odds_ratio_threshold,
                cfr_curve,
                seq_curve,
                treatment_seeking_factor,
                latest_report,
                t_last_treatment,
                doomed_val,
                ops,
                rng,
                wh,
                wh_cfg,
                clock,
                drugs,
                mon,
                age_years,
                age_now_or_ts1,
                pg_state,
            )?;
        } else if indirect_mort_bugfix || !pg.indirect_mortality {
            uncomplicated_5day(
                is_imm,
                is_dt5,
                hs_memory,
                treatment_seeking_factor,
                latest_report,
                t_last_treatment,
                ops,
                rng,
                wh,
                wh_cfg,
                clock,
                diags,
                drugs,
                mon,
                age_ts0,
                age_now_or_ts1,
                pg_state,
            )?;
        }
    } else if pg_state.intersects(EpisodeState::SICK) {
        uncomplicated_5day(
            is_imm,
            is_dt5,
            hs_memory,
            treatment_seeking_factor,
            latest_report,
            t_last_treatment,
            ops,
            rng,
            wh,
            wh_cfg,
            clock,
            diags,
            drugs,
            mon,
            age_ts0,
            age_now_or_ts1,
            pg_state,
        )?;
    }

    if pg.indirect_mortality && *doomed_val == doomed::NOT_DOOMED {
        *doomed_val = -clock.one_ts();
    }
    if *t_last_treatment == clock.ts0() {
        ops.remove_first_event(latest_report, SubPopRemoveKind::OnFirstTreatment, mon);
    }
    if pg_state.intersects(EpisodeState::SICK) {
        ops.remove_first_event(latest_report, SubPopRemoveKind::OnFirstBout, mon);
    }
    Ok(())
}

#[allow(clippy::too_many_arguments)]
fn uncomplicated_5day(
    is_imm: Option<&ImmediateOutcomesConfig>,
    is_dt5: Option<&DecisionTree5DayConfig>,
    hs_memory: SimTime,
    tsf: f64,
    latest_report: &mut Episode,
    t_last_treatment: &mut SimTime,
    ops: &mut dyn ClinicalHostOps,
    rng: &mut LocalRng,
    wh: &mut WithinHostState,
    wh_cfg: &WithinHostConfig,
    clock: &SimClock,
    diags: &DiagnosticRegistry,
    drugs: &DrugRegistry,
    mon: &mut MonitoringState,
    age_ts0: SimTime,
    age_now_or_ts1: SimTime,
    mut pg_state: EpisodeState,
) -> Result<(), ClinicalError> {
    let ts0 = clock.ts0();
    let regimen = if t_last_treatment.saturating_add(hs_memory) > ts0 {
        pg_state |= EpisodeState::SECOND_CASE;
        1usize
    } else {
        0usize
    };
    let host = ops.host_mon_ctx();
    latest_report.update(mon, ts0, hs_memory, host, wh.infection_origin(), pg_state);

    let common = is_imm.map_or_else(|| &is_dt5.unwrap().common, |c| &c.common);
    let x = rng.uniform_01();
    if x >= common.access_uc_any[regimen] * tsf {
        return Ok(());
    }

    if let Some(imm) = is_imm {
        if imm.use_diagnostic_uc {
            mon.record_host_event(Measure::NTreatDiagnostics, host, 1.0, None);
            let diag = diags.monitoring_diagnostic();
            if !wh.diagnostic_result(rng, diag, clock.latest_ts0()) {
                return Ok(());
            }
        }
        *t_last_treatment = ts0;
        mon.record_host_event(REGIMEN_MEASURES[regimen], host, 1.0, None);
        let p = if x < common.access_uc_self_treat[regimen] * tsf {
            imm.cure_rate_uc_self_treat[regimen]
        } else {
            imm.cure_rate_uc_official[regimen]
        };
        if rng.bernoulli(p) {
            imm.treatment_uc[regimen].apply(ops, rng, wh, wh_cfg, clock, drugs, mon, age_now_or_ts1)?;
        }
        let host_after = ops.host_mon_ctx();
        wh.optional_pq_treatment(rng, wh_cfg, mon, &host_after);
    } else if let Some(dt5) = is_dt5 {
        let age_years_ts0 = om_core::in_years(age_ts0);
        let tree = if x < common.access_uc_self_treat[regimen] * tsf {
            &dt5.tree_uc_self_treat
        } else {
            &dt5.tree_uc_official
        };
        let out = tree.exec(
            ops,
            rng,
            wh,
            wh_cfg,
            clock,
            drugs,
            mon,
            age_years_ts0,
            age_now_or_ts1,
            pg_state,
            latest_report.time,
        )?;
        let host_after = ops.host_mon_ctx();
        if out.treated {
            *t_last_treatment = ts0;
            mon.record_host_event(REGIMEN_MEASURES[regimen], host_after, 1.0, None);
        }
        if out.screened {
            mon.record_host_event(Measure::NTreatDiagnostics, host_after, 1.0, None);
        }
        wh.optional_pq_treatment(rng, wh_cfg, mon, &host_after);
    }
    Ok(())
}

#[allow(clippy::too_many_arguments)]
fn severe_malaria_5day(
    common: &Cm5DayCommonConfig,
    hs_memory: SimTime,
    odds_ratio_threshold: f64,
    cfr_curve: &AgeGroupInterpolator,
    seq_curve: &AgeGroupInterpolator,
    tsf: f64,
    latest_report: &mut Episode,
    t_last_treatment: &mut SimTime,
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
    pg_state: EpisodeState,
) -> Result<(), ClinicalError> {
    let p2 = common.access_severe * tsf;
    let p3 = common.cure_rate_severe;
    let p4 = cfr_curve.eval(age_years);
    let x_or = p4 * odds_ratio_threshold;
    let p5a = x_or / (1.0 - p4 + x_or);
    let p5b = if common.cfr_pf_use_hospital { p4 } else { p5a };
    let p6 = seq_curve.eval(age_years);
    let p7 = p6;

    let mut q = [0.0f64; 9];
    q[0] = (1.0 - p2) * p5a;
    q[1] = q[0] + (1.0 - p2) * (1.0 - p5a) * p7;
    q[2] = q[1] + (1.0 - p2) * (1.0 - p5a) * (1.0 - p7);
    q[3] = q[2] + p2 * (1.0 - p3) * p5b;
    q[4] = q[3] + p2 * (1.0 - p3) * (1.0 - p5b) * p7;
    q[5] = q[4] + p2 * (1.0 - p3) * (1.0 - p5b) * (1.0 - p7);
    q[6] = q[5] + p2 * p3 * p4;
    q[7] = q[6] + p2 * p3 * (1.0 - p4) * p6;
    q[8] = q[7] + p2 * p3 * (1.0 - p4) * (1.0 - p6);

    let host = ops.host_mon_ctx();
    let ex_hosp_death = p2 * (p3 * p4 + (1.0 - p3) * p5b);
    let ex_death = ex_hosp_death + (1.0 - p2) * p5a;
    let ex_seq = (p2 * (p3 * (1.0 - p4) + (1.0 - p3) * (1.0 - p5b)) + (1.0 - p2) * (1.0 - p5a)) * p6;
    mon.record_host_stat(Measure::ExpectedHospitalDeaths, host, ex_hosp_death, 0, 0, 0);
    mon.record_host_stat(Measure::ExpectedDirectDeaths, host, ex_death, 0, 0, 0);
    mon.record_host_stat(Measure::ExpectedSequelae, host, ex_seq, 0, 0, 0);

    let prandom = rng.uniform_01();
    let ts0 = clock.ts0();
    let origin = wh.infection_origin();

    if prandom >= q[2] {
        *t_last_treatment = ts0;
        mon.record_host_event(Measure::NTreatments3, host, 1.0, None);
        let state_treated = pg_state | EpisodeState::EVENT_IN_HOSPITAL;
        if prandom >= q[5] {
            common
                .treatment_severe
                .apply(ops, rng, wh, wh_cfg, clock, drugs, mon, age_now_or_ts1)?;
            let h2 = ops.host_mon_ctx();
            let origin2 = wh.infection_origin();
            if prandom < q[6] {
                latest_report.update(mon, ts0, hs_memory, h2, origin2, state_treated | EpisodeState::DIRECT_DEATH);
                *doomed_val = doomed::DOOMED_COMPLICATED;
            } else if prandom < q[7] {
                latest_report.update(mon, ts0, hs_memory, h2, origin2, state_treated | EpisodeState::SEQUELAE);
            } else {
                latest_report.update(mon, ts0, hs_memory, h2, origin2, state_treated | EpisodeState::RECOVERY);
            }
        } else if prandom < q[3] {
            latest_report.update(mon, ts0, hs_memory, host, origin, state_treated | EpisodeState::DIRECT_DEATH);
            *doomed_val = doomed::DOOMED_COMPLICATED;
        } else if prandom < q[4] {
            latest_report.update(mon, ts0, hs_memory, host, origin, state_treated | EpisodeState::SEQUELAE);
        } else {
            latest_report.update(mon, ts0, hs_memory, host, origin, pg_state);
        }
    } else if prandom < q[0] {
        latest_report.update(mon, ts0, hs_memory, host, origin, pg_state | EpisodeState::DIRECT_DEATH);
        *doomed_val = doomed::DOOMED_COMPLICATED;
    } else if prandom < q[1] {
        latest_report.update(mon, ts0, hs_memory, host, origin, pg_state | EpisodeState::SEQUELAE);
    } else {
        latest_report.update(mon, ts0, hs_memory, host, origin, pg_state);
    }
    Ok(())
}
