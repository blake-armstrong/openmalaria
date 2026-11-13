//! *Plasmodium vivax* configuration, Primaquine parameters, and brood state (`WHVivax.cpp`).

use crate::error::WithinHostError;
use crate::infection::InfectionOrigin;
use crate::pathogenesis::PathogenesisConfig;
use om_core::sampler::{LognormalSampler, WeibullSampler};
use om_core::unit_parse::{DefaultUnit, read_short_duration};
use om_core::{ModelOptions, Parameters, SIM_NEVER, SimClock, SimTime};
use om_pkpd::create_lognormal_sampler;
use om_rng::LocalRng;
use om_schema::health_system::LiverStageDrugSpec;
use om_schema::scenario::{HypnozoiteReleaseDist, ModelSpec};
use serde::{Deserialize, Serialize};
use std::collections::BTreeSet;

/// Truncated lognormal hypnozoite release sampler (`WHVivax.cpp::HypnozoiteReleaseDistribution`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct HypnozoiteReleaseSampler {
    pub sampler: LognormalSampler,
    pub latent_relapse: f64,
}

impl HypnozoiteReleaseSampler {
    fn from_dist(dist: &HypnozoiteReleaseDist) -> Result<Self, WithinHostError> {
        Ok(Self {
            sampler: create_lognormal_sampler(&dist.dist)?,
            latent_relapse: dist.latent_relapse,
        })
    }

    pub(crate) fn sample_release_delay(
        &self,
        rng: &mut LocalRng,
        clock: &SimClock,
    ) -> Result<SimTime, WithinHostError> {
        const LIVER_STAGE_MAX_DAYS: f64 = 16.0 * 30.0;
        for _ in 0..999 {
            let delay = self.sampler.sample(rng);
            if (0.0..=LIVER_STAGE_MAX_DAYS).contains(&delay) {
                return Ok(clock.round_to_ts_from_days(delay + self.latent_relapse));
            }
        }
        Err(WithinHostError::Scenario(
            "<vivax><hypnozoiteRelease>: random delay calculation exceeded 1000 resamples".into(),
        ))
    }
}

/// Health-system Primaquine (`<liverStageDrug>`) parameters (`WHVivax::setHSParameters`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct VivaxHsParams {
    pub ignore_no_pq: bool,
    pub p_het_no_pq: f64,
    pub p_receive_pq: f64,
    pub effectiveness_pq: f64,
}

impl Default for VivaxHsParams {
    fn default() -> Self {
        Self {
            ignore_no_pq: false,
            p_het_no_pq: 0.0,
            p_receive_pq: 0.0,
            effectiveness_pq: 1.0,
        }
    }
}

impl VivaxHsParams {
    /// Parses `<liverStageDrug>` and enforces that `changeHS` does not alter `pHumanCannotReceive`.
    pub fn from_spec(
        spec: Option<&LiverStageDrugSpec>,
        prev: Option<Self>,
    ) -> Result<Self, WithinHostError> {
        let next = if let Some(elt) = spec {
            Self {
                ignore_no_pq: elt.ignore_cannot_receive.unwrap_or(false),
                p_het_no_pq: elt.p_human_cannot_receive,
                p_receive_pq: elt.p_use_uncomplicated.unwrap_or(0.0),
                effectiveness_pq: elt.effectiveness_on_use,
            }
        } else {
            Self::default()
        };
        if let Some(old) = prev
            && !old.p_het_no_pq.is_nan()
            && (old.p_het_no_pq - next.p_het_no_pq).abs() > 0.0
        {
            return Err(WithinHostError::Scenario(
                "changeHS cannot change pHumanCannotReceive value".into(),
            ));
        }
        Ok(next)
    }
}

