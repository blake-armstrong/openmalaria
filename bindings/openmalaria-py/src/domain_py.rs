//! Standalone PyO3 bindings for `om-within-host` (`GenotypeRegistry`, `Diagnostic`)
//! and `om-transmission` (`TransmissionSummary`).

use openmalaria::core::{ModelOptions, SimClock};
use openmalaria::rng::MasterRng;
use openmalaria::transmission::{PerHostConfig, TransmissionModel};
use openmalaria::within_host::{
    Diagnostic, DiagnosticRegistry, GenotypeRegistry, options_from_scenario, params_from_scenario,
};
use pyo3::prelude::*;

use crate::rng_core_py::PyLocalRng;
use crate::sim_py::PyScenario;
use crate::val_err;

fn scenario_clock_and_opts(scenario: &openmalaria::Scenario) -> PyResult<(SimClock, ModelOptions)> {
    let interval = scenario.model.parameters.as_ref().map_or(5, |p| p.interval);
    let clock = SimClock::new(interval, scenario.demography.maximum_age_yrs).map_err(val_err)?;
    let opts = options_from_scenario(scenario, clock.one_ts()).map_err(val_err)?;
    Ok((clock, opts))
}

/// Multi-locus parasite genotype registry (`om_within_host::GenotypeRegistry`).
#[pyclass(name = "GenotypeRegistry", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyGenotypeRegistry {
    inner: GenotypeRegistry,
}

#[pymethods]
impl PyGenotypeRegistry {
    #[staticmethod]
    pub fn single() -> Self {
        Self {
            inner: GenotypeRegistry::single(),
        }
    }

    #[staticmethod]
    pub fn from_scenario(scenario: &PyScenario) -> PyResult<Self> {
        let inner = GenotypeRegistry::new(&scenario.inner).map_err(val_err)?;
        Ok(Self { inner })
    }

    #[getter]
    pub fn num_genotypes(&self) -> usize {
        self.inner.n()
    }

    pub fn initial_frequencies(&self) -> Vec<f64> {
        self.inner.initial_frequencies()
    }

    pub fn fitnesses(&self) -> Vec<f64> {
        self.inner.genotypes().iter().map(|g| g.fitness).collect()
    }

    pub fn hrp2_deficient_flags(&self) -> Vec<bool> {
        self.inner
            .genotypes()
            .iter()
            .map(|g| g.hrp2_deficient)
            .collect()
    }

    pub fn find_allele_code(&self, locus: &str, allele: &str) -> Option<u32> {
        let code = self.inner.find_allele_code(locus, allele);
        (code != openmalaria::within_host::UNKNOWN_ALLELE).then_some(code)
    }

    #[pyo3(signature = (rng, weights=None))]
    pub fn sample_genotype(&self, rng: &mut PyLocalRng, weights: Option<Vec<f64>>) -> PyResult<u32> {
        let w = weights.unwrap_or_default();
        if !w.is_empty() && w.len() != self.inner.n() {
            return Err(val_err("weights length must match num_genotypes"));
        }
        Ok(self.inner.sample_genotype(&mut rng.inner, &w))
    }

    pub fn format_table(&self) -> String {
        self.inner.format_genotypes_table()
    }
}

/// Deterministic or stochastic malaria diagnostic (`om_within_host::Diagnostic`).
#[pyclass(name = "Diagnostic", module = "openmalaria._core")]
#[derive(Clone, Copy, Debug)]
pub struct PyDiagnostic {
    inner: Diagnostic,
}

#[pymethods]
impl PyDiagnostic {
    #[staticmethod]
    #[pyo3(signature = (min_density, uses_hrp2=false))]
    pub fn deterministic(min_density: f64, uses_hrp2: bool) -> PyResult<Self> {
        if min_density < 0.0 || !min_density.is_finite() {
            return Err(val_err("min_density must be finite and >= 0"));
        }
        Ok(Self {
            inner: Diagnostic {
                dens_lim: min_density,
                specificity: f64::NAN,
                uses_hrp2,
            },
        })
    }

    #[staticmethod]
    #[pyo3(signature = (dens_50, specificity, uses_hrp2=false))]
    pub fn stochastic(dens_50: f64, specificity: f64, uses_hrp2: bool) -> PyResult<Self> {
        if dens_50 < 0.0 || !dens_50.is_finite() || !(0.0..=1.0).contains(&specificity) {
            return Err(val_err("require dens_50 >= 0 and specificity in [0, 1]"));
        }
        Ok(Self {
            inner: Diagnostic {
                dens_lim: dens_50,
                specificity: if dens_50 == 0.0 { f64::NAN } else { specificity },
                uses_hrp2,
            },
        })
    }

