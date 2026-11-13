//! Thin `openMalaria` CLI binary built strictly as a sequence of safe `openmalaria` library calls.
#![forbid(unsafe_code)]

use std::process::ExitCode;

use openmalaria::{CliArgs, execute_cli};

fn main() -> ExitCode {
    let args = match CliArgs::parse_env() {
        Ok(args) => args,
        Err(err) => {
            eprintln!("{err}");
            return ExitCode::from(err.exit_code());
        }
    };
    match execute_cli(&args) {
        Ok(_) => ExitCode::SUCCESS,
        Err(err) => {
            eprintln!("{err}");
            ExitCode::from(err.exit_code())
        }
    }
}
