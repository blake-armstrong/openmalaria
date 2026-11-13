//! Unified `ClinicalConfig` and per-human `ClinicalState` (`ClinicalModel.cpp`).

use crate::cm_5day::run_cm_5day_update;
use crate::episode::{Episode, EpisodeState, doomed};
use crate::error::{ClinicalError, ClinicalHostOps, ComponentResolver};
use crate::es_state::EventSchedulerState;
use crate::event_scheduler::EventSchedulerConfig;
use crate::immediate_outcomes::{DecisionTree5DayConfig, ImmediateOutcomesConfig};
use crate::mortality::{InfantMortality, NeonatalMortality};
use om_core::unit_parse::{DefaultUnit, read_short_duration};
use om_core::{
    AgeGroupInterpolator, ModelOptions, OptionCode, Parameter, Parameters, SIM_NEVER, SimClock,
    SimTime,
};
use om_monitoring::{Measure, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_schema::Scenario;
use om_schema::health_system::{HealthSystemSpec, HealthSystemVariant};
use om_within_host::{
    DiagnosticRegistry, WithinHostConfig, WithinHostState, age_interp_from_schema,
};
use serde::{Deserialize, Serialize};

/// Active clinical case-management backend configuration.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum ClinicalVariantConfig {
    ImmediateOutcomes(Box<ImmediateOutcomesConfig>),
    DecisionTree5Day(Box<DecisionTree5DayConfig>),
    EventScheduler(Box<EventSchedulerConfig>),
}

/// Scenario-level clinical model configuration (`ClinicalModel::init` + `setHS`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ClinicalConfig {
    pub hs_memory: SimTime,
    pub indirect_mort_bugfix: bool,
    pub health_system_memory_fix: bool,
    pub odds_ratio_threshold: f64,
    pub case_fatality_rate: AgeGroupInterpolator,
    pub p_sequelae_inpatient: AgeGroupInterpolator,
    pub variant: ClinicalVariantConfig,
}

impl ClinicalConfig {
    /// Initializes `ClinicalConfig` from `<model><clinical>` and `<healthSystem>`.
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        scenario: &Scenario,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        let clinical = &scenario.model.clinical;
        let indirect_mort_bugfix = options.get(OptionCode::IndirectMortalityFix);
        let health_system_memory_fix = options.get(OptionCode::HealthSystemMemoryFix);
        let hs_memory =
            read_short_duration(clock, &clinical.health_system_memory, DefaultUnit::Steps)
                .map_err(|e| {
                    ClinicalError::Scenario(format!("model/clinical/healthSystemMemory: {e}"))
                })?;
        let odds_ratio_threshold = parameters.try_get(Parameter::LogOddsRatioCfCommunity)?.exp();

        let hs = &scenario.health_system;
        let mut case_fatality_rate = age_interp_from_schema(&hs.cfr, clock, "CFR")?;
        let p_sequelae_inpatient =
            age_interp_from_schema(&hs.p_sequelae_inpatient, clock, "pSequelaeInpatient")?;

        let variant = if options.get(OptionCode::ClinicalEventScheduler) {
            let HealthSystemVariant::EventScheduler(ref es) = hs.variant else {
                return Err(ClinicalError::Scenario(
                    "Expected EventScheduler section in healthSystem data (initial or intervention)"
                        .into(),
                ));
            };
            ClinicalVariantConfig::EventScheduler(Box::new(EventSchedulerConfig::from_schema(
                es,
                parameters,
                options,
                clinical,
                hs_memory,
                clock,
                diags,
                drugs,
                &mut case_fatality_rate,
                resolve,
            )?))
        } else {
            match &hs.variant {
                HealthSystemVariant::ImmediateOutcomes(io) => {
                    ClinicalVariantConfig::ImmediateOutcomes(Box::new(
                        ImmediateOutcomesConfig::from_schema(io, options, clock, resolve)?,
                    ))
                }
                HealthSystemVariant::DecisionTree5Day(dt5) => {
                    ClinicalVariantConfig::DecisionTree5Day(Box::new(
                        DecisionTree5DayConfig::from_schema(
                            dt5, options, hs_memory, clock, diags, drugs, resolve,
                        )?,
                    ))
                }
                HealthSystemVariant::EventScheduler(_) => {
                    return Err(ClinicalError::Scenario(
                        "Expected DecisionTree5Day section in healthSystem data (initial or intervention)"
                            .into(),
                    ));
                }
            }
        };

