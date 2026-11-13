//! Per-host availability, mosquito feeding survival, percentiles, and active vector interventions
//! (`model/Transmission/PerHost.h`, `model/Transmission/PerHost.cpp`).

use std::collections::BTreeMap;

use om_core::{
    AgeGroupInterpolator, AnySampler, BetaSampler, ModelOptions, OptionCode, SimClock, SimTime,
};
use om_monitoring::ComponentId;
use om_rng::{LocalRng, MasterRng};
use om_schema::common::AgeGroupValues;
use om_schema::entomology::MosqParams;
use om_within_host::age_interp_from_schema;
use serde::{Deserialize, Serialize};

use crate::error::TransmissionError;
use crate::irs_gvi::{HumanGvi, HumanIrs, HumanVectorInterv, VectorIntervConfig};
use crate::itn::HumanItn;

/// Per-species host heterogeneity distributions (`OM::Transmission::PerHostAnophParams`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct PerHostAnophParams {
    pub ento_availability: AnySampler,
    pub ento_availability_factor: f64,
    pub prob_mosq_biting: BetaSampler,
    pub prob_mosq_find_rest_site: BetaSampler,
    pub prob_mosq_survival_resting: BetaSampler,
}

impl PerHostAnophParams {
    /// Initializes species-level availability and feeding beta samplers (`PerHostAnophParams::init`).
    pub fn new(mosq: &MosqParams, options: &ModelOptions) -> Result<Self, TransmissionError> {
        let ento_availability = AnySampler::from_xml_cv(
            1.0,
            &mosq.availability.distr,
            mosq.availability.cv,
            mosq.availability.variance,
            mosq.availability.truncate,
        )?;
        if mosq.availability.distr != "const"
            && (options.get(OptionCode::NegativeBinomialMassAction)
                || options.get(OptionCode::LognormalMassAction)
                || options.get(OptionCode::ComorbTransHet))
        {
            return Err(TransmissionError::Scenario(
                "entoAvailability heterogeneity is incompatible with NEGATIVE_BINOMIAL_MASS_ACTION, \
                 LOGNORMAL_MASS_ACTION, and COMORB_TRANS_HET"
                    .into(),
            ));
        }
        Ok(Self {
            ento_availability,
            ento_availability_factor: f64::NAN,
            prob_mosq_biting: BetaSampler::from_mean_variance(
                mosq.mosq_prob_biting.mean,
                mosq.mosq_prob_biting.variance,
            )?,
            prob_mosq_find_rest_site: BetaSampler::from_mean_variance(
                mosq.mosq_prob_find_rest_site.mean,
                mosq.mosq_prob_find_rest_site.variance,
            )?,
            prob_mosq_survival_resting: BetaSampler::from_mean_variance(
                mosq.mosq_prob_resting.mean,
                mosq.mosq_prob_resting.variance,
            )?,
        })
    }
}

/// Scenario-level per-host transmission configuration replacing static `PerHost::relAvailAge`
/// and `PerHostAnophParams::params` (`model/Transmission/PerHost.cpp`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PerHostConfig {
    pub rel_avail_age: AgeGroupInterpolator,
    pub adult_age: SimTime,
    pub species_params: Vec<PerHostAnophParams>,
    pub ento_availability_percentiles: Option<Vec<f64>>,
    pub vector_intervs: BTreeMap<ComponentId, VectorIntervConfig>,
}

impl PerHostConfig {
    /// Builds `PerHostConfig` from `<human><availabilityToMosquitoes>` (`PerHost::init`).
    pub fn new(avail_to_mosq: &AgeGroupValues, clock: &SimClock) -> Result<Self, TransmissionError> {
        let rel_avail_age =
            age_interp_from_schema(avail_to_mosq, clock, "availabilityToMosquitoes")?;
        let adult_age = clock.from_years_d(rel_avail_age.first_global_maximum());
        Ok(Self {
            rel_avail_age,
            adult_age,
            species_params: Vec::new(),
            ento_availability_percentiles: None,
            vector_intervs: BTreeMap::new(),
        })
    }

    /// Registers a per-host vector intervention (`ITN`, `IRS`, or `GVI`) by `ComponentId`.
    pub fn register_vector_interv(&mut self, cfg: VectorIntervConfig) {
        self.vector_intervs.insert(cfg.id(), cfg);
    }

    /// Looks up a registered vector intervention configuration.
    #[inline]
    #[must_use]
    pub fn vector_interv(&self, id: ComponentId) -> Option<&VectorIntervConfig> {
        self.vector_intervs.get(&id)
    }

