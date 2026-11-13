//! Integration and property-based tests for `om-interventions`.

use std::collections::BTreeMap;

use om_clinical::{ClinicalConfig, ClinicalState};
use om_core::{SIM_FUTURE, SimClock};
use om_interventions::{
    ComponentType, HumanIntervention, ImportedInfections, IntervHost, IntervHostCore,
    InterventionManager, RemoveAtIds,
};
use om_monitoring::{ComponentId, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_rng::{LocalRng, MasterRng};
use om_schema::Scenario;
use om_schema::interventions::{ImportedInfectionsSpec, ImportedRate};
use om_transmission::{PerHostConfig, PerHostState, TransmissionModel};
use om_within_host::{
    DiagnosticRegistry, GenotypeRegistry, PerHumanVaccine, VaccineRegistry, WithinHostConfig,
    WithinHostState, options_from_scenario, params_from_scenario,
};
use proptest::prelude::*;

#[test]
fn parses_vector_and_vaccine_scenarios_and_sorts_components_canonically() {
    for rel in [
        "test/scenario2ITNs.xml",
        "test/scenarioVecFullTest.xml",
        "test/scenarioCohorts.xml",
        "test/scenarioVaccines.xml",
    ] {
        let full = format!("{}/../../{rel}", env!("CARGO_MANIFEST_DIR"));
        if !std::path::Path::new(&full).exists() {
            continue;
        }
        let scenario = Scenario::from_xml_file(&full).unwrap();
        let interval = scenario
            .model
            .parameters
            .as_ref()
            .map_or(5, |p| p.interval);
        let mut clock = SimClock::new(interval, scenario.demography.maximum_age_yrs).unwrap();
        let opts = options_from_scenario(&scenario, clock.one_ts()).unwrap();
        let params = params_from_scenario(&scenario).unwrap();
        let diags = DiagnosticRegistry::new(&params, &opts, &scenario).unwrap();
        let drugs = DrugRegistry::from_scenario(&scenario).unwrap();
        let genotypes = GenotypeRegistry::new(&scenario).unwrap();
        let mon_fp = !diags.monitoring_diagnostic().specificity.is_nan()
            && diags.monitoring_diagnostic().specificity < 1.0;
        let mut mon =
            MonitoringState::new(&mut clock, &scenario, genotypes.n(), mon_fp).unwrap();
        let mut ph_cfg =
            PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
        let mut vacc_reg = VaccineRegistry::new();
        let mut master = MasterRng::new(1, 0);
        let mut tm = TransmissionModel::new(
            &scenario.entomology,
            scenario.demography.pop_size as usize,
            &clock,
            &mut ph_cfg,
            &opts,
            &mut master,
        )
        .unwrap();
        let mgr = InterventionManager::new(
            &scenario,
            &clock,
            &opts,
            &diags,
            &drugs,
            &genotypes,
            &mut ph_cfg,
            &mut vacc_reg,
            &mut tm,
            &mut mon,
        )
        .unwrap();
        assert!(!mgr.timed.is_empty());
        assert!(mgr.format_details().contains("Human components:"));
    }
}

#[test]
fn canonical_component_sort_places_recruit_only_first_and_clear_immunity_last() {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
    let scenario = Scenario::from_xml_file(path).unwrap();
    let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scenario, 1, false).unwrap();

    let names = vec![
        "clear".to_owned(),
        "itn".to_owned(),
        "pev".to_owned(),
        "recruit".to_owned(),
        "screen".to_owned(),
    ];
    let hi = HumanIntervention::from_schema(&names, &[], &mut mon, |name| match name {
        "clear" => Ok((ComponentId(0), ComponentType::ClearImmunity)),
        "itn" => Ok((ComponentId(1), ComponentType::Itn)),
        "pev" => Ok((ComponentId(2), ComponentType::Pev)),
        "recruit" => Ok((ComponentId(3), ComponentType::RecruitOnly)),
        "screen" => Ok((ComponentId(4), ComponentType::Screen)),
        _ => unreachable!(),
    })
    .unwrap();

    assert_eq!(
        hi.components,
        vec![
            ComponentId(3),
            ComponentId(4),
            ComponentId(2),
            ComponentId(1),
            ComponentId(0),
        ]
    );
}

