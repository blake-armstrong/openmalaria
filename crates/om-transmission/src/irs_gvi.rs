//! Generic Vector Intervention (GVI) and unified per-host vector intervention dispatch
//! (`model/interventions/GVI.*`, `model/Transmission/PerHost.*`).

use std::collections::BTreeMap;

use om_core::{DecayFunction, DecaySample, SIM_NEVER, SimClock, SimTime};
use om_monitoring::ComponentId;
use om_rng::LocalRng;
use om_schema::interventions_human::{GviAnophParams, GviDesc};
use serde::{Deserialize, Serialize};

use crate::error::{TransmissionError, map_by_species};
pub use crate::irs::{HumanIrs, IrsAnopheles, IrsComponentParams, IrsSurvivalFactor};
use crate::itn::{HumanItn, ItnComponentParams};

/// Species-specific GVI parameters (`GVIComponent::GVIAnopheles`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct GviAnopheles {
    pub proportion_protected: f64,
    pub deterrency: f64,
    pub preprandial_killing_effect: f64,
    pub postprandial_killing_effect: f64,
    pub fecundity_reduction: f64,
}

impl GviAnopheles {
    fn from_spec(elt: &GviAnophParams, proportion_use: f64) -> Result<Self, TransmissionError> {
        if elt.prop_active != 0.0 && elt.prop_active != 1.0 {
            return Err(TransmissionError::Scenario(
                "GVI.description.propActive: must be either 0 or 1".into(),
            ));
        }
        let det = elt.deterrency.unwrap_or(0.0);
        let pre = elt.preprandial_killing_effect.unwrap_or(0.0);
        let post = elt.postprandial_killing_effect.unwrap_or(0.0);
        let fec = elt.fecundity_reduction.unwrap_or(0.0);
        if !(det <= 1.0
            && (0.0..=1.0).contains(&pre)
            && (0.0..=1.0).contains(&post)
            && (0.0..=1.0).contains(&fec))
        {
            return Err(TransmissionError::Scenario(
                "GVI parameters out of bounds (require deterrency<=1 and killing/fecundity in [0,1])"
                    .into(),
            ));
        }
        Ok(Self {
            proportion_protected: proportion_use * elt.prop_active,
            deterrency: det,
            preprandial_killing_effect: pre,
            postprandial_killing_effect: post,
            fecundity_reduction: fec,
        })
    }
}

/// Scenario-level GVI component configuration (`OM::interventions::GVIComponent`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct GviComponentParams {
    pub id: ComponentId,
    pub decay: DecayFunction,
    pub species: Vec<GviAnopheles>,
}

impl GviComponentParams {
    pub fn new(
        id: ComponentId,
        desc: &GviDesc,
        clock: &SimClock,
        species_index: &BTreeMap<String, usize>,
    ) -> Result<Self, TransmissionError> {
        let prop_use = desc.usage.unwrap_or(1.0);
        if !(0.0..=1.0).contains(&prop_use) {
            return Err(TransmissionError::Scenario(
                "GVI.description.usage: must be within range [0,1]".into(),
            ));
        }
        let species = map_by_species(
            "GVI intervention",
            species_index,
            desc.anopheles_params
                .iter()
                .map(|p| (p.mosquito.clone(), p)),
            |_, p| GviAnopheles::from_spec(p, prop_use),
        )?;
        Ok(Self {
            id,
            decay: DecayFunction::from_spec(&desc.decay, Some(clock), "GVI.decay")?,
            species,
        })
    }
}

/// Per-human GVI state (`OM::interventions::HumanGVI`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct HumanGvi {
    pub id: ComponentId,
    pub deploy_time: SimTime,
    pub decay_het: DecaySample,
}

impl HumanGvi {
    pub fn new(rng: &mut LocalRng, clock: &SimClock, params: &GviComponentParams) -> Self {
        Self {
            id: params.id,
            deploy_time: clock.now_or_ts1(),
            decay_het: params.decay.het_sample(rng),
        }
    }

    pub fn redeploy(&mut self, clock: &SimClock) {
        self.deploy_time = clock.now_or_ts1();
    }

    #[inline]
    #[must_use]
    pub fn decay_factor(&self, clock: &SimClock, params: &GviComponentParams) -> f64 {
        let age_days = f64::from(clock.now_or_ts1() - self.deploy_time);
        params.decay.eval(age_days, self.decay_het)
    }
}

/// Unified scenario-level configuration for a per-host vector intervention (`ITN | IRS | GVI`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum VectorIntervConfig {
    Itn(ItnComponentParams),
    Irs(IrsComponentParams),
    Gvi(GviComponentParams),
}