    /// Evaluates age-dependent relative availability (`PerHost::relativeAvailabilityAge`).
    #[inline]
    #[must_use]
    pub fn relative_availability_age(&self, age_years: f64) -> f64 {
        self.rel_avail_age.eval(age_years)
    }

    /// Computes or returns the `p`-th percentile (`0..=100`) of total entomological availability
    /// using an isolated `MasterRng::new(0, 0)` stream (`PerHostAnophParams::getEntoAvailabilityPercentile`).
    pub fn ento_availability_percentile(&mut self, p: usize) -> f64 {
        if p == 100 {
            return f64::MAX;
        }
        let table = self.ento_availability_percentiles.get_or_insert_with(|| {
            let mut seed = MasterRng::new(0, 0);
            let mut rng = LocalRng::from_master(&mut seed);
            let n_samples = 100_000_usize;
            let mut samples = vec![0.0_f64; n_samples];
            for sample in &mut samples {
                for sp in &self.species_params {
                    *sample += sp.ento_availability_factor * sp.ento_availability.sample(&mut rng);
                }
            }
            samples.sort_by(f64::total_cmp);
            let mut pct = vec![0.0_f64; 100];
            for i in 1..100 {
                pct[i] = samples[i * (n_samples / 100)];
            }
            pct
        });
        table[p]
    }
}

/// Per-human transmission state (`OM::Transmission::PerHost`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PerHostState {
    pub outside_transmission: bool,
    pub relative_availability_het: f64,
    pub anoph_ento_availability_raw: Vec<f64>,
    pub anoph_ento_availability: Vec<f64>,
    pub anoph_prob_mosq_biting: Vec<f64>,
    pub anoph_prob_mosq_resting: Vec<f64>,
    pub copula_gaussian_samples: BTreeMap<ComponentId, f64>,
    pub active_components: Vec<HumanVectorInterv>,
}

impl PerHostState {
    /// Initializes a newborn human's `PerHostState` (`PerHost::initialise`), preserving exact RNG draw order.
    pub fn new(
        rng: &mut LocalRng,
        cfg: &PerHostConfig,
        availability_factor: f64,
    ) -> Self {
        let n = cfg.species_params.len();
        let mut anoph_ento_availability_raw = Vec::with_capacity(n);
        let mut anoph_ento_availability = Vec::with_capacity(n);
        let mut anoph_prob_mosq_biting = Vec::with_capacity(n);
        let mut anoph_prob_mosq_resting = Vec::with_capacity(n);

        for sp in &cfg.species_params {
            let raw = sp.ento_availability.sample(rng);
            anoph_ento_availability_raw.push(raw);
            anoph_ento_availability
                .push(sp.ento_availability_factor * raw * availability_factor);
            anoph_prob_mosq_biting.push(sp.prob_mosq_biting.sample(rng));
            let p_c = sp.prob_mosq_find_rest_site.sample(rng);
            let p_d = sp.prob_mosq_survival_resting.sample(rng);
            anoph_prob_mosq_resting.push(p_c * p_d);
        }

        Self {
            outside_transmission: false,
            relative_availability_het: availability_factor,
            anoph_ento_availability_raw,
            anoph_ento_availability,
            anoph_prob_mosq_biting,
            anoph_prob_mosq_resting,
            copula_gaussian_samples: BTreeMap::new(),
            active_components: Vec::new(),
        }
    }

    /// Deploys or redeploys a per-host vector intervention (`PerHost::deployComponent`).
    pub fn deploy_component(
        &mut self,
        rng: &mut LocalRng,
        clock: &SimClock,
        cfg: &VectorIntervConfig,
    ) {
        let target_id = cfg.id();
        for existing in &mut self.active_components {
            if existing.id() == target_id {
                match (existing, cfg) {
                    (HumanVectorInterv::Itn(h), VectorIntervConfig::Itn(p)) => {
                        h.redeploy(rng, clock, p);
                    }
                    (HumanVectorInterv::Irs(h), VectorIntervConfig::Irs(p)) => {
                        h.redeploy(rng, clock, p);
                    }
                    (HumanVectorInterv::Gvi(h), VectorIntervConfig::Gvi(_)) => {
                        h.redeploy(clock);
                    }
                    _ => {}
                }
                return;
            }
        }
        let part = match cfg {
            VectorIntervConfig::Itn(p) => HumanVectorInterv::Itn(HumanItn::new(rng, clock, p)),
            VectorIntervConfig::Irs(p) => HumanVectorInterv::Irs(HumanIrs::new(rng, clock, p)),
            VectorIntervConfig::Gvi(p) => HumanVectorInterv::Gvi(HumanGvi::new(rng, clock, p)),
        };
        self.active_components.push(part);
    }

