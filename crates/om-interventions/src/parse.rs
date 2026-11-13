//! Schema v50 `<human>` interventions compilation (`model/interventions/InterventionManager.cpp`).

use std::collections::BTreeMap;

use om_clinical::{ClinicalError, CmDecisionTree};
use om_core::unit_parse::{DefaultUnit, read_date, read_duration, read_short_duration};
use om_core::{ModelOptions, OptionCode, SIM_FUTURE, SIM_NEVER, SimClock, SimTime};
use om_monitoring::{ComponentId, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_schema::interventions::HumanInterventionsSpec;
use om_schema::interventions_human::HumanComponentKind;
use om_transmission::{
    GviComponentParams, IrsComponentParams, ItnComponentParams, PerHostConfig, VectorIntervConfig,
};
use om_within_host::{
    DiagnosticRegistry, GenotypeRegistry, VaccineComponentDef, VaccineKind, VaccineRegistry,
};

use crate::components::{
    ComponentType, HumanComponentAction, HumanComponentDef, HumanIntervention, VectorIntervKind,
};
use crate::deployments::ContinuousHumanDeployment;
use crate::error::IntervError;
use crate::host::RemoveAtIds;
use crate::timed::{TimedDeployment, TimedDeploymentKind, TimedHumanDeployment};

pub(crate) fn lookup_component(
    identifier_map: &BTreeMap<String, ComponentId>,
    components: &[HumanComponentDef],
    text_id: &str,
) -> Result<(ComponentId, ComponentType), IntervError> {
    let Some(&id) = identifier_map.get(text_id) else {
        return Err(IntervError::Scenario(format!(
            "unable to find an intervention component with id \"{text_id}\" (wrong name, no definition or used before definition?)"
        )));
    };
    Ok((id, components[id.0 as usize].comp_type))
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn build_human_components(
    human: &HumanInterventionsSpec,
    clock: &SimClock,
    options: &ModelOptions,
    hs_memory: SimTime,
    species_map: &BTreeMap<String, usize>,
    diags: &DiagnosticRegistry,
    drugs: &DrugRegistry,
    genotypes: &GenotypeRegistry,
    per_host_cfg: &mut PerHostConfig,
    vaccine_reg: &mut VaccineRegistry,
    mon: &mut MonitoringState,
    identifier_map: &mut BTreeMap<String, ComponentId>,
    remove_at: &mut RemoveAtIds,
    components: &mut Vec<HumanComponentDef>,
) -> Result<(), IntervError> {
    for comp in &human.components {
        if identifier_map.contains_key(&comp.id) {
            return Err(IntervError::Scenario(format!(
                "The id attribute of interventions.human.component elements must be unique; found \"{}\" twice.",
                comp.id
            )));
        }
        let id = ComponentId(components.len() as u32);
        let mut expire_after = SIM_FUTURE;
        if let Some(rem) = &comp.sub_pop_removal {
            if rem.on_first_bout {
                remove_at.push(SubPopRemoveKind::OnFirstBout, id);
            }
            if rem.on_first_infection {
                remove_at.push(SubPopRemoveKind::OnFirstInfection, id);
            }
            if rem.on_first_treatment {
                remove_at.push(SubPopRemoveKind::OnFirstTreatment, id);
            }
            if let Some(after_yrs) = rem.after_years {
                expire_after = clock.from_years_n(after_yrs);
            }
        }

        let (comp_type, action) = match &comp.kind {
            HumanComponentKind::RecruitmentOnly => {
                (ComponentType::RecruitOnly, HumanComponentAction::RecruitmentOnly)
            }
            HumanComponentKind::Screen(scr) => {
                let diagnostic = *diags.get(&scr.diagnostic)?;
                let positive = HumanIntervention::from_schema(
                    &scr.positive_components,
                    &[],
                    mon,
                    |name| lookup_component(identifier_map, components, name),
                )?;
                let negative = HumanIntervention::from_schema(
                    &scr.negative_components,
                    &[],
                    mon,
                    |name| lookup_component(identifier_map, components, name),
                )?;
                (
                    ComponentType::Screen,
                    HumanComponentAction::Screen {
                        diagnostic,
                        positive,
                        negative,
                    },
                )
            }
            HumanComponentKind::TreatSimple {
                duration_liver,
                duration_blood,
            } => {
                let dur_l = read_short_duration(clock, duration_liver, DefaultUnit::None)
                    .map_err(|e| IntervError::Scenario(format!("treatSimple: {e}")))?;
                let dur_b = read_short_duration(clock, duration_blood, DefaultUnit::None)
                    .map_err(|e| IntervError::Scenario(format!("treatSimple: {e}")))?;
                let neg1 = -clock.one_ts();
                if dur_l < neg1 || dur_b < neg1 {
                    return Err(IntervError::Scenario(
                        "treatSimple: cannot have durationBlood or durationLiver less than -1"
                            .into(),
                    ));
                }
                if options.get(OptionCode::VivaxSimpleModel) && (dur_l != 0 || dur_b != neg1) {
                    return Err(IntervError::Scenario(
                        "vivax model only supports timestepsLiver=0, timestepsBlood=-1".into(),
                    ));
                }
                (
                    ComponentType::TreatSimple,
                    HumanComponentAction::TreatSimple {
                        time_liver: dur_l,
                        time_blood: dur_b,
                    },
                )
            }
            HumanComponentKind::TreatPkPd {
                schedule,
                dosage,
                delay_h,
            } => (
                ComponentType::TreatPkPd,
                HumanComponentAction::TreatPkPd {
                    schedule: drugs.find_schedule(schedule)?,
                    dosage: drugs.find_dosages(dosage)?,
                    delay_d: *delay_h / 24.0,
                },
            ),
            HumanComponentKind::DecisionTree(dt_spec) => {
                let resolver = |name: &str| -> Result<(ComponentId, u8), ClinicalError> {
                    lookup_component(identifier_map, components, name)
                        .map(|(cid, ty)| (cid, ty as u8))
                        .map_err(|e| ClinicalError::Scenario(e.to_string()))
                };
                let tree = CmDecisionTree::from_schema(
                    dt_spec, false, hs_memory, clock, diags, drugs, &resolver,
                )?;
                (ComponentType::CmDt, HumanComponentAction::DecisionTree(tree))
            }
            HumanComponentKind::Pev(desc) => {
                let def = VaccineComponentDef::from_desc(
                    id, desc, VaccineKind::Pev, clock, options, genotypes,
                )?;
                vaccine_reg.register(def);
                (ComponentType::Pev, HumanComponentAction::Vaccine(VaccineKind::Pev))
            }
            HumanComponentKind::Bsv(desc) => {
                let def = VaccineComponentDef::from_desc(
                    id, desc, VaccineKind::Bsv, clock, options, genotypes,
                )?;
                vaccine_reg.register(def);
                (ComponentType::Bsv, HumanComponentAction::Vaccine(VaccineKind::Bsv))
            }
            HumanComponentKind::Tbv(desc) => {
                let def = VaccineComponentDef::from_desc(
                    id, desc, VaccineKind::Tbv, clock, options, genotypes,
                )?;
                vaccine_reg.register(def);
                (ComponentType::Tbv, HumanComponentAction::Vaccine(VaccineKind::Tbv))
            }
            HumanComponentKind::Itn(desc) => {
                let p = ItnComponentParams::new(id, desc, clock, species_map)?;
                per_host_cfg.register_vector_interv(VectorIntervConfig::Itn(p));
                (ComponentType::Itn, HumanComponentAction::Vector(VectorIntervKind::Itn))
            }
            HumanComponentKind::Irs(desc) => {
                let p = IrsComponentParams::new(id, desc, clock, species_map)?;
                per_host_cfg.register_vector_interv(VectorIntervConfig::Irs(p));
                (ComponentType::Irs, HumanComponentAction::Vector(VectorIntervKind::Irs))
            }
            HumanComponentKind::Gvi(desc) => {
                let p = GviComponentParams::new(id, desc, clock, species_map)?;
                per_host_cfg.register_vector_interv(VectorIntervConfig::Gvi(p));
                (ComponentType::Gvi, HumanComponentAction::Vector(VectorIntervKind::Gvi))
            }
            HumanComponentKind::ClearImmunity => {
                (ComponentType::ClearImmunity, HumanComponentAction::ClearImmunity)
            }
        };

        identifier_map.insert(comp.id.clone(), id);
        components.push(HumanComponentDef {
            id,
            xml_id: comp.id.clone(),
            comp_type,
            expire_after,
            action,
        });
    }
    Ok(())
}

pub(crate) fn build_human_deployments(
    human: &HumanInterventionsSpec,
    clock: &SimClock,
    mon: &mut MonitoringState,
    identifier_map: &BTreeMap<String, ComponentId>,
    components: &[HumanComponentDef],
    continuous: &mut Vec<ContinuousHumanDeployment>,
    timed: &mut Vec<TimedDeployment>,
) -> Result<(), IntervError> {
    for rule in &human.deployments {
        let intervention = HumanIntervention::from_schema(
            &rule.components,
            &rule.conditions,
            mon,
            |name| lookup_component(identifier_map, components, name),
        )?;

        for cts_block in &rule.continuous {
            let (sub_pop, complement) = match &cts_block.restrict_to_sub_pop {
                Some(r) => (
                    lookup_component(identifier_map, components, &r.id)?.0,
                    r.complement,
                ),
                None => (ComponentId::WHOLE_POP, false),
            };
            for dep in &cts_block.deploys {
                let begin = match &dep.begin {
                    Some(b) => read_date(clock, b, DefaultUnit::Steps).map_err(|e| {
                        IntervError::Scenario(format!(
                            "interventions/human/deployment/continuous/deploy: {e}"
                        ))
                    })?,
                    None => clock.start_date(),
                };
                let end = match &dep.end {
                    Some(e_str) => read_date(clock, e_str, DefaultUnit::Steps).map_err(|e| {
                        IntervError::Scenario(format!(
                            "interventions/human/deployment/continuous/deploy: {e}"
                        ))
                    })?,
                    None => SIM_FUTURE,
                };
                continuous.push(ContinuousHumanDeployment::from_schema(
                    clock,
                    begin,
                    end,
                    dep,
                    intervention.clone(),
                    sub_pop,
                    complement,
                )?);
            }
        }

        for timed_block in &rule.timed {
            let (sub_pop, complement) = match &timed_block.restrict_to_sub_pop {
                Some(r) => (
                    lookup_component(identifier_map, components, &r.id)?.0,
                    r.complement,
                ),
                None => (ComponentId::WHOLE_POP, false),
            };
            let mut deploy_times = Vec::new();
            for dep in &timed_block.deploys {
                let mut date = read_date(clock, &dep.time, DefaultUnit::Steps).map_err(|e| {
                    IntervError::Scenario(format!(
                        "interventions/human/deployment/timed/deploy/time: {e}"
                    ))
                })?;
                if dep.repeat_step.is_some() != dep.repeat_end.is_some() {
                    return Err(IntervError::Scenario(
                        "deploy: use of repeatStep or repeatEnd without other".into(),
                    ));
                }
                if let (Some(step_s), Some(end_s)) = (&dep.repeat_step, &dep.repeat_end) {
                    let step = read_duration(clock, step_s, DefaultUnit::None).map_err(|e| {
                        IntervError::Scenario(format!(
                            "interventions/human/deployment/timed/deploy/time: {e}"
                        ))
                    })?;
                    if step < clock.one_ts() {
                        return Err(IntervError::Scenario("deploy: repeatStep must be >= 1".into()));
                    }
                    let end = read_date(clock, end_s, DefaultUnit::None).map_err(|e| {
                        IntervError::Scenario(format!(
                            "interventions/human/deployment/timed/deploy/time: {e}"
                        ))
                    })?;
                    while date < end {
                        deploy_times.push((date, dep));
                        date += step;
                    }
                } else {
                    deploy_times.push((date, dep));
                }
            }
            deploy_times.sort_by_key(|&(d, _)| d);
            let mut last_date = SIM_NEVER;
            for &(d, _) in &deploy_times {
                if d == last_date {
                    return Err(IntervError::Scenario(format!(
                        "Timed deployment of components {} has multiple deployments at date {d} (step {})",
                        rule.components.join(", "),
                        clock.in_steps(d - clock.start_date())
                    )));
                }
                last_date = d;
            }
            let cum_cov_id = match &timed_block.cumulative_coverage_component {
                Some(cid) => Some(lookup_component(identifier_map, components, cid)?.0),
                None => None,
            };
            for (d, dep) in deploy_times {
                let thd = TimedHumanDeployment::from_schema(
                    clock,
                    dep,
                    intervention.clone(),
                    sub_pop,
                    complement,
                    cum_cov_id,
                )?;
                timed.push(TimedDeployment::new(
                    clock,
                    d,
                    TimedDeploymentKind::Human(Box::new(thd)),
                )?);
            }
        }
    }
    Ok(())
}
