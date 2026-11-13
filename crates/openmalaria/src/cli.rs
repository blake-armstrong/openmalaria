//! Command-line argument parser and execution driver with 100% flag parity against
//! `model/util/CommandLine.cpp` and `model/main.cpp`.

use std::path::{Path, PathBuf};

use om_monitoring::OutputFormat;
use thiserror::Error;

use crate::simulation::OpenMalariaError;

/// Inspection query flags supported by the OpenMalaria CLI (`--print-*`, `--sample-interpolations`).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum InspectionKind {
    ModelOptions,
    AnnualEir,
    Interventions,
    SurveyTimes,
    Genotypes,
    SampleInterpolations,
}

/// High-level outcome returned by [`execute_cli`].
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum CliOutcome {
    PrintedHelpOrVersion,
    ValidatedOnly,
    Inspected(Vec<InspectionKind>),
    CheckpointedAndStopped,
    Simulated,
}

/// CLI argument or execution error with exit-status mapping matching `model/main.cpp`.
#[derive(Debug, Error)]
pub enum CliError {
    #[error("Command-line error: {0}")]
    Usage(String),
    #[error(transparent)]
    Runtime(#[from] OpenMalariaError),
}

impl CliError {
    /// Returns a non-zero exit code matching OpenMalaria C++ conventions (`64` for usage, `1` for runtime).
    #[must_use]
    pub const fn exit_code(&self) -> u8 {
        match self {
            Self::Usage(_) => 64,
            Self::Runtime(_) => 1,
        }
    }
}

/// Parsed OpenMalaria CLI options (`OM::util::CommandLine`).
#[derive(Clone, Debug)]
pub struct CliArgs {
    pub program_name: String,
    pub resource_dir: Option<PathBuf>,
    pub scenario_path: PathBuf,
    pub output_path: PathBuf,
    pub output_format: OutputFormat,
    pub compress_output: bool,
    pub ctsout_path: PathBuf,
    pub checkpoint: bool,
    pub checkpoint_stop: bool,
    pub checkpoint_file: PathBuf,
    pub skip_simulation: bool,
    pub deprecation_warnings: bool,
    pub verbose: bool,
    pub progress: bool,
    pub debug_vector_fitting: bool,
    pub inspections: Vec<InspectionKind>,
    pub show_version: bool,
    pub show_help: bool,
}

impl CliArgs {
    /// Parses `std::env::args()`.
    pub fn parse_env() -> Result<Self, CliError> {
        let raw: Vec<String> = std::env::args().collect();
        Self::parse_from(&raw)
    }

