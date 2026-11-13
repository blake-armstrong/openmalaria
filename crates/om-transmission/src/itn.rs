//! Extended Insecticide-Treated Net (ITN) parameterization and per-host state (`model/interventions/ITN.*`).

use std::collections::BTreeMap;

use om_core::{
    DecayFunction, DecaySample, LognormalSampler, NormalSample, NormalSampler, SIM_NEVER, SimClock,
    SimTime,
};
use om_monitoring::ComponentId;
use om_rng::LocalRng;
use om_rng::cdf::ugaussian_pinv;
use om_schema::common::SampledValueLn;
use om_schema::interventions_human::{ItnAnophParams, ItnDesc};
use serde::{Deserialize, Serialize};

use crate::error::{TransmissionError, map_by_species};
pub use crate::itn_curves::{ItnRelativeAttractiveness, ItnSurvivalFactor};

fn lognormal_from_xml(spec: &SampledValueLn) -> Result<LognormalSampler, TransmissionError> {
    if spec.distr == "const" {
        if spec.cv.is_some_and(|v| v != 0.0) || spec.variance.is_some_and(|v| v != 0.0) {
            return Err(TransmissionError::Scenario(
                "CV and variance must be zero or omitted when distr=\"const\"".into(),
            ));
        }
        return Ok(LognormalSampler::from_mean_cv(spec.mean, 0.0, None)?);
    }
    if spec.distr != "lognormal" {
        return Err(TransmissionError::Scenario(format!(
            "ITN sampler expected distr=\"const\" or \"lognormal\", got {}",
            spec.distr
        )));
    }
    if spec.cv.is_some() == spec.variance.is_some() {
        return Err(TransmissionError::Scenario(
            "ITN sampler: exactly one of CV or variance must be specified".into(),
        ));
    }
    if let Some(cv) = spec.cv {
        Ok(LognormalSampler::from_mean_cv(spec.mean, cv, spec.truncate)?)
    } else {
        let var = spec.variance.unwrap_or(0.0);
        if var == 0.0 && spec.mean == 0.0 {
            Ok(LognormalSampler::from_mean_cv(0.0, 0.0, spec.truncate)?)
        } else {
            Ok(LognormalSampler::from_mean_variance(spec.mean, var, spec.truncate)?)
        }
    }
}

/// Species-specific ITN curves (`ITNComponent::ITNAnopheles`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct ItnAnopheles {
    pub proportion_protected: f64,
    pub proportion_unprotected: f64,
    pub rel_attractiveness: ItnRelativeAttractiveness,
    pub preprandial_killing: ItnSurvivalFactor,
    pub postprandial_killing: ItnSurvivalFactor,
    pub rel_fecundity: ItnSurvivalFactor,
}

impl ItnAnopheles {
    fn from_spec(
        elt: &ItnAnophParams,
        proportion_use: f64,
        max_insecticide: f64,
    ) -> Result<Self, TransmissionError> {
        if elt.prop_active != 0.0 && elt.prop_active != 1.0 {
            return Err(TransmissionError::Scenario(
                "ITN.description.propActive: must be either 0 or 1".into(),
            ));
        }
        let proportion_protected = proportion_use * elt.prop_active;
        let rel_fecundity = match &elt.fecundity_reduction {
            Some(f) => ItnSurvivalFactor::from_mode(
                f,
                max_insecticide,
                elt.hole_index_max,
                "ITN.fecundityReduction",
                false,
            )?,
            None => ItnSurvivalFactor::identity(),
        };
        Ok(Self {
            proportion_protected,
            proportion_unprotected: 1.0 - proportion_protected,
            rel_attractiveness: ItnRelativeAttractiveness::from_spec(
                &elt.deterrency,
                max_insecticide,
                elt.hole_index_max,
            )?,
            preprandial_killing: ItnSurvivalFactor::from_mode(
                &elt.preprandial_killing,
                max_insecticide,
                elt.hole_index_max,
                "ITN.preprandialKillingFactor",
                false,
            )?,
            postprandial_killing: ItnSurvivalFactor::from_mode(
                &elt.postprandial_killing,
                max_insecticide,
                elt.hole_index_max,
                "ITN.postprandialKillingFactor",
                false,
            )?,
            rel_fecundity,
        })
    }

    #[inline]
    #[must_use]
    pub fn by_protection(&self, x: f64) -> f64 {
        x * self.proportion_protected + self.proportion_unprotected
    }
}

/// Scenario-level ITN component configuration (`OM::interventions::ITNComponent`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ItnComponentParams {
    pub id: ComponentId,
    pub initial_insecticide: NormalSampler,
    pub max_insecticide: f64,
    pub hole_rate: LognormalSampler,
    pub rip_rate: LognormalSampler,
    pub rip_factor: f64,
    pub insecticide_decay: DecayFunction,
    pub attrition_of_nets: DecayFunction,
    pub species: Vec<ItnAnopheles>,
}

