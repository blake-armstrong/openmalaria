//! Standalone PyO3 bindings for 50-variant mechanistic `MolineauxInfection` (`om-within-host`).

use openmalaria::core::{ModelName, ModelOptions, Parameters, SimTime};
use openmalaria::within_host::{
    CommonInfection, CommonInfectionConfig, InfectionOrigin, MolineauxConfig, MolineauxInfection,
};
use pyo3::prelude::*;
use pyo3::types::PyDict;

use crate::rng_core_py::PyLocalRng;
use crate::val_err;

const LATENT_P_DAYS: SimTime = 15;
const START_T0: SimTime = 30389;

fn lin_slope(xs: &[f64], ys: &[f64]) -> f64 {
    let n = xs.len() as f64;
    let mx = xs.iter().sum::<f64>() / n;
    let my = ys.iter().sum::<f64>() / n;
    let (mut num, mut den) = (0.0, 0.0);
    for (&x, &y) in xs.iter().zip(ys.iter()) {
        let dx = x - mx;
        num += dx * (y - my);
        den += dx * dx;
    }
    num / den
}

fn sample_sd(vals: &[f64]) -> f64 {
    if vals.len() < 2 {
        return f64::NAN;
    }
    let m = vals.iter().sum::<f64>() / (vals.len() as f64);
    (vals.iter().map(|&v| (v - m).powi(2)).sum::<f64>() / ((vals.len() - 1) as f64)).sqrt()
}

/// 50-variant mechanistic *P. falciparum* intra-host model (`om_within_host::MolineauxInfection`).
#[pyclass(name = "MolineauxModel", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyMolineauxModel {
    cfg: MolineauxConfig,
}

#[pymethods]
impl PyMolineauxModel {
    #[new]
    #[pyo3(signature = (mode="pairwise", repl_gamma=false))]
    pub fn new(mode: &str, repl_gamma: bool) -> PyResult<Self> {
        let mut entries: Vec<(&str, bool)> = vec![("MOLINEAUX_WITHIN_HOST_MODEL", true)];
        match mode {
            "original" => {}
            "pairwise" => entries.push(("MOLINEAUX_PAIRWISE_SAMPLE", true)),
            "1st_max_gamma" => entries.push(("FIRST_LOCAL_MAXIMUM_GAMMA", true)),
            "mean_dur_gamma" => entries.push(("MEAN_DURATION_GAMMA", true)),
            other => {
                return Err(val_err(format!(
                    "unsupported Molineaux mode '{other}' (expected 'original' or 'pairwise')"
                )));
            }
        }
        if repl_gamma {
            entries.push(("PARASITE_REPLICATION_GAMMA", true));
        }
        let opts = ModelOptions::from_xml_entries(ModelName::None, entries, 1).map_err(val_err)?;
        let params = Parameters::from_xml_entries(
            ModelName::None,
            [
                (15, 0.177_378_570_987_455),
                (34, 4.7601),
                (35, 0.5008),
                (36, 2.2736),
                (37, 0.2315),
            ],
        )
        .map_err(val_err)?;
        let cfg = MolineauxConfig::new(&params, &opts).map_err(val_err)?;
        Ok(Self { cfg })
    }

