//! Error types and host-operations callback trait for `om-clinical`.

use crate::episode::Episode;
use om_core::SimClock;
use om_monitoring::{ComponentId, DeployMethod, HostMonCtx, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_within_host::{WithinHostConfig, WithinHostState};
use thiserror::Error;

/// Errors returned by clinical model configuration and execution.
#[derive(Debug, Error)]
pub enum ClinicalError {
    /// Core utility, unit-parsing, or interpolation error.
    #[error(transparent)]
    Core(#[from] om_core::CoreError),

    /// Within-host model error.
    #[error(transparent)]
    WithinHost(#[from] om_within_host::WithinHostError),

    /// Monitoring configuration error.
    #[error(transparent)]
    Monitoring(#[from] om_monitoring::MonError),

    /// PK/PD pharmacology error.
    #[error(transparent)]
    PkPd(#[from] om_pkpd::PkPdError),

    /// XML scenario validation error.
    #[error("scenario error: {0}")]
    Scenario(String),

    /// Numerical or decision-tree domain error.
    #[error("numerical error: {0}")]
    Numerical(String),
}

/// Resolves an XML component name to `(ComponentId, component_type_sort_rank)`.
pub type ComponentResolver<'a> = &'a dyn Fn(&str) -> Result<(ComponentId, u8), ClinicalError>;

/// Default component resolver that rejects unknown component IDs when no interventions are registered.
pub fn empty_component_resolver(name: &str) -> Result<(ComponentId, u8), ClinicalError> {
    Err(ClinicalError::Scenario(format!(
        "unable to find an intervention component with id \"{name}\" (wrong name, no definition or used before definition?)"
    )))
}

/// Per-human intervention and transmission side effects invoked synchronously during clinical updates.
///
/// Allows `om-clinical` to trigger human intervention component deployments (`CMDTDeploy` and
/// `TriggeredDeployments`) in exact C++ RNG draw order without introducing a cyclic dependency on
/// `om-interventions`.
pub trait ClinicalHostOps {
    /// Returns `true` if this human is currently an active member of `component` (`Human::isInSubPop`).
    fn is_in_sub_pop(&self, component: ComponentId) -> bool;

    /// Deploys pre-sorted `components` to this human (`HumanIntervention::deploy` with `VaccineLimits::default()`).
    #[allow(clippy::too_many_arguments)]
    fn deploy_components(
        &mut self,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        age_steps_now_or_ts1: i32,
        method: DeployMethod,
        components: &[ComponentId],
    ) -> Result<HostMonCtx, ClinicalError>;

    /// Returns the human's current `HostMonCtx` (`age_group`, `cohort_set`).
    fn host_mon_ctx(&self) -> HostMonCtx;

    /// Sets `perHostTransmission.outsideTransmission` during hospitalisation (`ClinicalEventScheduler`).
    fn set_outside_transmission(&mut self, outside: bool);

    /// Removes sub-populations configured with `onFirstBout` or `onFirstTreatment` (`Human::removeFirstEvent`).
    fn remove_first_event(
        &mut self,
        latest_report: &mut Episode,
        reason: SubPopRemoveKind,
        mon: &mut MonitoringState,
    );
}

/// No-op [`ClinicalHostOps`] implementation for standalone clinical unit tests.
#[derive(Clone, Copy, Debug, Default)]
pub struct NoopClinicalHostOps {
    pub host: HostMonCtx,
    pub outside_transmission: bool,
}

impl ClinicalHostOps for NoopClinicalHostOps {
    fn is_in_sub_pop(&self, _component: ComponentId) -> bool {
        false
    }

    fn deploy_components(
        &mut self,
        _rng: &mut LocalRng,
        _wh: &mut WithinHostState,
        _wh_cfg: &WithinHostConfig,
        _clock: &SimClock,
        _drugs: &DrugRegistry,
        _mon: &mut MonitoringState,
        _age_steps_now_or_ts1: i32,
        _method: DeployMethod,
        _components: &[ComponentId],
    ) -> Result<HostMonCtx, ClinicalError> {
        Ok(self.host)
    }

    fn host_mon_ctx(&self) -> HostMonCtx {
        self.host
    }

    fn set_outside_transmission(&mut self, outside: bool) {
        self.outside_transmission = outside;
    }

    fn remove_first_event(
        &mut self,
        _latest_report: &mut Episode,
        _reason: SubPopRemoveKind,
        _mon: &mut MonitoringState,
    ) {
    }
}
