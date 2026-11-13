//! Timed mass, cumulative, Gaussian-copula, and vector/system deployments (`model/interventions/Deployments.h`).

use om_core::{SIM_FUTURE, SimClock, SimTime};
use om_monitoring::{CohortRegistry, ComponentId, DeployMethod, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::cdf::{beta_pinv, ugaussian_p, ugaussian_pinv};
use om_schema::entomology::NonVectorSpec;
use om_schema::health_system::HealthSystemSpec;
use om_schema::interventions::AddNonHumanAnoph;
use om_schema::interventions_human::MassDeploy;
use om_transmission::PerHostConfig;
use om_within_host::{VaccineRegistry, WithinHostConfig};
use serde::{Deserialize, Serialize};

use crate::bridge::IntervExecCtx;
use crate::components::{HumanComponentDef, HumanIntervention};
use crate::deployments::HumanDeploymentBase;
use crate::error::IntervError;
use crate::host::{IntervHost, RemoveAtIds};

/// Timed mass human deployment (standard or `<cumulativeCoverage>`, `Deployments.h:209-396`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct TimedHumanDeployment {
    pub base: HumanDeploymentBase,
    pub min_age: SimTime,
    pub max_age: SimTime,
    pub min_availability: usize,
    pub max_availability: usize,
    pub cumulative_cov_id: Option<ComponentId>,
}

impl TimedHumanDeployment {
    /// Parses `<timed><deploy>` attributes (`TimedHumanDeployment` / `TimedCumulativeHumanDeployment`).
    pub fn from_schema(
        clock: &SimClock,
        mass: &MassDeploy,
        intervention: HumanIntervention,
        sub_pop: ComponentId,
        complement: bool,
        cumulative_cov_id: Option<ComponentId>,
    ) -> Result<Self, IntervError> {
        let base = HumanDeploymentBase::from_schema(&mass.base, intervention, sub_pop, complement)?;
        let min_age = clock.from_years_n(mass.min_age);
        let max_age = mass.max_age.map_or(SIM_FUTURE, |y| clock.from_years_n(y));
        if min_age < 0 || max_age < min_age {
            return Err(IntervError::Scenario(
                "timed intervention must have 0 <= minAge <= maxAge".into(),
            ));
        }
        let min_avail = mass.base.min_availability.unwrap_or(0);
        let max_avail = mass.base.max_availability.unwrap_or(100);
        if min_avail < 0 || max_avail < min_avail || max_avail > 100 {
            return Err(IntervError::Scenario(
                "timed intervention must have 0 <= minAvailability <= maxAvailability <= 100"
                    .into(),
            ));
        }
        Ok(Self {
            base,
            min_age,
            max_age,
            min_availability: min_avail as usize,
            max_availability: max_avail as usize,
            cumulative_cov_id,
        })
    }

