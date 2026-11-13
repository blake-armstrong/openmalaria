//! Unified `TransmissionModel` enum (`NonVector` | `Vector`) replacing polymorphic `OM::Transmission::TransmissionModel`.

use std::collections::BTreeMap;

use om_core::{ModelOptions, OptionCode, SimClock, SimTime};
use om_monitoring::{ComponentId, HostMonCtx, MonitoringState};
use om_rng::{LocalRng, MasterRng};
use om_schema::entomology::{Entomology, EntomologyBackend, NonVectorSpec};
use serde::{Deserialize, Serialize};

use crate::base::TransmissionBase;
use crate::error::TransmissionError;
use crate::non_vector::NonVectorModel;
use crate::per_host::{PerHostConfig, PerHostState};
use crate::vector::VectorModel;

/// Polymorphic transmission engine (`OM::Transmission::createTransmissionModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum TransmissionModel {
    NonVector(Box<NonVectorModel>),
    Vector(Box<VectorModel>),
}

impl TransmissionModel {
    /// Creates the configured transmission model from `<entomology>` (`createTransmissionModel`).
    pub fn new(
        ento: &Entomology,
        population_size: usize,
        clock: &SimClock,
        per_host_cfg: &mut PerHostConfig,
        options: &ModelOptions,
        master_rng: &mut MasterRng,
    ) -> Result<Self, TransmissionError> {
        match &ento.backend {
            EntomologyBackend::NonVector(nv) => {
                if options.get(OptionCode::VectorLifeCycleModel)
                    || options.get(OptionCode::VectorSimpleMpdModel)
                {
                    return Err(TransmissionError::Scenario(
                        "VECTOR_*_MODEL is only compatible with the vector model".into(),
                    ));
                }
                Ok(Self::NonVector(Box::new(NonVectorModel::new(
                    ento,
                    nv,
                    clock,
                    per_host_cfg,
                    options,
                )?)))
            }
            EntomologyBackend::Vector(vec_spec) => Ok(Self::Vector(Box::new(VectorModel::new(
                ento,
                vec_spec,
                population_size,
                clock,
                per_host_cfg,
                options,
                master_rng,
            )?))),
        }
    }

    /// Shared `TransmissionBase`.
    #[inline]
    #[must_use]
    pub fn base(&self) -> &TransmissionBase {
        match self {
            Self::NonVector(m) => &m.base,
            Self::Vector(m) => &m.base,
        }
    }

    /// Mutable `TransmissionBase`.
    #[inline]
    pub fn base_mut(&mut self) -> &mut TransmissionBase {
        match self {
            Self::NonVector(m) => &mut m.base,
            Self::Vector(m) => &mut m.base,
        }
    }

    /// Returns the sorted species index map when backed by `VectorModel`.
    #[inline]
    #[must_use]
    pub fn species_index_map(&self) -> Option<&BTreeMap<String, usize>> {
        match self {
            Self::NonVector(_) => None,
            Self::Vector(v) => Some(&v.species_index),
        }
    }

    /// Scales EIR (`TransmissionModel::scaleEIR`).
    pub fn scale_eir(&mut self, factor: f64) {
        match self {
            Self::NonVector(m) => m.scale_eir(factor),
            Self::Vector(m) => m.scale_eir(factor),
        }
    }

    /// Warmup iteration controller (`TransmissionModel::initIterate`).
    pub fn init_iterate(&mut self, clock: &SimClock) -> Result<SimTime, TransmissionError> {
        match self {
            Self::NonVector(m) => m.init_iterate(clock),
            Self::Vector(m) => m.init_iterate(),
        }
    }

    /// Applies `<changeEIR>` (`TransmissionModel::changeEIRIntervention`).
    pub fn change_eir_intervention(
        &mut self,
        clock: &SimClock,
        nv: &NonVectorSpec,
    ) -> Result<(), TransmissionError> {
        match self {
            Self::NonVector(m) => m.change_eir_intervention(clock, nv),
            Self::Vector(m) => m.change_eir_intervention(clock, nv),
        }
    }

    /// Uninfects vectors (`TransmissionModel::uninfectVectors`).
    pub fn uninfect_vectors(&mut self) {
        match self {
            Self::NonVector(m) => m.uninfect_vectors(),
            Self::Vector(m) => m.uninfect_vectors(),
        }
    }

    /// Evaluates per-host EIR and updates adult EIR accumulators (`TransmissionModel::getEIR`).
    #[allow(clippy::too_many_arguments)]
    pub fn get_eir(
        &mut self,
        clock: &SimClock,
        host_rng: &mut LocalRng,
        host: &mut PerHostState,
        per_host_cfg: &PerHostConfig,
        age: SimTime,
        age_years: f64,
        n_genotypes: usize,
        mon: &mut MonitoringState,
        mon_ctx: HostMonCtx,
        expired_cohorts: &mut Vec<ComponentId>,
        eir_i: &mut Vec<f64>,
        eir_l: &mut Vec<f64>,
    ) -> Result<f64, TransmissionError> {
        match self {
            Self::NonVector(m) => {
                m.calculate_eir(
                    clock,
                    host,
                    per_host_cfg,
                    age_years,
                    mon,
                    mon_ctx,
                    eir_i,
                    eir_l,
                )?;
                let sum_i: f64 = eir_i.iter().sum();
                let sum_l: f64 = eir_l.iter().sum();
                Ok(m.base.accumulate_host_eir(age, sum_i, sum_l))
            }
            Self::Vector(m) => {
                m.calculate_eir(
                    clock,
                    host_rng,
                    host,
                    per_host_cfg,
                    age_years,
                    n_genotypes,
                    mon,
                    mon_ctx,
                    expired_cohorts,
                    eir_i,
                    eir_l,
                );
                let sum_i: f64 = eir_i.iter().sum();
                let sum_l: f64 = eir_l.iter().sum();
                Ok(m.base.accumulate_host_eir(age, sum_i, sum_l))
            }
        }
    }

    /// Finalizes adult EIR for the step (`TransmissionModel::surveyEIR`).
    pub fn survey_eir(&mut self, clock: &SimClock) {
        self.base_mut().survey_eir(clock);
    }

    /// Updates `lagged_kappa` (and `initial_kappa` in `NonVectorModel`) (`TransmissionModel::updateKappa`).
    pub fn update_kappa<I>(
        &mut self,
        clock: &SimClock,
        hosts: I,
    ) -> Result<f64, TransmissionError>
    where
        I: IntoIterator<Item = (f64, f64)>,
    {
        let current = self.base_mut().update_kappa(clock, hosts)?;
        if let Self::NonVector(nv) = self {
            nv.record_kappa(clock, current);
        }
        Ok(current)
    }

    /// Writes survey summaries (`TransmissionModel::summarize`).
    pub fn summarize(&mut self, clock: &SimClock, n_genotypes: usize, mon: &mut MonitoringState) {
        match self {
            Self::NonVector(m) => m.base.summarize(clock, mon),
            Self::Vector(m) => m.summarize(clock, n_genotypes, mon),
        }
    }
}
