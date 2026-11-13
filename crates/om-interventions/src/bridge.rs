//! Execution context and [`ClinicalHostOps`] bridge (`IntervClinicalBridge`).

use om_clinical::{ClinicalError, ClinicalHostOps, Episode};
use om_core::SimClock;
use om_monitoring::{
    CohortRegistry, ComponentId, DeployMethod, HostMonCtx, MonitoringState, SubPopRemoveKind,
};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_transmission::PerHostConfig;
use om_within_host::{VaccineLimits, VaccineRegistry, WithinHostConfig, WithinHostState};

use crate::components::HumanComponentDef;
use crate::error::IntervError;
use crate::host::{IntervHost, IntervHostCore, RemoveAtIds};

/// Deploys a pre-sorted slice of [`ComponentId`]s, adding to cohort BEFORE executing `component.deploy(...)`.
#[allow(clippy::too_many_arguments)]
pub fn deploy_component_slice(
    component_ids: &[ComponentId],
    host: &mut IntervHost<'_>,
    ctx: &IntervExecCtx<'_>,
    clock: &SimClock,
    wh_cfg: &WithinHostConfig,
    drugs: &DrugRegistry,
    mon: &mut MonitoringState,
    method: DeployMethod,
    vacc_limits: VaccineLimits,
) -> Result<(), IntervError> {
    for &cid in component_ids {
        let comp = &ctx.components[cid.0 as usize];
        host.core
            .add_to_cohort(clock, ctx.cohorts, comp.id, comp.expire_after);
        comp.deploy(host, ctx, clock, wh_cfg, drugs, mon, method, vacc_limits)?;
    }
    Ok(())
}

/// Shared read-only registries needed during human component execution.
#[derive(Clone, Copy)]
pub struct IntervExecCtx<'a> {
    pub components: &'a [HumanComponentDef],
    pub cohorts: &'a CohortRegistry,
    pub remove_at: &'a RemoveAtIds,
    pub per_host_cfg: &'a PerHostConfig,
    pub vaccine_reg: &'a VaccineRegistry,
    pub n_genotypes: usize,
}

/// Adapter implementing [`ClinicalHostOps`] on [`IntervHostCore`] for both clinical updates and
/// intervention `DecisionTree` components.
pub struct IntervClinicalBridge<'b, 'a, 'c> {
    pub core: &'b mut IntervHostCore<'a>,
    pub ctx: &'c IntervExecCtx<'c>,
    pub clock: &'c SimClock,
}

impl ClinicalHostOps for IntervClinicalBridge<'_, '_, '_> {
    fn is_in_sub_pop(&self, component: ComponentId) -> bool {
        self.core.is_in_sub_pop(self.clock, component)
    }

    fn deploy_components(
        &mut self,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        _age_steps_now_or_ts1: i32,
        method: DeployMethod,
        components: &[ComponentId],
    ) -> Result<HostMonCtx, ClinicalError> {
        let mut host = IntervHost {
            core: IntervHostCore {
                dob: self.core.dob,
                next_cts_dist: self.core.next_cts_dist,
                age_group: self.core.age_group,
                cohort_set: self.core.cohort_set,
                sub_pop_exp: self.core.sub_pop_exp,
                vaccine: self.core.vaccine,
                per_host: self.core.per_host,
                clinical: self.core.clinical,
            },
            rng,
            within_host: wh,
        };
        deploy_component_slice(
            components,
            &mut host,
            self.ctx,
            clock,
            wh_cfg,
            drugs,
            mon,
            method,
            VaccineLimits::default(),
        )
        .map_err(|e| ClinicalError::Scenario(e.to_string()))?;
        Ok(self.core.host_mon_ctx())
    }

    fn host_mon_ctx(&self) -> HostMonCtx {
        self.core.host_mon_ctx()
    }

    fn set_outside_transmission(&mut self, outside: bool) {
        self.core.per_host.outside_transmission = outside;
    }

    fn remove_first_event(
        &mut self,
        latest_report: &mut Episode,
        reason: SubPopRemoveKind,
        mon: &mut MonitoringState,
    ) {
        self.core
            .remove_first_event_episode(latest_report, self.clock, self.ctx.remove_at, reason, mon);
    }
}
