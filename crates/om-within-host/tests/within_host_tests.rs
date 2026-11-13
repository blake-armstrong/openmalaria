//! Unit and property tests for `om-within-host` (genotypes, diagnostics, Molineaux, Descriptive, Vivax).

use approx::assert_relative_eq;
use om_core::SimClock;
use om_monitoring::MonitoringState;
use om_pkpd::DrugRegistry;
use om_rng::{LocalRng, MasterRng};
use om_schema::Scenario;
use om_within_host::{
    Diagnostic, DiagnosticRegistry, GenotypeRegistry, InfectionOrigin, MolineauxConfig,
    MolineauxInfection, PerHumanVaccine, VaccineRegistry, WithinHostConfig, WithinHostState,
    get_infection_origin, options_from_scenario, params_from_scenario,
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
fn genotypes_cartesian_expansion_and_sampling() {
    let scn = load_scenario("test/scenarioGenotypes.xml");
    let reg = GenotypeRegistry::new(&scn).expect("genotypes init");
    assert!(reg.n() >= 2);
    let freq_sum: f64 = reg.initial_frequencies().iter().sum();
    assert_relative_eq!(freq_sum, 1.0, epsilon = 1e-12);

    let mut master = MasterRng::new(7, 0);
    let mut rng = LocalRng::from_master(&mut master);
    for _ in 0..50 {
        let g = reg.sample_genotype(&mut rng, &[]);
        assert!((g as usize) < reg.n());
    }
}

#[test]
fn infection_origin_precedence_matches_cpp() {
    assert_eq!(get_infection_origin([]), InfectionOrigin::Indigenous);
    assert_eq!(
        get_infection_origin([InfectionOrigin::Imported, InfectionOrigin::Imported]),
        InfectionOrigin::Imported
    );
    assert_eq!(
        get_infection_origin([InfectionOrigin::Imported, InfectionOrigin::Indigenous]),
        InfectionOrigin::Indigenous
    );
    assert_eq!(
        get_infection_origin([
            InfectionOrigin::Imported,
            InfectionOrigin::Indigenous,
            InfectionOrigin::Introduced
        ]),
        InfectionOrigin::Introduced
    );
}

#[test]
fn descriptive_molineaux_and_vivax_scenarios_initialize_and_step() {
    for rel in [
        "test/scenarioVecFullTest.xml",
        "test/scenarioMolineaux.xml",
        "test/scenarioVivax.xml",
    ] {
        let scn = load_scenario(rel);
        let interval = scn.model.parameters.as_ref().map_or(5, |b| b.interval);
        let opts = options_from_scenario(&scn, interval).expect("options");
        let params = params_from_scenario(&scn).expect("params");
        let mut clock = SimClock::new(interval, scn.demography.maximum_age_yrs).expect("clock");

        let genotypes = GenotypeRegistry::new(&scn).expect("genotypes");
        let drugs = DrugRegistry::from_scenario(&scn).expect("drugs");
        let diags = DiagnosticRegistry::new(&params, &opts, &scn).expect("diags");
        let mon = MonitoringState::new(
            &mut clock,
            &scn,
            genotypes.n(),
            diags.monitoring_diagnostic().allows_false_positives(),
        )
        .expect("mon");
        clock.reset_for_warmup();

        let wh_cfg =
            WithinHostConfig::new(&params, &opts, &clock, &scn, &mon, None).expect("wh_cfg");

        let mut master = MasterRng::new(1, 0);
        let mut rng = LocalRng::from_master(&mut master);
        let mut wh = WithinHostState::new(&mut rng, &wh_cfg, genotypes.n(), 1.0).expect("wh");
        let vac = PerHumanVaccine::new();
        let vac_reg = VaccineRegistry::new();
        let weights = vec![1.0; genotypes.n()];

        for step in 0..8 {
            clock.start_update();
            let mut ni = 0;
            let mut nl = i32::from(step == 0);
            wh.update(
                &mut rng,
                &wh_cfg,
                &clock,
                &genotypes,
                &drugs,
                &vac,
                &vac_reg,
                &mut ni,
                &mut nl,
                &weights,
                &weights,
                10.0,
            )
            .expect("step update");
            assert!(wh.total_density_safe().is_finite());
            clock.end_update();
        }
    }
}

#[test]
fn molineaux_pairwise_sample_finite_trajectory() {
    let scn = load_scenario("test/scenarioMolineaux.xml");
    let interval = scn.model.parameters.as_ref().map_or(1, |b| b.interval);
    let opts = options_from_scenario(&scn, interval).unwrap();
    let params = params_from_scenario(&scn).unwrap();
    let mut cfg = MolineauxConfig::new(&params, &opts).unwrap();
    cfg.pairwise_p_star_sample = true;

    let mut master = MasterRng::new(123, 0);
    let mut rng = LocalRng::from_master(&mut master);
    let mut inf = MolineauxInfection::new(&mut rng, &cfg, 0, 0, InfectionOrigin::Indigenous);
    for day in 0..30 {
        let extinct = inf.update_density(&cfg, 1.0, day, 50.0);
        assert!(inf.base.density.is_finite() && inf.base.density >= 0.0);
        if extinct {
            break;
        }
    }
}

proptest! {
    #[test]
    fn stochastic_diagnostic_respects_specificity_at_zero_density(
        dens_50 in 0.1f64..1000.0,
        spec in 0.0f64..=1.0,
        seed in 1u64..1000
    ) {
        let diag = Diagnostic {
            dens_lim: dens_50,
            specificity: spec,
            uses_hrp2: false,
        };
        let mut master = MasterRng::new(seed, 0);
        let mut rng = LocalRng::from_master(&mut master);
        if (spec - 1.0).abs() < 1e-15 {
            prop_assert!(!diag.is_positive(&mut rng, 0.0, 0.0));
        }
    }
}
