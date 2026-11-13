//! Base parasite infection types and polymorphic `CommonInfection` dispatch (`Infection.h`, `CommonInfection.h`).

pub mod descriptive;
pub mod dummy;
pub mod empirical;
pub mod molineaux;
pub mod penny;

pub use descriptive::{DescriptiveConfig, DescriptiveInfection};
pub use dummy::DummyInfection;
pub use empirical::{EmpiricalConfig, EmpiricalInfection};
pub use molineaux::{MolineauxConfig, MolineauxInfection};
pub use penny::{PennyConfig, PennyInfection};

use om_core::{SimTime, mod_nn};
use om_pkpd::InfectionKnCache;
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};

/// Epidemiological origin of an infection (`OM::WithinHost::InfectionOrigin`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum InfectionOrigin {
    /// Directly imported into the human population via intervention/importation rate.
    Imported = 0,
    /// Locally transmitted from mosquitoes infected by imported infections.
    Introduced = 1,
    /// Locally transmitted from mosquitoes infected by introduced or indigenous infections.
    Indigenous = 2,
}

/// Aggregates the host-level [`InfectionOrigin`] across active infections (`Infection.h::get_infection_origin`).
///
/// Rules:
/// - Empty -> `Indigenous`
/// - Any `Introduced` -> `Introduced`
/// - Else any `Indigenous` -> `Indigenous`
/// - Else (all `Imported`) -> `Imported`
pub fn get_infection_origin<I>(origins: I) -> InfectionOrigin
where
    I: IntoIterator<Item = InfectionOrigin>,
{
    let mut any = false;
    let mut n_introduced = 0usize;
    let mut n_indigenous = 0usize;
    for origin in origins {
        any = true;
        match origin {
            InfectionOrigin::Introduced => n_introduced += 1,
            InfectionOrigin::Indigenous => n_indigenous += 1,
            InfectionOrigin::Imported => {}
        }
    }
    if !any {
        InfectionOrigin::Indigenous
    } else if n_introduced > 0 {
        InfectionOrigin::Introduced
    } else if n_indigenous > 0 {
        InfectionOrigin::Indigenous
    } else {
        InfectionOrigin::Imported
    }
}

/// Common fields shared by every *P. falciparum* infection clone (`OM::WithinHost::Infection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct InfectionBase {
    /// Inoculation date (`sim::nowOrTs0()`).
    pub start_date: SimTime,
    /// Current asexual parasite density (`PRBC / uL`).
    pub density: f64,
    /// Cumulative parasite density exposure `J` since inoculation.
    pub cumulative_exposure_j: f64,
    /// Parasite genotype index (`0..Genotypes::N()`).
    pub genotype: u32,
    /// Epidemiological origin (`Imported`, `Introduced`, `Indigenous`).
    pub origin: InfectionOrigin,
    /// Per-infection sampled PK/PD `IC50^slope` cache (`CommonInfection::Kn`).
    pub kn_cache: InfectionKnCache,
}

impl InfectionBase {
    /// Creates a new liver-stage infection starting at `now_or_ts0`.
    #[must_use]
    pub fn new(start_date: SimTime, genotype: u32, origin: InfectionOrigin) -> Self {
        Self {
            start_date,
            density: 0.0,
            cumulative_exposure_j: 0.0,
            genotype,
            origin,
            kn_cache: InfectionKnCache::default(),
        }
    }

    /// True once the infection has passed the hard-coded 5-day liver stage (`latestTs0 - startDate > 5`).
    #[inline]
    #[must_use]
    pub const fn blood_stage(&self, latest_ts0: SimTime) -> bool {
        latest_ts0 - self.start_date > 5
    }

    /// Resets clone-specific cumulative exposure (`Infection::clearImmunity`).
    #[inline]
    pub fn clear_immunity(&mut self) {
        self.cumulative_exposure_j = 0.0;
    }
}

/// Active `CommonWithinHost` daily infection sub-model configuration.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum CommonInfectionConfig {
    Dummy,
    Empirical(Box<EmpiricalConfig>),
    Molineaux(MolineauxConfig),
    Penny(PennyConfig),
}

/// Concrete daily *P. falciparum* infection enum avoiding heap-allocated trait objects (`CommonInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum CommonInfection {
    Dummy(DummyInfection),
    Empirical(EmpiricalInfection),
    Molineaux(Box<MolineauxInfection>),
    Penny(PennyInfection),
}

impl CommonInfection {
    /// Samples and constructs a new `CommonInfection` according to `cfg`.
    pub fn create<R: RngCore>(
        cfg: &CommonInfectionConfig,
        rng: &mut OmRng<R>,
        start_date: SimTime,
        genotype: u32,
        origin: InfectionOrigin,
    ) -> Self {
        match cfg {
            CommonInfectionConfig::Dummy => {
                Self::Dummy(DummyInfection::new(start_date, genotype, origin))
            }
            CommonInfectionConfig::Empirical(ecfg) => {
                Self::Empirical(EmpiricalInfection::new(rng, ecfg, start_date, genotype, origin, 1.0))
            }
            CommonInfectionConfig::Molineaux(mcfg) => Self::Molineaux(Box::new(
                MolineauxInfection::new(rng, mcfg, start_date, genotype, origin),
            )),
            CommonInfectionConfig::Penny(pcfg) => {
                Self::Penny(PennyInfection::new(rng, pcfg, start_date, genotype, origin))
            }
        }
    }

    /// Shared infection metadata and `Kn` cache.
    #[inline]
    #[must_use]
    pub fn base(&self) -> &InfectionBase {
        match self {
            Self::Dummy(i) => &i.base,
            Self::Empirical(i) => &i.base,
            Self::Molineaux(i) => &i.base,
            Self::Penny(i) => &i.base,
        }
    }

    /// Mutable shared infection metadata and `Kn` cache.
    #[inline]
    pub fn base_mut(&mut self) -> &mut InfectionBase {
        match self {
            Self::Dummy(i) => &mut i.base,
            Self::Empirical(i) => &mut i.base,
            Self::Molineaux(i) => &mut i.base,
            Self::Penny(i) => &mut i.base,
        }
    }

    /// Daily density update (`CommonInfection::update`); returns `true` when the infection goes extinct.
    #[allow(clippy::too_many_arguments)]
    pub fn update<R: RngCore>(
        &mut self,
        cfg: &CommonInfectionConfig,
        rng: &mut OmRng<R>,
        survival_factor: f64,
        now: SimTime,
        latent_p: SimTime,
        body_mass: f64,
    ) -> bool {
        let bs_age = now - self.base().start_date - latent_p;
        if bs_age < 0 {
            return false;
        }
        match (self, cfg) {
            (Self::Dummy(inf), CommonInfectionConfig::Dummy) => inf.update_density(survival_factor),
            (Self::Empirical(inf), CommonInfectionConfig::Empirical(ecfg)) => {
                inf.update_density(rng, ecfg, survival_factor, bs_age)
            }
            (Self::Molineaux(inf), CommonInfectionConfig::Molineaux(mcfg)) => {
                inf.update_density(mcfg, survival_factor, bs_age, body_mass)
            }
            (Self::Penny(inf), CommonInfectionConfig::Penny(pcfg)) => {
                inf.update_density(rng, pcfg, survival_factor, bs_age)
            }
            _ => unreachable!("CommonInfection variant always matches CommonInfectionConfig"),
        }
    }
}

#[allow(dead_code)]
#[inline]
pub(crate) const fn mod_usize(a: i32, b: i32) -> usize {
    mod_nn(a, b) as usize
}