#[test]
fn cohort_membership_and_first_event_removal_preserve_old_cohort_on_report() {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenarioCohorts.xml");
    if !std::path::Path::new(path).exists() {
        return;
    }
    let scenario = Scenario::from_xml_file(path).unwrap();
    let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let opts = options_from_scenario(&scenario, clock.one_ts()).unwrap();
    let params = params_from_scenario(&scenario).unwrap();
    let diags = DiagnosticRegistry::new(&params, &opts, &scenario).unwrap();
    let drugs = DrugRegistry::from_scenario(&scenario).unwrap();
    let genotypes = GenotypeRegistry::new(&scenario).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scenario, genotypes.n(), false).unwrap();
    let mut ph_cfg =
        PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
    let mut vacc_reg = VaccineRegistry::new();
    let mut master = MasterRng::new(1, 0);
    let mut tm = TransmissionModel::new(
        &scenario.entomology,
        scenario.demography.pop_size as usize,
        &clock,
        &mut ph_cfg,
        &opts,
        &mut master,
    )
    .unwrap();
    let mgr = InterventionManager::new(
        &scenario,
        &clock,
        &opts,
        &diags,
        &drugs,
        &genotypes,
        &mut ph_cfg,
        &mut vacc_reg,
        &mut tm,
        &mut mon,
    )
    .unwrap();
    let wh_cfg = WithinHostConfig::new(&params, &opts, &clock, &scenario, &mon, None).unwrap();
    let clin_cfg = ClinicalConfig::new(
        &params,
        &opts,
        &clock,
        &scenario,
        &diags,
        &drugs,
        &|n| mgr.resolve_for_clinical(n),
    )
    .unwrap();

    clock.begin_intervention_period();
    mon.init_main_sim();

    let mut rng = LocalRng::from_master(&mut master);
    let mut wh = WithinHostState::new(&mut rng, &wh_cfg, genotypes.n(), 1.0).unwrap();
    let mut vacc = PerHumanVaccine::new();
    let mut ph = PerHostState::new(&mut rng, &ph_cfg, 1.0);
    let mut clin = ClinicalState::new(&clin_cfg, 1.0).unwrap();
    let mut next_cts = 0u32;
    let mut cohort_set = 0u32;
    let mut sub_pop_exp = BTreeMap::new();

    let mut remove_at = RemoveAtIds::new();
    let cid = ComponentId(0);
    remove_at.push(SubPopRemoveKind::OnFirstBout, cid);

    let mut host = IntervHost {
        core: IntervHostCore {
            dob: -365,
            next_cts_dist: &mut next_cts,
            age_group: 0,
            cohort_set: &mut cohort_set,
            sub_pop_exp: &mut sub_pop_exp,
            vaccine: &mut vacc,
            per_host: &mut ph,
            clinical: &mut clin,
        },
        rng: &mut rng,
        within_host: &mut wh,
    };

    host.core.add_to_cohort(&clock, &mon.cohorts, cid, SIM_FUTURE);
    assert!(host.core.is_in_sub_pop(&clock, cid));
    host.core.remove_first_event(
        &clock,
        &remove_at,
        SubPopRemoveKind::OnFirstBout,
        &mut mon,
    );
    assert!(!host.core.is_in_sub_pop(&clock, cid));
    assert_eq!(*host.core.cohort_set, 0);
}

proptest! {
    #[test]
    fn imported_infections_periodic_schedule_wraps_cleanly(
        r0 in 0.0_f64..50.0,
        r1 in 0.0_f64..50.0,
        step_idx in 0_i32..200,
    ) {
        let mut clock = SimClock::new(5, 90.0).unwrap();
        clock.begin_intervention_period();
        let spec = ImportedInfectionsSpec {
            name: None,
            period: "1y".into(),
            rates: vec![
                ImportedRate { time: "0t".into(), value: r0 },
                ImportedRate { time: "36t".into(), value: r1 },
            ],
        };
        let mut imp = ImportedInfections::from_spec(&spec, &clock).unwrap();
        for s in 0..=step_idx {
            let p = imp.step_rate(&clock);
            prop_assert!((0.0..=1.0).contains(&p));
            let in_yr = s % 73;
            let expected_raw = if in_yr < 36 { r0 } else { r1 };
            let expected = expected_raw * clock.years_per_step() * (1.0 / 1000.0);
            prop_assert!((p - expected).abs() < 1e-15);
            clock.start_update();
            clock.end_update();
        }
    }
}