    /// Deploys across `hosts` in either standard (with optional Gaussian copula) or cumulative mode.
    #[allow(clippy::too_many_arguments)]
    pub fn deploy<'b>(
        &self,
        hosts: &mut [IntervHost<'b>],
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
    ) -> Result<(), IntervError> {
        let min_pct = per_host_cfg.ento_availability_percentile(self.min_availability);
        let max_pct = per_host_cfg.ento_availability_percentile(self.max_availability);
        let n_sp = per_host_cfg.species_params.len();
        let exec_ctx = IntervExecCtx {
            components,
            cohorts,
            remove_at,
            per_host_cfg,
            vaccine_reg,
            n_genotypes,
        };

        if let Some(cum_id) = self.cumulative_cov_id {
            let mut unprotected_indices = Vec::new();
            let mut total = 0usize;
            for (idx, host) in hosts.iter().enumerate() {
                let age = host.core.age(clock.now());
                if age >= self.min_age && age < self.max_age {
                    let avail: f64 = host.core.per_host.anoph_ento_availability[..n_sp]
                        .iter()
                        .sum();
                    if avail >= min_pct
                        && avail <= max_pct
                        && (self.base.sub_pop == ComponentId::WHOLE_POP
                            || (host.core.is_in_sub_pop(clock, self.base.sub_pop)
                                != self.base.complement))
                    {
                        total += 1;
                        if !host.core.is_in_sub_pop(clock, cum_id) {
                            unprotected_indices.push(idx);
                        }
                    }
                }
            }
            if total == 0 {
                return Ok(());
            }
            let prop_protected = (total - unprotected_indices.len()) as f64 / (total as f64);
            if prop_protected < self.base.coverage {
                let add_cov = (self.base.coverage - prop_protected) / (1.0 - prop_protected);
                for idx in unprotected_indices {
                    let host = &mut hosts[idx];
                    if host.rng.uniform_01() < add_cov {
                        self.base.intervention.deploy(
                            host,
                            &exec_ctx,
                            clock,
                            wh_cfg,
                            drugs,
                            mon,
                            DeployMethod::Timed,
                            self.base.vacc_limits,
                        )?;
                    }
                }
            }
            return Ok(());
        }

        for host in hosts {
            let age = host.core.age(clock.now());
            if age < self.min_age || age >= self.max_age {
                continue;
            }
            let avail: f64 = host.core.per_host.anoph_ento_availability[..n_sp]
                .iter()
                .sum();
            let mut probability = self.base.coverage;
            if self.base.copula && self.base.coverage > 0.0 {
                let m = self.base.coverage;
                let var = self.base.coverage_var;
                let alpha = ((1.0 - m) / var - 1.0 / m) * (m * m);
                let beta = alpha * (1.0 / m - 1.0);
                if n_sp != 1 {
                    return Err(IntervError::Scenario(
                        "[Gaussian copula]: only supports one mosquito species".into(),
                    ));
                }
                let ux = per_host_cfg.species_params[0]
                    .ento_availability
                    .cdf(host.core.per_host.anoph_ento_availability_raw[0]);
                if ux < 1.0 {
                    let xx = ugaussian_pinv(ux);
                    let cid = self.base.sub_pop;
                    let g = if let Some(&cached) = host.core.per_host.copula_gaussian_samples.get(&cid)
                    {
                        cached
                    } else {
                        let sample = host.rng.gauss(0.0, 1.0);
                        host.core.per_host.copula_gaussian_samples.insert(cid, sample);
                        sample
                    };
                    let corr = self.base.coverage_corr;
                    let yy = corr * xx + g * (1.0 - corr * corr).sqrt();
                    let uy = ugaussian_p(yy);
                    if alpha < 0.0 || beta < 0.0 {
                        return Err(IntervError::Scenario(
                            "[Gaussian copula]: resulting alpha and beta parameters must be positive"
                                .into(),
                        ));
                    }
                    probability = beta_pinv(uy, alpha, beta);
                } else {
                    probability = host.rng.beta(alpha, beta);
                }
            }

            if avail >= min_pct
                && avail <= max_pct
                && (self.base.sub_pop == ComponentId::WHOLE_POP
                    || (host.core.is_in_sub_pop(clock, self.base.sub_pop)
                        != self.base.complement))
                && host.rng.bernoulli(probability)
            {
                self.base.intervention.deploy(
                    host,
                    &exec_ctx,
                    clock,
                    wh_cfg,
                    drugs,
                    mon,
                    DeployMethod::Timed,
                    self.base.vacc_limits,
                )?;
            }
        }
        Ok(())
    }
}

/// Polymorphic timed deployment payload (`OM::interventions::TimedDeployment` hierarchy).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum TimedDeploymentKind {
    Human(Box<TimedHumanDeployment>),
    ChangeHs(Box<HealthSystemSpec>),
    ChangeEir(Box<NonVectorSpec>),
    UninfectVectors,
    VectorPop {
        instance: usize,
    },
    VectorTrap {
        instance: usize,
        ratio: f64,
        lifespan: SimTime,
    },
    AddNonHumanHosts {
        name: String,
        lifespan: SimTime,
        species: Vec<AddNonHumanAnoph>,
    },
    ModifyNonHumanHosts {
        name: String,
        instance: usize,
    },
    Dummy,
}

/// Single timed deployment scheduled at `date` (`TimedDeployment`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct TimedDeployment {
    pub date: SimTime,
    pub kind: TimedDeploymentKind,
}

impl TimedDeployment {
    /// Validates `date >= clock.start_date()` (`TimedDeployment` constructor).
    pub fn new(clock: &SimClock, date: SimTime, kind: TimedDeploymentKind) -> Result<Self, IntervError> {
        if date < clock.start_date() {
            return Err(IntervError::Scenario(
                "timed intervention deployment: may not be negative".into(),
            ));
        }
        Ok(Self { date, kind })
    }
}