        Ok(Self {
            hs_memory,
            indirect_mort_bugfix,
            health_system_memory_fix,
            odds_ratio_threshold,
            case_fatality_rate,
            p_sequelae_inpatient,
            variant,
        })
    }

    /// Replaces `<healthSystem>` during a `changeHS` intervention (`ClinicalModel::setHS`).
    #[allow(clippy::too_many_arguments)]
    pub fn set_health_system(
        &mut self,
        hs: &HealthSystemSpec,
        options: &ModelOptions,
        clock: &SimClock,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        wh_cfg: &mut WithinHostConfig,
        resolve: ComponentResolver<'_>,
    ) -> Result<(), ClinicalError> {
        self.case_fatality_rate = age_interp_from_schema(&hs.cfr, clock, "CFR")?;
        self.p_sequelae_inpatient =
            age_interp_from_schema(&hs.p_sequelae_inpatient, clock, "pSequelaeInpatient")?;
        match (&mut self.variant, &hs.variant) {
            (ClinicalVariantConfig::EventScheduler(es_cfg), HealthSystemVariant::EventScheduler(es)) => {
                es_cfg.set_health_system(
                    es,
                    self.hs_memory,
                    clock,
                    diags,
                    drugs,
                    &mut self.case_fatality_rate,
                    resolve,
                )?;
            }
            (ClinicalVariantConfig::ImmediateOutcomes(io_cfg), HealthSystemVariant::ImmediateOutcomes(io)) => {
                **io_cfg = ImmediateOutcomesConfig::from_schema(io, options, clock, resolve)?;
                if options.get(OptionCode::VivaxSimpleModel) {
                    wh_cfg.update_vivax_hs(io.liver_stage_drug.as_ref())?;
                }
            }
            (ClinicalVariantConfig::DecisionTree5Day(dt_cfg), HealthSystemVariant::DecisionTree5Day(dt)) => {
                **dt_cfg = DecisionTree5DayConfig::from_schema(
                    dt, options, self.hs_memory, clock, diags, drugs, resolve,
                )?;
                if options.get(OptionCode::VivaxSimpleModel) {
                    wh_cfg.update_vivax_hs(dt.liver_stage_drug.as_ref())?;
                }
            }
            (ClinicalVariantConfig::EventScheduler(_), _) => {
                return Err(ClinicalError::Scenario(
                    "Expected EventScheduler section in healthSystem data (initial or intervention)".into(),
                ));
            }
            (ClinicalVariantConfig::ImmediateOutcomes(_), _) => {
                return Err(ClinicalError::Scenario(
                    "Expected ImmediateOutcomes section in healthSystem data (initial or intervention)".into(),
                ));
            }
            (ClinicalVariantConfig::DecisionTree5Day(_), _) => {
                return Err(ClinicalError::Scenario(
                    "Expected DecisionTree5Day section in healthSystem data (initial or intervention)".into(),
                ));
            }
        }
        Ok(())
    }
}

/// Per-human case-management variant state.
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub enum ClinicalVariantState {
    Cm5Day { treatment_seeking_factor: f64 },
    EventScheduler(EventSchedulerState),
}

/// Per-human clinical model state (`OM::Clinical::ClinicalModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ClinicalState {
    pub latest_report: Episode,
    pub latest_state: EpisodeState,
    pub doomed: i32,
    pub t_last_treatment: SimTime,
    pub variant: ClinicalVariantState,
}

impl ClinicalState {
    /// Creates a newborn per-human `ClinicalState` (`ClinicalModel::createClinicalModel`).
    pub fn new(cfg: &ClinicalConfig, treatment_seeking_factor: f64) -> Result<Self, ClinicalError> {
        let variant = match cfg.variant {
            ClinicalVariantConfig::EventScheduler(_) => {
                ClinicalVariantState::EventScheduler(EventSchedulerState::new(treatment_seeking_factor)?)
            }
            ClinicalVariantConfig::ImmediateOutcomes(_)
            | ClinicalVariantConfig::DecisionTree5Day(_) => ClinicalVariantState::Cm5Day {
                treatment_seeking_factor,
            },
        };
        Ok(Self {
            latest_report: Episode::new(cfg.health_system_memory_fix),
            latest_state: EpisodeState::NONE,
            doomed: doomed::NOT_DOOMED,
            t_last_treatment: SIM_NEVER,
            variant,
        })
    }

    /// Checks whether the human has reached `max_human_age` or died (`ClinicalModel::isDead`).
    #[inline]
    pub fn is_dead(&mut self, age: SimTime, max_human_age: SimTime) -> bool {
        if age >= max_human_age {
            self.doomed = doomed::DOOMED_TOO_OLD;
        }
        self.doomed > doomed::NOT_DOOMED
    }

