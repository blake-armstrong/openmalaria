//! Shared `HumanDeploymentBase` and age-targeted `ContinuousHumanDeployment` (`model/interventions/Deployments.h`).

use om_core::{SIM_FUTURE, SimClock, SimTime, in_years};
use om_monitoring::{CohortRegistry, ComponentId, DeployMethod, MonitoringState};
use om_pkpd::DrugRegistry;
use om_schema::interventions_human::{ContinuousDeploy, DeploymentBase};
use om_transmission::PerHostConfig;
use om_within_host::{VaccineLimits, VaccineRegistry, WithinHostConfig};
use serde::{Deserialize, Serialize};

use crate::bridge::IntervExecCtx;
use crate::components::{HumanComponentDef, HumanIntervention};
use crate::error::IntervError;
use crate::host::{IntervHost, RemoveAtIds};

/// Shared human deployment parameters (`OM::interventions::HumanDeploymentBase`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct HumanDeploymentBase {
    pub copula: bool,
    pub coverage: f64,
    pub coverage_corr: f64,
    pub coverage_var: f64,
    pub vacc_limits: VaccineLimits,
    pub sub_pop: ComponentId,
    pub complement: bool,
    pub intervention: HumanIntervention,
}

impl HumanDeploymentBase {
    /// Parses `DeploymentBase` attributes (`Deployments.h:162-192`).
    pub fn from_schema(
        base: &DeploymentBase,
        intervention: HumanIntervention,
        sub_pop: ComponentId,
        complement: bool,
    ) -> Result<Self, IntervError> {
        if !(0.0..=1.0).contains(&base.coverage) {
            return Err(IntervError::Scenario(
                "intervention deployment coverage must be in range [0,1]".into(),
            ));
        }
        let mut copula = false;
        let mut coverage_corr = 0.0;
        let mut coverage_var = 0.0;
        if base.coverage_corr.is_some() || base.coverage_var.is_some() {
            let (Some(corr), Some(var)) = (base.coverage_corr, base.coverage_var) else {
                return Err(IntervError::Scenario(
                    "[Gaussian copula]: both coverageCorr and coverageVar must be present".into(),
                ));
            };
            if var < 0.0 {
                return Err(IntervError::Scenario(
                    "[Gaussian copula]: negative variance is not allowed".into(),
                ));
            }
            if var > 0.0 {
                coverage_corr = corr;
                coverage_var = var;
                copula = true;
            }
        }

        let mut vacc_limits = VaccineLimits::default();
        if let Some(v) = base.vacc_min_prev_doses {
            if v < 0 {
                return Err(IntervError::Scenario("vaccMinPrevDoses: min value is 0".into()));
            }
            vacc_limits.min_prev_doses = v as u32;
        }
        if let Some(v) = base.vacc_max_cum_doses {
            if v < 0 {
                return Err(IntervError::Scenario("vaccMaxCumDoses: min value is 0".into()));
            }
            vacc_limits.max_cum_doses = v as u32;
        }

        Ok(Self {
            copula,
            coverage: base.coverage,
            coverage_corr,
            coverage_var,
            vacc_limits,
            sub_pop,
            complement,
            intervention,
        })
    }

    /// Formats `sub_pop` for `--print-interventions`.
    #[must_use]
    pub fn sub_pop_label(&self) -> String {
        if self.sub_pop == ComponentId::WHOLE_POP {
            "whole".to_owned()
        } else {
            self.sub_pop.0.to_string()
        }
    }
}

/// Age-targeted continuous deployment (`ContinuousHumanDeployment`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ContinuousHumanDeployment {
    pub base: HumanDeploymentBase,
    pub begin: SimTime,
    pub end: SimTime,
    pub deploy_age: SimTime,
    pub min_availability: usize,
    pub max_availability: usize,
}

