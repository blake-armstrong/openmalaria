//! Thin `PyO3` Python bindings for the safe Rust `openmalaria` library and its core modules.
//!
//! Contains zero simulation logic; every operation delegates directly to safe `openmalaria`
//! crates (`om-rng`, `om-core`, `om-pkpd`, `om-within-host`, `om-transmission`, `om-monitoring`,
//! `om-schema`, and `om-sim`) while releasing the Python GIL during heavy simulation workloads.

mod domain_py;
mod infection_py;
mod molineaux_py;
mod pkpd_py;
mod rng_core_py;
mod sim_py;

use openmalaria::SCHEMA_VERSION;
use pyo3::exceptions::{PyRuntimeError, PyValueError};
use pyo3::prelude::*;

pub use domain_py::{PyDiagnostic, PyGenotypeRegistry, PyTransmissionSummary};
pub use infection_py::{
    PyEmpiricalModel, PyPennyModel, PyVivaxRelapseSampler, cdf_beta_p, cdf_gamma_p,
    cdf_lognormal_p, cdf_ugaussian_p,
};
pub use molineaux_py::PyMolineauxModel;
pub use pkpd_py::{PyDrugRegistry, PyPatientPkPd};
pub use rng_core_py::{
    PyAgeGroupInterpolator, PyDecayFunction, PyLocalRng, PyMasterRng, PyParameters, PySimClock,
    fourier_exp_idft, fourier_log_coefficients, list_measures, measure_info,
};
pub use sim_py::{
    PyScenario, PySimulation, PySimulationResult, run_batch, run_scenario, run_scenario_xml,
    validate_scenario,
};

pub(crate) fn val_err(e: impl std::fmt::Display) -> PyErr {
    PyValueError::new_err(e.to_string())
}

pub(crate) fn rt_err(e: impl std::fmt::Display) -> PyErr {
    PyRuntimeError::new_err(e.to_string())
}

#[pymodule]
fn _core(m: &Bound<'_, PyModule>) -> PyResult<()> {
    m.add("SCHEMA_VERSION", SCHEMA_VERSION)?;

    // Full Scenario & Simulation orchestration
    m.add_class::<PyScenario>()?;
    m.add_class::<PySimulation>()?;
    m.add_class::<PySimulationResult>()?;
    m.add_function(wrap_pyfunction!(validate_scenario, m)?)?;
    m.add_function(wrap_pyfunction!(run_scenario, m)?)?;
    m.add_function(wrap_pyfunction!(run_scenario_xml, m)?)?;
    m.add_function(wrap_pyfunction!(run_batch, m)?)?;

    // Core PRNG, Clock, Interpolator, Decay, Parameters, Fourier & Monitoring primitives
    m.add_class::<PyMasterRng>()?;
    m.add_class::<PyLocalRng>()?;
    m.add_class::<PySimClock>()?;
    m.add_class::<PyDecayFunction>()?;
    m.add_class::<PyAgeGroupInterpolator>()?;
    m.add_class::<PyParameters>()?;
    m.add_function(wrap_pyfunction!(fourier_exp_idft, m)?)?;
    m.add_function(wrap_pyfunction!(fourier_log_coefficients, m)?)?;
    m.add_function(wrap_pyfunction!(measure_info, m)?)?;
    m.add_function(wrap_pyfunction!(list_measures, m)?)?;

    // Standalone PK/PD, Within-Host Diagnostics/Genotypes/Infections & Entomology/Transmission
    m.add_class::<PyDrugRegistry>()?;
    m.add_class::<PyPatientPkPd>()?;
    m.add_class::<PyGenotypeRegistry>()?;
    m.add_class::<PyDiagnostic>()?;
    m.add_class::<PyTransmissionSummary>()?;
    m.add_class::<PyMolineauxModel>()?;
    m.add_class::<PyPennyModel>()?;
    m.add_class::<PyEmpiricalModel>()?;
    m.add_class::<PyVivaxRelapseSampler>()?;
    m.add_function(wrap_pyfunction!(cdf_ugaussian_p, m)?)?;
    m.add_function(wrap_pyfunction!(cdf_gamma_p, m)?)?;
    m.add_function(wrap_pyfunction!(cdf_beta_p, m)?)?;
    m.add_function(wrap_pyfunction!(cdf_lognormal_p, m)?)?;

    Ok(())
}
