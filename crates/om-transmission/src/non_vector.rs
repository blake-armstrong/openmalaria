//! Non-Vector transmission model (`model/Transmission/NonVectorModel.h`).

use om_core::{DAYS_IN_YEAR, ModelOptions, SimClock, SimTime, mod_nn};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_schema::entomology::{Entomology, NonVectorSpec};
use serde::{Deserialize, Serialize};

use crate::base::{SimulationMode, TransmissionBase};
use crate::error::TransmissionError;
use crate::per_host::{PerHostConfig, PerHostState};

const MIN_EIR_MULT: f64 = 0.01;
const N_YEARS_WARMUP_DATA: i32 = 5;

/// Arithmetic daily mean EIR (`OM::Transmission::averageEIR` in `TransmissionModel.h`).
pub fn average_eir(spec: &NonVectorSpec) -> Result<f64, TransmissionError> {
    if spec.eir_daily.is_empty() {
        return Err(TransmissionError::Scenario("no daily values given".into()));
    }
    let sum: f64 = spec.eir_daily.iter().map(|e| e.value).sum();
    Ok(sum / (spec.eir_daily.len() as f64))
}

/// Non-vector entomological inoculation model (`OM::Transmission::NonVectorModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct NonVectorModel {
    pub base: TransmissionBase,
    /// Sporozoite development duration in days (`nSpore`).
    pub n_spore: SimTime,
    /// EIR per time step during `<changeEIR>` (`interventionEIR`).
    pub intervention_eir: Vec<f64>,
    /// Multi-year warmup buffer (`5 * steps_per_year`), folded to `steps_per_year` in `init_iterate`.
    pub initial_kappa: Vec<f64>,
}

impl NonVectorModel {
    /// Constructs a `NonVectorModel` (`createNonVectorModel` + `NonVectorModel::NonVectorModel`).
    pub fn new(
        ento: &Entomology,
        spec: &NonVectorSpec,
        clock: &SimClock,
        per_host_cfg: &PerHostConfig,
        options: &ModelOptions,
    ) -> Result<Self, TransmissionError> {
        if (spec.eir_daily.len() as i32) < DAYS_IN_YEAR {
            return Err(TransmissionError::Scenario(
                "insufficient EIRDaily data for a year".into(),
            ));
        }
        let n_spore = spec.eip_duration;
        let lagged_len = (clock.in_steps(n_spore) + 1).max(1) as usize;
        let steps_per_year = clock.steps_per_year();
        let mut initialisation_eir = vec![0.0_f64; steps_per_year];
        let mut n_days = vec![0_i32; steps_per_year];
        let min_eir = MIN_EIR_MULT * average_eir(spec)?;

        for (mpcday, item) in spec.eir_daily.iter().enumerate() {
            let eir_daily = item.value.max(min_eir);
            let idx = mod_nn(clock.in_steps(mpcday as i32), steps_per_year as i32) as usize;
            n_days[idx] += 1;
            initialisation_eir[idx] += eir_daily;
        }
        for i in 0..steps_per_year {
            initialisation_eir[i] *= f64::from(clock.one_ts()) / f64::from(n_days[i]);
        }

        let mut base = TransmissionBase::new(
            initialisation_eir,
            SimulationMode::from_schema(ento.mode),
            lagged_len,
            per_host_cfg.adult_age,
            options,
        );
        if let Some(scaled) = ento.scaled_annual_eir {
            let factor = scaled / base.annual_eir;
            base.scale_eir(factor);
        }

        let warmup_steps = clock.in_steps(SimClock::from_years_i(N_YEARS_WARMUP_DATA)) as usize;
        Ok(Self {
            base,
            n_spore,
            intervention_eir: Vec::new(),
            initial_kappa: vec![0.0; warmup_steps],
        })
    }

    /// Second-stage initialization (`NonVectorModel::init2`).
    pub fn init2(&mut self) {
        self.base.simulation_mode = SimulationMode::ForcedEir;
    }

    /// Scales EIR (`NonVectorModel::scaleEIR`).
    pub fn scale_eir(&mut self, factor: f64) {
        self.base.scale_eir(factor);
    }

    /// Records `current_kappa` into `initial_kappa` during `ForcedEir` (`NonVectorModel::updateKappa`).
    pub fn record_kappa(&mut self, clock: &SimClock, current_kappa: f64) {
        if self.base.simulation_mode == SimulationMode::ForcedEir && !self.initial_kappa.is_empty()
        {
            let idx = clock.modulo_steps(clock.ts1(), self.initial_kappa.len() as i32) as usize;
            self.initial_kappa[idx] = current_kappa;
        }
    }

