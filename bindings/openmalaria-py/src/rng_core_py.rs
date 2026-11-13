//! Standalone PyO3 bindings for `om-rng`, `om-core`, and `om-monitoring` primitives.

use openmalaria::core::fourier::{exp_idft, log_fourier_coefficients};
use openmalaria::core::unit_parse::{DefaultUnit, duration_to_days, parse_date};
use openmalaria::core::{
    AgeGroupInterpolator, DecayFunction, DecaySample, DecaySpec, InterpKind, Parameter, Parameters,
    SIM_NEVER, SimClock,
};
use openmalaria::monitoring::{MEASURE_DEFS, find_out_measure};
use openmalaria::rng::{LocalRng, MasterRng, RngCore};
use openmalaria::within_host::params_from_scenario;
use pyo3::prelude::*;

use crate::sim_py::PyScenario;
use crate::val_err;

/// Master cryptographic `ChaCha<8>` RNG using OpenMalaria's custom IV (`om_rng::MasterRng`).
#[pyclass(name = "MasterRng", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyMasterRng {
    pub(crate) inner: MasterRng,
}

#[pymethods]
impl PyMasterRng {
    #[new]
    #[pyo3(signature = (seed, stream=0))]
    pub fn new(seed: u64, stream: u64) -> Self {
        Self {
            inner: MasterRng::new(seed, stream),
        }
    }

    pub fn reseed(&mut self, seed: u64, stream: u64) {
        self.inner.seed(seed, stream);
    }

    pub fn spawn_local(&mut self) -> PyLocalRng {
        PyLocalRng {
            inner: LocalRng::from_master(&mut self.inner),
        }
    }

    pub fn uniform_01(&mut self) -> f64 {
        self.inner.uniform_01()
    }
}

/// Per-host / per-submodel 256-bit `Xoshiro256+` RNG with pure-Rust GSL 2.8 variates (`om_rng::LocalRng`).
#[pyclass(name = "LocalRng", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyLocalRng {
    pub(crate) inner: LocalRng,
}

#[pymethods]
impl PyLocalRng {
    #[new]
    #[pyo3(signature = (seed, stream=0))]
    pub const fn new(seed: u64, stream: u64) -> Self {
        Self {
            inner: LocalRng::new(seed, stream),
        }
    }

    #[staticmethod]
    pub const fn from_words(a: u64, b: u64, c: u64, d: u64) -> Self {
        Self {
            inner: LocalRng::from_words(a, b, c, d),
        }
    }

    #[staticmethod]
    pub fn from_master(master: &mut PyMasterRng) -> Self {
        Self {
            inner: LocalRng::from_master(&mut master.inner),
        }
    }

    pub fn spawn_child(&mut self) -> Self {
        Self {
            inner: LocalRng::from_local(&mut self.inner),
        }
    }

    pub fn gen_u64(&mut self) -> u64 {
        self.inner.core_mut().gen_u64()
    }

    pub fn uniform_01(&mut self) -> f64 {
        self.inner.uniform_01()
    }

    pub fn uniform_int(&mut self, n: i32) -> PyResult<i32> {
        if n <= 0 {
            return Err(val_err("uniform_int requires n > 0"));
        }
        Ok(self.inner.uniform(n))
    }

    pub fn bernoulli(&mut self, prob: f64) -> PyResult<bool> {
        if !prob.is_finite() {
            return Err(val_err("bernoulli probability must be finite"));
        }
        Ok(self.inner.bernoulli(prob))
    }

    #[pyo3(signature = (mean=0.0, std=1.0))]
    pub fn gauss(&mut self, mean: f64, std: f64) -> f64 {
        self.inner.gauss(mean, std)
    }

    pub fn gamma(&mut self, a: f64, b: f64) -> PyResult<f64> {
        if a <= 0.0 || b <= 0.0 {
            return Err(val_err("gamma requires shape a > 0 and scale b > 0"));
        }
        Ok(self.inner.gamma(a, b))
    }

    pub fn log_normal(&mut self, meanlog: f64, stdlog: f64) -> f64 {
        self.inner.log_normal(meanlog, stdlog)
    }

    pub fn beta(&mut self, a: f64, b: f64) -> PyResult<f64> {
        if a <= 0.0 || b <= 0.0 {
            return Err(val_err("beta requires a > 0 and b > 0"));
        }
        Ok(self.inner.beta(a, b))
    }

    pub fn beta_with_mean(&mut self, mean: f64, b: f64) -> PyResult<f64> {
        if !(0.0..1.0).contains(&mean) || mean == 0.0 || b <= 0.0 {
            return Err(val_err("beta_with_mean requires 0 < mean < 1 and b > 0"));
        }
        Ok(self.inner.beta_with_mean(mean, b))
    }

