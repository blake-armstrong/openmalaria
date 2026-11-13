//! Per-species Anopheles feeding-cycle and sporozoite transmission model
//! (`model/Transmission/Anopheles/AnophelesModel.h`, `AnophelesModel.cpp`).

pub mod calc_nv0;
pub mod emergence;
pub mod interventions;
pub mod mpd;
pub mod step;
pub mod types;

use std::collections::BTreeMap;

use om_core::{DAYS_IN_YEAR, SIM_FUTURE, SimClock, mod_nn};
use om_schema::entomology::SimpleMpdSpec;
use om_within_host::GenotypeRegistry;
use serde::{Deserialize, Serialize};

use crate::anopheles::mpd::SimpleMpdState;
pub use crate::anopheles::types::{
    MosquitoParams, Nhh, NhhParams, SimpleDecayingValue, TrapData, TrapParams, VecStat,
};
use crate::error::TransmissionError;
use crate::per_host::PerHostAnophParams;

/// Per-species mosquito transmission model (`OM::Transmission::Anopheles::AnophelesModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct AnophelesModel {
    pub mosq: MosquitoParams,
    pub simple_mpd: Option<SimpleMpdState>,
    pub nhh_avail: f64,
    pub nhh_sigma_df: f64,
    pub nhh_sigma_dff: f64,
    pub partial_init_eir: Vec<f64>,
    pub init_avail: f64,
    pub species_eir: Vec<f64>,
    pub partial_eir_i: Vec<f64>,
    pub partial_eir_l: Vec<f64>,
    pub intervention_eir: Vec<f64>,
    pub eir_rotate_angle: f64,
    pub fs_coeffic: Vec<f64>,
    pub forced_s_v: Vec<f64>,
    pub init_nv_from_sv: f64,
    pub init_sv_from_eir: f64,
    pub init_ov_from_sv: f64,
    pub quinquennial_s_v: Vec<f64>,
    pub init_nv0_from_sv: f64,
    pub mosq_emerge_rate: Vec<f64>,
    pub n_v_length: i32,
    pub p_a: Vec<f64>,
    pub p_df: Vec<f64>,
    pub p_dif_i: Vec<f64>,
    pub p_dif_l: Vec<f64>,
    pub p_dff: Vec<f64>,
    pub n_v: Vec<f64>,
    pub o_v_i: Vec<f64>,
    pub o_v_l: Vec<f64>,
    pub s_v_i: Vec<f64>,
    pub s_v_l: Vec<f64>,
    pub p_amu: Vec<f64>,
    pub p_a1: Vec<f64>,
    pub p_ah: Vec<f64>,
    pub(crate) f_array: Vec<f64>,
    pub(crate) ftau_array: Vec<f64>,
    pub(crate) uninfected_v: Vec<f64>,
    pub time_step_n_v0: f64,
    pub nhh_instances: BTreeMap<String, Nhh>,
    pub trap_params: Vec<TrapParams>,
    pub baited_traps: Vec<TrapData>,
    pub prob_additional_death_sugar_feeding_intervs: Vec<SimpleDecayingValue>,
    pub seeking_death_rate_intervs: Vec<SimpleDecayingValue>,
    pub prob_death_ovipositing_intervs: Vec<SimpleDecayingValue>,
    pub emergence_reduction: Vec<SimpleDecayingValue>,
    pub reduce_nhh_availability: BTreeMap<String, Vec<SimpleDecayingValue>>,
    pub reduce_p_b_i: BTreeMap<String, Vec<SimpleDecayingValue>>,
    pub reduce_p_c_i: BTreeMap<String, Vec<SimpleDecayingValue>>,
    pub reduce_p_d_i: BTreeMap<String, Vec<SimpleDecayingValue>>,
    pub reduce_fecundity: BTreeMap<String, Vec<SimpleDecayingValue>>,
}

