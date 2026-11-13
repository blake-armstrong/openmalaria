//! Standalone PyO3 bindings for `PennyModel`, `EmpiricalModel`, `VivaxRelapseSampler`,
//! and exact GSL 2.8 CDFs (`om_rng::cdf`).

use std::path::PathBuf;

use openmalaria::core::{ModelName, ModelOptions, SimClock, SimTime, mod_nn};
use openmalaria::rng::cdf::{beta_p, gamma_p, lognormal_p, ugaussian_p};
use openmalaria::schema::health_system::HealthSystemVariant;
use openmalaria::within_host::{
    CommonInfection, CommonInfectionConfig, EmpiricalConfig, InfectionOrigin, PennyConfig,
    PennyInfection, VivaxBrood, VivaxConfig, options_from_scenario, params_from_scenario,
};
use pyo3::prelude::*;
use pyo3::types::PyDict;

use crate::rng_core_py::PyLocalRng;
use crate::sim_py::PyScenario;
use crate::val_err;

const LATENT_P_DAYS: SimTime = 15;
const START_T0: SimTime = 30389;

/// Circulating & sequestered *P. falciparum* asexual intra-host model (`om_within_host::PennyInfection`).
#[pyclass(name = "PennyModel", module = "openmalaria._core")]
#[derive(Clone, Copy, Debug)]
pub struct PyPennyModel {
    cfg: PennyConfig,
}

#[pymethods]
impl PyPennyModel {
    #[new]
    #[pyo3(signature = (immune_threshold_gamma=false, update_density_gamma=false))]
    pub fn new(immune_threshold_gamma: bool, update_density_gamma: bool) -> PyResult<Self> {
        let mut entries = Vec::new();
        if immune_threshold_gamma {
            entries.push(("IMMUNE_THRESHOLD_GAMMA", true));
        }
        if update_density_gamma {
            entries.push(("UPDATE_DENSITY_GAMMA", true));
        }
        let opts = ModelOptions::from_xml_entries(ModelName::None, entries, 1).map_err(val_err)?;
        Ok(Self {
            cfg: PennyConfig::new(&opts),
        })
    }

    /// Simulates one infection and returns `((threshold_N, threshold_C, threshold_V), cir_dens, seq_dens)`.
    #[pyo3(signature = (rng, survival_factor=1.0))]
    #[allow(clippy::type_complexity)]
    pub fn simulate_trajectory<'py>(
        &self,
        py: Python<'py>,
        rng: &mut PyLocalRng,
        survival_factor: f64,
    ) -> PyResult<((f64, f64, f64), Bound<'py, PyAny>, Bound<'py, PyAny>)> {
        let inf = PennyInfection::new(
            &mut rng.inner,
            &self.cfg,
            START_T0,
            u32::MAX,
            InfectionOrigin::Indigenous,
        );
        let thresholds = (inf.threshold_n, inf.threshold_c, inf.threshold_v);
        let common_cfg = CommonInfectionConfig::Penny(self.cfg);
        let mut wrapped = CommonInfection::Penny(inf);
        let (mut cir, mut seq) = (Vec::new(), Vec::new());
        let mut now = START_T0;
        loop {
            let extinct = wrapped.update(
                &common_cfg,
                &mut rng.inner,
                survival_factor,
                now,
                LATENT_P_DAYS,
                f64::NAN,
            );
            let mut age_days = now - START_T0 - LATENT_P_DAYS;
            while age_days < 0 {
                age_days += 6;
            }
            let CommonInfection::Penny(ref p) = wrapped else {
                unreachable!()
            };
            cir.push(p.base.density);
            seq.push(p.seq_densities[mod_nn(age_days, 6) as usize]);
            now += 1;
            if extinct {
                break;
            }
        }
        let np = py.import("numpy")?;
        Ok((
            thresholds,
            np.call_method1("asarray", (cir,))?,
            np.call_method1("asarray", (seq,))?,
        ))
    }
}

/// Auto-regressive daily *P. falciparum* intra-host model (`om_within_host::EmpiricalInfection`).
#[pyclass(name = "EmpiricalModel", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyEmpiricalModel {
    cfg: EmpiricalConfig,
}

#[pymethods]
impl PyEmpiricalModel {
    #[new]
    #[pyo3(signature = (resource_dir=None))]
    pub fn new(resource_dir: Option<PathBuf>) -> PyResult<Self> {
        let cfg = EmpiricalConfig::new(resource_dir.as_deref()).map_err(val_err)?;
        Ok(Self { cfg })
    }