    pub fn poisson(&mut self, lam: f64) -> PyResult<i32> {
        self.inner.try_poisson(lam).map_err(val_err)
    }

    pub fn weibull(&mut self, scale: f64, shape: f64) -> PyResult<f64> {
        if scale <= 0.0 || shape <= 0.0 {
            return Err(val_err("weibull requires scale > 0 and shape > 0"));
        }
        Ok(self.inner.weibull(scale, shape))
    }
}

/// Instance-owned simulation clock (`om_core::SimClock`).
#[pyclass(name = "SimClock", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PySimClock {
    pub(crate) inner: SimClock,
}

#[pymethods]
impl PySimClock {
    #[new]
    #[pyo3(signature = (interval_days=5, max_age_years=90.0))]
    pub fn new(interval_days: i32, max_age_years: f64) -> PyResult<Self> {
        let inner = SimClock::new(interval_days, max_age_years).map_err(val_err)?;
        Ok(Self { inner })
    }

    #[getter]
    pub const fn one_ts(&self) -> i32 {
        self.inner.one_ts()
    }

    #[getter]
    pub const fn steps_per_year(&self) -> usize {
        self.inner.steps_per_year()
    }

    #[getter]
    pub const fn years_per_step(&self) -> f64 {
        self.inner.years_per_step()
    }

    #[getter]
    pub const fn max_human_age_days(&self) -> i32 {
        self.inner.max_human_age()
    }

    #[getter]
    pub const fn now_days(&self) -> i32 {
        self.inner.now()
    }

    #[getter]
    pub const fn ts0_days(&self) -> i32 {
        self.inner.ts0()
    }

    #[getter]
    pub const fn ts1_days(&self) -> i32 {
        self.inner.ts1()
    }

    pub fn reset_for_warmup(&mut self) {
        self.inner.reset_for_warmup();
    }

    pub fn start_update(&mut self) {
        self.inner.start_update();
    }

    pub fn end_update(&mut self) {
        self.inner.end_update();
    }

    #[pyo3(signature = (raw, default_unit="days"))]
    pub fn parse_duration_days(&self, raw: &str, default_unit: &str) -> PyResult<f64> {
        let unit = match default_unit {
            "none" => DefaultUnit::None,
            "days" | "d" => DefaultUnit::Days,
            "years" | "y" => DefaultUnit::Years,
            "steps" | "t" => DefaultUnit::Steps,
            other => return Err(val_err(format!("unknown default_unit '{other}'"))),
        };
        duration_to_days(Some(&self.inner), raw, unit).map_err(val_err)
    }

    pub fn parse_date_days(&self, raw: &str) -> PyResult<Option<i32>> {
        let d = parse_date(&self.inner, raw).map_err(val_err)?;
        Ok((d != SIM_NEVER).then_some(d))
    }
}

/// Decay curve for vaccines, ITNs, IRS, and vector interventions (`om_core::DecayFunction`).
#[pyclass(name = "DecayFunction", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyDecayFunction {
    inner: DecayFunction,
}

#[pymethods]
impl PyDecayFunction {
    #[new]
    #[pyo3(signature = (function="exponential", l=None, k=1.0, cv=0.0, increasing=false, initial_efficacy=1.0, clock=None))]
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        function: &str,
        l: Option<String>,
        k: f64,
        cv: f64,
        increasing: bool,
        initial_efficacy: f64,
        clock: Option<&PySimClock>,
    ) -> PyResult<Self> {
        let spec = DecaySpec {
            function: function.to_owned(),
            l,
            k,
            cv,
            increasing,
            initial_efficacy,
            ..DecaySpec::default()
        };
        let clk_ref = clock.map(|c| &c.inner);
        let inner = DecayFunction::from_spec(&spec, clk_ref, "DecayFunction").map_err(val_err)?;
        Ok(Self { inner })
    }

    #[pyo3(signature = (age_days, het_factor=1.0))]
    pub fn eval(&self, age_days: f64, het_factor: f64) -> f64 {
        self.inner
            .eval(age_days, DecaySample::from_factor(het_factor))
    }

    #[pyo3(signature = (ages_days, het_factor=1.0))]
    pub fn eval_curve(&self, ages_days: Vec<f64>, het_factor: f64) -> Vec<f64> {
        let sample = DecaySample::from_factor(het_factor);
        ages_days
            .into_iter()
            .map(|t| self.inner.eval(t, sample))
            .collect()
    }

    pub fn sample_het_factor(&self, rng: &mut PyLocalRng) -> f64 {
        self.inner.het_sample(&mut rng.inner).factor()
    }

    pub fn sample_age_of_decay(&self, clock: &PySimClock, rng: &mut PyLocalRng) -> i32 {
        self.inner
            .sample_age_of_decay(&clock.inner, &mut rng.inner)
    }
}