    /// Parses an explicit `argv` slice (element `0` is the executable name) matching `CommandLine::parse`.
    pub fn parse_from(argv: &[String]) -> Result<Self, CliError> {
        let program_name = argv
            .first()
            .cloned()
            .unwrap_or_else(|| "openMalaria".to_owned());
        let mut resource_path: Option<String> = None;
        let mut scenario_file = String::new();
        let mut output_name = String::new();
        let mut output_format = OutputFormat::Txt;
        let mut compress_output = false;
        let mut ctsout_name = String::new();
        let mut checkpoint = false;
        let mut checkpoint_stop = false;
        let mut checkpoint_file = String::new();
        let mut skip_simulation = false;
        let mut deprecation_warnings = true;
        let mut verbose = false;
        let mut progress = false;
        let mut debug_vector_fitting = false;
        let mut inspections = Vec::new();
        let mut show_version = false;
        let mut show_help = false;

        let next_arg = |idx: &mut usize| -> Result<String, CliError> {
            *idx += 1;
            argv.get(*idx).cloned().ok_or_else(|| {
                CliError::Usage("Expected an argument following the last option".into())
            })
        };

        let mut i = 1_usize;
        while i < argv.len() {
            let arg = &argv[i];
            if let Some(long) = arg.strip_prefix("--") {
                match long {
                    "verbose" => verbose = true,
                    "progress" => progress = true,
                    "resource-path" => {
                        if resource_path.is_some() {
                            return Err(CliError::Usage(
                                "--resource-path (or -p) may only be given once".into(),
                            ));
                        }
                        resource_path = Some(next_arg(&mut i)?);
                    }
                    "scenario" => {
                        if !scenario_file.is_empty() {
                            return Err(CliError::Usage(
                                "--scenario argument may only be given once".into(),
                            ));
                        }
                        scenario_file = next_arg(&mut i)?;
                    }
                    "output" => {
                        if !output_name.is_empty() {
                            return Err(CliError::Usage(
                                "--output argument may only be given once".into(),
                            ));
                        }
                        output_name = next_arg(&mut i)?;
                    }
                    "output-format" => match next_arg(&mut i)?.as_str() {
                        "txt" => output_format = OutputFormat::Txt,
                        "bin" => output_format = OutputFormat::Bin,
                        _ => {
                            return Err(CliError::Usage(
                                "--output-format must be txt or bin".into(),
                            ));
                        }
                    },
                    "compress-output" => compress_output = true,
                    "ctsout" => {
                        if !ctsout_name.is_empty() {
                            return Err(CliError::Usage(
                                "--ctsout argument may only be given once".into(),
                            ));
                        }
                        ctsout_name = next_arg(&mut i)?;
                    }
                    "name" => {
                        if !ctsout_name.is_empty()
                            || !output_name.is_empty()
                            || !scenario_file.is_empty()
                        {
                            return Err(CliError::Usage(
                                "--name may not be used along with --scenario, --output or --ctsout"
                                    .into(),
                            ));
                        }
                        let name = next_arg(&mut i)?;
                        scenario_file = format!("scenario{name}.xml");
                        output_name = format!("output{name}");
                        ctsout_name = format!("ctsout{name}.txt");
                    }
                    "validate-only" => skip_simulation = true,
                    "no-deprecation-warnings" => deprecation_warnings = false,
                    "print-model" => {
                        push_unique(&mut inspections, InspectionKind::ModelOptions);
                        skip_simulation = true;
                    }
                    "print-EIR" => {
                        push_unique(&mut inspections, InspectionKind::AnnualEir);
                        skip_simulation = true;
                    }
                    "print-interventions" => {
                        push_unique(&mut inspections, InspectionKind::Interventions);
                        skip_simulation = true;
                    }
                    "print-survey-times" => {
                        push_unique(&mut inspections, InspectionKind::SurveyTimes);
                        skip_simulation = true;
                    }
                    "print-genotypes" => {
                        push_unique(&mut inspections, InspectionKind::Genotypes);
                        skip_simulation = true;
                    }
                    "sample-interpolations" => {
                        push_unique(&mut inspections, InspectionKind::SampleInterpolations);
                        skip_simulation = true;
                    }
                    "checkpoint" => checkpoint = true,
                    "checkpoint-file" => {
                        if !checkpoint_file.is_empty() {
                            return Err(CliError::Usage(
                                "--checkpoint-file argument may only be given once".into(),
                            ));
                        }
                        checkpoint = true;
                        checkpoint_file = next_arg(&mut i)?;
                    }
                    "checkpoint-stop" => {
                        checkpoint = true;
                        checkpoint_stop = true;
                    }
                    "debug-vector-fitting" => debug_vector_fitting = true,
                    "version" => show_version = true,
                    "help" => show_help = true,
                    other => {
                        return Err(CliError::Usage(format!(
                            "Unrecognised command-line option: --{other}"
                        )));
                    }
                }
            } else if let Some(shorts) = arg.strip_prefix('-') {
                if shorts.is_empty() {
                    return Err(CliError::Usage("Unexpected parameter: -".into()));
                }
                let chars: Vec<char> = shorts.chars().collect();
                for (j, &ch) in chars.iter().enumerate() {
                    let is_last = j + 1 == chars.len();
                    match ch {
                        'V' => verbose = true,
                        'p' => {
                            if !is_last {
                                return Err(CliError::Usage(
                                    "a path must be given as next argument after -p".into(),
                                ));
                            }
                            if resource_path.is_some() {
                                return Err(CliError::Usage(
                                    "--resource-path (or -p) may only be given once".into(),
                                ));
                            }
                            resource_path = Some(next_arg(&mut i)?);
                        }
                        'm' => {
                            push_unique(&mut inspections, InspectionKind::ModelOptions);
                            skip_simulation = true;
                        }
                        's' => {
                            if !scenario_file.is_empty() {
                                return Err(CliError::Usage(
                                    "-s argument may only be given once".into(),
                                ));
                            }
                            scenario_file = next_arg(&mut i)?;
                        }
                        'o' => {
                            if !output_name.is_empty() {
                                return Err(CliError::Usage(
                                    "-o argument may only be given once".into(),
                                ));
                            }
                            output_name = next_arg(&mut i)?;
                        }
                        'n' => {
                            if !ctsout_name.is_empty()
                                || !output_name.is_empty()
                                || !scenario_file.is_empty()
                            {
                                return Err(CliError::Usage(
                                    "--name may not be used along with --scenario, --output or --ctsout".into(),
                                ));
                            }
                            let name = next_arg(&mut i)?;
                            scenario_file = format!("scenario{name}.xml");
                            output_name = format!("output{name}");
                            ctsout_name = format!("ctsout{name}.txt");
                        }
                        'c' => checkpoint = true,
                        'v' => show_version = true,
                        'z' => compress_output = true,
                        'h' => show_help = true,
                        other => {
                            return Err(CliError::Usage(format!(
                                "Unrecognised command-line option: -{other}"
                            )));
                        }
                    }
                }
            } else {
                return Err(CliError::Usage(format!("Unexpected parameter: {arg}")));
            }
            i += 1;
        }

        if scenario_file.is_empty() {
            scenario_file = "scenario.xml".to_owned();
        }
        let resolved_output = resolve_output_name(&output_name, output_format, compress_output)?;
        if ctsout_name.is_empty() {
            ctsout_name = "ctsout.txt".to_owned();
        }
        if checkpoint_file.is_empty() {
            checkpoint_file = "checkpoint".to_owned();
        }
        let resource_dir = resource_path.map(PathBuf::from);
        let scenario_path = lookup_resource(resource_dir.as_deref(), &scenario_file);

        Ok(Self {
            program_name,
            resource_dir,
            scenario_path,
            output_path: PathBuf::from(resolved_output),
            output_format,
            compress_output,
            ctsout_path: PathBuf::from(ctsout_name),
            checkpoint,
            checkpoint_stop,
            checkpoint_file: PathBuf::from(checkpoint_file),
            skip_simulation,
            deprecation_warnings,
            verbose,
            progress,
            debug_vector_fitting,
            inspections,
            show_version,
            show_help,
        })
    }
}

/// Resolves the survey output filename and extension (`CommandLine.cpp::resolveOutputName`).
pub fn resolve_output_name(
    raw: &str,
    format: OutputFormat,
    compressed: bool,
) -> Result<String, CliError> {
    let mut ext = match format {
        OutputFormat::Txt => ".txt".to_owned(),
        OutputFormat::Bin => ".bin".to_owned(),
    };
    if compressed {
        ext.push_str(".gz");
    }
    let mut name = if raw.is_empty() {
        "output".to_owned()
    } else {
        raw.to_owned()
    };
    if Path::new(&name).extension().is_none() {
        name.push_str(&ext);
    } else if !name.ends_with(&ext) {
        return Err(CliError::Usage(format!(
            "Output filename \"{name}\" must end in \"{ext}\""
        )));
    }
    Ok(name)
}

fn lookup_resource(resource_dir: Option<&Path>, rel_or_abs: &str) -> PathBuf {
    let p = Path::new(rel_or_abs);
    if p.is_absolute() {
        p.to_path_buf()
    } else if let Some(dir) = resource_dir {
        dir.join(p)
    } else {
        p.to_path_buf()
    }
}

fn push_unique(vec: &mut Vec<InspectionKind>, item: InspectionKind) {
    if !vec.contains(&item) {
        vec.push(item);
    }
}
