//! Supporting data types for [`super::AnophelesModel`] (`AnophelesModel.h`, `SimpleDecayingValue.h`).

use om_core::{DecayFunction, DecaySample, DecaySpec, SIM_NEVER, SimClock, SimTime};
use om_rng::LocalRng;
use serde::{Deserialize, Serialize};

use crate::error::TransmissionError;

/// Scalar intervention effect decaying from `initial` to `0.0` (`OM::util::SimpleDecayingValue`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct SimpleDecayingValue {
    decay: Option<DecayFunction>,
    initial: f64,
    het: Option<DecaySample>,
    deploy_t: SimTime,
}

impl Default for SimpleDecayingValue {
    fn default() -> Self {
        Self {
            decay: None,
            initial: 0.0,
            het: None,
            deploy_t: SIM_NEVER,
        }
    }
}

impl SimpleDecayingValue {
    /// Configures a decaying scalar intervention value.
    pub fn configured(
        initial: f64,
        spec: &DecaySpec,
        clock: &SimClock,
        name: &str,
    ) -> Result<Self, TransmissionError> {
        Ok(Self {
            decay: Some(DecayFunction::from_spec(spec, Some(clock), name)?),
            initial,
            het: None,
            deploy_t: SIM_NEVER,
        })
    }

    /// Deploys at `time`, drawing 1 heterogeneity sample if configured.
    pub fn deploy(&mut self, rng: &mut LocalRng, time: SimTime) {
        if let Some(df) = &self.decay {
            self.deploy_t = time;
            self.het = Some(df.het_sample(rng));
        }
    }

    /// Evaluates current decayed value at `time`.
    #[inline]
    #[must_use]
    pub fn current_value(&self, time: SimTime) -> f64 {
        match (&self.decay, self.het) {
            (Some(df), Some(h)) => self.initial * df.eval(f64::from(time - self.deploy_t), h),
            _ => 0.0,
        }
    }
}

/// Mosquito bionomics parameters (`Anopheles::MosquitoParams`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct MosquitoParams {
    pub name: String,
    pub laid_eggs_same_day_proportion: f64,
    pub survival_feeding_cycle_probability: f64,
    pub human_blood_index: f64,
    pub prob_biting: f64,
    pub prob_find_rest_site: f64,
    pub prob_resting: f64,
    pub prob_ovipositing: f64,
    pub seeking_duration: f64,
    pub prob_mosq_survival_ovipositing: f64,
    pub min_infected_threshold: f64,
    pub seeking_death_rate: f64,
    pub rest_duration: SimTime,
    pub eip_duration: SimTime,
}

/// Non-human host baseline specification (`Anopheles::NhhParams`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct NhhParams {
    pub name: String,
    pub mosq_relative_ento_availability: f64,
    pub mosq_prob_biting: f64,
    pub mosq_prob_find_rest_site: f64,
    pub mosq_prob_resting: f64,
    pub host_fecundity_factor: f64,
}

/// Active non-human host population (`Anopheles::Nhh`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct Nhh {
    pub avail_i: f64,
    pub p_b_i: f64,
    pub p_c_i: f64,
    pub p_d_i: f64,
    pub rel_fecundity: f64,
    pub expiry: SimTime,
}

/// Baited trap parameters (`Anopheles::TrapParams`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct TrapParams {
    pub rel_avail: f64,
    pub avail_decay: DecayFunction,
}

/// Deployed baited trap instance (`Anopheles::TrapData`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct TrapData {
    pub instance: usize,
    pub initial_avail: f64,
    pub avail_het: DecaySample,
    pub deploy_time: SimTime,
    pub expiry: SimTime,
}

/// Continuous reporting vector statistic selector (`Anopheles::VecStat`).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VecStat {
    Pa,
    Pdf,
    Pdif,
    Nv,
    Ov,
    Sv,
    PaMu,
    Pa1,
    Pah,
}