/// Age-group step or piecewise-linear interpolator (`om_core::AgeGroupInterpolator`).
#[pyclass(name = "AgeGroupInterpolator", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyAgeGroupInterpolator {
    inner: AgeGroupInterpolator,
}

#[pymethods]
impl PyAgeGroupInterpolator {
    #[new]
    #[pyo3(signature = (groups, interpolation="linear", max_age_years=90.0))]
    pub fn new(
        groups: Vec<(f64, f64)>,
        interpolation: &str,
        max_age_years: f64,
    ) -> PyResult<Self> {
        let kind = InterpKind::from_xml(Some(interpolation)).map_err(val_err)?;
        let max_days = (max_age_years * 365.0).floor() as i32;
        let inner = AgeGroupInterpolator::from_groups(&groups, kind, max_days, "ageGroup")
            .map_err(val_err)?;
        Ok(Self { inner })
    }

    pub fn eval(&self, age_years: f64) -> f64 {
        self.inner.eval(age_years)
    }

    pub fn eval_many(&self, ages_years: Vec<f64>) -> Vec<f64> {
        ages_years.into_iter().map(|a| self.inner.eval(a)).collect()
    }

    pub fn scale(&mut self, factor: f64) {
        self.inner.scale(factor);
    }

    #[getter]
    pub fn first_global_maximum(&self) -> f64 {
        self.inner.first_global_maximum()
    }
}

/// Dense epidemiological parameter table (`om_core::Parameters`).
#[pyclass(name = "Parameters", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyParameters {
    inner: Parameters,
}

#[pymethods]
impl PyParameters {
    #[staticmethod]
    pub fn base() -> PyResult<Self> {
        let inner =
            Parameters::from_xml_entries(openmalaria::core::ModelName::Base, []).map_err(val_err)?;
        Ok(Self { inner })
    }

    #[staticmethod]
    pub fn from_scenario(scenario: &PyScenario) -> PyResult<Self> {
        let inner = params_from_scenario(&scenario.inner).map_err(val_err)?;
        Ok(Self { inner })
    }

    pub fn get(&self, xml_number: i32) -> PyResult<f64> {
        let code = Parameter::from_xml_number(xml_number)
            .ok_or_else(|| val_err(format!("invalid parameter XML number {xml_number}")))?;
        self.inner.try_get(code).map_err(val_err)
    }
}

/// Evaluates `exp(IDFT(coeffs))` over `length` points (`om_core::fourier::exp_idft`).
#[pyfunction]
#[pyo3(signature = (coeffs, length=365, r_angle=0.0))]
pub fn fourier_exp_idft(coeffs: Vec<f64>, length: usize, r_angle: f64) -> PyResult<Vec<f64>> {
    if length == 0 {
        return Err(val_err("length must be > 0"));
    }
    let mut out = vec![0.0_f64; length];
    exp_idft(&mut out, &coeffs, r_angle).map_err(val_err)?;
    Ok(out)
}

/// Computes `2 * n_harmonics + 1` Fourier coefficients of `ln(series)` (`log_fourier_coefficients`).
#[pyfunction]
pub fn fourier_log_coefficients(series: Vec<f64>, n_harmonics: usize) -> PyResult<Vec<f64>> {
    let mut fc = vec![0.0_f64; 2 * n_harmonics + 1];
    log_fourier_coefficients(&series, &mut fc).map_err(val_err)?;
    Ok(fc)
}

#[derive(FromPyObject)]
pub enum IntOrStr {
    Int(i32),
    Str(String),
}

/// Resolves an OpenMalaria survey `OutMeasure` by name or output ID (`(out_id, name, is_double)`).
#[pyfunction]
pub fn measure_info(query: IntOrStr) -> PyResult<(i32, String, bool)> {
    match query {
        IntOrStr::Str(name) => {
            let def = find_out_measure(&name)
                .ok_or_else(|| val_err(format!("unknown survey measure '{name}'")))?;
            Ok((def.out_id, def.name.to_owned(), def.is_double))
        }
        IntOrStr::Int(id) => {
            let def = MEASURE_DEFS
                .iter()
                .find(|d| d.out_id == id)
                .ok_or_else(|| val_err(format!("unknown survey measure out_id={id}")))?;
            Ok((def.out_id, def.name.to_owned(), def.is_double))
        }
    }
}

/// Lists all public (`out_id >= 0`) OpenMalaria survey measures as `(out_id, name, is_double)`.
#[pyfunction]
pub fn list_measures() -> Vec<(i32, String, bool)> {
    MEASURE_DEFS
        .iter()
        .filter(|d| d.out_id >= 0)
        .map(|d| (d.out_id, d.name.to_owned(), d.is_double))
        .collect()
}
