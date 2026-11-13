//! Thin `PyO3` Python bindings for the safe Rust `openmalaria` library.
//!
//! Contains zero simulation logic; every operation delegates directly to `openmalaria` while
//! releasing the Python GIL during warmup, stepping, calibration, and Rayon batch sweeps.

use std::path::PathBuf;

use openmalaria::{
    SCHEMA_VERSION, Scenario, Simulation, SimulationConfig, SimulationOutput,
    validate_scenario_file, validate_scenario_xml,
};
use pyo3::exceptions::{PyRuntimeError, PyValueError};
use pyo3::prelude::*;
use pyo3::types::{PyBytes, PyDict};

fn val_err(e: impl std::fmt::Display) -> PyErr {
    PyValueError::new_err(e.to_string())
}

fn rt_err(e: impl std::fmt::Display) -> PyErr {
    PyRuntimeError::new_err(e.to_string())
}

/// Validated OpenMalaria Schema v50 scenario with immutable fluent override methods.
#[pyclass(name = "Scenario", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyScenario {
    inner: Scenario,
    resource_dir: Option<PathBuf>,
}

#[pymethods]
impl PyScenario {
    /// Loads and validates a scenario XML file from `path`.
    #[staticmethod]
    #[pyo3(signature = (path, resource_dir=None))]
    pub fn from_xml(path: PathBuf, resource_dir: Option<PathBuf>) -> PyResult<Self> {
        let inner = Scenario::from_xml_file(&path).map_err(val_err)?;
        let resolved_dir = resource_dir.or_else(|| path.parent().map(PathBuf::from));
        Ok(Self {
            inner,
            resource_dir: resolved_dir,
        })
    }

    /// Parses and validates an in-memory scenario XML string.
    #[staticmethod]
    #[pyo3(signature = (xml, resource_dir=None))]
    pub fn from_xml_str(xml: &str, resource_dir: Option<PathBuf>) -> PyResult<Self> {
        let inner = Scenario::from_xml_str(xml).map_err(val_err)?;
        Ok(Self {
            inner,
            resource_dir,
        })
    }

    /// Re-runs Schema v50 post-validation, returning an optional deprecation warning string.
    pub fn validate(&self) -> PyResult<Option<String>> {
        self.inner.validate().map_err(val_err)
    }

    /// Returns a cloned `Scenario` with `<computationParameters iseed="..."/>` overridden.
    #[must_use]
    pub fn with_seed(&self, seed: i32) -> Self {
        Self {
            inner: self.inner.clone().with_seed(seed),
            resource_dir: self.resource_dir.clone(),
        }
    }

    /// Returns a cloned `Scenario` with `<demography popSize="..."/>` overridden.
    #[must_use]
    pub fn with_pop_size(&self, pop_size: i32) -> Self {
        Self {
            inner: self.inner.clone().with_pop_size(pop_size),
            resource_dir: self.resource_dir.clone(),
        }
    }

    /// Returns a cloned `Scenario` with model parameter `number` set to `value`.
    #[must_use]
    pub fn with_parameter(&self, number: i32, value: f64) -> Self {
        Self {
            inner: self.inner.clone().with_parameter(number, value),
            resource_dir: self.resource_dir.clone(),
        }
    }

    /// Returns a cloned `Scenario` with `<ModelOptions>` `name` set to `value`.
    #[must_use]
    pub fn with_option(&self, name: &str, value: bool) -> Self {
        Self {
            inner: self.inner.clone().with_option(name, value),
            resource_dir: self.resource_dir.clone(),
        }
    }

    #[getter]
    pub fn name(&self) -> &str {
        &self.inner.name
    }

    #[getter]
    pub const fn seed(&self) -> i32 {
        self.inner.model.iseed
    }

    #[getter]
    pub const fn pop_size(&self) -> i32 {
        self.inner.demography.pop_size
    }

    #[getter]
    pub const fn schema_version(&self) -> i32 {
        self.inner.schema_version
    }

    #[getter]
    pub fn resource_dir(&self) -> Option<String> {
        self.resource_dir
            .as_ref()
            .map(|p| p.to_string_lossy().into_owned())
    }
}

/// Completed simulation outputs (columnar survey arrays, optional continuous series, and text).
#[pyclass(name = "SimulationResult", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PySimulationResult {
    inner: SimulationOutput,
}

