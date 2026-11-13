//! Shared transmission state, kappa ring buffer, adult EIR tracking, and survey reporting
//! (`model/Transmission/TransmissionModel.h`).

use om_core::{ModelOptions, OptionCode, SIM_NEVER, SimClock, SimTime};
use om_monitoring::{Measure, MonitoringState};
use om_schema::entomology::EntomologyMode;
use serde::{Deserialize, Serialize};

use crate::error::TransmissionError;

/// Active transmission operating regime (`OM::Transmission::SimulationMode`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum SimulationMode {
    /// Equilibrium/forced EIR mode (`forcedEIR`).
    ForcedEir,
    /// `<changeEIR>` schedule active (`transientEIRknown`).
    TransientEirKnown,
    /// Dynamic feedback transmission (`dynamicEIR`).
    DynamicEir,
}

impl SimulationMode {
    /// Converts schema `EntomologyMode` into target post-warmup `SimulationMode`.
    #[inline]
    #[must_use]
    pub const fn from_schema(mode: EntomologyMode) -> Self {
        match mode {
            EntomologyMode::Forced => Self::ForcedEir,
            EntomologyMode::Dynamic => Self::DynamicEir,
        }
    }
}

/// Shared state across `NonVectorModel` and `VectorModel` (`OM::Transmission::TransmissionModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct TransmissionBase {
    /// Current operating mode (always `ForcedEir` during warmup, switched to `intervention_mode` after warmup).
    pub simulation_mode: SimulationMode,
    /// Configured mode for the main intervention period (`mode="forced"` or `mode="dynamic"`).
    pub intervention_mode: SimulationMode,
    /// Per-time-step annual EIR cycle used during forced initialization (length `steps_per_year`).
    pub initialisation_eir: Vec<f64>,
    /// Circular history of infectiousness `kappa` (`steps_per_year` for Vector, `in_steps(n_spore) + 1` for NonVector).
    pub lagged_kappa: Vec<f64>,
    /// Sum of `initialisation_eir` across the year (infectious bites per adult per year).
    pub annual_eir: f64,
    annual_average_kappa: f64,
    sum_annual_kappa: f64,
    ts_adult_eir: f64,
    ts_adult_eir_i: f64,
    ts_adult_eir_l: f64,
    ts_adult_ento_inocs: f64,
    ts_adult_ento_inocs_i: f64,
    ts_adult_ento_inocs_l: f64,
    ts_num_adults: i32,
    survey_input_eir: f64,
    survey_simulated_eir: f64,
    survey_simulated_eir_i: f64,
    survey_simulated_eir_l: f64,
    last_survey_time: SimTime,
    pub adult_age: SimTime,
    num_transmitting_humans: i32,
    pub opt_vaccine_genotype: bool,
}

impl TransmissionBase {
    /// Constructs `TransmissionBase` (`TransmissionModel::TransmissionModel`).
    #[must_use]
    pub fn new(
        initialisation_eir: Vec<f64>,
        intervention_mode: SimulationMode,
        lagged_kappa_len: usize,
        adult_age: SimTime,
        options: &ModelOptions,
    ) -> Self {
        let annual_eir = initialisation_eir.iter().sum();
        Self {
            simulation_mode: SimulationMode::ForcedEir,
            intervention_mode,
            initialisation_eir,
            lagged_kappa: vec![0.0; lagged_kappa_len.max(1)],
            annual_eir,
            annual_average_kappa: f64::NAN,
            sum_annual_kappa: 0.0,
            ts_adult_eir: 0.0,
            ts_adult_eir_i: 0.0,
            ts_adult_eir_l: 0.0,
            ts_adult_ento_inocs: 0.0,
            ts_adult_ento_inocs_i: 0.0,
            ts_adult_ento_inocs_l: 0.0,
            ts_num_adults: 0,
            survey_input_eir: 0.0,
            survey_simulated_eir: 0.0,
            survey_simulated_eir_i: 0.0,
            survey_simulated_eir_l: 0.0,
            last_survey_time: SIM_NEVER,
            adult_age,
            num_transmitting_humans: 0,
            opt_vaccine_genotype: options.get(OptionCode::VaccineGenotype),
        }
    }

    /// Scales `initialisation_eir` and `annual_eir` by `factor`.
    pub fn scale_eir(&mut self, factor: f64) {
        for v in &mut self.initialisation_eir {
            *v *= factor;
        }
        self.annual_eir = self.initialisation_eir.iter().sum();
    }

    /// Accumulates per-host EIR into adult accumulators (`TransmissionModel::getEIR`).
    #[inline]
    pub fn accumulate_host_eir(&mut self, age: SimTime, sum_eir_i: f64, sum_eir_l: f64) -> f64 {
        let all_eir = sum_eir_i + sum_eir_l;
        if age >= self.adult_age {
            self.ts_adult_ento_inocs_i += sum_eir_i;
            self.ts_adult_ento_inocs_l += sum_eir_l;
            self.ts_adult_ento_inocs += all_eir;
            self.ts_num_adults += 1;
        }
        all_eir
    }

