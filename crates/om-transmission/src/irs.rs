//! Indoor Residual Spraying (IRS) component parameters and per-host state (`model/interventions/IRS.*`).

use std::collections::BTreeMap;

use om_core::{DecayFunction, DecaySample, NormalSampler, SimClock, SimTime};
use om_monitoring::ComponentId;
use om_rng::LocalRng;
use om_rng::cdf::ugaussian_pinv;
use om_schema::interventions_human::{IrsAnophParams, IrsDesc, IrsKillingEffect};
use serde::{Deserialize, Serialize};

use crate::error::{TransmissionError, map_by_species};

/// 3-parameter IRS survival factor (`IRSAnopheles::SurvivalFactor`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct IrsSurvivalFactor {
    pub bf: f64,
    pub pf: f64,
    pub insecticide_scaling: f64,
    pub inv_base_survival: f64,
}

impl IrsSurvivalFactor {
    #[must_use]
    pub const fn identity() -> Self {
        Self {
            bf: 0.0,
            pf: 0.0,
            insecticide_scaling: 0.0,
            inv_base_survival: 1.0,
        }
    }

    fn from_spec(elt: &IrsKillingEffect, max_insecticide: f64) -> Result<Self, TransmissionError> {
        if !(0.0..1.0).contains(&elt.base_factor) {
            return Err(TransmissionError::Scenario(
                "IRS killingFactor: expected baseFactor in [0, 1)".into(),
            ));
        }
        if elt.insecticide_scaling_factor.is_nan() || elt.insecticide_scaling_factor < 0.0 {
            return Err(TransmissionError::Scenario(
                "IRS killingFactor: expected non-negative scaling factor".into(),
            ));
        }
        let pmax = 1.0 - (-max_insecticide * elt.insecticide_scaling_factor).exp();
        if !(elt.insecticide_factor >= 0.0 && elt.base_factor + elt.insecticide_factor * pmax <= 1.0)
        {
            return Err(TransmissionError::Scenario(
                "IRS killingFactor: bounds not met".into(),
            ));
        }
        Ok(Self {
            bf: elt.base_factor,
            pf: elt.insecticide_factor,
            insecticide_scaling: elt.insecticide_scaling_factor,
            inv_base_survival: 1.0 / (1.0 - elt.base_factor),
        })
    }

    #[inline]
    #[must_use]
    pub fn eval(&self, insecticide_content: f64) -> f64 {
        let p = 1.0 - (-insecticide_content * self.insecticide_scaling).exp();
        let k = self.bf + self.pf * p;
        (1.0 - k) * self.inv_base_survival
    }
}

/// Species-specific IRS parameters (`IRSComponent::IRSAnopheles`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct IrsAnopheles {
    pub proportion_protected: f64,
    pub proportion_unprotected: f64,
    pub l_pf_deterrency: f64,
    pub deterrency_scaling: f64,
    pub preprandial_killing: IrsSurvivalFactor,
    pub postprandial_killing: IrsSurvivalFactor,
    pub fecundity_effect: IrsSurvivalFactor,
}

impl IrsAnopheles {
    fn from_spec(
        elt: &IrsAnophParams,
        proportion_use: f64,
        max_insecticide: f64,
    ) -> Result<Self, TransmissionError> {
        if elt.prop_active != 0.0 && elt.prop_active != 1.0 {
            return Err(TransmissionError::Scenario(
                "IRS.description.propActive: must be either 0 or 1".into(),
            ));
        }
        if elt.deterrency_insecticide_factor.is_nan() || elt.deterrency_insecticide_factor <= 0.0 {
            return Err(TransmissionError::Scenario(
                "IRS.relativeAvailability: expected insecticideFactor > 0".into(),
            ));
        }
        let proportion_protected = proportion_use * elt.prop_active;
        let fecundity_effect = match &elt.fecundity_reduction {
            Some(f) => IrsSurvivalFactor::from_spec(f, max_insecticide)?,
            None => IrsSurvivalFactor::identity(),
        };
        Ok(Self {
            proportion_protected,
            proportion_unprotected: 1.0 - proportion_protected,
            l_pf_deterrency: elt.deterrency_insecticide_factor.ln(),
            deterrency_scaling: elt.deterrency_scaling_factor,
            preprandial_killing: IrsSurvivalFactor::from_spec(
                &elt.preprandial_killing,
                max_insecticide,
            )?,
            postprandial_killing: IrsSurvivalFactor::from_spec(
                &elt.postprandial_killing,
                max_insecticide,
            )?,
            fecundity_effect,
        })
    }