    /// True if treated within `hs_memory` (`isExistingCase` for `onlyNewEpisode` surveys).
    #[inline]
    #[must_use]
    pub fn is_existing_case(&self, cfg: &ClinicalConfig, now: SimTime) -> bool {
        let last = match self.variant {
            ClinicalVariantState::Cm5Day { .. } => self.t_last_treatment,
            ClinicalVariantState::EventScheduler(ref es) => es.time_last_treatment,
        };
        now > last && now <= last.saturating_add(cfg.hs_memory)
    }

    /// Flushes any buffered episode report (`ClinicalModel::flushReports`).
    #[inline]
    pub fn flush_reports(&mut self, mon: &mut MonitoringState) {
        self.latest_report.flush(mon);
    }

    /// Updates indirect-mortality countdown, neonatal mortality, pathogenesis morbidity, and case management
    /// (`ClinicalModel::update` in `ClinicalModel.cpp:140`).
    #[allow(clippy::too_many_arguments)]
    pub fn update(
        &mut self,
        cfg: &ClinicalConfig,
        neonatal: &NeonatalMortality,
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
        new_born: bool,
    ) -> Result<(), ClinicalError> {
        if self.doomed < doomed::NOT_DOOMED {
            self.doomed -= clock.one_ts();
        }
        if self.doomed <= doomed::DOOMED_EXPIRED {
            mon.record_host_event(Measure::NIndDeaths, ops.host_mon_ctx(), 1.0, None);
            self.doomed = doomed::DOOMED_INDIRECT;
            return Ok(());
        }
        if new_born && neonatal.event_neonatal_mortality(rng) {
            mon.record_host_event(Measure::NIndDeaths, ops.host_mon_ctx(), 1.0, None);
            self.doomed = doomed::DOOMED_NEONATAL;
            return Ok(());
        }

        let is_doomed = self.doomed != doomed::NOT_DOOMED;
        let host = ops.host_mon_ctx();
        let pg = wh.determine_morbidity(rng, wh_cfg, mon, &host, age_years, is_doomed);
        self.latest_state = pg.state;

        match (&mut self.variant, &cfg.variant) {
            (ClinicalVariantState::Cm5Day { treatment_seeking_factor }, ClinicalVariantConfig::ImmediateOutcomes(imm)) => {
                run_cm_5day_update(
                    Some(imm),
                    None,
                    cfg.hs_memory,
                    cfg.indirect_mort_bugfix,
                    cfg.odds_ratio_threshold,
                    &cfg.case_fatality_rate,
                    &cfg.p_sequelae_inpatient,
                    *treatment_seeking_factor,
                    &mut self.latest_report,
                    &mut self.t_last_treatment,
                    &mut self.doomed,
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    diags,
                    drugs,
                    mon,
                    age_years,
                    age_ts0,
                    age_now_or_ts1,
                    pg,
                )
            }
            (ClinicalVariantState::Cm5Day { treatment_seeking_factor }, ClinicalVariantConfig::DecisionTree5Day(dt5)) => {
                run_cm_5day_update(
                    None,
                    Some(dt5),
                    cfg.hs_memory,
                    cfg.indirect_mort_bugfix,
                    cfg.odds_ratio_threshold,
                    &cfg.case_fatality_rate,
                    &cfg.p_sequelae_inpatient,
                    *treatment_seeking_factor,
                    &mut self.latest_report,
                    &mut self.t_last_treatment,
                    &mut self.doomed,
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    diags,
                    drugs,
                    mon,
                    age_years,
                    age_ts0,
                    age_now_or_ts1,
                    pg,
                )
            }
            (ClinicalVariantState::EventScheduler(es_state), ClinicalVariantConfig::EventScheduler(es_cfg)) => {
                es_state.do_clinical_update(
                    es_cfg,
                    cfg.hs_memory,
                    cfg.indirect_mort_bugfix,
                    &cfg.case_fatality_rate,
                    &cfg.p_sequelae_inpatient,
                    &mut self.latest_report,
                    &mut self.doomed,
                    ops,
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_years,
                    age_now_or_ts1,
                    pg,
                )
            }
            _ => unreachable!(),
        }
    }

    /// Updates `InfantMortality` risk and deaths for infants `< 1` year old (`updateInfantDeaths`).
    #[inline]
    pub fn update_infant_deaths(&self, infant_mortality: &mut InfantMortality, clock: &SimClock, age: SimTime) {
        if age < om_core::DAYS_IN_YEAR {
            let index = (age / clock.one_ts()) as usize;
            let is_doomed = self.doomed == doomed::DOOMED_COMPLICATED
                || self.doomed == doomed::DOOMED_NEXT_TS
                || self.doomed == doomed::DOOMED_NEONATAL;
            infant_mortality.report_risk(index, is_doomed);
        }
    }
}