#[pymethods]
impl PySimulationResult {
    /// Returns survey outputs as `{"survey": [...], "group": [...], "measure": [...], "value": [...]}`.
    pub fn surveys_dict<'py>(&self, py: Python<'py>) -> PyResult<Bound<'py, PyDict>> {
        let d = PyDict::new(py);
        d.set_item("survey", &self.inner.surveys.surveys)?;
        d.set_item("group", &self.inner.surveys.groups)?;
        d.set_item("measure", &self.inner.surveys.measures)?;
        d.set_item("value", &self.inner.surveys.values)?;
        Ok(d)
    }

    /// Returns survey outputs as a dictionary of 1-D `numpy.ndarray` columns.
    pub fn surveys_numpy<'py>(&self, py: Python<'py>) -> PyResult<Bound<'py, PyDict>> {
        let np = py.import("numpy")?;
        let d = PyDict::new(py);
        d.set_item("survey", np.call_method1("asarray", (&self.inner.surveys.surveys,))?)?;
        d.set_item("group", np.call_method1("asarray", (&self.inner.surveys.groups,))?)?;
        d.set_item("measure", np.call_method1("asarray", (&self.inner.surveys.measures,))?)?;
        d.set_item("value", np.call_method1("asarray", (&self.inner.surveys.values,))?)?;
        Ok(d)
    }

    /// Returns continuous time-series columns (`{header: [values...]}`) if `<continuous>` was enabled.
    pub fn continuous_dict<'py>(&self, py: Python<'py>) -> PyResult<Option<Bound<'py, PyDict>>> {
        let Some(cts) = &self.inner.continuous else {
            return Ok(None);
        };
        let d = PyDict::new(py);
        for (hdr, col) in cts.headers.iter().zip(&cts.columns) {
            d.set_item(hdr, col)?;
        }
        Ok(Some(d))
    }

    /// Returns continuous time-series columns as `numpy.ndarray`s if `<continuous>` was enabled.
    pub fn continuous_numpy<'py>(&self, py: Python<'py>) -> PyResult<Option<Bound<'py, PyDict>>> {
        let Some(cts) = &self.inner.continuous else {
            return Ok(None);
        };
        let np = py.import("numpy")?;
        let d = PyDict::new(py);
        for (hdr, col) in cts.headers.iter().zip(&cts.columns) {
            d.set_item(hdr, np.call_method1("asarray", (col,))?)?;
        }
        Ok(Some(d))
    }

    #[getter]
    pub fn surveys_text(&self) -> &str {
        &self.inner.surveys_text
    }

    #[getter]
    pub fn continuous_text(&self) -> Option<&str> {
        self.inner.continuous_text.as_deref()
    }

    #[getter]
    pub const fn all_cause_imr(&self) -> f64 {
        self.inner.all_cause_imr
    }

    #[getter]
    pub fn num_survey_rows(&self) -> usize {
        self.inner.surveys.values.len()
    }
}

/// Stateful, instance-owned OpenMalaria simulation handle supporting step-by-step execution
/// and in-memory checkpoint branching.
#[pyclass(name = "Simulation", module = "openmalaria._core")]
pub struct PySimulation {
    inner: Simulation,
}

#[pymethods]
impl PySimulation {
    #[new]
    #[pyo3(signature = (scenario, resource_dir=None, verbose=false, progress=false))]
    pub fn new(
        scenario: &PyScenario,
        resource_dir: Option<PathBuf>,
        verbose: bool,
        progress: bool,
    ) -> PyResult<Self> {
        let cfg = SimulationConfig {
            resource_dir: resource_dir.or_else(|| scenario.resource_dir.clone()),
            verbose,
            progress,
        };
        let inner = Simulation::with_config(scenario.inner.clone(), cfg).map_err(rt_err)?;
        Ok(Self { inner })
    }

    #[getter]
    pub const fn interv_days(&self) -> i32 {
        self.inner.interv_days()
    }

    #[getter]
    pub const fn now_days(&self) -> i32 {
        self.inner.now_days()
    }

    #[getter]
    pub fn population_size(&self) -> usize {
        self.inner.population_size()
    }

    #[getter]
    pub fn current_kappa(&self) -> f64 {
        self.inner.current_kappa()
    }

    pub fn run_warmup(&mut self, py: Python<'_>) -> PyResult<()> {
        py.allow_threads(|| self.inner.run_warmup()).map_err(rt_err)
    }

    pub fn calibrate_eir(&mut self, py: Python<'_>) -> PyResult<()> {
        py.allow_threads(|| self.inner.calibrate_eir()).map_err(rt_err)
    }

    pub fn begin_main_phase(&mut self) {
        self.inner.begin_main_phase();
    }

    pub fn warmup_and_calibrate(&mut self, py: Python<'_>) -> PyResult<()> {
        py.allow_threads(|| self.inner.warmup_and_calibrate())
            .map_err(rt_err)
    }