    #[inline]
    #[must_use]
    pub fn by_protection(&self, x: f64) -> f64 {
        x * self.proportion_protected + self.proportion_unprotected
    }
}

/// Scenario-level IRS component configuration (`OM::interventions::IRSComponent`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct IrsComponentParams {
    pub id: ComponentId,
    pub initial_insecticide: NormalSampler,
    pub max_insecticide: f64,
    pub insecticide_decay: DecayFunction,
    pub species: Vec<IrsAnopheles>,
}

impl IrsComponentParams {
    pub fn new(
        id: ComponentId,
        desc: &IrsDesc,
        clock: &SimClock,
        species_index: &BTreeMap<String, usize>,
    ) -> Result<Self, TransmissionError> {
        let initial_insecticide = NormalSampler::from_xml(
            desc.initial_insecticide.mean,
            &desc.initial_insecticide.distr,
            desc.initial_insecticide.sd,
        )?;
        let max_insecticide = ugaussian_pinv(0.999) * initial_insecticide.sigma()
            + initial_insecticide.mu();
        let prop_use = desc.usage.unwrap_or(1.0);
        if !(0.0..=1.0).contains(&prop_use) {
            return Err(TransmissionError::Scenario(
                "IRS.description.usage: must be within range [0,1]".into(),
            ));
        }
        let species = map_by_species(
            "IRS intervention",
            species_index,
            desc.anopheles_params
                .iter()
                .map(|p| (p.mosquito.clone(), p)),
            |_, p| IrsAnopheles::from_spec(p, prop_use, max_insecticide),
        )?;
        Ok(Self {
            id,
            initial_insecticide,
            max_insecticide,
            insecticide_decay: DecayFunction::from_spec(
                &desc.insecticide_decay,
                Some(clock),
                "interventions.human.IRS.description.insecticideDecay",
            )?,
            species,
        })
    }

    #[inline]
    pub fn sample_initial_insecticide(&self, rng: &mut LocalRng) -> f64 {
        self.initial_insecticide
            .sample(rng)
            .clamp(0.0, self.max_insecticide)
    }
}

/// Per-human IRS state (`OM::interventions::HumanIRS`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct HumanIrs {
    pub id: ComponentId,
    pub deploy_time: SimTime,
    pub initial_insecticide: f64,
    pub insecticide_decay_het: DecaySample,
}

impl HumanIrs {
    /// Preserves exact RNG draw order: `sampleInitialInsecticide(rng)` THEN `hetSample(rng)`.
    pub fn new(rng: &mut LocalRng, clock: &SimClock, params: &IrsComponentParams) -> Self {
        let initial_insecticide = params.sample_initial_insecticide(rng);
        let insecticide_decay_het = params.insecticide_decay.het_sample(rng);
        Self {
            id: params.id,
            deploy_time: clock.now_or_ts1(),
            initial_insecticide,
            insecticide_decay_het,
        }
    }

    pub fn redeploy(&mut self, rng: &mut LocalRng, clock: &SimClock, params: &IrsComponentParams) {
        self.deploy_time = clock.now_or_ts1();
        self.initial_insecticide = params.sample_initial_insecticide(rng);
    }

    #[inline]
    #[must_use]
    pub fn insecticide_content(&self, clock: &SimClock, params: &IrsComponentParams) -> f64 {
        let age_days = f64::from(clock.now_or_ts1() - self.deploy_time);
        self.initial_insecticide
            * params
                .insecticide_decay
                .eval(age_days, self.insecticide_decay_het)
    }
}
