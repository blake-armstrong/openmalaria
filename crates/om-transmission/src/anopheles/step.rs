//! Time-step `advance_period` and daily `update` recurrences for [`AnophelesModel`]
//! (`model/Transmission/Anopheles/AnophelesModel.cpp:470-827`).

use om_core::solvers::secant_root;
use om_core::{DAYS_IN_YEAR, SimClock, SimTime, mod_nn};

use crate::anopheles::AnophelesModel;
use crate::error::TransmissionError;

impl AnophelesModel {
    /// Advances the mosquito population across one simulation step (`AnophelesModel::advancePeriod`).
    #[allow(clippy::too_many_arguments)]
    pub fn advance_period(
        &mut self,
        clock: &SimClock,
        n_genotypes: usize,
        sum_avail: f64,
        mut sigma_df: f64,
        sigma_dif_i: &mut [f64],
        sigma_dif_l: &mut [f64],
        mut sigma_dff: f64,
        is_dynamic: bool,
    ) -> Result<(), TransmissionError> {
        let ts0 = clock.ts0();
        let mut leave_rate = self.mosq.seeking_death_rate;
        for inc in &self.seeking_death_rate_intervs {
            leave_rate *= 1.0 + inc.current_value(ts0);
        }
        let mu_v_interv = leave_rate;
        leave_rate += sum_avail;

        // Expire non-human host instances (`sim::ts0() >= expiry`).
        self.nhh_instances.retain(|_, nhh| ts0 < nhh.expiry);

        let mut current_nhh = self.nhh_instances.clone();
        for (name, decays) in &self.reduce_nhh_availability {
            if let Some(nhh) = current_nhh.get_mut(name) {
                for d in decays {
                    nhh.avail_i *= 1.0 - d.current_value(ts0);
                }
            }
        }
        for (name, decays) in &self.reduce_p_b_i {
            if let Some(nhh) = current_nhh.get_mut(name) {
                for d in decays {
                    nhh.p_b_i *= 1.0 - d.current_value(ts0);
                }
            }
        }
        for (name, decays) in &self.reduce_p_c_i {
            if let Some(nhh) = current_nhh.get_mut(name) {
                for d in decays {
                    nhh.p_c_i *= 1.0 - d.current_value(ts0);
                }
            }
        }
        for (name, decays) in &self.reduce_p_d_i {
            if let Some(nhh) = current_nhh.get_mut(name) {
                for d in decays {
                    nhh.p_d_i *= 1.0 - d.current_value(ts0);
                }
            }
        }
        for (name, decays) in &self.reduce_fecundity {
            if let Some(nhh) = current_nhh.get_mut(name) {
                for d in decays {
                    nhh.rel_fecundity *= 1.0 - d.current_value(ts0);
                }
            }
        }

        let mut modified_nhh_avail = 0.0;
        let mut modified_nhh_sigma_df = 0.0;
        let mut modified_nhh_sigma_dff = 0.0;
        for nhh in current_nhh.values() {
            modified_nhh_avail += nhh.avail_i;
            let df = nhh.avail_i * nhh.p_b_i * nhh.p_c_i * nhh.p_d_i;
            modified_nhh_sigma_df += df;
            modified_nhh_sigma_dff += df * nhh.rel_fecundity;
        }
        leave_rate += modified_nhh_avail;
        sigma_df += modified_nhh_sigma_df;
        sigma_dff += modified_nhh_sigma_dff;

        // Expire baited traps (`sim::ts0() > expiry`) and add active trap availability.
        self.baited_traps.retain(|trap| ts0 <= trap.expiry);
        for trap in &self.baited_traps {
            let age = f64::from(ts0 - trap.deploy_time);
            let coeff = self.trap_params[trap.instance]
                .avail_decay
                .eval(age, trap.avail_het);
            leave_rate += trap.initial_avail * coeff;
        }

        // ATSB sugar-feeding mortality root solver (`quadratic_fdf` + GSL secant).
        let p_death_seeking: f64 = self
            .prob_additional_death_sugar_feeding_intervs
            .iter()
            .map(|d| d.current_value(ts0))
            .sum();
        if p_death_seeking > 1.0 {
            return Err(TransmissionError::Scenario(
                "VectorPop: cumulative probability of death while seeking > 1".into(),
            ));
        }
        if p_death_seeking > 0.0 {
            let theta_d = self.mosq.seeking_duration;
            let base_rate = sum_avail + modified_nhh_avail + mu_v_interv;
            // Preserves C++ `quadratic_fdf` initial derivative quirk verbatim (`AnophelesModel.cpp:95-100`).
            let a_t = secant_root(
                |x| {
                    let tmp = x + base_rate;
                    let y = (1.0 - (-tmp * theta_d).exp()) * x / tmp - p_death_seeking;
                    let a = (1.0 - (-tmp).exp()) * x / (tmp * tmp);
                    let b = (1.0 - (-tmp).exp()) / tmp;
                    let c = (-tmp * theta_d).exp() * x * theta_d / tmp;
                    (y, -a + b + c)
                },
                0.5,
                0.0,
                1e-4,
                20,
            )?;
            leave_rate += a_t;
        }

        let ts_p_a = (-leave_rate * self.mosq.seeking_duration).exp();
        let avail_divisor = (1.0 - ts_p_a) / leave_rate;
        let mut alpha_e = avail_divisor * self.mosq.prob_mosq_survival_ovipositing;
        for p_death in &self.prob_death_ovipositing_intervs {
            alpha_e *= 1.0 - p_death.current_value(ts0);
        }
        let ts_p_df = sigma_df * alpha_e;
        let ts_p_dff = sigma_dff * alpha_e;
        for v in sigma_dif_i.iter_mut() {
            *v *= alpha_e;
        }
        for v in sigma_dif_l.iter_mut() {
            *v *= alpha_e;
        }

        self.partial_eir_i.clear();
        self.partial_eir_i.resize(n_genotypes, 0.0);
        self.partial_eir_l.clear();
        self.partial_eir_l.resize(n_genotypes, 0.0);
        self.time_step_n_v0 = 0.0;

        let out_denom = self.mosq.seeking_death_rate + sum_avail + modified_nhh_avail;
        let ts_p_amu = (1.0 - ts_p_a) * self.mosq.seeking_death_rate / out_denom;
        let ts_p_a1 = (1.0 - ts_p_a) * sum_avail / out_denom;
        let ts_p_ah = (1.0 - ts_p_a) * modified_nhh_avail / out_denom;

        let next_ts = ts0 + clock.one_ts();
        for d0 in ts0..next_ts {
            self.update_day(
                clock,
                n_genotypes,
                d0,
                ts_p_a,
                ts_p_amu,
                ts_p_a1,
                ts_p_ah,
                ts_p_df,
                sigma_dif_i,
                sigma_dif_l,
                ts_p_dff,
                is_dynamic,
                avail_divisor,
            )?;
        }
        Ok(())
    }

