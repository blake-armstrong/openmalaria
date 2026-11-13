//! Simplified Mosquito Population Dynamics (`model/Transmission/Anopheles/SimpleMPDAnophelesModel.h`).

use om_core::{DAYS_IN_YEAR, SimClock, SimTime, mod_nn};
use om_schema::entomology::SimpleMpdSpec;
use serde::{Deserialize, Serialize};

use crate::error::TransmissionError;

/// Aquatic density-dependent emergence state (`OM::Transmission::Anopheles::SimpleMPDAnophelesModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct SimpleMpdState {
    pub development_duration: SimTime,
    pub prob_preadult_survival: f64,
    pub f_eggs_laid_by_oviposit: f64,
    pub quinquennial_ovipositing: Vec<f64>,
    pub inv_larval_resources: Vec<f64>,
    pub n_ovipositing_delayed: Vec<f64>,
}

impl SimpleMpdState {
    /// Validates and constructs `SimpleMpdState` from `<simpleMPD>`.
    pub fn from_spec(spec: &SimpleMpdSpec) -> Result<Self, TransmissionError> {
        let development_duration = spec.development_duration;
        if !(development_duration > 0) {
            return Err(TransmissionError::Scenario(
                "entomology.vector.simpleMPD.developmentDuration: must be positive".into(),
            ));
        }
        let prob_preadult_survival = spec.development_survival;
        if !(0.0..=1.0).contains(&prob_preadult_survival) {
            return Err(TransmissionError::Scenario(
                "entomology.vector.simpleMPD.developmentSurvival: must be in range [0,1]".into(),
            ));
        }
        let f_eggs_laid_by_oviposit = spec.female_eggs_laid_by_oviposit;
        if f_eggs_laid_by_oviposit.is_nan() || f_eggs_laid_by_oviposit <= 0.0 {
            return Err(TransmissionError::Scenario(
                "entomology.vector.simpleMPD.femaleEggsLaidByOviposit: must be positive".into(),
            ));
        }
        Ok(Self {
            development_duration,
            prob_preadult_survival,
            f_eggs_laid_by_oviposit,
            quinquennial_ovipositing: vec![0.0; SimClock::from_years_i(5) as usize],
            inv_larval_resources: vec![0.0; DAYS_IN_YEAR as usize],
            n_ovipositing_delayed: vec![0.0; development_duration as usize],
        })
    }

    /// Initializes `n_ovipositing_delayed` and `inv_larval_resources` (`SimpleMPDAnophelesModel::init2`).
    pub fn init2(
        &mut self,
        rest_duration: SimTime,
        ts_p_dff: f64,
        init_nv_from_sv: f64,
        forced_s_v: &[f64],
        mosq_emerge_rate: &[f64],
    ) {
        let y1 = DAYS_IN_YEAR;
        let tau = rest_duration;
        for t in 0..self.development_duration {
            let idx = mod_nn(t + tau, self.development_duration) as usize;
            self.n_ovipositing_delayed[idx] = ts_p_dff * init_nv_from_sv * forced_s_v[t as usize];
        }
        for t in 0..y1 {
            let src = mod_nn(t + y1 - tau - self.development_duration, y1) as usize;
            let yt = self.f_eggs_laid_by_oviposit * ts_p_dff * init_nv_from_sv * forced_s_v[src];
            let nv0 = mosq_emerge_rate[t as usize];
            self.inv_larval_resources[t as usize] =
                (self.prob_preadult_survival * yt - nv0) / (nv0 * yt);
        }
    }

    /// Scales `n_ovipositing_delayed` (`SimpleMPDAnophelesModel::scale`).
    pub fn scale(&mut self, factor: f64) {
        for v in &mut self.n_ovipositing_delayed {
            *v *= factor;
        }
    }

    /// Updates `inv_larval_resources` from 5-year oviposition history (`SimpleMPDAnophelesModel::initIterate`).
    pub fn init_iterate(&mut self, mosq_emerge_rate: &[f64]) {
        let y1 = DAYS_IN_YEAR;
        let y2 = SimClock::from_years_i(2);
        let y3 = SimClock::from_years_i(3);
        let y4 = SimClock::from_years_i(4);
        let y5 = SimClock::from_years_i(5);

        for t in 0..y1 {
            let ttj = t - self.development_duration;
            let avg_ovip = 0.2
                * (self.quinquennial_ovipositing[(ttj + y1) as usize]
                    + self.quinquennial_ovipositing[(ttj + y2) as usize]
                    + self.quinquennial_ovipositing[(ttj + y3) as usize]
                    + self.quinquennial_ovipositing[(ttj + y4) as usize]
                    + self.quinquennial_ovipositing[mod_nn(ttj + y5, y5) as usize]);
            let yt = self.f_eggs_laid_by_oviposit * avg_ovip;
            let nv0 = mosq_emerge_rate[t as usize];
            self.inv_larval_resources[t as usize] =
                (self.prob_preadult_survival * yt - nv0) / (nv0 * yt);
        }
    }

    /// Computes density-dependent adult emergence (`SimpleMPDAnophelesModel::getEmergenceRate`).
    pub fn get_emergence_rate(
        &mut self,
        clock: &SimClock,
        d0: SimTime,
        n_ovipositing: f64,
    ) -> Result<f64, TransmissionError> {
        let d1 = d0 + 1;
        let delay_idx = mod_nn(d1, self.development_duration) as usize;
        let yt = self.f_eggs_laid_by_oviposit * self.n_ovipositing_delayed[delay_idx];
        let gamma = self.inv_larval_resources[mod_nn(d0, DAYS_IN_YEAR) as usize];
        let emergence = self.prob_preadult_survival * yt / (1.0 + gamma * yt);
        self.n_ovipositing_delayed[delay_idx] = n_ovipositing;
        self.quinquennial_ovipositing[mod_nn(d1, SimClock::from_years_i(5)) as usize] =
            n_ovipositing;

        if clock.interv_time() > 0 && emergence < 0.0 {
            return Err(TransmissionError::Numerical(format!(
                "SimpleMPD model: negative emergence at t={d0}: {emergence}"
            )));
        }
        Ok(emergence.max(0.0))
    }

    /// Mean larval resources over the previous step (`SimpleMPDAnophelesModel::getResAvailability`).
    #[must_use]
    pub fn get_res_availability(&self, clock: &SimClock) -> f64 {
        let start = clock.now() - clock.one_ts() + DAYS_IN_YEAR;
        let mut total = 0.0;
        for i in start..(start + clock.one_ts()) {
            let dy = mod_nn(i, DAYS_IN_YEAR) as usize;
            total += 1.0 / self.inv_larval_resources[dy];
        }
        total / f64::from(clock.one_ts())
    }
}