    /// Folds 5-year `initial_kappa` and switches mode (`NonVectorModel::initIterate`).
    pub fn init_iterate(&mut self, clock: &SimClock) -> Result<SimTime, TransmissionError> {
        self.base.simulation_mode = self.base.intervention_mode;
        if self.base.simulation_mode != SimulationMode::DynamicEir {
            return Ok(0);
        }
        let spy = clock.steps_per_year();
        let total_len = self.initial_kappa.len();
        for i in spy..total_len {
            let dst = mod_nn(i as i32, spy as i32) as usize;
            self.initial_kappa[dst] += self.initial_kappa[i];
        }
        let factor = (spy as f64) / (total_len as f64);
        self.initial_kappa.truncate(spy);
        for v in &mut self.initial_kappa {
            *v *= factor;
            if v.is_nan() || *v <= 0.0 {
                return Err(TransmissionError::InitialKappa(
                    "initialKappa is invalid".into(),
                ));
            }
        }
        Ok(0)
    }

    /// Applies `<changeEIR>` (`NonVectorModel::changeEIRIntervention`).
    pub fn change_eir_intervention(
        &mut self,
        clock: &SimClock,
        nv: &NonVectorSpec,
    ) -> Result<(), TransmissionError> {
        self.base.simulation_mode = SimulationMode::TransientEirKnown;
        if self.n_spore != nv.eip_duration {
            return Err(TransmissionError::Scenario(
                "change-of-EIR intervention cannot change EIP duration".into(),
            ));
        }
        let required_days = (clock.end_date() - clock.start_date() + 1).max(0) as usize;
        if nv.eir_daily.len() < required_days {
            return Err(TransmissionError::Scenario(
                "Insufficient intervention phase EIR values provided".into(),
            ));
        }
        let n_steps = (clock.in_steps(nv.eir_daily.len() as i32 - 1) + 1) as usize;
        let mut n_days = vec![0_i32; n_steps];
        self.intervention_eir.clear();
        self.intervention_eir.resize(n_steps, 0.0);
        let min_eir = MIN_EIR_MULT * average_eir(nv)?;
        for (mpcday, item) in nv.eir_daily.iter().enumerate() {
            let eir_daily = item.value.max(min_eir);
            let istep = clock.in_steps(mpcday as i32) as usize;
            n_days[istep] += 1;
            self.intervention_eir[istep] += eir_daily;
        }
        for (eir_step, &nd) in self.intervention_eir.iter_mut().zip(&n_days) {
            *eir_step *= f64::from(clock.one_ts()) / f64::from(nd);
        }
        self.base.annual_eir = f64::NAN;
        Ok(())
    }

    /// Resets `lagged_kappa` to `0.0` (`NonVectorModel::uninfectVectors`).
    pub fn uninfect_vectors(&mut self) {
        self.base.lagged_kappa.fill(0.0);
    }

    /// Calculates single-genotype EIR for `host` (`NonVectorModel::calculateEIR`).
    #[allow(clippy::too_many_arguments)]
    pub fn calculate_eir(
        &self,
        clock: &SimClock,
        host: &PerHostState,
        per_host_cfg: &PerHostConfig,
        age_years: f64,
        mon: &mut MonitoringState,
        mon_ctx: HostMonCtx,
        eir_i: &mut Vec<f64>,
        eir_l: &mut Vec<f64>,
    ) -> Result<(), TransmissionError> {
        eir_i.clear();
        eir_i.push(0.0);
        eir_l.clear();
        eir_l.push(0.0);

        match self.base.simulation_mode {
            SimulationMode::ForcedEir => {
                eir_l[0] = self.base.initialisation_eir[clock.modulo_year_steps(clock.ts0())];
            }
            SimulationMode::TransientEirKnown => {
                let idx = clock.in_steps(clock.interv_time()) as usize;
                eir_l[0] = self.intervention_eir[idx];
            }
            SimulationMode::DynamicEir => {
                eir_l[0] = self.base.initialisation_eir[clock.modulo_year_steps(clock.ts0())];
                if clock.interv_time() >= 0 {
                    let t = clock.in_steps(clock.ts1() - self.n_spore);
                    let lk = self.base.lagged_kappa
                        [t.rem_euclid(self.base.lagged_kappa.len() as i32) as usize];
                    let ik = self.initial_kappa
                        [t.rem_euclid(clock.steps_per_year() as i32) as usize];
                    eir_l[0] *= lk / ik;
                }
            }
        }
        if !eir_l[0].is_finite() {
            return Err(TransmissionError::InitialKappa(
                "non-vector dynamic EIR is non-finite".into(),
            ));
        }
        eir_l[0] *= host.relative_availability_het_age(per_host_cfg, age_years);
        mon.record_host_stat(Measure::InnoculationsPerAgeGroup, mon_ctx, eir_l[0], 0, 0, 0);
        mon.record_host_stat(Measure::InnoculationsPerVector, mon_ctx, eir_l[0], 0, 0, 0);
        Ok(())
    }
}