    /// Updates per-host active vector interventions (ITN attrition/holes); appends expired cohort IDs.
    pub fn update(
        &mut self,
        rng: &mut LocalRng,
        clock: &SimClock,
        cfg: &PerHostConfig,
        expired_cohorts: &mut Vec<ComponentId>,
    ) {
        for interv in &mut self.active_components {
            if let HumanVectorInterv::Itn(h) = interv
                && let Some(VectorIntervConfig::Itn(p)) = cfg.vector_interv(h.id)
                && let Some(exp_id) = h.update(rng, clock, p)
            {
                expired_cohorts.push(exp_id);
            }
        }
    }

    /// Age-dependent availability (`0.0` if outside transmission, matching `PerHost::relativeAvailabilityAge`).
    #[inline]
    #[must_use]
    pub fn relative_availability_age(&self, cfg: &PerHostConfig, age_years: f64) -> f64 {
        if self.outside_transmission {
            0.0
        } else {
            cfg.relative_availability_age(age_years)
        }
    }

    /// Non-Vector relative availability (`0.0` if outside transmission, else `age_factor * het`).
    #[inline]
    #[must_use]
    pub fn relative_availability_het_age(&self, cfg: &PerHostConfig, age_years: f64) -> f64 {
        self.relative_availability_het * self.relative_availability_age(cfg, age_years)
    }

    /// Adult-unadjusted availability with active deterrency (`PerHost::entoAvailabilityHetVecItv`).
    #[inline]
    #[must_use]
    pub fn ento_availability_het_vec_itv(
        &self,
        cfg: &PerHostConfig,
        clock: &SimClock,
        species: usize,
    ) -> f64 {
        let mut alpha_i = self.anoph_ento_availability[species];
        for comp in &self.active_components {
            if let Some(icfg) = cfg.vector_interv(comp.id()) {
                alpha_i *= comp.relative_attractiveness(species, clock, icfg);
            }
        }
        alpha_i
    }

    /// Full age-adjusted availability (`PerHost::entoAvailabilityFull`).
    #[inline]
    #[must_use]
    pub fn ento_availability_full(
        &self,
        cfg: &PerHostConfig,
        clock: &SimClock,
        species: usize,
        age_years: f64,
    ) -> f64 {
        if self.outside_transmission {
            0.0
        } else {
            self.ento_availability_het_vec_itv(cfg, clock, species)
                * cfg.relative_availability_age(age_years)
        }
    }

    /// Pre-prandial mosquito biting probability (`PerHost::probMosqBiting`).
    #[inline]
    #[must_use]
    pub fn prob_mosq_biting(&self, cfg: &PerHostConfig, clock: &SimClock, species: usize) -> f64 {
        let mut p_b = self.anoph_prob_mosq_biting[species];
        for comp in &self.active_components {
            if let Some(icfg) = cfg.vector_interv(comp.id()) {
                p_b *= comp.preprandial_survival(species, clock, icfg);
            }
        }
        p_b
    }

    /// Combined `P_C_i * P_D_i` post-prandial resting survival (`PerHost::probMosqResting`).
    #[inline]
    #[must_use]
    pub fn prob_mosq_resting(&self, cfg: &PerHostConfig, clock: &SimClock, species: usize) -> f64 {
        let mut p_rest = self.anoph_prob_mosq_resting[species];
        for comp in &self.active_components {
            if let Some(icfg) = cfg.vector_interv(comp.id()) {
                p_rest *= comp.postprandial_survival(species, clock, icfg);
            }
        }
        p_rest
    }

    /// Relative mosquito fecundity (`PerHost::relMosqFecundity`).
    #[inline]
    #[must_use]
    pub fn rel_mosq_fecundity(
        &self,
        cfg: &PerHostConfig,
        clock: &SimClock,
        species: usize,
    ) -> f64 {
        let mut fec = 1.0;
        for comp in &self.active_components {
            if let Some(icfg) = cfg.vector_interv(comp.id()) {
                fec *= comp.rel_fecundity(species, clock, icfg);
            }
        }
        fec
    }

    /// Combined `alpha_i * P_B_i` (`PerHost::availBite`).
    #[inline]
    #[must_use]
    pub fn avail_bite(&self, cfg: &PerHostConfig, clock: &SimClock, species: usize) -> f64 {
        if self.outside_transmission {
            0.0
        } else {
            self.ento_availability_het_vec_itv(cfg, clock, species)
                * self.prob_mosq_biting(cfg, clock, species)
        }
    }
}
