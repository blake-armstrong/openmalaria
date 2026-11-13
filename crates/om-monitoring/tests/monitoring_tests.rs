//! Unit and property-based tests for `om-monitoring`.

use om_core::SimClock;
use om_monitoring::{
    ContinuousReporter, ContinuousSource, CtsMetric, CtsValue, DeployMethod, HostMonCtx,
    MEASURE_DEFS, Measure, MonitoringState, format_cpp_g6,
};
use om_schema::Scenario;
use proptest::prelude::*;

fn fmt_g6(v: f64) -> String {
    let mut s = String::new();
    format_cpp_g6(v, &mut s);
    s
}

#[test]
fn measure_defs_match_enum_discriminants() {
    for (idx, def) in MEASURE_DEFS.iter().enumerate() {
        assert_eq!(def.measure.idx(), idx, "mismatch at {}", def.name);
    }
    assert_eq!(Measure::COUNT, 90);
}

#[test]
fn cpp_g6_matches_golden_ostream_examples() {
    assert_eq!(fmt_g6(0.0), "0");
    assert_eq!(fmt_g6(18.735), "18.735");
    assert_eq!(fmt_g6(23.81384), "23.8138");
    assert_eq!(fmt_g6(0.05894431), "0.0589443");
    assert_eq!(fmt_g6(0.005074021), "0.00507402");
    assert_eq!(fmt_g6(7_360_291.0), "7.36029e+06");
    assert_eq!(fmt_g6(7_385_300.0), "7.3853e+06");
    assert_eq!(fmt_g6(0.00009999999), "0.0001");
    assert_eq!(fmt_g6(0.0000123456), "1.23456e-05");
}

#[test]
fn overflow_age_bin_is_allocated_in_condition_sum_but_excluded_from_output() {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
    let scenario = Scenario::from_xml_file(path).unwrap();
    let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scenario, 1, false).unwrap();
    let cond_key = mon.setup_condition("nHost", 10.0, 20.0, false).unwrap();
    assert!(!mon.check_condition(cond_key));

    mon.init_main_sim();
    let overflow_bin = mon.age_groups.len() - 1;
    mon.record_host_stat(
        Measure::NHost,
        HostMonCtx { age_group: 0, cohort_set: 0 },
        5.0,
        0,
        0,
        0,
    );
    mon.record_host_stat(
        Measure::NHost,
        HostMonCtx { age_group: overflow_bin, cohort_set: 0 },
        7.0,
        0,
        0,
        0,
    );
    mon.record_deploy(
        Measure::NMassItns,
        Measure::NEpiItns,
        HostMonCtx { age_group: 0, cohort_set: 0 },
        DeployMethod::Timed,
        1.0,
    );

    // Condition sum includes overflow bin (5 + 7 == 12 inside [10, 20]):
    mon.conclude_survey();
    assert!(mon.check_condition(cond_key));

    // Output rows exclude overflow bin (so survey 1 group 1 nHost == 5, and no group == overflow_bin + 1):
    let cols = mon.to_survey_columns(42.5);
    let nhost_survey1: f64 = cols
        .surveys
        .iter()
        .zip(&cols.measures)
        .zip(&cols.values)
        .filter(|&((&s, &m), _)| s == 1 && m == 0)
        .map(|(_, &v)| v)
        .sum();
    assert_eq!(nhost_survey1, 5.0);
}

#[test]
fn binary_output_header_and_columnar_layout_roundtrip() {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenario1.xml");
    let scenario = Scenario::from_xml_file(path).unwrap();
    let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scenario, 1, false).unwrap();
    mon.init_main_sim();
    mon.record_host_stat(
        Measure::NHost,
        HostMonCtx { age_group: 0, cohort_set: 0 },
        3.0,
        0,
        0,
        0,
    );
    let mut bin = Vec::new();
    mon.write_bin(&mut bin, 15.25).unwrap();
    assert_eq!(&bin[0..8], b"OMOUTBIN");
    let ver = u32::from_le_bytes(bin[8..12].try_into().unwrap());
    let int_rows = u64::from_le_bytes(bin[12..20].try_into().unwrap());
    let dbl_rows = u64::from_le_bytes(bin[20..28].try_into().unwrap());
    assert_eq!(ver, 2);
    let expected_bytes =
        28 + 12 * ((int_rows + dbl_rows) as usize) + 4 * (int_rows as usize) + 8 * (dbl_rows as usize);
    assert_eq!(bin.len(), expected_bytes);
}

struct DummyCts;
impl ContinuousSource for DummyCts {
    fn eval_metric(&mut self, metric: CtsMetric, out: &mut Vec<CtsValue>) {
        match metric {
            CtsMetric::HostDemography => {
                for c in [1, 2, 3, 4, 5] {
                    out.push(CtsValue::Int(c));
                }
            }
            CtsMetric::NV0 | CtsMetric::Alpha => {
                out.push(CtsValue::Float(1340.24));
                out.push(CtsValue::Float(685.264));
                out.push(CtsValue::Float(132.015));
            }
            _ => out.push(CtsValue::Float(1.5)),
        }
    }
}

#[test]
fn continuous_reporter_matches_vec_full_test_headers() {
    let path = concat!(env!("CARGO_MANIFEST_DIR"), "/../../test/scenarioVecFullTest.xml");
    let scenario = Scenario::from_xml_file(path).unwrap();
    let clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let species = vec![
        "arabiensis".to_string(),
        "funestus".to_string(),
        "gambiae_ss".to_string(),
    ];
    let mut cts = ContinuousReporter::new(&clock, &scenario.monitoring, true, &species).unwrap();
    assert!(cts.is_enabled());
    let mut clock_main = clock.clone();
    clock_main.begin_intervention_period();
    cts.update(&clock_main, &mut DummyCts);
    let txt = cts.as_text().unwrap();
    assert!(txt.starts_with("##\t##\ntimestep\tinput EIR\tsimulated EIR\thuman infectiousness\tN_v0(arabiensis)"));
}

proptest! {
    #[test]
    fn prop_cpp_g6_parses_within_6_sig_digits(x in -1e12f64..1e12f64) {
        let s = fmt_g6(x);
        let parsed: f64 = s.parse().unwrap();
        if x.abs() > 1e-9 {
            let rel = ((parsed - x) / x).abs();
            prop_assert!(rel <= 5.0001e-6, "x={x} -> s={s} (rel={rel})");
        }
    }
}