impl ItnComponentParams {
    /// Compiles an `ItnDesc` against the simulation clock and sorted species map.
    pub fn new(
        id: ComponentId,
        desc: &ItnDesc,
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
        let mut hole_rate = lognormal_from_xml(&desc.hole_rate)?;
        hole_rate.scale_mean(clock.years_per_step());
        let mut rip_rate = lognormal_from_xml(&desc.rip_rate)?;
        rip_rate.scale_mean(clock.years_per_step());
        let prop_use = desc.usage.unwrap_or(1.0);
        if !(0.0..=1.0).contains(&prop_use) {
            return Err(TransmissionError::Scenario(
                "ITN.description.proportionUse: must be within range [0,1]".into(),
            ));
        }
        let species = map_by_species(
            "ITN",
            species_index,
            desc.anopheles_params
                .iter()
                .map(|p| (p.mosquito.clone(), p)),
            |_, p| ItnAnopheles::from_spec(p, prop_use, max_insecticide),
        )?;
        Ok(Self {
            id,
            initial_insecticide,
            max_insecticide,
            hole_rate,
            rip_rate,
            rip_factor: desc.rip_factor,
            insecticide_decay: DecayFunction::from_spec(
                &desc.insecticide_decay,
                Some(clock),
                "ITNDescription.insecticideDecay",
            )?,
            attrition_of_nets: DecayFunction::from_spec(
                &desc.attrition_of_nets,
                Some(clock),
                "ITNDescription.attritionOfNets",
            )?,
            species,
        })
    }
}

/// Per-human ITN state (`OM::interventions::HumanITN`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct HumanItn {
    pub id: ComponentId,
    pub deploy_time: SimTime,
    pub disposal_time: SimTime,
    pub n_holes: i32,
    pub hole_index: f64,
    pub initial_insecticide: f64,
    pub hole_rate: f64,
    pub rip_rate: f64,
    pub insecticide_decay_het: DecaySample,
}

impl HumanItn {
    /// First-time deployment onto a human (`ITNComponent::makeHumanPart`).
    pub fn new(rng: &mut LocalRng, clock: &SimClock, params: &ItnComponentParams) -> Self {
        let x = NormalSample::generate(rng);
        let hole_rate = params.hole_rate.sample_normal(x);
        let rip_rate = params.rip_rate.sample_normal(x);
        let insecticide_decay_het = params.insecticide_decay.het_sample_normal(x);
        let disposal_time =
            clock.now_or_ts0() + params.attrition_of_nets.sample_age_of_decay(clock, rng);
        let initial_insecticide = params
            .initial_insecticide
            .sample(rng)
            .clamp(0.0, params.max_insecticide);
        Self {
            id: params.id,
            deploy_time: clock.now_or_ts1(),
            disposal_time,
            n_holes: 0,
            hole_index: 0.0,
            initial_insecticide,
            hole_rate,
            rip_rate,
            insecticide_decay_het,
        }
    }

    /// Redeploys an ITN on a human who previously held `params.id` (`HumanITN::redeploy`).
    pub fn redeploy(&mut self, rng: &mut LocalRng, clock: &SimClock, params: &ItnComponentParams) {
        self.deploy_time = clock.now_or_ts1();
        self.disposal_time =
            clock.now_or_ts1() + params.attrition_of_nets.sample_age_of_decay(clock, rng);
        self.n_holes = 0;
        self.hole_index = 0.0;
        self.initial_insecticide = params
            .initial_insecticide
            .sample(rng)
            .clamp(0.0, params.max_insecticide);
    }

    /// Steps attrition and stochastic hole/rip accumulation; returns `Some(id)` when disposed.
    pub fn update(
        &mut self,
        rng: &mut LocalRng,
        clock: &SimClock,
        params: &ItnComponentParams,
    ) -> Option<ComponentId> {
        if self.deploy_time == SIM_NEVER {
            return None;
        }
        if clock.ts0() >= self.disposal_time {
            self.deploy_time = SIM_NEVER;
            return Some(self.id);
        }
        let new_holes = if self.hole_rate > 0.0 {
            rng.poisson(self.hole_rate)
        } else {
            0
        };
        self.n_holes += new_holes;
        self.hole_index += f64::from(new_holes);
        let lambda = f64::from(self.n_holes) * self.rip_rate;
        if lambda > 0.0 {
            self.hole_index += params.rip_factor * f64::from(rng.poisson(lambda));
        }
        None
    }

    /// Current insecticide content (`0.0` if disposed).
    #[inline]
    #[must_use]
    pub fn insecticide_content(&self, clock: &SimClock, params: &ItnComponentParams) -> f64 {
        if self.deploy_time == SIM_NEVER {
            return 0.0;
        }
        let age_days = f64::from(clock.now_or_ts1() - self.deploy_time);
        self.initial_insecticide
            * params
                .insecticide_decay
                .eval(age_days, self.insecticide_decay_het)
    }
}
