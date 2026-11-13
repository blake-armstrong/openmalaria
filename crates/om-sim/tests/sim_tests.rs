//! Integration, checkpoint determinism, batch determinism, and `proptest` demography tests for `om-sim`.

use om_core::SimClock;
use om_schema::Scenario;
use om_sim::{AgeStructure, CheckpointSnapshot, SimulationConfig, SimulationEngine, run_batch};
use proptest::prelude::*;

fn test_resource_dir() -> std::path::PathBuf {
    std::path::PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../../test"))
}

fn load_test_scenario(name: &str) -> Scenario {
    Scenario::from_xml_file(test_resource_dir().join(name)).expect("valid scenario")
}

#[test]
fn scenario1_runs_and_produces_deterministic_surveys() {
    let scenario = load_test_scenario("scenario1.xml").with_pop_size(80);
    let cfg = SimulationConfig {
        resource_dir: Some(test_resource_dir()),
        ..SimulationConfig::default()
    };
    let mut eng1 = SimulationEngine::from_scenario(scenario.clone(), cfg.clone()).unwrap();
    let out1 = eng1.run().unwrap();
    assert!(!out1.surveys.values.is_empty());

    let mut eng2 = SimulationEngine::from_scenario(scenario, cfg).unwrap();
    let out2 = eng2.run().unwrap();
    assert_eq!(out1, out2);
}

#[test]
fn checkpoint_gzip_roundtrip_matches_uninterrupted_run() {
    let scenario = load_test_scenario("scenario2ITNs.xml").with_pop_size(60);
    let cfg = SimulationConfig {
        resource_dir: Some(test_resource_dir()),
        ..SimulationConfig::default()
    };

    let mut direct = SimulationEngine::from_scenario(scenario.clone(), cfg.clone()).unwrap();
    let direct_out = direct.run().unwrap();

    let mut first_half = SimulationEngine::from_scenario(scenario.clone(), cfg.clone()).unwrap();
    first_half.warmup_and_calibrate().unwrap();
    let gz_bytes = first_half.snapshot().to_gzip_bytes().unwrap();

    let restored_snap = CheckpointSnapshot::from_gzip_bytes(&gz_bytes).unwrap();
    let mut second_half = SimulationEngine::from_scenario(scenario, cfg).unwrap();
    second_half.restore_snapshot(restored_snap).unwrap();
    while second_half.step().unwrap() {}
    let ckpt_out = second_half.finish().unwrap();

    assert_eq!(direct_out, ckpt_out);
}

#[test]
fn vivax_and_parallel_batch_runner_are_deterministic() {
    let vivax = load_test_scenario("scenarioVivax.xml").with_pop_size(50);
    let cfg = SimulationConfig {
        resource_dir: Some(test_resource_dir()),
        ..SimulationConfig::default()
    };
    let scenarios: Vec<Scenario> = (1..=4).map(|s| vivax.clone().with_seed(s)).collect();
    let batch1 = run_batch(&scenarios, &cfg, Some(2)).unwrap();
    let batch2 = run_batch(&scenarios, &cfg, Some(4)).unwrap();
    assert_eq!(batch1, batch2);
    assert_eq!(batch1.len(), 4);
}

proptest! {
    #[test]
    fn age_structure_target_cum_pop_is_monotonic_and_bounded(pop_size in 25_usize..500) {
        let scenario = load_test_scenario("scenario1.xml");
        let clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
        let age_struct = AgeStructure::new(&scenario.demography, &clock).unwrap();
        let max_ts = age_struct.max_tsteps_per_life();
        let mut prev = 0_usize;
        // Traverse from oldest (max_ts - 1) down to 0 so cumulative population grows to pop_size
        for ts in (0..max_ts).rev() {
            let cur = age_struct.target_cum_pop(ts, pop_size);
            prop_assert!(cur >= prev);
            prop_assert!(cur <= pop_size);
            prev = cur;
        }
        prop_assert_eq!(age_struct.target_cum_pop(0, pop_size), pop_size);
    }
}
