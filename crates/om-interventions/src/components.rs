//! Human intervention components and canonical sort order
//! (`model/interventions/Interfaces.h`, `model/interventions/HumanInterventionComponents.h`).

use om_clinical::CmDecisionTree;
use om_core::{SimClock, SimTime, in_years};
use om_monitoring::{ComponentId, DeployMethod, Measure, MonitoringState};
use om_pkpd::DrugRegistry;
use om_schema::interventions_human::DeployCondition;
use om_within_host::{Diagnostic, VaccineKind, VaccineLimits, WithinHostConfig};
use serde::{Deserialize, Serialize};

use crate::bridge::{IntervClinicalBridge, IntervExecCtx, deploy_component_slice};
use crate::error::IntervError;
use crate::host::IntervHost;

/// Canonical execution sort key within a [`HumanIntervention`] (`OM::interventions::Component::Type`).
#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
pub enum ComponentType {
    RecruitOnly = 0,
    Screen = 1,
    TreatSimple = 2,
    TreatPkPd = 3,
    CmDt = 4,
    Pev = 5,
    Bsv = 6,
    Tbv = 7,
    Ipt = 8,
    Itn = 9,
    Irs = 10,
    Gvi = 11,
    ClearImmunity = 12,
}

/// Vector intervention reporting flavour for [`HumanComponentAction::Vector`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum VectorIntervKind {
    Itn,
    Irs,
    Gvi,
}

/// Bundled human intervention list with optional dynamic threshold `<condition>` gates (`HumanIntervention`).
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct HumanIntervention {
    /// Component IDs stably sorted by [`ComponentType`].
    pub components: Vec<ComponentId>,
    /// Condition indices inside [`MonitoringState`].
    pub conditions: Vec<usize>,
}

impl HumanIntervention {
    /// Resolves and stably sorts `comp_names` by [`ComponentType`], registering `conds` on `mon`.
    pub fn from_schema<F>(
        comp_names: &[String],
        conds: &[DeployCondition],
        mon: &mut MonitoringState,
        mut resolve: F,
    ) -> Result<Self, IntervError>
    where
        F: FnMut(&str) -> Result<(ComponentId, ComponentType), IntervError>,
    {
        let mut pairs = Vec::with_capacity(comp_names.len());
        for name in comp_names {
            pairs.push(resolve(name)?);
        }
        pairs.sort_by_key(|&(_, ty)| ty);
        let components = pairs.into_iter().map(|(id, _)| id).collect();

        let mut conditions = Vec::with_capacity(conds.len());
        for cond in conds {
            let min = cond.min_value.unwrap_or(f64::NEG_INFINITY);
            let max = cond.max_value.unwrap_or(f64::INFINITY);
            conditions.push(mon.setup_condition(&cond.measure, min, max, cond.initial_state)?);
        }
        Ok(Self {
            components,
            conditions,
        })
    }

    /// Deploys all components in canonical order if all `<condition>`s pass (`HumanIntervention::deploy`).
    #[allow(clippy::too_many_arguments)]
    pub fn deploy(
        &self,
        host: &mut IntervHost<'_>,
        ctx: &IntervExecCtx<'_>,
        clock: &SimClock,
        wh_cfg: &WithinHostConfig,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        method: DeployMethod,
        vacc_limits: VaccineLimits,
    ) -> Result<(), IntervError> {
        for &ck in &self.conditions {
            if !mon.check_condition(ck) {
                return Ok(());
            }
        }
        deploy_component_slice(
            &self.components,
            host,
            ctx,
            clock,
            wh_cfg,
            drugs,
            mon,
            method,
            vacc_limits,
        )
    }

    /// Formats `id1, id2` for `--print-interventions`.
    #[must_use]
    pub fn format_ids(&self) -> String {
        self.components
            .iter()
            .map(|c| c.0.to_string())
            .collect::<Vec<_>>()
            .join(", ")
    }
}

/// Concrete action executed by a [`HumanComponentDef`].
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum HumanComponentAction {
    RecruitmentOnly,
    Screen {
        diagnostic: Diagnostic,
        positive: HumanIntervention,
        negative: HumanIntervention,
    },
    TreatSimple {
        time_liver: SimTime,
        time_blood: SimTime,
    },
    TreatPkPd {
        schedule: usize,
        dosage: usize,
        delay_d: f64,
    },
    DecisionTree(CmDecisionTree),
    Vaccine(VaccineKind),
    Vector(VectorIntervKind),
    ClearImmunity,
}

/// Compiled `<human><component>` definition (`HumanInterventionComponent`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct HumanComponentDef {
    pub id: ComponentId,
    pub xml_id: String,
    pub comp_type: ComponentType,
    pub expire_after: SimTime,
    pub action: HumanComponentAction,
}

