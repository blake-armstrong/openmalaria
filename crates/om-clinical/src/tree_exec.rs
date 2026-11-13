//! Runtime evaluation (`exec`) for [`CmDecisionTree`] (`CMDecisionTree.cpp`).

use crate::episode::EpisodeState;
use crate::error::{ClinicalError, ClinicalHostOps};
use crate::tree::{CmDecisionTree, CmDtOut};
use om_core::{SimClock, SimTime};
use om_monitoring::{DeployMethod, Measure, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_within_host::{InfectionOrigin, WithinHostConfig, WithinHostState};

impl CmDecisionTree {
    /// Executes the decision tree (`CMDecisionTree::exec` in `CMDecisionTree.cpp`).
    #[allow(clippy::too_many_arguments)]
    pub fn exec(
        &self,
        ops: &mut dyn ClinicalHostOps,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        age_years: f64,
        age_steps_now_or_ts1: SimTime,
        pg_state: EpisodeState,
        latest_episode_time: SimTime,
    ) -> Result<CmDtOut, ClinicalError> {
        match self {
            Self::Multiple(children) => {
                let mut result = CmDtOut::default();
                for ch in children {
                    let r2 = ch.exec(
                        ops,
                        rng,
                        wh,
                        wh_cfg,
                        clock,
                        drugs,
                        mon,
                        age_years,
                        age_steps_now_or_ts1,
                        pg_state,
                        latest_episode_time,
                    )?;
                    // CMDTMultiple::exec ORs result.treated without propagating r2.screened.
                    result.treated = result.treated || r2.treated;
                }
                Ok(result)
            }
            Self::CaseType {
                first_line,
                second_line,
            } => {
                let b = if pg_state.intersects(EpisodeState::SECOND_CASE) {
                    second_line
                } else {
                    first_line
                };
                b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::InfectionOrigin {
                imported,
                introduced,
                indigenous,
            } => {
                let b = match wh.infection_origin() {
                    InfectionOrigin::Imported => imported,
                    InfectionOrigin::Introduced => introduced,
                    InfectionOrigin::Indigenous => indigenous,
                };
                b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::Diagnostic {
                diagnostic,
                positive,
                negative,
            } => {
                let b = if wh.diagnostic_result(rng, diagnostic, clock.latest_ts0()) {
                    positive
                } else {
                    negative
                };
                let mut res = b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )?;
                res.screened = true;
                Ok(res)
            }
            Self::Uncomplicated {
                memory,
                positive,
                negative,
            } => {
                let cond = ((pg_state.intersects(EpisodeState::SICK)
                    && !pg_state.intersects(EpisodeState::COMPLICATED))
                    || pg_state.intersects(EpisodeState::MALARIA))
                    && latest_episode_time.saturating_add(*memory) >= clock.now_or_ts0();
                let b = if cond { positive } else { negative };
                b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::Severe { positive, negative } => {
                let b = if pg_state.intersects(EpisodeState::COMPLICATED) {
                    positive
                } else {
                    negative
                };
                b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::Cohort {
                component,
                positive,
                negative,
            } => {
                let b = if ops.is_in_sub_pop(*component) {
                    positive
                } else {
                    negative
                };
                b.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::Random { branches } => {
                let u = rng.uniform_01();
                let idx = branches
                    .partition_point(|&(cum_p, _)| cum_p <= u)
                    .min(branches.len() - 1);
                branches[idx].1.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::Age { branches } => {
                let idx = branches.partition_point(|&(ub, _)| ub <= age_years);
                if idx >= branches.len() {
                    return Err(ClinicalError::Numerical(
                        "bad age-based decision tree switch".into(),
                    ));
                }
                branches[idx].1.exec(
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_steps_now_or_ts1,
                    pg_state,
                    latest_episode_time,
                )
            }
            Self::NoTreatment => Ok(CmDtOut::default()),
            Self::TreatFailure => Ok(CmDtOut {
                treated: true,
                screened: false,
            }),
            Self::Report(out_ids) => {
                let host = ops.host_mon_ctx();
                for &oid in out_ids {
                    mon.record_host_event(Measure::NCmdtReport, host, 1.0, Some(oid));
                }
                Ok(CmDtOut::default())
            }
            Self::TreatPkPd(list) => {
                for t in list {
                    wh.treat_pkpd(wh_cfg, drugs, t.schedule, t.dosage, age_years, 0.0)?;
                }
                Ok(CmDtOut {
                    treated: true,
                    screened: false,
                })
            }
            Self::TreatSimple(list) => {
                let host = ops.host_mon_ctx();
                let mut bs = false;
                for &(dl, db) in list {
                    bs = wh.treat_simple(rng, wh_cfg, clock, mon, &host, dl, db)?;
                }
                Ok(CmDtOut {
                    treated: bs,
                    screened: false,
                })
            }
            Self::Deploy(components) => {
                ops.deploy_components(
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_steps_now_or_ts1,
                    DeployMethod::Treat,
                    components,
                )?;
                Ok(CmDtOut::default())
            }
        }
    }
}
