//! Instance-owned `InterventionManager` replacing process-wide static maps and queues
//! (`model/interventions/InterventionManager.h`, `model/interventions/InterventionManager.cpp`).

use std::collections::BTreeMap;

use om_clinical::{ClinicalConfig, ClinicalError};
use om_core::unit_parse::{DefaultUnit, read_date, read_short_duration};
use om_core::{ModelOptions, SIM_FUTURE, SimClock};
use om_monitoring::{CohortRegistry, ComponentId, MonError, MonitoringState};
use om_pkpd::DrugRegistry;
use om_schema::Scenario;
use om_transmission::{PerHostConfig, TransmissionModel};
use om_within_host::{
    DiagnosticRegistry, GenotypeRegistry, VaccineRegistry, WithinHostConfig,
};
use serde::{Deserialize, Serialize};

use crate::bridge::IntervExecCtx;
use crate::components::{ComponentType, HumanComponentDef};
use crate::deployments::ContinuousHumanDeployment;
use crate::error::IntervError;
use crate::host::{IntervHost, RemoveAtIds};
use crate::imported::ImportedInfections;
use crate::parse::{build_human_components, build_human_deployments, lookup_component};
use crate::parse_vector::build_vector_deployments;
use crate::timed::{TimedDeployment, TimedDeploymentKind};

/// Instance-owned manager for all human, vector, and system interventions (`OM::interventions::InterventionManager`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct InterventionManager {
    pub identifier_map: BTreeMap<String, ComponentId>,
    pub components: Vec<HumanComponentDef>,
    pub remove_at: RemoveAtIds,
    pub continuous: Vec<ContinuousHumanDeployment>,
    pub timed: Vec<TimedDeployment>,
    pub next_timed: usize,
    pub imported_infections: ImportedInfections,
}