    #[allow(clippy::too_many_arguments)]
    fn update_day(
        &mut self,
        clock: &SimClock,
        n_genotypes: usize,
        d0: SimTime,
        ts_p_a: f64,
        ts_p_amu: f64,
        ts_p_a1: f64,
        ts_p_ah: f64,
        ts_p_df: f64,
        ts_p_dif_i: &[f64],
        ts_p_dif_l: &[f64],
        ts_p_dff: f64,
        is_dynamic: bool,
        eir_factor: f64,
    ) -> Result<(), TransmissionError> {
        let ts0 = clock.ts0();
        let mut intervention_survival = 1.0;
        for red in &self.emergence_reduction {
            intervention_survival *= 1.0 - red.current_value(ts0);
        }

        let d1 = d0 + 1;
        let nv_len = self.n_v_length;
        let d1_mod = d1 + nv_len;
        let t1 = mod_nn(d1, nv_len) as usize;
        let t0 = mod_nn(d0, nv_len) as usize;
        let tau = self.mosq.rest_duration;
        let eip = self.mosq.eip_duration;
        let ttau = mod_nn(d1_mod - tau, nv_len) as usize;

        self.p_a[t1] = ts_p_a;
        self.p_amu[t1] = ts_p_amu;
        self.p_a1[t1] = ts_p_a1;
        self.p_ah[t1] = ts_p_ah;
        self.p_df[t1] = ts_p_df;
        self.p_dff[t1] = ts_p_dff;

        let n = n_genotypes;
        self.p_dif_i[t1 * n..(t1 + 1) * n].copy_from_slice(ts_p_dif_i);
        self.p_dif_l[t1 * n..(t1 + 1) * n].copy_from_slice(ts_p_dif_l);

        // Recursive fArray (NDEMD eq. 1.6)
        for idx in 1..=(tau as usize) {
            let tn = mod_nn(d1_mod - (idx as i32), nv_len) as usize;
            self.f_array[idx] = self.f_array[idx - 1] * self.p_a[tn];
        }
        self.f_array[tau as usize] += self.p_df[ttau];
        let fa_end = (eip - tau) as usize;
        for idx in ((tau as usize) + 1)..=fa_end {
            let tn = mod_nn(d1_mod - (idx as i32), nv_len) as usize;
            self.f_array[idx] =
                self.p_df[tn] * self.f_array[idx - (tau as usize)] + self.p_a[tn] * self.f_array[idx - 1];
        }

        // Recursive ftauArray (NDEMD eq. 1.7)
        let f_prod_end = (tau * 2) as usize;
        for idx in ((tau as usize) + 1)..=f_prod_end {
            let tn = mod_nn(d1_mod - (idx as i32), nv_len) as usize;
            self.ftau_array[idx] = self.ftau_array[idx - 1] * self.p_a[tn];
        }
        self.ftau_array[f_prod_end] +=
            self.p_df[mod_nn(d1_mod - (f_prod_end as i32), nv_len) as usize];
        for idx in (f_prod_end + 1)..(eip as usize) {
            let tn = mod_nn(d1_mod - (idx as i32), nv_len) as usize;
            self.ftau_array[idx] = self.p_df[tn] * self.ftau_array[idx - (tau as usize)]
                + self.p_a[tn] * self.ftau_array[idx - 1];
        }

        for d in 1..(nv_len as usize) {
            let t = mod_nn(d1_mod - (d as i32), nv_len) as usize;
            let mut sum = self.n_v[t];
            for g in 0..n {
                sum -= self.o_v_i[t * n + g] + self.o_v_l[t * n + g];
            }
            self.uninfected_v[d] = sum;
        }

        let mut total_s_v = 0.0;
        let ts_base = d1_mod - eip;
        let tsm = mod_nn(ts_base, nv_len) as usize;
        let uninf_tau = self.uninfected_v[tau as usize];
        let uninf_eip = self.uninfected_v[eip as usize];
        let fa_eip = self.f_array[fa_end];

        for g in 0..n {
            self.o_v_i[t1 * n + g] = self.p_dif_i[ttau * n + g] * uninf_tau
                + self.p_a[t0] * self.o_v_i[t0 * n + g]
                + self.p_df[ttau] * self.o_v_i[ttau * n + g];
            self.o_v_l[t1 * n + g] = self.p_dif_l[ttau * n + g] * uninf_tau
                + self.p_a[t0] * self.o_v_l[t0 * n + g]
                + self.p_df[ttau] * self.o_v_l[ttau * n + g];

            let (mut sum_i, mut sum_l) = (0.0, 0.0);
            for l in 1..tau {
                let tsl = mod_nn(ts_base - l, nv_len) as usize;
                let w = self.p_df[ttau]
                    * self.uninfected_v[(eip + l) as usize]
                    * self.ftau_array[(eip + l - tau) as usize];
                sum_i += self.p_dif_i[tsl * n + g] * w;
                sum_l += self.p_dif_l[tsl * n + g] * w;
            }

            let mut sv_i = self.p_dif_i[tsm * n + g] * fa_eip * uninf_eip
                + sum_i
                + self.p_a[t0] * self.s_v_i[t0 * n + g]
                + self.p_df[ttau] * self.s_v_i[ttau * n + g];
            let mut sv_l = self.p_dif_l[tsm * n + g] * fa_eip * uninf_eip
                + sum_l
                + self.p_a[t0] * self.s_v_l[t0 * n + g]
                + self.p_df[ttau] * self.s_v_l[ttau * n + g];

            if is_dynamic && sv_i + sv_l <= self.mosq.min_infected_threshold {
                sv_l = 0.0;
                sv_i = 0.0;
            }
            self.s_v_i[t1 * n + g] = sv_i;
            self.s_v_l[t1 * n + g] = sv_l;
            self.partial_eir_i[g] += sv_i * eir_factor;
            self.partial_eir_l[g] += sv_l * eir_factor;
            total_s_v += sv_i + sv_l;
        }

        let d5_year = mod_nn(d1, SimClock::from_years_i(5)) as usize;
        self.quinquennial_s_v[d5_year] = total_s_v;

        let n_ovipositing = self.p_dff[ttau] * self.n_v[ttau];
        let emerge = if let Some(mpd) = &mut self.simple_mpd {
            mpd.get_emergence_rate(clock, d0, n_ovipositing)?
        } else {
            self.mosq_emerge_rate[mod_nn(d0, DAYS_IN_YEAR) as usize]
        };
        let new_adults = emerge * intervention_survival;
        self.n_v[t1] = new_adults + self.p_a[t0] * self.n_v[t0] + n_ovipositing;
        self.time_step_n_v0 += new_adults;
        Ok(())
    }
}
