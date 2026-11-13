//! Deterministic modular growth `DummyInfection` (`DummyInfection.cpp`).

use crate::infection::{InfectionBase, InfectionOrigin};
use om_core::{SimTime, mod_nn};
use serde::{Deserialize, Serialize};

/// Minimal test/dummy daily infection (`OM::WithinHost::DummyInfection`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DummyInfection {
    pub base: InfectionBase,
}

impl DummyInfection {
    /// Creates a `DummyInfection` starting at density `16.0` (`DummyInfection::DummyInfection`).
    #[must_use]
    pub fn new(start_date: SimTime, genotype: u32, origin: InfectionOrigin) -> Self {
        let mut base = InfectionBase::new(start_date, genotype, origin);
        base.density = 16.0;
        Self { base }
    }

    /// Updates density for one day (`DummyInfection::updateDensity`); returns `true` if extinct (`< 1.0`).
    pub fn update_density(&mut self, survival_factor: f64) -> bool {
        const GROWTH_RATE: f64 = 8.0;
        const PARASITE_THRESHOLD: f64 = 1.0;

        let scaled = (self.base.density * GROWTH_RATE) as i32;
        self.base.density = f64::from(mod_nn(scaled, 20_000)) * survival_factor;
        self.base.cumulative_exposure_j += self.base.density;
        self.base.density < PARASITE_THRESHOLD
    }
}