impl ContinuousHumanDeployment {
    /// Constructs a `ContinuousHumanDeployment` (`Deployments.h:615-649`).
    pub fn from_schema(
        clock: &SimClock,
        begin: SimTime,
        end: SimTime,
        elt: &ContinuousDeploy,
        intervention: HumanIntervention,
        sub_pop: ComponentId,
        complement: bool,
    ) -> Result<Self, IntervError> {
        let base = HumanDeploymentBase::from_schema(&elt.base, intervention, sub_pop, complement)?;
        if begin < clock.start_date() || end < begin {
            return Err(IntervError::Scenario(
                "continuous intervention must have startDate <= begin <= end".into(),
            ));
        }
        let deploy_age = clock.from_years_n(elt.target_age_yrs);
        if deploy_age <= 0 {
            return Err(IntervError::Scenario(format!(
                "continuous intervention with target age {} years corresponds to time step {}; must be at least 1.",
                elt.target_age_yrs,
                clock.in_steps(deploy_age)
            )));
        }
        if deploy_age > clock.max_human_age() {
            return Err(IntervError::Scenario(format!(
                "continuous intervention must have target age no greater than {}",
                in_years(clock.max_human_age())
            )));
        }
        let min_avail = elt.base.min_availability.unwrap_or(0);
        let max_avail = elt.base.max_availability.unwrap_or(100);
        if min_avail < 0 || max_avail < min_avail || max_avail > 100 {
            return Err(IntervError::Scenario(
                "timed intervention must have 0 <= minAvailability <= maxAvailability <= 100"
                    .into(),
            ));
        }
        Ok(Self {
            base,
            begin,
            end,
            deploy_age,
            min_availability: min_avail as usize,
            max_availability: max_avail as usize,
        })
    }

    /// Evaluates age/date/sub-pop/coverage filters (`ContinuousHumanDeployment::filterAndDeploy`).
    /// Returns `Ok(false)` iff `deploy_age > host.age(now)`.
    #[allow(clippy::too_many_arguments)]
    pub fn filter_and_deploy(
        &self,
        host: &mut IntervHost<'_>,
        components: &[HumanComponentDef],
        cohorts: &CohortRegistry,
        remove_at: &RemoveAtIds,
        per_host_cfg: &mut PerHostConfig,
        vaccine_reg: &VaccineRegistry,
        n_genotypes: usize,
        clock: &SimClock,
        wh_cfg: &WithinHostConfig,
        drugs: &DrugRegistry,
        mon: &mut MonitoringState,
    ) -> Result<bool, IntervError> {
        let age = host.core.age(clock.now());
        if self.deploy_age > age {
            return Ok(false);
        }
        if self.deploy_age == age {
            let n_sp = per_host_cfg.species_params.len();
            let availability: f64 = host.core.per_host.anoph_ento_availability_raw[..n_sp]
                .iter()
                .sum();
            let min_pct = per_host_cfg.ento_availability_percentile(self.min_availability);
            let max_pct = per_host_cfg.ento_availability_percentile(self.max_availability);
            if availability >= min_pct && availability <= max_pct {
                let now = clock.interv_date();
                if self.begin <= now
                    && now < self.end
                    && (self.base.sub_pop == ComponentId::WHOLE_POP
                        || (host.core.is_in_sub_pop(clock, self.base.sub_pop)
                            != self.base.complement))
                    && host.rng.uniform_01() < self.base.coverage
                {
                    let exec_ctx = IntervExecCtx {
                        components,
                        cohorts,
                        remove_at,
                        per_host_cfg,
                        vaccine_reg,
                        n_genotypes,
                    };
                    self.base.intervention.deploy(
                        host,
                        &exec_ctx,
                        clock,
                        wh_cfg,
                        drugs,
                        mon,
                        DeployMethod::Cts,
                        self.base.vacc_limits,
                    )?;
                }
            }
        }
        Ok(true)
    }

    /// Formats details for `--print-interventions`.
    #[must_use]
    pub fn format_details(&self) -> String {
        let end_str = if self.end == SIM_FUTURE {
            "(none)".to_owned()
        } else {
            self.end.to_string()
        };
        format!(
            "Human:\n\tbegin: {}\tend: {end_str}\tdeployAge: {}y\tsubpop: {}\tcomplement: {}\tcoverage: {}\t{}",
            self.begin,
            in_years(self.deploy_age),
            self.base.sub_pop_label(),
            u8::from(self.base.complement),
            self.base.coverage,
            self.base.intervention.format_ids()
        )
    }
}