    /// Simulates one infection until clearance and returns post-latent daily densities (`PRBC/uL`).
    #[pyo3(signature = (rng, survival_factor=1.0, body_mass=71.43))]
    pub fn simulate_trajectory<'py>(
        &self,
        py: Python<'py>,
        rng: &mut PyLocalRng,
        survival_factor: f64,
        body_mass: f64,
    ) -> PyResult<Bound<'py, PyAny>> {
        let inf = MolineauxInfection::new(
            &mut rng.inner,
            &self.cfg,
            START_T0,
            u32::MAX,
            InfectionOrigin::Indigenous,
        );
        let common_cfg = CommonInfectionConfig::Molineaux(self.cfg.clone());
        let mut wrapped = CommonInfection::Molineaux(Box::new(inf));
        let mut out = Vec::new();
        let mut now = START_T0;
        loop {
            let extinct = wrapped.update(
                &common_cfg,
                &mut rng.inner,
                survival_factor,
                now,
                LATENT_P_DAYS,
                body_mass,
            );
            if now - START_T0 - LATENT_P_DAYS >= 0 {
                out.push(wrapped.base().density);
            }
            now += 1;
            if extinct {
                break;
            }
        }
        py.import("numpy")?.call_method1("asarray", (out,))
    }

    /// Simulates `n_replicates` stochastic infections and returns the 9 Molineaux Table 1 metrics.
    #[pyo3(signature = (rng, n_replicates=200, body_mass=71.43, c_compat_sd=true))]
    pub fn simulate_cohort_stats<'py>(
        &self,
        py: Python<'py>,
        rng: &mut PyLocalRng,
        n_replicates: usize,
        body_mass: f64,
        c_compat_sd: bool,
    ) -> PyResult<Bound<'py, PyDict>> {
        let common_cfg = CommonInfectionConfig::Molineaux(self.cfg.clone());
        let mut init_slope = vec![f64::NAN; n_replicates];
        let mut log_1st_max = vec![f64::NAN; n_replicates];
        let mut no_max = vec![0.0; n_replicates];
        let mut slope_max = vec![f64::NAN; n_replicates];
        let mut gm_interv = vec![f64::NAN; n_replicates];
        let mut sd_log = vec![f64::NAN; n_replicates];
        let mut prop_pos_1st = vec![f64::NAN; n_replicates];
        let mut prop_pos_2nd = vec![f64::NAN; n_replicates];
        let mut last_pos_day = vec![f64::NAN; n_replicates];

        for run in 0..n_replicates {
            let inf = MolineauxInfection::new(
                &mut rng.inner,
                &self.cfg,
                START_T0,
                u32::MAX,
                InfectionOrigin::Indigenous,
            );
            let mut wrapped = CommonInfection::Molineaux(Box::new(inf));
            let mut dens = Vec::new();
            let mut now = START_T0;
            while !wrapped.update(&common_cfg, &mut rng.inner, 1.0, now, LATENT_P_DAYS, body_mass) {
                dens.push(wrapped.base().density);
                now += 1;
            }
            let step = 2usize;
            let (mut first_pos, mut last_pos) = (0usize, 0usize);
            let (mut maxima_t, mut maxima_ld) = (Vec::new(), Vec::new());
            let mut day = 0usize;
            while day < dens.len() {
                if first_pos == 0 && dens[day] > 0.0 {
                    first_pos = day;
                }
                if dens[day] > 0.0 {
                    last_pos = day;
                }
                if day >= step
                    && day + step < dens.len()
                    && dens[day] > dens[day - step]
                    && dens[day] > dens[day + step]
                {
                    maxima_t.push(day as f64);
                    maxima_ld.push(dens[day].log10());
                }
                day += step;
            }
            last_pos_day[run] = (last_pos - first_pos) as f64;
            no_max[run] = maxima_t.len() as f64;
            if maxima_t.is_empty() {
                continue;
            }
            log_1st_max[run] = maxima_ld[0];
            let len_init = ((maxima_t[0] as usize - first_pos) / step) + 1;
            let xs: Vec<f64> = (0..len_init).map(|i| (step * i + first_pos) as f64).collect();
            let ys: Vec<f64> = (0..len_init)
                .map(|i| dens[step * i + first_pos].log10())
                .collect();
            init_slope[run] = lin_slope(&xs, &ys);
            slope_max[run] = lin_slope(&maxima_t, &maxima_ld);

            let mut gm = 1.0f64;
            let mut log_intervals = if c_compat_sd {
                vec![0.0; maxima_t.len() - 1]
            } else {
                Vec::with_capacity(maxima_t.len().saturating_sub(1))
            };
            for i in 1..maxima_t.len() {
                let iv = maxima_t[i] - maxima_t[i - 1];
                gm *= iv;
                log_intervals.push(iv.log10());
            }
            gm_interv[run] = gm.powf(1.0 / ((maxima_t.len() - 1) as f64));
            sd_log[run] = sample_sd(&log_intervals);

            let mid_pos = ((first_pos + last_pos) / 2 / step) * step;
            let c1 = (first_pos..=mid_pos)
                .step_by(step)
                .filter(|&d| dens[d] > 10.0)
                .count();
            prop_pos_1st[run] = (c1 as f64) / (((mid_pos - first_pos) / step + 1) as f64);
            let c2 = ((mid_pos + step)..=last_pos)
                .step_by(step)
                .filter(|&d| dens[d] > 10.0)
                .count();
            prop_pos_2nd[run] = (c2 as f64) / (((last_pos - mid_pos) / step) as f64);
        }

        let np = py.import("numpy")?;
        let d = PyDict::new(py);
        d.set_item("init_slope", np.call_method1("asarray", (init_slope,))?)?;
        d.set_item("log_1st_max", np.call_method1("asarray", (log_1st_max,))?)?;
        d.set_item("no_max", np.call_method1("asarray", (no_max,))?)?;
        d.set_item("slope_max", np.call_method1("asarray", (slope_max,))?)?;
        d.set_item("GM_interv", np.call_method1("asarray", (gm_interv,))?)?;
        d.set_item("SD_log", np.call_method1("asarray", (sd_log,))?)?;
        d.set_item("prop_pos_1st", np.call_method1("asarray", (prop_pos_1st,))?)?;
        d.set_item("prop_pos_2nd", np.call_method1("asarray", (prop_pos_2nd,))?)?;
        d.set_item("last_pos_day", np.call_method1("asarray", (last_pos_day,))?)?;
        Ok(d)
    }
}
