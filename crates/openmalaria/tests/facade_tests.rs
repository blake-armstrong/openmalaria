//! Integration tests for the `openmalaria` public Rust library and CLI driver.

use openmalaria::{
    CliArgs, CliOutcome, InspectionKind, OutputFormat, Scenario, Simulation, execute_cli,
    resolve_output_name, run_seed_sweep, validate_scenario_file,
};

fn test_dir() -> std::path::PathBuf {
    std::path::PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../../test"))
}

#[test]
fn cli_parser_and_inspection_queries_match_command_line_spec() {
    assert_eq!(
        resolve_output_name("", OutputFormat::Txt, false).unwrap(),
        "output.txt"
    );
    assert_eq!(
        resolve_output_name("custom", OutputFormat::Bin, true).unwrap(),
        "custom.bin.gz"
    );
    assert!(resolve_output_name("bad.txt", OutputFormat::Bin, false).is_err());

    let argv = vec![
        "openMalaria".into(),
        "-p".into(),
        test_dir().to_string_lossy().into_owned(),
        "-s".into(),
        "scenario2ITNs.xml".into(),
        "-m".into(),
        "--print-EIR".into(),
        "--print-genotypes".into(),
    ];
    let args = CliArgs::parse_from(&argv).unwrap();
    assert!(args.skip_simulation);
    assert_eq!(
        args.inspections,
        vec![
            InspectionKind::ModelOptions,
            InspectionKind::AnnualEir,
            InspectionKind::Genotypes
        ]
    );
    let outcome = execute_cli(&args).unwrap();
    assert_eq!(outcome, CliOutcome::Inspected(args.inspections));
}

#[test]
fn simulation_builder_stepping_and_seed_sweep_succeed() {
    let dir = test_dir();
    let warn = validate_scenario_file(dir.join("scenario1.xml"), Some(&dir)).unwrap();
    assert!(warn.is_none());

    let scenario = Scenario::from_xml_file(dir.join("scenario1.xml"))
        .unwrap()
        .with_pop_size(40);
    let mut sim = Simulation::builder(scenario.clone())
        .with_resource_dir(&dir)
        .build()
        .unwrap();
    sim.warmup_and_calibrate().unwrap();
    let ckpt = sim.to_checkpoint_bytes().unwrap();
    let mut steps = 0_usize;
    while sim.step().unwrap() {
        steps += 1;
    }
    assert!(steps > 0);
    let stepped_out = sim.finish().unwrap();

    let mut sim2 = Simulation::builder(scenario.clone())
        .with_resource_dir(&dir)
        .build()
        .unwrap();
    sim2.restore_checkpoint_bytes(&ckpt).unwrap();
    let resumed_out = sim2.run_main_phase().unwrap();
    assert_eq!(stepped_out, resumed_out);

    let sweep = run_seed_sweep(
        &scenario,
        &[1, 2, 3],
        &openmalaria::SimulationConfig {
            resource_dir: Some(dir),
            ..Default::default()
        },
        Some(2),
    )
    .unwrap();
    assert_eq!(sweep.len(), 3);
}