    pub fn step(&mut self, py: Python<'_>) -> PyResult<bool> {
        py.allow_threads(|| self.inner.step()).map_err(rt_err)
    }

    pub fn run_main_phase(&mut self, py: Python<'_>) -> PyResult<PySimulationResult> {
        let out = py
            .allow_threads(|| self.inner.run_main_phase())
            .map_err(rt_err)?;
        Ok(PySimulationResult { inner: out })
    }

    pub fn finish(&mut self) -> PyResult<PySimulationResult> {
        let out = self.inner.finish().map_err(rt_err)?;
        Ok(PySimulationResult { inner: out })
    }

    pub fn run(&mut self, py: Python<'_>) -> PyResult<PySimulationResult> {
        let out = py.allow_threads(|| self.inner.run()).map_err(rt_err)?;
        Ok(PySimulationResult { inner: out })
    }

    pub fn to_checkpoint_bytes<'py>(&self, py: Python<'py>) -> PyResult<Bound<'py, PyBytes>> {
        let bytes = self.inner.to_checkpoint_bytes().map_err(rt_err)?;
        Ok(PyBytes::new(py, &bytes))
    }

    pub fn restore_checkpoint_bytes(&mut self, data: &[u8]) -> PyResult<()> {
        self.inner.restore_checkpoint_bytes(data).map_err(rt_err)
    }
}

/// Validates a scenario XML file on disk and returns an optional deprecation warning.
#[pyfunction]
#[pyo3(signature = (path, resource_dir=None))]
pub fn validate_scenario(path: PathBuf, resource_dir: Option<PathBuf>) -> PyResult<Option<String>> {
    let dir = resource_dir.or_else(|| path.parent().map(PathBuf::from));
    validate_scenario_file(&path, dir.as_deref()).map_err(val_err)
}

/// Runs a scenario XML file end-to-end while releasing the GIL.
#[pyfunction]
#[pyo3(signature = (path, resource_dir=None))]
pub fn run_scenario(
    py: Python<'_>,
    path: PathBuf,
    resource_dir: Option<PathBuf>,
) -> PyResult<PySimulationResult> {
    let dir = resource_dir.or_else(|| path.parent().map(PathBuf::from));
    let out = py
        .allow_threads(|| openmalaria::run_scenario_file(&path, dir.as_deref()))
        .map_err(rt_err)?;
    Ok(PySimulationResult { inner: out })
}

/// Runs a scenario XML string end-to-end while releasing the GIL.
#[pyfunction]
#[pyo3(signature = (xml, resource_dir=None))]
pub fn run_scenario_xml(
    py: Python<'_>,
    xml: &str,
    resource_dir: Option<PathBuf>,
) -> PyResult<PySimulationResult> {
    let out = py
        .allow_threads(|| validate_scenario_xml(xml, resource_dir.as_deref()).and_then(|_| {
            openmalaria::run_scenario_xml(xml, resource_dir.as_deref())
        }))
        .map_err(rt_err)?;
    Ok(PySimulationResult { inner: out })
}

/// Executes a list of `Scenario` instances in parallel across a Rayon thread pool with the GIL released.
#[pyfunction]
#[pyo3(signature = (scenarios, resource_dir=None, threads=None))]
pub fn run_batch(
    py: Python<'_>,
    scenarios: Vec<PyScenario>,
    resource_dir: Option<PathBuf>,
    threads: Option<usize>,
) -> PyResult<Vec<PySimulationResult>> {
    let inferred_dir = resource_dir.or_else(|| scenarios.first().and_then(|s| s.resource_dir.clone()));
    let raw_scenarios: Vec<Scenario> = scenarios.into_iter().map(|s| s.inner).collect();
    let cfg = SimulationConfig {
        resource_dir: inferred_dir,
        ..SimulationConfig::default()
    };
    let outputs = py
        .allow_threads(|| openmalaria::run_batch(&raw_scenarios, &cfg, threads))
        .map_err(rt_err)?;
    Ok(outputs
        .into_iter()
        .map(|inner| PySimulationResult { inner })
        .collect())
}

#[pymodule]
fn _core(m: &Bound<'_, PyModule>) -> PyResult<()> {
    m.add("SCHEMA_VERSION", SCHEMA_VERSION)?;
    m.add_class::<PyScenario>()?;
    m.add_class::<PySimulation>()?;
    m.add_class::<PySimulationResult>()?;
    m.add_function(wrap_pyfunction!(validate_scenario, m)?)?;
    m.add_function(wrap_pyfunction!(run_scenario, m)?)?;
    m.add_function(wrap_pyfunction!(run_scenario_xml, m)?)?;
    m.add_function(wrap_pyfunction!(run_batch, m)?)?;
    Ok(())
}