    /// Runs `survival_factors` daily post-latent steps (`bs_age = 1..=len`) and returns densities.
    pub fn simulate_steps<'py>(
        &self,
        py: Python<'py>,
        rng: &mut PyLocalRng,
        survival_factors: Vec<f64>,
    ) -> PyResult<Bound<'py, PyAny>> {
        let common_cfg = CommonInfectionConfig::Empirical(Box::new(self.cfg.clone()));
        let mut inf = CommonInfection::create(
            &common_cfg,
            &mut rng.inner,
            START_T0,
            u32::MAX,
            InfectionOrigin::Indigenous,
        );
        for d in 0..15 {
            inf.update(&common_cfg, &mut rng.inner, 1.0, START_T0 + d, LATENT_P_DAYS, f64::NAN);
        }
        let mut out = Vec::with_capacity(survival_factors.len());
        for (now, f) in (START_T0 + 16..).zip(survival_factors) {
            inf.update(&common_cfg, &mut rng.inner, f, now, LATENT_P_DAYS, f64::NAN);
            out.push(inf.base().density);
        }
        py.import("numpy")?.call_method1("asarray", (out,))
    }
}

/// *Plasmodium vivax* hypnozoite brood & latent relapse sampler (`om_within_host::VivaxConfig`).
#[pyclass(name = "VivaxRelapseSampler", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyVivaxRelapseSampler {
    cfg: VivaxConfig,
    clock: SimClock,
}

#[pymethods]
impl PyVivaxRelapseSampler {
    #[staticmethod]
    pub fn from_scenario(scenario: &PyScenario) -> PyResult<Self> {
        let s = &scenario.inner;
        let interval = s.model.parameters.as_ref().map_or(5, |p| p.interval);
        let clock = SimClock::new(interval, s.demography.maximum_age_yrs).map_err(val_err)?;
        let opts = options_from_scenario(s, clock.one_ts()).map_err(val_err)?;
        let params = params_from_scenario(s).map_err(val_err)?;
        let hs_drug = match &s.health_system.variant {
            HealthSystemVariant::ImmediateOutcomes(io) => io.liver_stage_drug.as_ref(),
            HealthSystemVariant::DecisionTree5Day(dt) => dt.liver_stage_drug.as_ref(),
            HealthSystemVariant::EventScheduler(_) => None,
        };
        let cfg =
            VivaxConfig::new(&params, &opts, &clock, &s.model, hs_drug).map_err(val_err)?;
        Ok(Self { cfg, clock })
    }

    #[pyo3(signature = (rng, n_primary=5000))]
    pub fn sample_broods<'py>(
        &self,
        py: Python<'py>,
        rng: &mut PyLocalRng,
        n_primary: usize,
    ) -> PyResult<Bound<'py, PyDict>> {
        let mut counts = Vec::with_capacity(n_primary);
        let mut delays_days = Vec::new();
        let base_t = self.clock.now_or_ts0() + self.cfg.latent_p;
        for _ in 0..n_primary {
            let brood = VivaxBrood::new(
                &mut rng.inner,
                &self.cfg,
                &self.clock,
                InfectionOrigin::Indigenous,
            )
            .map_err(val_err)?;
            let n_rel = brood.release_dates.len().saturating_sub(1);
            counts.push(n_rel as i32);
            for &rel_t in &brood.release_dates {
                if rel_t > base_t {
                    // SimTime in OpenMalaria is directly measured in days (`one_ts == interval` days).
                    delays_days.push((rel_t - base_t) as f64);
                }
            }
        }
        let np = py.import("numpy")?;
        let d = PyDict::new(py);
        d.set_item("hypnozoite_counts", np.call_method1("asarray", (counts,))?)?;
        d.set_item("relapse_delays_days", np.call_method1("asarray", (delays_days,))?)?;
        d.set_item("latent_p_days", self.cfg.latent_p as f64)?;
        d.set_item("cum_prob_map", self.cfg.n_hypnozoites_prob_map.clone())?;
        Ok(d)
    }
}

#[pyfunction]
pub fn cdf_ugaussian_p(x: f64) -> f64 {
    ugaussian_p(x)
}

#[pyfunction]
pub fn cdf_gamma_p(x: f64, a: f64, b: f64) -> f64 {
    gamma_p(x, a, b)
}

#[pyfunction]
pub fn cdf_beta_p(x: f64, a: f64, b: f64) -> f64 {
    beta_p(x, a, b)
}

#[pyfunction]
pub fn cdf_lognormal_p(x: f64, zeta: f64, sigma: f64) -> f64 {
    lognormal_p(x, zeta, sigma)
}