/// Scenario-level *P. vivax* configuration (`WHVivax::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct VivaxConfig {
    pub latent_p: SimTime,
    pub prob_blood_stage_infectious_to_mosq: f64,
    pub n_hypnozoites_prob_map: Vec<(f64, i32)>,
    pub latent_relapse_1st: HypnozoiteReleaseSampler,
    pub latent_relapse_2nd: Option<HypnozoiteReleaseSampler>,
    pub p_second_release: f64,
    pub blood_stage_protection_latency: SimTime,
    pub blood_stage_length: WeibullSampler,
    pub p_primary_a: f64,
    pub p_primary_b: f64,
    pub p_relapse_one_a: f64,
    pub p_relapse_one_b: f64,
    pub p_relapse_two_a: f64,
    pub p_relapse_two_b: f64,
    pub p_event_is_severe: f64,
    pub is_option_b: bool,
    pub hs: VivaxHsParams,
    pub pathogenesis: PathogenesisConfig,
}

impl VivaxConfig {
    /// Initializes `VivaxConfig` from `<model><vivax>` and initial health system.
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        model: &ModelSpec,
        hs_drug: Option<&LiverStageDrugSpec>,
    ) -> Result<Self, WithinHostError> {
        let latent_p = if let Some(ref pblock) = model.parameters {
            read_short_duration(clock, &pblock.latentp, DefaultUnit::None).map_err(|e| {
                WithinHostError::Scenario(format!("model/parameters/latentP: {e}"))
            })?
        } else {
            read_short_duration(clock, "15d", DefaultUnit::Days)?
        };

        let elt = model.vivax.as_ref().ok_or_else(|| {
            WithinHostError::Scenario("no vivax model description in scenario XML".into())
        })?;
        let hr = &elt.hypnozoite_release;
        let latent_relapse_1st = HypnozoiteReleaseSampler::from_dist(&hr.first_release_days)?;
        let (latent_relapse_2nd, p_second_release) =
            if let Some(ref d2) = hr.second_release_days {
                (Some(HypnozoiteReleaseSampler::from_dist(d2)?), hr.p_second_release)
            } else {
                (None, f64::NAN)
            };

        let mut total = 0.0;
        for n in 0..=hr.max_hypnozoites {
            total += hr.base_hypnozoites.powi(n);
        }
        let mut cum_p = 0.0;
        let mut n_hypnozoites_prob_map = Vec::with_capacity((hr.max_hypnozoites + 1) as usize);
        for n in 0..=hr.max_hypnozoites {
            cum_p += hr.base_hypnozoites.powi(n) / total;
            n_hypnozoites_prob_map.push((cum_p, n));
        }

        let ce = &elt.clinical_events;
        let is_option_b = match ce.vivax_clin_option.as_str() {
            "A1j" | "A2j" => false,
            "B1j" | "B2j" => true,
            other => {
                return Err(WithinHostError::Scenario(format!(
                    "Invalid vivaxClinOption: {other}. Accepted values are: A1j, A2j, B1j, B2j."
                )));
            }
        };

        let hs = VivaxHsParams::from_spec(hs_drug, None)?;
        let pathogenesis =
            PathogenesisConfig::new(parameters, options, clock, &model.clinical, true)?;

        Ok(Self {
            latent_p,
            prob_blood_stage_infectious_to_mosq: elt.prob_blood_stage_infectious_to_mosq,
            n_hypnozoites_prob_map,
            latent_relapse_1st,
            latent_relapse_2nd,
            p_second_release,
            blood_stage_protection_latency: clock
                .round_to_ts_from_days(elt.blood_stage_protection_latency),
            blood_stage_length: WeibullSampler::new(
                elt.blood_stage_length_days.scale,
                elt.blood_stage_length_days.shape,
            ),
            p_primary_a: ce.p_primary_infection.a,
            p_primary_b: ce.p_primary_infection.b,
            p_relapse_one_a: ce.p_relapse_one.a,
            p_relapse_one_b: ce.p_relapse_one.b,
            p_relapse_two_a: ce.p_relapse_two_plus.a,
            p_relapse_two_b: ce.p_relapse_two_plus.b,
            p_event_is_severe: ce.p_event_is_severe,
            is_option_b,
            hs,
            pathogenesis,
        })
    }

    pub(crate) fn sample_n_hypnozoites(&self, rng: &mut LocalRng) -> i32 {
        let x = rng.uniform_01();
        for &(cum_p, n) in &self.n_hypnozoites_prob_map {
            if cum_p > x {
                return n;
            }
        }
        self.n_hypnozoites_prob_map.last().map_or(0, |&(_, n)| n)
    }

    pub(crate) fn sample_release_delay(
        &self,
        rng: &mut LocalRng,
        clock: &SimClock,
    ) -> Result<SimTime, WithinHostError> {
        let second = self.p_second_release == 1.0
            || (self.p_second_release > 0.0 && rng.bernoulli(self.p_second_release));
        if second && let Some(ref d2) = self.latent_relapse_2nd {
            d2.sample_release_delay(rng, clock)
        } else {
            self.latent_relapse_1st.sample_release_delay(rng, clock)
        }
    }
}

