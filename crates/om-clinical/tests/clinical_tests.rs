//! Unit and property tests for `om-clinical` (`ImmediateOutcomes`, `DecisionTree5Day`,
//! `EventScheduler`, `Episode`, `InfantMortality`, `NeonatalMortality`).

use approx::assert_relative_eq;
use om_clinical::{
    ClinicalConfig, ClinicalState, Episode, EpisodeState, InfantMortality, NeonatalMortality,
    NoopClinicalHostOps, doomed, empty_component_resolver,
};
use om_core::SimClock;
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::{LocalRng, MasterRng};
use om_schema::Scenario;
use om_within_host::{
    DiagnosticRegistry, GenotypeRegistry, InfectionOrigin, WithinHostConfig, WithinHostState,
    options_from_scenario, params_from_scenario,
};
use proptest::prelude::*;
use std::path::Path;

fn load_scenario(rel: &str) -> Scenario {
    let p = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../..")
        .join(rel);
    Scenario::from_xml_file(p).expect("scenario should parse")
}

#[test]
fn episode_severity_and_hospital_outcome_reporting() {
    let scn = load_scenario("test/scenario1.xml");
    let mut clock = SimClock::new(5, scn.demography.maximum_age_yrs).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scn, 1, false).unwrap();
    mon.init_main_sim();

    let mut ep = Episode::new(true);
    let host = HostMonCtx { age_group: 0, cohort_set: 0 };
    ep.update(
        &mut mon,
        0,
        30,
        host,
        InfectionOrigin::Indigenous,
        EpisodeState::STATE_MALARIA,
    );
    // Escalate within hs_memory to severe hospital recovery
    ep.update(
        &mut mon,
        10,
        30,
        host,
        InfectionOrigin::Indigenous,
        EpisodeState::STATE_SEVERE | EpisodeState::EVENT_IN_HOSPITAL | EpisodeState::RECOVERY,
    );
    ep.flush(&mut mon);
    assert_eq!(ep.time, om_core::SIM_NEVER);
    if mon.is_used(Measure::NSevere) {
        assert_relative_eq!(mon.survey_sum(Measure::NSevere, 0), 1.0);
    }
}

#[test]
fn immediate_outcomes_dt5day_and_event_scheduler_scenarios_step() {
    for rel in [
        "test/scenarioVecFullTest.xml",
        "test/scenarioDT5Day.xml",
        "test/scenarioMolineaux.xml",
        "test/scenarioVivax.xml",
    ] {
        let p = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..").join(rel);
        if !p.exists() {
            continue;
        }
        let scn = Scenario::from_xml_file(p).expect("parse");
        let interval = scn.model.parameters.as_ref().map_or(5, |b| b.interval);
        let opts = options_from_scenario(&scn, interval).expect("opts");
        let params = params_from_scenario(&scn).expect("params");
        let mut clock = SimClock::new(interval, scn.demography.maximum_age_yrs).expect("clock");
        let genotypes = GenotypeRegistry::new(&scn).expect("geno");
        let drugs = DrugRegistry::from_scenario(&scn).expect("drugs");
        let diags = DiagnosticRegistry::new(&params, &opts, &scn).expect("diags");
        let mut mon = MonitoringState::new(
            &mut clock,
            &scn,
            genotypes.n(),
            diags.monitoring_diagnostic().allows_false_positives(),
        )
        .expect("mon");
        clock.reset_for_warmup();

        let wh_cfg = WithinHostConfig::new(&params, &opts, &clock, &scn, &mon, None).expect("wh_cfg");
        let clin_cfg = ClinicalConfig::new(
            &params,
            &opts,
            &clock,
            &scn,
            &diags,
            &drugs,
            &empty_component_resolver,
        )
        .expect("clin_cfg");
        let mut imr = InfantMortality::new(&params, &clock).expect("imr");
        let mut neo = NeonatalMortality::new(&scn.model.clinical, &clock, &diags).expect("neo");

        let mut master = MasterRng::new(42, 0);
        let mut rng = LocalRng::from_master(&mut master);
        let mut wh = WithinHostState::new(&mut rng, &wh_cfg, genotypes.n(), 1.0).expect("wh");
        let mut clin = ClinicalState::new(&clin_cfg, 1.0).expect("clin");
        let mut ops = NoopClinicalHostOps::default();

        for step in 0..6 {
            clock.start_update();
            neo.update_from_counts(&clock, 100, 20);
            let age = (step + 1) * clock.one_ts();
            clin.update(
                &clin_cfg,
                &neo,
                &mut ops,
                &mut rng,
                &mut wh,
                &wh_cfg,
                &clock,
                &diags,
                &drugs,
                &mut mon,
                om_core::in_years(age),
                age,
                age,
                step == 0,
            )
            .expect("clin step");
            clin.update_infant_deaths(&mut imr, &clock, age);
            clock.end_update();
            if clin.is_dead(age, clock.max_human_age()) {
                assert!(clin.doomed > doomed::NOT_DOOMED);
                break;
            }
        }
    }
}

proptest! {
    #[test]
    fn neonatal_mortality_risk_bounded_and_monotonic(
        p1 in 0usize..=100,
        p2 in 0usize..=100,
    ) {
        let scn = load_scenario("test/scenario1.xml");
        let interval = scn.model.parameters.as_ref().map_or(5, |b| b.interval);
        let opts = options_from_scenario(&scn, interval).unwrap();
        let params = params_from_scenario(&scn).unwrap();
        let mut clock = SimClock::new(interval, scn.demography.maximum_age_yrs).unwrap();
        clock.start_update();
        let diags = DiagnosticRegistry::new(&params, &opts, &scn).unwrap();

        let (lo, hi) = if p1 <= p2 { (p1, p2) } else { (p2, p1) };
        let mut neo_lo = NeonatalMortality::new(&scn.model.clinical, &clock, &diags).unwrap();
        let mut neo_hi = NeonatalMortality::new(&scn.model.clinical, &clock, &diags).unwrap();
        neo_lo.update_from_counts(&clock, 100, lo);
        neo_hi.update_from_counts(&clock, 100, hi);

        prop_assert!(neo_lo.risk_from_maternal_infection >= 0.0);
        prop_assert!(neo_hi.risk_from_maternal_infection <= 1.0);
        prop_assert!(neo_lo.risk_from_maternal_infection <= neo_hi.risk_from_maternal_infection + 1e-15);
    }
}
