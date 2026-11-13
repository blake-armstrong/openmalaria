//! Execution driver for parsed [`CliArgs`] (`model/main.cpp` + help/version banner).

use om_schema::{SCHEMA_VERSION, Scenario};
use om_sim::SimulationConfig;

use crate::cli::{CliArgs, CliError, CliOutcome, InspectionKind};
use crate::simulation::{OpenMalariaError, Simulation};

/// Executes a parsed [`CliArgs`] workflow end-to-end (`model/main.cpp`).
pub fn execute_cli(args: &CliArgs) -> Result<CliOutcome, CliError> {
    if args.show_version || args.show_help {
        print_banner_and_help(args);
        return Ok(CliOutcome::PrintedHelpOrVersion);
    }

    let scenario = Scenario::from_xml_file(&args.scenario_path).map_err(OpenMalariaError::from)?;
    if let Some(warn) = scenario.validate().map_err(OpenMalariaError::from)?
        && args.deprecation_warnings
    {
        eprintln!("Warning: {warn}");
    }

    let cfg = SimulationConfig {
        resource_dir: args.resource_dir.clone(),
        verbose: args.verbose,
        progress: args.progress,
    };
    let mut sim = Simulation::with_config(scenario, cfg)?;

    for &kind in &args.inspections {
        let text = match kind {
            InspectionKind::ModelOptions => sim.engine().format_model_details(),
            InspectionKind::AnnualEir => sim.engine().format_annual_eir(),
            InspectionKind::Interventions => sim.engine().format_interventions(),
            InspectionKind::SurveyTimes => sim.engine().format_survey_times(),
            InspectionKind::Genotypes => sim.engine().format_genotypes(),
            InspectionKind::SampleInterpolations => sim.engine().format_interpolations(),
        };
        print!("{text}");
    }

    if args.skip_simulation {
        return Ok(if args.inspections.is_empty() {
            CliOutcome::ValidatedOnly
        } else {
            CliOutcome::Inspected(args.inspections.clone())
        });
    }

    let started_from_ckpt = args.checkpoint && args.checkpoint_file.is_file();
    if started_from_ckpt {
        sim.restore_checkpoint_file(&args.checkpoint_file)?;
    } else {
        sim.warmup_and_calibrate()?;
        if args.checkpoint {
            sim.save_checkpoint_file(&args.checkpoint_file, false)?;
            if args.checkpoint_stop {
                eprintln!("Checkpoint test: checkpoint written; exiting...");
                return Ok(CliOutcome::CheckpointedAndStopped);
            }
        }
    }

    sim.run_main_phase()?;
    let compress_cts = args
        .ctsout_path
        .extension()
        .is_some_and(|e| e.eq_ignore_ascii_case("gz"));
    sim.write_output_files(
        &args.output_path,
        args.output_format,
        args.compress_output,
        &args.ctsout_path,
        compress_cts,
    )?;
    Ok(CliOutcome::Simulated)
}

fn print_banner_and_help(args: &CliArgs) {
    eprintln!(
        "OpenMalaria simulator of malaria epidemiology and control (Safe Rust edition).\n\
         \tschema version:\t{SCHEMA_VERSION}\n\
         \tprogram version:\t{}\n",
        env!("CARGO_PKG_VERSION")
    );
    if args.show_help {
        eprintln!(
            "Usage: {} [options]\n\
             Options:\n\
             \x20-V --verbose               Verbose output\n\
             \x20-p --resource-path PATH    Resource lookup directory\n\
             \x20-s --scenario FILE.xml     Scenario XML file (default: scenario.xml)\n\
             \x20-o --output FILE           Survey output file (default: output.txt)\n\
             \x20   --output-format txt|bin Survey output format\n\
             \x20   --ctsout FILE.txt       Continuous output file (default: ctsout.txt)\n\
             \x20-n --name NAME             Shorthand for scenarioNAME.xml / outputNAME / ctsoutNAME.txt\n\
             \x20-z --compress-output       Gzip-compress survey output (.gz)\n\
             \x20   --validate-only         Validate scenario without simulating\n\
             \x20-m --print-model           Print non-default model options and exit\n\
             \x20   --print-EIR             Print annual EIR and exit\n\
             \x20   --print-interventions   Print intervention details and exit\n\
             \x20   --print-survey-times    Print survey schedule and exit\n\
             \x20   --print-genotypes       Print parasite genotype IDs and exit\n\
             \x20   --sample-interpolations Sample age-group interpolators and exit\n\
             \x20-c --checkpoint            Read/write checkpoint before main phase\n\
             \x20   --checkpoint-file FILE  Base name for checkpoint files (default: checkpoint)\n\
             \x20   --checkpoint-stop       Exit immediately after writing checkpoint\n\
             \x20-v --version               Print schema and program version\n\
             \x20-h --help                  Print this help message",
            args.program_name
        );
    }
}