impl AnophelesModel {
    /// Creates and runs `initialise`, `initAvailability`, and `initEIR` (`createAnophelesModel`).
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        mosq: MosquitoParams,
        simple_mpd_spec: Option<&SimpleMpdSpec>,
        nhhs: &[NhhParams],
        population_size: usize,
        init_eir_365: Vec<f64>,
        fs_coeffic: Vec<f64>,
        eir_rotate_angle: f64,
        prop_infectious: f64,
        prop_infected: f64,
        clock: &SimClock,
        per_host_anoph: &mut PerHostAnophParams,
    ) -> Result<Self, TransmissionError> {
        let simple_mpd = match simple_mpd_spec {
            Some(s) => Some(SimpleMpdState::from_spec(s)?),
            None => None,
        };
        let n_v_length = mosq.eip_duration + mosq.rest_duration;
        let mut f_array = vec![0.0; (mosq.eip_duration - mosq.rest_duration + 1) as usize];
        f_array[0] = 1.0;
        let mut ftau_array = vec![0.0; mosq.eip_duration as usize];
        ftau_array[mosq.rest_duration as usize] = 1.0;
        let mut uninfected_v = vec![0.0; n_v_length as usize];
        uninfected_v[0] = f64::NAN;

        let mut model = Self {
            mosq,
            simple_mpd,
            nhh_avail: f64::NAN,
            nhh_sigma_df: f64::NAN,
            nhh_sigma_dff: f64::NAN,
            partial_init_eir: vec![0.0; clock.steps_per_year()],
            init_avail: f64::NAN,
            species_eir: Vec::new(),
            partial_eir_i: Vec::new(),
            partial_eir_l: Vec::new(),
            intervention_eir: Vec::new(),
            eir_rotate_angle,
            fs_coeffic,
            forced_s_v: vec![0.0; DAYS_IN_YEAR as usize],
            init_nv_from_sv: 1.0 / prop_infectious,
            init_sv_from_eir: f64::NAN,
            init_ov_from_sv: (1.0 / prop_infectious) * prop_infected,
            quinquennial_s_v: vec![0.0; SimClock::from_years_i(5) as usize],
            init_nv0_from_sv: f64::NAN,
            mosq_emerge_rate: vec![0.0; DAYS_IN_YEAR as usize],
            n_v_length,
            p_a: Vec::new(),
            p_df: Vec::new(),
            p_dif_i: Vec::new(),
            p_dif_l: Vec::new(),
            p_dff: Vec::new(),
            n_v: Vec::new(),
            o_v_i: Vec::new(),
            o_v_l: Vec::new(),
            s_v_i: Vec::new(),
            s_v_l: Vec::new(),
            p_amu: Vec::new(),
            p_a1: Vec::new(),
            p_ah: Vec::new(),
            f_array,
            ftau_array,
            uninfected_v,
            time_step_n_v0: 0.0,
            nhh_instances: BTreeMap::new(),
            trap_params: Vec::new(),
            baited_traps: Vec::new(),
            prob_additional_death_sugar_feeding_intervs: Vec::new(),
            seeking_death_rate_intervs: Vec::new(),
            prob_death_ovipositing_intervs: Vec::new(),
            emergence_reduction: Vec::new(),
            reduce_nhh_availability: BTreeMap::new(),
            reduce_p_b_i: BTreeMap::new(),
            reduce_p_c_i: BTreeMap::new(),
            reduce_p_d_i: BTreeMap::new(),
            reduce_fecundity: BTreeMap::new(),
        };
        model.init_availability(nhhs, population_size, per_host_anoph)?;
        model.init_eir(clock, init_eir_365);
        Ok(model)
    }

    fn init_availability(
        &mut self,
        nhhs: &[NhhParams],
        population_size: usize,
        per_host_anoph: &mut PerHostAnophParams,
    ) -> Result<(), TransmissionError> {
        let a0 = self.mosq.laid_eggs_same_day_proportion;
        let pf = self.mosq.survival_feeding_cycle_probability;
        let chi = self.mosq.human_blood_index;
        let (p_b1, p_c1, p_d1, p_e1) = (
            self.mosq.prob_biting,
            self.mosq.prob_find_rest_site,
            self.mosq.prob_resting,
            self.mosq.prob_ovipositing,
        );
        let init_p_a = 1.0 - a0;
        let avail_factor = -init_p_a.ln() / (self.mosq.seeking_duration * (1.0 - init_p_a));
        let (p_a1, p_ah) = if nhhs.is_empty() {
            (a0 * pf / (p_b1 * p_c1 * p_d1 * p_e1), 0.0)
        } else {
            let v = chi * p_d1 * p_e1;
            let chi1 = 1.0 - chi;
            let (mut sum_xi, mut sum_u, mut sum_uvw) = (0.0, 0.0, 0.0);
            for nhh in nhhs {
                let xi_i = nhh.mosq_relative_ento_availability;
                sum_xi += xi_i;
                let u_i = xi_i * nhh.mosq_prob_biting * nhh.mosq_prob_find_rest_site;
                sum_u += u_i;
                let w_i = chi1 * nhh.mosq_prob_resting * p_e1;
                sum_uvw += u_i * (v + w_i);
            }
            if !(sum_xi > 0.9999 && sum_xi < 1.0001) {
                return Err(TransmissionError::Scenario(
                    "The sum of relative entomological availability across non-human hosts must be 1"
                        .into(),
                ));
            }
            (
                (a0 * pf * chi * sum_u) / (p_b1 * p_c1 * sum_uvw),
                (a0 * pf * chi1) / sum_uvw,
            )
        };

        let factor = (p_a1 / (population_size as f64)) * avail_factor;
        per_host_anoph.ento_availability_factor = factor;
        self.init_avail = factor;

        self.nhh_avail = 0.0;
        self.nhh_sigma_df = 0.0;
        self.nhh_sigma_dff = 0.0;
        for nhh in nhhs {
            let avail_i = (p_ah * nhh.mosq_relative_ento_availability) * avail_factor;
            self.nhh_avail += avail_i;
            let df =
                avail_i * nhh.mosq_prob_biting * nhh.mosq_prob_find_rest_site * nhh.mosq_prob_resting;
            self.nhh_sigma_df += df;
            self.nhh_sigma_dff += df * nhh.host_fecundity_factor;
            self.nhh_instances.insert(
                nhh.name.clone(),
                Nhh {
                    avail_i,
                    p_b_i: nhh.mosq_prob_biting,
                    p_c_i: nhh.mosq_prob_find_rest_site,
                    p_d_i: nhh.mosq_prob_resting,
                    rel_fecundity: nhh.host_fecundity_factor,
                    expiry: SIM_FUTURE,
                },
            );
        }

        let mu1 = (1.0 - (init_p_a + p_a1 + p_ah)) / (1.0 - init_p_a);
        let mu2 = -init_p_a.ln() / self.mosq.seeking_duration;
        self.mosq.seeking_death_rate = mu1 * mu2;
        if self.mosq.seeking_death_rate <= 0.0 {
            return Err(TransmissionError::Scenario(
                "Anopheles::init mosq.seekingDeathRate is <= 0".into(),
            ));
        }
        Ok(())
    }

    fn init_eir(&mut self, clock: &SimClock, init_eir_365: Vec<f64>) {
        let spy = clock.steps_per_year() as i32;
        for (day, &val) in init_eir_365.iter().enumerate() {
            let step = mod_nn(clock.in_steps(day as i32), spy) as usize;
            self.partial_init_eir[step] += val;
        }
        self.species_eir = init_eir_365;
    }

    /// Scales internal EIR (`AnophelesModel::scaleEIR`).
    pub fn scale_eir(&mut self, factor: f64) {
        if !self.fs_coeffic.is_empty() {
            self.fs_coeffic[0] += factor.ln();
        }
        for v in &mut self.partial_init_eir {
            *v *= factor;
        }
        for v in &mut self.species_eir {
            *v *= factor;
        }
    }

    /// Scales vector state arrays (`AnophelesModel::scale` + `SimpleMPD::scale`).
    pub fn scale(&mut self, factor: f64) {
        for arr in [
            &mut self.n_v,
            &mut self.o_v_i,
            &mut self.o_v_l,
            &mut self.s_v_i,
            &mut self.s_v_l,
        ] {
            for v in arr {
                *v *= factor;
            }
        }
        if let Some(mpd) = &mut self.simple_mpd {
            mpd.scale(factor);
        }
    }

    /// Second-stage initialization once human population exists (`AnophelesModel::init2`).
    #[allow(clippy::too_many_arguments)]
    pub fn init2(
        &mut self,
        n_humans: usize,
        mean_pop_avail: f64,
        sum_avail: f64,
        sigma_f: f64,
        mut sigma_df: f64,
        mut sigma_dff: f64,
        genotypes: &GenotypeRegistry,
    ) {
        let leave_rate = sum_avail + self.nhh_avail + self.mosq.seeking_death_rate;
        sigma_df += self.nhh_sigma_df;
        sigma_dff += self.nhh_sigma_dff;

        let ts_p_a = (-leave_rate * self.mosq.seeking_duration).exp();
        let avail_divisor = (1.0 - ts_p_a) / leave_rate;
        let sum_p_find_bite = sigma_f * avail_divisor;
        let ts_p_df = sigma_df * avail_divisor * self.mosq.prob_mosq_survival_ovipositing;
        let ts_p_dff = sigma_dff * avail_divisor * self.mosq.prob_mosq_survival_ovipositing;
        let denom = self.mosq.seeking_death_rate + sum_avail + self.nhh_avail;
        let ts_p_amu = (1.0 - ts_p_a) * self.mosq.seeking_death_rate / denom;
        let ts_p_a1 = (1.0 - ts_p_a) * sum_avail / denom;
        let ts_p_ah = (1.0 - ts_p_a) * self.nhh_avail / denom;

        self.init_nv0_from_sv = self.init_nv_from_sv * (1.0 - ts_p_a - ts_p_df);
        self.init_sv_from_eir = (n_humans as f64) * mean_pop_avail / sum_p_find_bite;
        self.forced_s_v = self
            .species_eir
            .iter()
            .map(|&v| v * self.init_sv_from_eir)
            .collect();

        let len = self.n_v_length as usize;
        let n_g = genotypes.n();
        self.n_v = vec![f64::NAN; len];
        self.o_v_i = vec![0.0; len * n_g];
        self.o_v_l = vec![f64::NAN; len * n_g];
        self.s_v_i = vec![0.0; len * n_g];
        self.s_v_l = vec![f64::NAN; len * n_g];
        self.p_a = vec![ts_p_a; len];
        self.p_df = vec![ts_p_df; len];
        self.p_dif_i = vec![0.0; len * n_g];
        self.p_dif_l = vec![0.0; len * n_g];
        self.p_dff = vec![ts_p_dff; len];
        self.p_amu = vec![ts_p_amu; len];
        self.p_a1 = vec![ts_p_a1; len];
        self.p_ah = vec![ts_p_ah; len];

        for t in 0..len {
            self.n_v[t] = self.forced_s_v[t] * self.init_nv_from_sv;
            for g in 0..n_g {
                let sv = self.forced_s_v[t] * genotypes.initial_freq(g);
                self.s_v_l[t * n_g + g] = sv;
                self.o_v_l[t * n_g + g] = sv * self.init_ov_from_sv;
            }
        }
        self.mosq_emerge_rate = self
            .forced_s_v
            .iter()
            .map(|&v| v * self.init_nv0_from_sv)
            .collect();

        if let Some(mpd) = &mut self.simple_mpd {
            mpd.init2(
                self.mosq.rest_duration,
                ts_p_dff,
                self.init_nv_from_sv,
                &self.forced_s_v,
                &self.mosq_emerge_rate,
            );
        }
    }

    /// Post-emergence-fit hook (`SimpleMPDAnophelesModel::initIterate`).
    pub fn on_init_iterate(&mut self) {
        if let Some(mpd) = &mut self.simple_mpd {
            mpd.init_iterate(&self.mosq_emerge_rate);
        }
    }
}