impl InterventionManager {
    /// Initializes all components, deployments, conditions, and `<cohorts>` from `scenario`
    /// (`InterventionManager::init` + `mon::initCohorts`).
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        scenario: &Scenario,
        clock: &SimClock,
        options: &ModelOptions,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        genotypes: &GenotypeRegistry,
        per_host_cfg: &mut PerHostConfig,
        vaccine_reg: &mut VaccineRegistry,
        transmission: &mut TransmissionModel,
        mon: &mut MonitoringState,
    ) -> Result<Self, IntervError> {
        let mut identifier_map = BTreeMap::new();
        let mut components = Vec::new();
        let mut remove_at = RemoveAtIds::new();
        let mut continuous = Vec::new();
        let mut timed = Vec::new();
        let mut imported_infections = ImportedInfections::new();

        let hs_memory = read_short_duration(
            clock,
            &scenario.model.clinical.health_system_memory,
            DefaultUnit::Steps,
        )
        .map_err(|e| IntervError::Scenario(format!("model/clinical/healthSystemMemory: {e}")))?;

        let spec = &scenario.interventions;
        for chs in &spec.change_hs {
            let date = read_date(clock, &chs.time, DefaultUnit::Steps).map_err(|e| {
                IntervError::Scenario(format!("interventions/changeHS/timedDeployment/time: {e}"))
            })?;
            timed.push(TimedDeployment::new(
                clock,
                date,
                TimedDeploymentKind::ChangeHs(Box::new(chs.health_system.clone())),
            )?);
        }
        for ceir in &spec.change_eir {
            let date = read_date(clock, &ceir.time, DefaultUnit::Steps).map_err(|e| {
                IntervError::Scenario(format!("interventions/changeEIR/timedDeployment/time: {e}"))
            })?;
            timed.push(TimedDeployment::new(
                clock,
                date,
                TimedDeploymentKind::ChangeEir(Box::new(ceir.non_vector.clone())),
            )?);
        }

        let empty_species = BTreeMap::new();
        let species_map = transmission.species_index_map().unwrap_or(&empty_species);

        if let Some(human) = &spec.human {
            build_human_components(
                human,
                clock,
                options,
                hs_memory,
                species_map,
                diags,
                drugs,
                genotypes,
                per_host_cfg,
                vaccine_reg,
                mon,
                &mut identifier_map,
                &mut remove_at,
                &mut components,
            )?;
            build_human_deployments(
                human,
                clock,
                mon,
                &identifier_map,
                &components,
                &mut continuous,
                &mut timed,
            )?;
        }

        if let Some(ii) = &spec.imported_infections {
            imported_infections = ImportedInfections::from_spec(ii, clock)?;
        }

        if !spec.insert_r0_case.is_empty() {
            return Err(IntervError::Scenario(
                "R_0 code is disabled to reduce maintenance. If you need it, either use an old \
                 OpenMalaria version (pre 32) or request it be reenabled."
                    .into(),
            ));
        }

        for t_str in &spec.uninfect_vectors {
            let date = read_date(clock, t_str, DefaultUnit::Steps)?;
            timed.push(TimedDeployment::new(
                clock,
                date,
                TimedDeploymentKind::UninfectVectors,
            )?);
        }

        build_vector_deployments(spec, clock, transmission, &mut timed)?;

        // Stable-sort both deployment lists (`InterventionManager.cpp:471-476`).
        continuous.sort_by_key(|c| c.deploy_age);
        timed.sort_by_key(|t| t.date);
        timed.push(TimedDeployment {
            date: SIM_FUTURE,
            kind: TimedDeploymentKind::Dummy,
        });

        // Populate `<monitoring><cohorts>` bitmask mappings now that `identifier_map` is ready.
        mon.cohorts
            .init_cohorts(&scenario.monitoring, |id_str| {
                identifier_map.get(id_str).copied().ok_or_else(|| {
                    MonError::Scenario(format!(
                        "unable to find an intervention component with id \"{id_str}\" \
                         (wrong name, no definition or used before definition?)"
                    ))
                })
            })?;

        Ok(Self {
            identifier_map,
            components,
            remove_at,
            continuous,
            timed,
            next_timed: 0,
            imported_infections,
        })
    }

    /// Resolves an XML component string ID (`InterventionManager::getComponentId`).
    pub fn get_component_id(&self, text_id: &str) -> Result<(ComponentId, ComponentType), IntervError> {
        lookup_component(&self.identifier_map, &self.components, text_id)
    }

    /// Resolves an XML component string ID into `(ComponentId, sort_rank)` for [`ClinicalConfig`].
    pub fn resolve_for_clinical(&self, name: &str) -> Result<(ComponentId, u8), ClinicalError> {
        self.get_component_id(name)
            .map(|(id, ty)| (id, ty as u8))
            .map_err(|e| ClinicalError::Scenario(e.to_string()))
    }

    /// Builds a read-only [`IntervExecCtx`] for `ClinicalHostOps` bridges.
    #[inline]
    #[must_use]
    pub fn exec_ctx<'a>(
        &'a self,
        cohorts: &'a CohortRegistry,
        per_host_cfg: &'a PerHostConfig,
        vaccine_reg: &'a VaccineRegistry,
        n_genotypes: usize,
    ) -> IntervExecCtx<'a> {
        IntervExecCtx {
            components: &self.components,
            cohorts,
            remove_at: &self.remove_at,
            per_host_cfg,
            vaccine_reg,
            n_genotypes,
        }
    }

    /// Re-applies historical `changeHS` and `changeEIR` deployments prior to `clock.interv_date()`
    /// when restoring a checkpoint (`InterventionManager::loadFromCheckpoint`).
    #[allow(clippy::too_many_arguments)]
    pub fn load_from_checkpoint(
        &mut self,
        clock: &SimClock,
        options: &ModelOptions,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        wh_cfg: &mut WithinHostConfig,
        clinical_cfg: &mut ClinicalConfig,
        transmission: &mut TransmissionModel,
    ) -> Result<(), IntervError> {
        let date = clock.interv_date();
        while self.timed[self.next_timed].date < date {
            match &self.timed[self.next_timed].kind {
                TimedDeploymentKind::ChangeHs(hs) => {
                    let resolver = |name: &str| {
                        lookup_component(&self.identifier_map, &self.components, name)
                            .map(|(id, ty)| (id, ty as u8))
                            .map_err(|e| ClinicalError::Scenario(e.to_string()))
                    };
                    clinical_cfg.set_health_system(
                        hs, options, clock, diags, drugs, wh_cfg, &resolver,
                    )?;
                }
                TimedDeploymentKind::ChangeEir(nv) => {
                    transmission.change_eir_intervention(clock, nv)?;
                }
                _ => {}
            }
            self.next_timed += 1;
        }
        Ok(())
    }

    /// Executes Step 3 of the main simulation loop: imported infections, timed deployments with
    /// `date <= clock.interv_date()`, and per-human continuous deployments (`InterventionManager::deploy`).
    #[allow(clippy::too_many_arguments)]
    pub fn deploy<'b>(
        &mut self,
        hosts: &mut [IntervHost<'b>],
        clock: &SimClock,
        options: &ModelOptions,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        genotypes: &GenotypeRegistry,
        per_host_cfg: &mut PerHostConfig,
        vaccine_reg: &VaccineRegistry,
        wh_cfg: &mut WithinHostConfig,
        clinical_cfg: &mut ClinicalConfig,
        transmission: &mut TransmissionModel,
        mon: &mut MonitoringState,
    ) -> Result<(), IntervError> {
        if clock.interv_time() < 0 {
            return Ok(());
        }

        self.imported_infections.import(
            clock,
            wh_cfg,
            genotypes,
            mon,
            hosts.iter_mut().map(|h| IntervHost {
                core: crate::host::IntervHostCore {
                    dob: h.core.dob,
                    next_cts_dist: h.core.next_cts_dist,
                    age_group: h.core.age_group,
                    cohort_set: h.core.cohort_set,
                    sub_pop_exp: h.core.sub_pop_exp,
                    vaccine: h.core.vaccine,
                    per_host: h.core.per_host,
                    clinical: h.core.clinical,
                },
                rng: h.rng,
                within_host: h.within_host,
            }),
        )?;

        let cohorts = mon.cohorts.clone();
        let n_genotypes = genotypes.n();

        let now = clock.interv_date();
        while self.timed[self.next_timed].date <= now {
            let cur_idx = self.next_timed;
            self.next_timed += 1;
            match &self.timed[cur_idx].kind {
                TimedDeploymentKind::Human(thd) => {
                    thd.deploy(
                        hosts,
                        &self.components,
                        &cohorts,
                        &self.remove_at,
                        per_host_cfg,
                        vaccine_reg,
                        n_genotypes,
                        clock,
                        wh_cfg,
                        drugs,
                        mon,
                    )?;
                }
                TimedDeploymentKind::ChangeHs(hs) => {
                    let resolver = |name: &str| {
                        lookup_component(&self.identifier_map, &self.components, name)
                            .map(|(id, ty)| (id, ty as u8))
                            .map_err(|e| ClinicalError::Scenario(e.to_string()))
                    };
                    clinical_cfg.set_health_system(
                        hs, options, clock, diags, drugs, wh_cfg, &resolver,
                    )?;
                }
                TimedDeploymentKind::ChangeEir(nv) => {
                    transmission.change_eir_intervention(clock, nv)?;
                }
                TimedDeploymentKind::UninfectVectors => {
                    transmission.uninfect_vectors();
                }
                TimedDeploymentKind::VectorPop { instance } => {
                    if let TransmissionModel::Vector(vm) = transmission {
                        vm.deploy_vector_pop_interv(clock, *instance)?;
                    }
                }
                TimedDeploymentKind::VectorTrap {
                    instance,
                    ratio,
                    lifespan,
                } => {
                    if let TransmissionModel::Vector(vm) = transmission {
                        let number = (hosts.len() as f64) * *ratio;
                        vm.deploy_vector_trap(clock, per_host_cfg, *instance, number, *lifespan)?;
                    }
                }
                TimedDeploymentKind::AddNonHumanHosts {
                    name,
                    lifespan,
                    species,
                } => {
                    if let TransmissionModel::Vector(vm) = transmission {
                        let pop_size = hosts.len() as f64;
                        vm.deploy_add_nhh(clock, per_host_cfg, name, *lifespan, pop_size, species)?;
                    }
                }
                TimedDeploymentKind::ModifyNonHumanHosts { name, instance } => {
                    if let TransmissionModel::Vector(vm) = transmission {
                        vm.deploy_nhh_modification(clock, name, *instance)?;
                    }
                }
                TimedDeploymentKind::Dummy => break,
            }
        }

        for host in hosts.iter_mut() {
            let mut next_cts = *host.core.next_cts_dist as usize;
            while next_cts < self.continuous.len() {
                if !self.continuous[next_cts].filter_and_deploy(
                    host,
                    &self.components,
                    &cohorts,
                    &self.remove_at,
                    per_host_cfg,
                    vaccine_reg,
                    n_genotypes,
                    clock,
                    wh_cfg,
                    drugs,
                    mon,
                )? {
                    break;
                }
                *host.core.next_cts_dist += 1;
                next_cts = *host.core.next_cts_dist as usize;
            }
        }

        Ok(())
    }
}