impl HumanComponentDef {
    /// Executes the component action (`HumanInterventionComponent::deploy`).
    #[allow(clippy::too_many_arguments)]
    pub fn deploy(
        &self,
        host: &mut IntervHost<'_>,
        ctx: &IntervExecCtx<'_>,
        clock: &SimClock,
        wh_cfg: &WithinHostConfig,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        method: DeployMethod,
        vacc_limits: VaccineLimits,
    ) -> Result<(), IntervError> {
        let mon_ctx = host.core.host_mon_ctx();
        match &self.action {
            HumanComponentAction::RecruitmentOnly => {
                mon.record_deploy(
                    Measure::NMassRecruitOnly,
                    Measure::NCtsRecruitOnly,
                    mon_ctx,
                    method,
                    1.0,
                );
            }
            HumanComponentAction::Screen {
                diagnostic,
                positive,
                negative,
            } => {
                mon.record_deploy(
                    Measure::NMassScreenings,
                    Measure::NCtsScreenings,
                    mon_ctx,
                    method,
                    1.0,
                );
                let branch = if host
                    .within_host
                    .diagnostic_result(host.rng, diagnostic, clock.latest_ts0())
                {
                    positive
                } else {
                    negative
                };
                branch.deploy(host, ctx, clock, wh_cfg, drugs, mon, method, vacc_limits)?;
            }
            HumanComponentAction::TreatSimple {
                time_liver,
                time_blood,
            } => {
                mon.record_deploy(Measure::NMdas, Measure::NCtsMda, mon_ctx, method, 1.0);
                host.within_host.treat_simple(
                    host.rng,
                    wh_cfg,
                    clock,
                    mon,
                    &mon_ctx,
                    *time_liver,
                    *time_blood,
                )?;
            }
            HumanComponentAction::TreatPkPd {
                schedule,
                dosage,
                delay_d,
            } => {
                mon.record_deploy(Measure::NMdas, Measure::NCtsMda, mon_ctx, method, 1.0);
                let age_yrs = in_years(host.core.age(clock.now_or_ts1()));
                host.within_host
                    .treat_pkpd(wh_cfg, drugs, *schedule, *dosage, age_yrs, *delay_d)?;
            }
            HumanComponentAction::DecisionTree(tree) => {
                let age_steps = host.core.age(clock.now_or_ts1());
                let age_yrs = in_years(age_steps);
                let pg_state = host.core.clinical.latest_state;
                let latest_ep_time = host.core.clinical.latest_report.time;
                let mut bridge = IntervClinicalBridge {
                    core: &mut host.core,
                    ctx,
                    clock,
                };
                let out = tree.exec(
                    &mut bridge,
                    host.rng,
                    host.within_host,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_yrs,
                    age_steps,
                    pg_state,
                    latest_ep_time,
                )?;
                let updated_ctx = bridge.core.host_mon_ctx();
                if out.treated {
                    mon.record_deploy(Measure::NMdas, Measure::NCtsMda, updated_ctx, method, 1.0);
                }
                if out.screened {
                    mon.record_deploy(
                        Measure::NMassScreenings,
                        Measure::NCtsScreenings,
                        updated_ctx,
                        method,
                        1.0,
                    );
                }
            }
            HumanComponentAction::Vaccine(_) => {
                let administered = host.core.vaccine.possibly_vaccinate(
                    host.rng,
                    ctx.vaccine_reg,
                    self.id,
                    vacc_limits,
                    ctx.n_genotypes,
                    clock.now_or_ts1(),
                );
                if administered && ctx.vaccine_reg.report_component() == self.id {
                    mon.record_deploy(
                        Measure::NMassVaccinations,
                        Measure::NEpiVaccinations,
                        mon_ctx,
                        method,
                        1.0,
                    );
                }
                if method == DeployMethod::Treat {
                    mon.record_host_event(Measure::NTreatDeployments, mon_ctx, 1.0, None);
                }
            }
            HumanComponentAction::Vector(vkind) => {
                let vcfg = ctx.per_host_cfg.vector_interv(self.id).ok_or_else(|| {
                    IntervError::Scenario(format!("missing vector config for {:?}", self.id))
                })?;
                host.core.per_host.deploy_component(host.rng, clock, vcfg);
                let (m_mass, m_cts) = match vkind {
                    VectorIntervKind::Itn => (Measure::NMassItns, Measure::NEpiItns),
                    VectorIntervKind::Irs => (Measure::NMassIrs, Measure::NCtsIrs),
                    VectorIntervKind::Gvi => (Measure::NMassGvi, Measure::NCtsGvi),
                };
                mon.record_deploy(m_mass, m_cts, mon_ctx, method, 1.0);
            }
            HumanComponentAction::ClearImmunity => {
                host.within_host.clear_immunity()?;
            }
        }
        Ok(())
    }

    /// Formats component details matching `--print-interventions`.
    #[must_use]
    pub fn format_details(&self) -> String {
        let label = match &self.action {
            HumanComponentAction::RecruitmentOnly => "Recruit only",
            HumanComponentAction::Screen { .. } => "Screen",
            HumanComponentAction::TreatSimple { .. } => "treatSimple",
            HumanComponentAction::TreatPkPd { .. } => "treatPKPD",
            HumanComponentAction::DecisionTree(_) => "Decision tree",
            HumanComponentAction::Vaccine(VaccineKind::Pev) => "PEV",
            HumanComponentAction::Vaccine(VaccineKind::Bsv) => "BSV",
            HumanComponentAction::Vaccine(VaccineKind::Tbv) => "TBV",
            HumanComponentAction::Vector(VectorIntervKind::Itn) => "ITN",
            HumanComponentAction::Vector(VectorIntervKind::Irs) => "IRS",
            HumanComponentAction::Vector(VectorIntervKind::Gvi) => "GVI",
            HumanComponentAction::ClearImmunity => "clear immunity",
        };
        format!("{}\t{label}", self.id.0)
    }
}