    /// Finalizes adult EIR for the step and accumulates into survey totals (`TransmissionModel::surveyEIR`).
    pub fn survey_eir(&mut self, clock: &SimClock) {
        let denom = f64::from(self.ts_num_adults);
        self.ts_adult_eir = self.ts_adult_ento_inocs / denom;
        self.ts_adult_ento_inocs = 0.0;
        self.ts_adult_eir_i = self.ts_adult_ento_inocs_i / denom;
        self.ts_adult_ento_inocs_i = 0.0;
        self.ts_adult_eir_l = self.ts_adult_ento_inocs_l / denom;
        self.ts_adult_ento_inocs_l = 0.0;
        self.ts_num_adults = 0;

        self.survey_input_eir += self.initialisation_eir[clock.modulo_year_steps(clock.ts0())];
        self.survey_simulated_eir += self.ts_adult_eir;
        self.survey_simulated_eir_i += self.ts_adult_eir_i;
        self.survey_simulated_eir_l += self.ts_adult_eir_l;
    }

    /// Updates human-to-mosquito infectiousness `kappa` (`TransmissionModel::updateKappa`).
    ///
    /// `hosts` yields `(avail, risk_trans)` for each human in the population, where `risk_trans`
    /// is already multiplied by `avail` and TBV vaccine factor.
    pub fn update_kappa<I>(
        &mut self,
        clock: &SimClock,
        hosts: I,
    ) -> Result<f64, TransmissionError>
    where
        I: IntoIterator<Item = (f64, f64)>,
    {
        let mut sum_wt_kappa = 0.0;
        let mut sum_weight = 0.0;
        let mut pop_size = 0_usize;
        self.num_transmitting_humans = 0;

        for (avail, risk_trans) in hosts {
            sum_weight += avail;
            if risk_trans > 0.0 {
                self.num_transmitting_humans += 1;
            }
            sum_wt_kappa += risk_trans;
            pop_size += 1;
        }

        let lk_mod = clock.modulo_steps(clock.ts1(), self.lagged_kappa.len() as i32) as usize;
        if pop_size == 0 {
            self.lagged_kappa[lk_mod] = 0.0;
        } else if sum_weight.is_nan() || sum_weight <= f64::MIN_POSITIVE * 10.0 {
            return Err(TransmissionError::Numerical(format!(
                "sumWeight is invalid: {sum_weight}, {sum_wt_kappa}, {pop_size}"
            )));
        } else {
            self.lagged_kappa[lk_mod] = sum_wt_kappa / sum_weight;
        }

        let tmod = clock.modulo_year_steps(clock.ts0());
        self.sum_annual_kappa += self.lagged_kappa[lk_mod] * self.initialisation_eir[tmod];
        if tmod == clock.steps_per_year() - 1 {
            self.annual_average_kappa = self.sum_annual_kappa / self.annual_eir;
            self.sum_annual_kappa = 0.0;
        }
        Ok(self.lagged_kappa[lk_mod])
    }

    /// Writes `nTransmit`, `annAvgK`, `inputEIR`, and `simulatedEIR*` survey measures (`TransmissionModel::summarize`).
    pub fn summarize(&mut self, clock: &SimClock, mon: &mut MonitoringState) {
        let lk_now = clock.modulo_steps(clock.now(), self.lagged_kappa.len() as i32) as usize;
        mon.record_stat(Measure::NTransmit, self.lagged_kappa[lk_now], 0, 0);
        mon.record_stat(Measure::AnnAvgK, self.annual_average_kappa, 0, 0);

        if !mon.is_reported() {
            return;
        }

        let duration = f64::from(clock.in_steps(clock.now() - self.last_survey_time));
        if duration > 0.0 {
            mon.record_stat(Measure::InputEir, self.survey_input_eir / duration, 0, 0);
            mon.record_stat(
                Measure::SimulatedEir,
                self.survey_simulated_eir / duration,
                0,
                0,
            );
            mon.record_stat(
                Measure::SimulatedEirIntroduced,
                self.survey_simulated_eir_i / duration,
                0,
                0,
            );
            mon.record_stat(
                Measure::SimulatedEirIndigenous,
                self.survey_simulated_eir_l / duration,
                0,
                0,
            );
        }

        self.survey_input_eir = 0.0;
        self.survey_simulated_eir = 0.0;
        self.survey_simulated_eir_i = 0.0;
        self.survey_simulated_eir_l = 0.0;
        self.last_survey_time = clock.now();
    }

    /// Continuous reporting: `input EIR` (`ctsCbInputEIR`).
    #[inline]
    #[must_use]
    pub fn cts_input_eir(&self, clock: &SimClock) -> f64 {
        let prev_step = (clock.now() - clock.one_ts()) / clock.one_ts();
        let idx = prev_step.rem_euclid(clock.steps_per_year() as i32) as usize;
        self.initialisation_eir[idx]
    }

    /// Continuous reporting: `simulated EIR` (`ctsCbSimulatedEIR`).
    #[inline]
    #[must_use]
    pub const fn cts_simulated_eir(&self) -> f64 {
        self.ts_adult_eir
    }

    /// Continuous reporting: `human infectiousness` (`ctsCbKappa`).
    #[inline]
    #[must_use]
    pub fn cts_kappa(&self, clock: &SimClock) -> f64 {
        let idx = clock.modulo_steps(clock.now(), self.lagged_kappa.len() as i32) as usize;
        self.lagged_kappa[idx]
    }

    /// Continuous reporting: `num transmitting humans` (`ctsCbNumTransmittingHumans`).
    #[inline]
    #[must_use]
    pub const fn cts_num_transmitting_humans(&self) -> i32 {
        self.num_transmitting_humans
    }
}