impl VectorIntervConfig {
    #[inline]
    #[must_use]
    pub const fn id(&self) -> ComponentId {
        match self {
            Self::Itn(p) => p.id,
            Self::Irs(p) => p.id,
            Self::Gvi(p) => p.id,
        }
    }
}

/// Unified per-human vector intervention instance (`PerHostInterventionData` enum replacement).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub enum HumanVectorInterv {
    Itn(HumanItn),
    Irs(HumanIrs),
    Gvi(HumanGvi),
}

impl HumanVectorInterv {
    #[inline]
    #[must_use]
    pub const fn id(&self) -> ComponentId {
        match self {
            Self::Itn(h) => h.id,
            Self::Irs(h) => h.id,
            Self::Gvi(h) => h.id,
        }
    }

    #[inline]
    #[must_use]
    pub const fn is_deployed(&self) -> bool {
        match self {
            Self::Itn(h) => h.deploy_time != SIM_NEVER,
            Self::Irs(h) => h.deploy_time != SIM_NEVER,
            Self::Gvi(h) => h.deploy_time != SIM_NEVER,
        }
    }

    #[inline]
    #[must_use]
    pub fn relative_attractiveness(
        &self,
        species: usize,
        clock: &SimClock,
        cfg: &VectorIntervConfig,
    ) -> f64 {
        match (self, cfg) {
            (Self::Itn(h), VectorIntervConfig::Itn(p)) => {
                if h.deploy_time == SIM_NEVER {
                    return 1.0;
                }
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(anoph.rel_attractiveness.eval(h.hole_index, ins))
            }
            (Self::Irs(h), VectorIntervConfig::Irs(p)) => {
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                let comp = 1.0 - (-ins * anoph.deterrency_scaling).exp();
                anoph.by_protection((anoph.l_pf_deterrency * comp).exp())
            }
            (Self::Gvi(h), VectorIntervConfig::Gvi(p)) => {
                let s = p.species[species];
                1.0 - h.decay_factor(clock, p) * s.deterrency * s.proportion_protected
            }
            _ => 1.0,
        }
    }

    #[inline]
    #[must_use]
    pub fn preprandial_survival(
        &self,
        species: usize,
        clock: &SimClock,
        cfg: &VectorIntervConfig,
    ) -> f64 {
        match (self, cfg) {
            (Self::Itn(h), VectorIntervConfig::Itn(p)) => {
                if h.deploy_time == SIM_NEVER {
                    return 1.0;
                }
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(
                    anoph
                        .preprandial_killing
                        .survival_factor(h.hole_index, ins),
                )
            }
            (Self::Irs(h), VectorIntervConfig::Irs(p)) => {
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(anoph.preprandial_killing.eval(ins))
            }
            (Self::Gvi(h), VectorIntervConfig::Gvi(p)) => {
                let s = p.species[species];
                1.0 - h.decay_factor(clock, p)
                    * s.preprandial_killing_effect
                    * s.proportion_protected
            }
            _ => 1.0,
        }
    }

    #[inline]
    #[must_use]
    pub fn postprandial_survival(
        &self,
        species: usize,
        clock: &SimClock,
        cfg: &VectorIntervConfig,
    ) -> f64 {
        match (self, cfg) {
            (Self::Itn(h), VectorIntervConfig::Itn(p)) => {
                if h.deploy_time == SIM_NEVER {
                    return 1.0;
                }
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(
                    anoph
                        .postprandial_killing
                        .survival_factor(h.hole_index, ins),
                )
            }
            (Self::Irs(h), VectorIntervConfig::Irs(p)) => {
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(anoph.postprandial_killing.eval(ins))
            }
            (Self::Gvi(h), VectorIntervConfig::Gvi(p)) => {
                let s = p.species[species];
                1.0 - h.decay_factor(clock, p)
                    * s.postprandial_killing_effect
                    * s.proportion_protected
            }
            _ => 1.0,
        }
    }

    #[inline]
    #[must_use]
    pub fn rel_fecundity(
        &self,
        species: usize,
        clock: &SimClock,
        cfg: &VectorIntervConfig,
    ) -> f64 {
        match (self, cfg) {
            (Self::Itn(h), VectorIntervConfig::Itn(p)) => {
                if h.deploy_time == SIM_NEVER {
                    return 1.0;
                }
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(anoph.rel_fecundity.survival_factor(h.hole_index, ins))
            }
            (Self::Irs(h), VectorIntervConfig::Irs(p)) => {
                let anoph = &p.species[species];
                let ins = h.insecticide_content(clock, p);
                anoph.by_protection(anoph.fecundity_effect.eval(ins))
            }
            (Self::Gvi(h), VectorIntervConfig::Gvi(p)) => {
                let s = p.species[species];
                1.0 - h.decay_factor(clock, p) * s.fecundity_reduction * s.proportion_protected
            }
            _ => 1.0,
        }
    }
}
