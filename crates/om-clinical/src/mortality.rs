//! Kaplan-Meier infant mortality and Goodman maternal neonatal mortality
//! (`ClinicalModel.cpp:192-238`, `Host/NeonatalMortality.cpp`).

use crate::error::ClinicalError;
use om_core::{Parameter, Parameters, SimClock, SimTime};
use om_rng::LocalRng;
use om_schema::health_system::ClinicalSpec;
use om_within_host::{Diagnostic, DiagnosticRegistry, WithinHostConfig, WithinHostState};
use serde::{Deserialize, Serialize};

/// Kaplan-Meier all-cause infant mortality tracker (`OM::Clinical::InfantMortality`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct InfantMortality {
    pub infant_deaths: Vec<i32>,
    pub infant_intervals_at_risk: Vec<i32>,
    pub non_malaria_mortality: f64,
}

impl InfantMortality {
    /// Initializes `InfantMortality` for `clock.steps_per_year()` age intervals (`InfantMortality::init`).
    pub fn new(parameters: &Parameters, clock: &SimClock) -> Result<Self, ClinicalError> {
        let n = clock.steps_per_year();
        Ok(Self {
            infant_deaths: vec![0; n],
            infant_intervals_at_risk: vec![0; n],
            non_malaria_mortality: parameters.try_get(Parameter::NonMalariaInfantMortality)?,
        })
    }

    /// Resets interval counters prior to the main simulation phase (`InfantMortality::preMainSimInit`).
    pub fn pre_main_sim_init(&mut self) {
        self.infant_deaths.fill(0);
        self.infant_intervals_at_risk.fill(0);
    }

    /// Records one infant interval at risk and optional death (`InfantMortality::reportRisk`).
    #[inline]
    pub fn report_risk(&mut self, index: usize, is_doomed: bool) {
        self.infant_intervals_at_risk[index] += 1;
        if is_doomed {
            self.infant_deaths[index] += 1;
        }
    }

    /// Computes all-cause infant mortality per 1,000 live births (`InfantMortality::allCause`).
    #[must_use]
    pub fn all_cause(&self) -> f64 {
        let mut prop_surviving = 1.0;
        for (&at_risk, &deaths) in self
            .infant_intervals_at_risk
            .iter()
            .zip(&self.infant_deaths)
        {
            prop_surviving *= f64::from(at_risk - deaths) / f64::from(at_risk);
        }
        (1.0 - prop_surviving) * 1000.0 + self.non_malaria_mortality
    }
}

const G_EST: f64 = 0.011;
const CRIT_PREV_2025: f64 = 0.25;
const CRIT_PREV_PRIM: f64 = 0.19;
const P_BIRTH_PRIM: f64 = 0.3;
const NEONATAL_Y: f64 = P_BIRTH_PRIM * G_EST;
const NEONATAL_Z: f64 = -1.0 / CRIT_PREV_2025;

/// Maternal malaria prevalence tracker and neonatal mortality model (`OM::Host::NeonatalMortality`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct NeonatalMortality {
    pub risk_from_maternal_infection: f64,
    pub prev_by_gestational_age: Vec<f64>,
    pub age_lb: SimTime,
    pub age_ub: SimTime,
    pub diagnostic: Diagnostic,
}

impl NeonatalMortality {
    /// Initializes the 5-month gestational prevalence buffer and diagnostic (`NeonatalMortality::init`).
    pub fn new(
        clinical: &ClinicalSpec,
        clock: &SimClock,
        diagnostics: &DiagnosticRegistry,
    ) -> Result<Self, ClinicalError> {
        let five_months_days = 5 * 30;
        let len = clock.in_steps(five_months_days).max(1) as usize;
        let diagnostic = if let Some(ref name) = clinical.neonatal_mortality_diagnostic {
            *diagnostics.get(name)?
        } else {
            *diagnostics.monitoring_diagnostic()
        };
        Ok(Self {
            risk_from_maternal_infection: 0.0,
            prev_by_gestational_age: vec![0.0; len],
            age_lb: SimClock::from_years_i(20),
            age_ub: SimClock::from_years_i(25),
            diagnostic,
        })
    }

    /// Samples whether a 1-step-old newborn dies from maternal infection (`eventNeonatalMortality`).
    #[inline]
    pub fn event_neonatal_mortality(&self, rng: &mut LocalRng) -> bool {
        rng.uniform_01() <= self.risk_from_maternal_infection
    }

    /// Returns `true` if `age_ts0` falls inside the `[20y, 25y)` maternal cohort.
    #[inline]
    #[must_use]
    pub const fn in_maternal_age_band(&self, age_ts0: SimTime) -> bool {
        age_ts0 >= self.age_lb && age_ts0 < self.age_ub
    }

    /// Tests patency of a `[20y, 25y)` potential mother using `self.diagnostic`.
    #[inline]
    pub fn test_mother_patent(
        &self,
        rng: &mut LocalRng,
        wh: &WithinHostState,
        latest_ts0: SimTime,
    ) -> bool {
        let _ = WithinHostConfig::update_vivax_hs;
        wh.diagnostic_result(rng, &self.diagnostic, latest_ts0)
    }

    /// Updates `risk_from_maternal_infection` from `(n_counter, p_counter)` (`NeonatalMortality::update`).
    pub fn update_from_counts(&mut self, clock: &SimClock, n_counter: usize, p_counter: usize) {
        let prev_2025 = if n_counter > 0 {
            (p_counter as f64) / (n_counter as f64)
        } else {
            0.25
        };
        let mut max_prev = prev_2025;
        let n_slots = self.prev_by_gestational_age.len() as i32;
        let index = clock.modulo_steps(clock.ts0(), n_slots) as usize;
        self.prev_by_gestational_age[index] = prev_2025;
        for &p in &self.prev_by_gestational_age {
            if p > max_prev {
                max_prev = p;
            }
        }
        let prev_pg = max_prev / (CRIT_PREV_PRIM + max_prev);
        self.risk_from_maternal_infection = NEONATAL_Y * (1.0 - (prev_pg * NEONATAL_Z).exp());
    }
}