    #[staticmethod]
    pub fn from_scenario_survey(scenario: &PyScenario) -> PyResult<Self> {
        let params = params_from_scenario(&scenario.inner).map_err(val_err)?;
        let (_, opts) = scenario_clock_and_opts(&scenario.inner)?;
        let reg = DiagnosticRegistry::new(&params, &opts, &scenario.inner).map_err(val_err)?;
        Ok(Self {
            inner: *reg.monitoring_diagnostic(),
        })
    }

    #[staticmethod]
    pub fn from_scenario_named(scenario: &PyScenario, name: &str) -> PyResult<Self> {
        let params = params_from_scenario(&scenario.inner).map_err(val_err)?;
        let (_, opts) = scenario_clock_and_opts(&scenario.inner)?;
        let reg = DiagnosticRegistry::new(&params, &opts, &scenario.inner).map_err(val_err)?;
        let diag = reg.get(name).map_err(val_err)?;
        Ok(Self { inner: *diag })
    }

    #[getter]
    pub const fn dens_lim(&self) -> f64 {
        self.inner.dens_lim
    }

    #[getter]
    pub fn specificity(&self) -> Option<f64> {
        (!self.inner.specificity.is_nan()).then_some(self.inner.specificity)
    }

    #[getter]
    pub const fn uses_hrp2(&self) -> bool {
        self.inner.uses_hrp2
    }

    pub fn allows_false_positives(&self) -> bool {
        self.inner.allows_false_positives()
    }

    #[pyo3(signature = (rng, density, density_hrp2=None))]
    pub fn is_positive(
        &self,
        rng: &mut PyLocalRng,
        density: f64,
        density_hrp2: Option<f64>,
    ) -> bool {
        self.inner
            .is_positive(&mut rng.inner, density, density_hrp2.unwrap_or(density))
    }
}

/// Standalone entomology and per-host biting availability inspector (`om_transmission`).
#[pyclass(name = "TransmissionSummary", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyTransmissionSummary {
    per_host: PerHostConfig,
    model: TransmissionModel,
}

#[pymethods]
impl PyTransmissionSummary {
    #[staticmethod]
    #[pyo3(signature = (scenario, seed=1))]
    pub fn from_scenario(scenario: &PyScenario, seed: u64) -> PyResult<Self> {
        let (clock, opts) = scenario_clock_and_opts(&scenario.inner)?;
        let mut per_host =
            PerHostConfig::new(&scenario.inner.model.human.availability_to_mosquitoes, &clock)
                .map_err(val_err)?;
        let mut master = MasterRng::new(seed, 0);
        let model = TransmissionModel::new(
            &scenario.inner.entomology,
            scenario.inner.demography.pop_size as usize,
            &clock,
            &mut per_host,
            &opts,
            &mut master,
        )
        .map_err(val_err)?;
        Ok(Self { per_host, model })
    }

    #[getter]
    pub fn annual_eir(&self) -> f64 {
        self.model.base().annual_eir
    }

    #[getter]
    pub fn simulation_mode(&self) -> String {
        format!("{:?}", self.model.base().simulation_mode)
    }

    #[getter]
    pub const fn adult_age_days(&self) -> i32 {
        self.per_host.adult_age
    }

    pub fn species_names(&self) -> Vec<String> {
        match &self.model {
            TransmissionModel::NonVector(_) => Vec::new(),
            TransmissionModel::Vector(vm) => vm
                .species
                .iter()
                .map(|sp| sp.mosq.name.clone())
                .collect(),
        }
    }

    pub fn initialisation_eir(&self) -> Vec<f64> {
        self.model.base().initialisation_eir.clone()
    }

    pub fn relative_availability_age(&self, age_years: f64) -> f64 {
        self.per_host.relative_availability_age(age_years)
    }

    pub fn ento_availability_percentile(&mut self, percentile: usize) -> PyResult<f64> {
        if percentile > 100 {
            return Err(val_err("percentile must be in 0..=100"));
        }
        Ok(self.per_host.ento_availability_percentile(percentile))
    }
}
