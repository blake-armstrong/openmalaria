//! Triggered deployments and simple treatment execution (`TriggeredDeployments`, `WHInterface::treatment`).

use crate::error::{ClinicalError, ClinicalHostOps, ComponentResolver};
use om_core::{SIM_FUTURE, SimClock, SimTime};
use om_monitoring::{ComponentId, DeployMethod, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::LocalRng;
use om_schema::common::TriggeredDeployGroup;
use om_schema::health_system::TreatmentOption;
use om_within_host::{SimpleTreatment, WithinHostConfig, WithinHostState};
use serde::{Deserialize, Serialize};

/// Resolves component names and stable-sorts by `Component::Type` (`HumanInterventionComponents.h:71`).
pub fn resolve_and_sort_components<'a, I>(
    names: I,
    resolve: ComponentResolver<'_>,
) -> Result<Vec<ComponentId>, ClinicalError>
where
    I: IntoIterator<Item = &'a str>,
{
    let mut pairs: Vec<(ComponentId, u8)> =
        names.into_iter().map(resolve).collect::<Result<_, _>>()?;
    pairs.sort_by_key(|&(_, rank)| rank);
    Ok(pairs.into_iter().map(|(id, _)| id).collect())
}

/// Age- and probability-gated triggered component list (`TriggeredDeployments::SubList`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct TriggeredSubList {
    pub min_age: SimTime,
    pub max_age: SimTime,
    pub coverage: f64,
    pub components: Vec<ComponentId>,
}

/// Triggered deployments attached to a `<treatmentOption>` (`OM::interventions::TriggeredDeployments`).
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct TriggeredDeployments {
    pub lists: Vec<TriggeredSubList>,
}

impl TriggeredDeployments {
    /// Resolves and validates `<deploy>` groups, stable-sorting components by `ComponentType` rank.
    pub fn from_groups(
        groups: &[TriggeredDeployGroup],
        clock: &SimClock,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        let mut lists = Vec::with_capacity(groups.len());
        for g in groups {
            let min_age = clock.from_years_n(g.min_age);
            let max_age = g.max_age.map_or(SIM_FUTURE, |a| clock.from_years_n(a));
            if min_age < 0 || max_age < min_age {
                return Err(ClinicalError::Scenario(
                    "triggered intervention must have 0 <= minAge <= maxAge".into(),
                ));
            }
            if !(0.0..=1.0).contains(&g.p) {
                return Err(ClinicalError::Scenario(
                    "triggered intervention must have 0 <= coverage <= 1".into(),
                ));
            }
            let components = if g.p <= 0.0 || min_age >= max_age {
                Vec::new()
            } else {
                resolve_and_sort_components(g.components.iter().map(String::as_str), resolve)?
            };
            lists.push(TriggeredSubList {
                min_age,
                max_age,
                coverage: g.p,
                components,
            });
        }
        Ok(Self { lists })
    }

    /// Executes triggered deployments (`TriggeredDeployments::deploy` in `HumanInterventionComponents.h:183`).
    #[allow(clippy::too_many_arguments)]
    pub fn deploy(
        &self,
        ops: &mut dyn ClinicalHostOps,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        age_steps_now_or_ts1: SimTime,
        method: DeployMethod,
    ) -> Result<(), ClinicalError> {
        for sub in &self.lists {
            if age_steps_now_or_ts1 >= sub.min_age
                && age_steps_now_or_ts1 < sub.max_age
                && (sub.coverage >= 1.0 || rng.bernoulli(sub.coverage))
            {
                ops.deploy_components(
                    rng,
                    wh,
                    wh_cfg,
                    clock,
                    drugs,
                    mon,
                    age_steps_now_or_ts1,
                    method,
                    &sub.components,
                )?;
            }
        }
        Ok(())
    }
}

/// Compiled `<treatmentOption>` combining simple stage clearance and triggered component deployments.
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct ResolvedSimpleTreatment {
    pub time_liver: SimTime,
    pub time_blood: SimTime,
    pub triggered: TriggeredDeployments,
}

impl ResolvedSimpleTreatment {
    /// Parses a `<treatmentOption>` and resolves its triggered component deployments.
    pub fn from_option(
        opt: &TreatmentOption,
        clock: &SimClock,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        let base = SimpleTreatment::from_option(opt, clock)?;
        let triggered = TriggeredDeployments::from_groups(&base.deployments, clock, resolve)?;
        Ok(Self {
            time_liver: base.time_liver,
            time_blood: base.time_blood,
            triggered,
        })
    }

    /// Executes `treatSimple` followed by `TriggeredDeployments::deploy(..., DeployMethod::Treat)`
    /// (`WHFalciparum::treatment` / `WHVivax::treatment`).
    #[allow(clippy::too_many_arguments)]
    pub fn apply(
        &self,
        ops: &mut dyn ClinicalHostOps,
        rng: &mut LocalRng,
        wh: &mut WithinHostState,
        wh_cfg: &WithinHostConfig,
        clock: &SimClock,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
        age_steps_now_or_ts1: SimTime,
    ) -> Result<(), ClinicalError> {
        let host = ops.host_mon_ctx();
        wh.treat_simple(rng, wh_cfg, clock, mon, &host, self.time_liver, self.time_blood)?;
        self.triggered.deploy(
            ops,
            rng,
            wh,
            wh_cfg,
            clock,
            drugs,
            mon,
            age_steps_now_or_ts1,
            DeployMethod::Treat,
        )
    }
}
