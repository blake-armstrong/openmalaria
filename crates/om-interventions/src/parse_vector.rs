//! Vector population, trap, and non-human-host `<interventions>` compilation (`InterventionManager.cpp:360-467`).

use om_core::unit_parse::{DefaultUnit, read_date, read_duration};
use om_core::SimClock;
use om_schema::interventions::InterventionsSpec;
use om_transmission::{TransmissionModel, map_by_species};

use crate::error::IntervError;
use crate::timed::{TimedDeployment, TimedDeploymentKind};

pub(crate) fn build_vector_deployments(
    spec: &InterventionsSpec,
    clock: &SimClock,
    transmission: &mut TransmissionModel,
    timed: &mut Vec<TimedDeployment>,
) -> Result<(), IntervError> {
    const VEC_ONLY_ERR: &str = "vector model interventions can not be used with the non-vector model";

    if !spec.vector_pop.is_empty() {
        let TransmissionModel::Vector(vm) = transmission else {
            return Err(IntervError::Scenario(VEC_ONLY_ERR.into()));
        };
        let mut instance = 0usize;
        for vp in &spec.vector_pop {
            if !vp.timed_deployments.is_empty() {
                vm.init_vector_interv(&vp.anopheles, instance, &vp.name, clock)?;
                for t_str in &vp.timed_deployments {
                    let date = read_date(clock, t_str, DefaultUnit::Steps)?;
                    timed.push(TimedDeployment::new(
                        clock,
                        date,
                        TimedDeploymentKind::VectorPop { instance },
                    )?);
                }
                instance += 1;
            }
        }
    }
    if !spec.add_non_human_hosts.is_empty() {
        let TransmissionModel::Vector(vm) = transmission else {
            return Err(IntervError::Scenario(VEC_ONLY_ERR.into()));
        };
        for elt in &spec.add_non_human_hosts {
            if !elt.deployments.is_empty() {
                map_by_species(
                    &elt.name,
                    &vm.species_index,
                    elt.anopheles.iter().map(|a| (a.mosquito.clone(), a)),
                    |_, a| Ok(a),
                )?;
                for dep in &elt.deployments {
                    let date = read_date(clock, &dep.time, DefaultUnit::Steps)?;
                    let lifespan = read_duration(clock, &dep.lifespan, DefaultUnit::None)?;
                    timed.push(TimedDeployment::new(
                        clock,
                        date,
                        TimedDeploymentKind::AddNonHumanHosts {
                            name: elt.name.clone(),
                            lifespan,
                            species: elt.anopheles.clone(),
                        },
                    )?);
                }
            }
        }
    }
    if !spec.non_human_hosts_modifications.is_empty() {
        let TransmissionModel::Vector(vm) = transmission else {
            return Err(IntervError::Scenario(VEC_ONLY_ERR.into()));
        };
        let mut instance = 0usize;
        for elt in &spec.non_human_hosts_modifications {
            if !elt.timed_deployments.is_empty() {
                vm.init_nhh_modification(
                    &elt.non_human_hosts_name,
                    instance,
                    &elt.anopheles,
                    &elt.decay,
                    clock,
                )?;
                for t_str in &elt.timed_deployments {
                    let date = read_date(clock, t_str, DefaultUnit::Steps)?;
                    timed.push(TimedDeployment::new(
                        clock,
                        date,
                        TimedDeploymentKind::ModifyNonHumanHosts {
                            name: elt.non_human_hosts_name.clone(),
                            instance,
                        },
                    )?);
                }
                instance += 1;
            }
        }
    }
    if !spec.vector_trap.is_empty() {
        let TransmissionModel::Vector(vm) = transmission else {
            return Err(IntervError::Scenario(VEC_ONLY_ERR.into()));
        };
        for (instance, trap) in spec.vector_trap.iter().enumerate() {
            vm.init_vector_trap(&trap.descriptions, instance, trap.name.as_deref(), clock)?;
            for dep in &trap.deployments {
                let date = read_date(clock, &dep.time, DefaultUnit::Steps)?;
                let lifespan = read_duration(clock, &dep.lifespan, DefaultUnit::None)?;
                timed.push(TimedDeployment::new(
                    clock,
                    date,
                    TimedDeploymentKind::VectorTrap {
                        instance,
                        ratio: dep.ratio_to_humans,
                        lifespan,
                    },
                )?);
            }
        }
    }
    Ok(())
}
