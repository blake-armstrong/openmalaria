//! Periodic and aperiodic exogenous imported infections (`model/Host/ImportedInfections.h`).

use om_core::unit_parse::{DefaultUnit, read_date, read_duration};
use om_core::{SimClock, SimTime, mod_nn};
use om_monitoring::{Measure, MonitoringState};
use om_schema::interventions::ImportedInfectionsSpec;
use om_within_host::{GenotypeRegistry, WithinHostConfig};
use serde::{Deserialize, Serialize};

use crate::error::IntervError;
use crate::host::IntervHost;

/// Single step-function rate entry `(time_offset, per_step_per_person_prob)`.
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct ImportedRateEntry {
    /// Time relative to `clock.start_date()` (or within `[0, period)` when periodic).
    pub time: SimTime,
    /// Per-host Bernoulli probability per time step (`value * years_per_step / 1000`).
    pub value: f64,
}

/// Schedule of exogenous imported infections (`OM::Host::ImportedInfections`).
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct ImportedInfections {
    /// Period in days (`0` for non-periodic schedules).
    pub period: SimTime,
    /// Deduplicated time-sorted step-function rates.
    pub rates: Vec<ImportedRateEntry>,
    /// Cached active rate index (`lastIndex` in checkpoint).
    pub last_index: usize,
}

impl ImportedInfections {
    /// Creates an empty (inactive) `ImportedInfections` schedule.
    #[must_use]
    pub const fn new() -> Self {
        Self {
            period: 0,
            rates: Vec::new(),
            last_index: 0,
        }
    }

    /// Parses `<importedInfections>` (`ImportedInfections::init`).
    pub fn from_spec(spec: &ImportedInfectionsSpec, clock: &SimClock) -> Result<Self, IntervError> {
        let period = read_duration(clock, &spec.period, DefaultUnit::Steps).map_err(|e| {
            IntervError::Scenario(format!("interventions/importedInfections/timed/period: {e}"))
        })?;
        if period < 0 {
            return Err(IntervError::Scenario(
                "interventions/importedInfections/timed/period: cannot be negative".into(),
            ));
        }

        let mut rates = Vec::with_capacity(spec.rates.len());
        for item in &spec.rates {
            let date = read_date(clock, &item.time, DefaultUnit::Steps).map_err(|e| {
                IntervError::Scenario(format!("interventions/importedInfections/timed/time: {e}"))
            })?;
            let rate_val = item.value * clock.years_per_step() * (1.0 / 1000.0);
            rates.push(ImportedRateEntry {
                time: date - clock.start_date(),
                value: rate_val,
            });
        }
        rates.sort_by_key(|r| r.time);

        if !rates.is_empty() {
            if period != 0 && rates[0].time != 0 {
                return Err(IntervError::Scenario(
                    "must specify rate at time zero when period is not zero".into(),
                ));
            }
            let mut deduped = Vec::with_capacity(rates.len());
            let mut last_val = rates[0].value;
            deduped.push(rates[0]);
            for entry in rates.into_iter().skip(1) {
                if entry.value != last_val {
                    last_val = entry.value;
                    deduped.push(entry);
                }
            }
            rates = deduped;
        }

        Ok(Self {
            period,
            rates,
            last_index: 0,
        })
    }

    /// Evaluates the current step's per-person import probability (`0.0` if inactive) and updates `last_index`.
    pub fn step_rate(&mut self, clock: &SimClock) -> f64 {
        if self.rates.is_empty() {
            return 0.0;
        }
        let mut now = clock.interv_time();
        debug_assert!(now >= 0);
        if self.period > 0 {
            now = mod_nn(now, self.period);
        }
        if self.rates[self.last_index].time > now {
            self.last_index = 0;
        }
        if now > self.rates[self.last_index].time
            && self.rates.len() > self.last_index + 1
            && self.rates[self.last_index + 1].time <= now
        {
            self.last_index += 1;
        }
        self.rates[self.last_index].value
    }

    /// Imports infections across `hosts` for the current time step (`ImportedInfections::import`).
    pub fn import<'b, I>(
        &mut self,
        clock: &SimClock,
        wh_cfg: &WithinHostConfig,
        genotypes: &GenotypeRegistry,
        mon: &mut MonitoringState,
        hosts: I,
    ) -> Result<(), IntervError>
    where
        I: IntoIterator<Item = IntervHost<'b>>,
    {
        if self.rates.is_empty() {
            return Ok(());
        }
        let rate_now = self.step_rate(clock);
        if rate_now > 0.0 {
            for host in hosts {
                if host.rng.bernoulli(rate_now) {
                    host.within_host
                        .import_infection(host.rng, wh_cfg, clock, genotypes)?;
                    let ctx = host.core.host_mon_ctx();
                    mon.record_host_event(Measure::NNewInfections, ctx, 1.0, None);
                    mon.record_host_event(Measure::NNewInfectionsImported, ctx, 1.0, None);
                }
            }
        }
        Ok(())
    }
}