/// Single *P. vivax* brood with reverse-sorted hypnozoite release dates (`VivaxBrood`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct VivaxBrood {
    pub release_dates: Vec<SimTime>,
    pub blood_stage_clear_date: SimTime,
    pub primary_has_started: bool,
    pub relapse_has_started: bool,
    pub relapseb_has_started: bool,
    pub had_event: bool,
    pub had_relapse: bool,
    pub origin: InfectionOrigin,
}

#[derive(Default)]
pub(crate) struct BroodUpdateResult {
    pub new_bs: bool,
    pub new_primary_bs: bool,
    pub new_relapse_bs: bool,
    pub new_relapseb_bs: bool,
    pub is_finished: bool,
}

impl VivaxBrood {
    /// Samples hypnozoite count and unique release dates (`VivaxBrood::VivaxBrood`).
    pub fn new(
        rng: &mut LocalRng,
        cfg: &VivaxConfig,
        clock: &SimClock,
        origin: InfectionOrigin,
    ) -> Result<Self, WithinHostError> {
        let mut releases = BTreeSet::new();
        let base_t = clock.now_or_ts0() + cfg.latent_p;
        releases.insert(base_t);
        let num_hyp = cfg.sample_n_hypnozoites(rng);
        let mut inserted = 0;
        while inserted < num_hyp {
            let delay = cfg.sample_release_delay(rng, clock)?;
            if releases.insert(base_t + delay) {
                inserted += 1;
            }
        }
        let release_dates = releases.into_iter().rev().collect();
        Ok(Self {
            release_dates,
            blood_stage_clear_date: SIM_NEVER,
            primary_has_started: false,
            relapse_has_started: false,
            relapseb_has_started: false,
            had_event: false,
            had_relapse: false,
            origin,
        })
    }

    /// True if blood-stage asexual/gametocyte infection is currently patent (`bloodStageClearDate > latestTs0`).
    #[inline]
    #[must_use]
    pub const fn is_patent(&self, latest_ts0: SimTime) -> bool {
        self.blood_stage_clear_date > latest_ts0
    }

    pub(crate) fn update(
        &mut self,
        rng: &mut LocalRng,
        cfg: &VivaxConfig,
        clock: &SimClock,
    ) -> BroodUpdateResult {
        let mut res = BroodUpdateResult::default();
        let ts0 = clock.ts0();
        while self.release_dates.last().copied() == Some(ts0) {
            self.release_dates.pop();
            if cfg.is_option_b
                && self.blood_stage_clear_date + cfg.blood_stage_protection_latency >= ts0
            {
                continue;
            }
            if !self.relapseb_has_started && self.relapse_has_started {
                self.relapseb_has_started = true;
                res.new_relapseb_bs = true;
            }
            if !self.relapse_has_started && self.primary_has_started {
                self.relapse_has_started = true;
                res.new_relapse_bs = true;
            }
            if !self.primary_has_started {
                self.primary_has_started = true;
                res.new_primary_bs = true;
            }
            res.new_bs = true;
            let len_days = cfg.blood_stage_length.sample(rng);
            self.blood_stage_clear_date = ts0 + clock.round_to_ts_from_days(len_days);
        }
        res.is_finished = !self.is_patent(clock.latest_ts0()) && self.release_dates.is_empty();
        res
    }
}
