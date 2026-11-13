//! Stationary population age-pyramid fitting (`model/PopulationAgeStructure.cpp`).

use om_core::solvers::nmsimplex_2d;
use om_core::{SimClock, floor_to_int, in_years};
use om_schema::demog_mon::Demography;
use serde::{Deserialize, Serialize};

use crate::error::SimError;

/// Constant population growth rate (`AgeStructure::rho = 0.0`).
const RHO: f64 = 0.0;

/// Smooth cumulative age distribution fitted via 2D GSL Nelder-Mead (`OM::AgeStructure`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct AgeStructure {
    /// Target cumulative proportion from oldest (`index 0`, `0.0`) to youngest (`index len - 1`, `1.0`).
    cum_age_prop: Vec<f64>,
    mu0: f64,
    mu1: f64,
    alpha0: f64,
    alpha1: f64,
}

impl AgeStructure {
    /// Fits the Brass-Gompertz-Makeham hazard parameters `(mu0, mu1, alpha0, alpha1)` to `<demography>`
    /// and precomputes `cum_age_prop` (`AgeStructure::init`).
    #[allow(clippy::excessive_precision)]
    pub fn new(demography: &Demography, clock: &SimClock) -> Result<Self, SimError> {
        let groups = &demography.age_group.groups;
        let ngroups = groups.len() + 1;
        let mut bounds = vec![0.0_f64; ngroups + 1];
        let mut percents = vec![0.0_f64; ngroups];

        // Prepend synthetic `[0, 1/12)` neonatal month group (`PopulationAgeStructure.cpp:125-137`).
        bounds[0] = 0.0;
        bounds[1] = 1.0 / 12.0;
        percents[0] = 0.0;
        let mut sum_perc = 0.0;
        for (i, g) in groups.iter().enumerate() {
            bounds[i + 2] = g.upperbound;
            percents[i + 1] = g.poppercent;
            sum_perc += g.poppercent;
        }
        let scale = 100.0 / sum_perc;
        for p in &mut percents {
            *p *= scale;
        }

        let mut mu0_out = 0.0;
        let mut mu1_out = 0.0;
        let mut alpha0_out = 4.0;
        let mut alpha1_out = 0.0;
        let mut m_buf = vec![0.0_f64; ngroups];
        let mut pred_buf = vec![0.0_f64; ngroups];

        let mut eval_rss = |param1: f64, param2: f64| -> f64 {
            const IMR: f64 = 0.1;
            let m_inf = -(1.0 - IMR).ln();

            let mu1 = param1.exp() / 100.0;
            let alpha1 = param2.exp() / 100.0;
            let alpha0 = 4.0;
            let mu0 = (m_inf - mu1 * ((alpha1 * 0.5).exp() - 1.0) * alpha0)
                / (alpha1 * (1.0 - (-alpha0 * 0.5).exp()));

            mu0_out = mu0;
            mu1_out = mu1;
            alpha0_out = alpha0;
            alpha1_out = alpha1;

            let mut sum_pred = 0.0;
            for i in 0..(ngroups - 1) {
                let midpt = (bounds[i + 1] + bounds[i]) * 0.5;
                let m1 = mu0 * (1.0 - (-alpha0 * midpt).exp()) / alpha0;
                let m2 = mu1 * ((alpha1 * midpt).exp() - 1.0) / alpha1;
                m_buf[i] = m1 + m2;
                pred_buf[i] = (bounds[i + 1] - bounds[i]) * (-RHO * midpt - m_buf[i]).exp();
                sum_pred += pred_buf[i];
            }
            for pred_val in pred_buf.iter_mut().take(ngroups - 1) {
                *pred_val = *pred_val / sum_pred * 100.0;
            }

            let l_inf = (-RHO * 0.5 - m_buf[1]).exp();
            let m_nn = -(1.0 - 0.4 * (1.0 - (-m_buf[1]).exp())).ln();
            let l1 = (1.0 / 12.0) * (-RHO / 24.0 - m_nn).exp();
            let perc_inf = percents[0] + percents[1];
            percents[0] = perc_inf * l1 / l_inf;
            percents[1] = perc_inf - percents[0];

            let mut rss = 0.0;
            for i in 0..(ngroups - 1) {
                let residual = pred_buf[i].ln() - percents[i].ln();
                rss += residual * residual;
            }
            rss
        };

        let best = nmsimplex_2d(
            &mut eval_rss,
            [0.371626412, 0.841209593],
            [0.1, 0.1],
            1e-2,
            100,
        )?;
        // Match `wCalcRSS(minimizer->x, nullptr)` final evaluation (`PopulationAgeStructure.cpp:105`).
        let _ = eval_rss(best[0], best[1]);

        let n_cells = (clock.in_steps(clock.max_human_age()) as usize) + 1;
        let mut cum_age_prop = vec![0.0_f64; n_cells];
        for j in 1..n_cells {
            let age = clock.from_ts((n_cells - j - 1) as i32);
            let age_years = in_years(age);
            let m1s = mu0_out * (1.0 - (-alpha0_out * age_years).exp()) / alpha0_out;
            let m2s = mu1_out * ((alpha1_out * age_years).exp() - 1.0) / alpha1_out;
            let ms = m1s + m2s;
            let mut pred_perc = (-RHO * age_years - ms).exp();
            if age >= clock.max_human_age() {
                pred_perc = 0.0;
            }
            cum_age_prop[j] = cum_age_prop[j - 1] + pred_perc;
        }
        let total_cum_pc = cum_age_prop[n_cells - 1];
        if total_cum_pc > 0.0 {
            for val in cum_age_prop.iter_mut().skip(1) {
                *val /= total_cum_pc;
            }
        }

        Ok(Self {
            cum_age_prop,
            mu0: mu0_out,
            mu1: mu1_out,
            alpha0: alpha0_out,
            alpha1: alpha1_out,
        })
    }

    /// Maximum individual lifetime in time-step slots (`AgeStructure::getMaxTStepsPerLife`).
    #[inline]
    #[must_use]
    pub fn max_tsteps_per_life(&self) -> usize {
        self.cum_age_prop.len()
    }

    /// Expected number of individuals aged `age_tsteps` time steps or older for `target_pop`
    /// (`AgeStructure::targetCumPop`).
    #[inline]
    #[must_use]
    pub fn target_cum_pop(&self, age_tsteps: usize, target_pop: usize) -> usize {
        if age_tsteps >= self.cum_age_prop.len() {
            return 0;
        }
        let index = self.cum_age_prop.len() - 1 - age_tsteps;
        floor_to_int(self.cum_age_prop[index] * (target_pop as f64) + 0.5).max(0) as usize
    }

    /// Raw cumulative age proportion slice (`0.0` at oldest index `0` to `1.0` at youngest `len - 1`).
    #[inline]
    #[must_use]
    pub fn cum_age_prop(&self) -> &[f64] {
        &self.cum_age_prop
    }
}
