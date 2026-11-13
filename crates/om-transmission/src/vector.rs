//! Multi-species vector transmission model (`model/Transmission/VectorModel.cpp`, `transmission.h`).

use std::collections::BTreeMap;

use om_core::{DAYS_IN_YEAR, ModelOptions, OptionCode, SimClock, SimTime, mod_nn};
use om_monitoring::{ComponentId, HostMonCtx, Measure, MonitoringState};
use om_rng::{LocalRng, MasterRng};
use om_schema::entomology::{Entomology, VectorSpec};
use om_within_host::GenotypeRegistry;
use serde::{Deserialize, Serialize};

use crate::anopheles::emergence::EmergenceEstimator;
use crate::anopheles::{AnophelesModel, MosquitoParams, NhhParams};
use crate::base::{SimulationMode, TransmissionBase};
use crate::error::TransmissionError;
use crate::per_host::{PerHostAnophParams, PerHostConfig, PerHostState};
use crate::vector_interventions::parse_seasonality;

const PROP_INFECTIOUS_INIT: f64 = 0.021;
const PROP_INFECTED_INIT: f64 = 0.078;

/// Multi-species vector transmission model (`OM::Transmission::VectorModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct VectorModel {
    pub base: TransmissionBase,
    /// Dedicated RNG stream drawn from `MasterRng` on construction (`VectorModel::m_rng`).
    pub rng: LocalRng,
    pub init_iterations: i32,
    pub mean_avail: f64,
    pub species: Vec<AnophelesModel>,
    pub estimators: Vec<EmergenceEstimator>,
    pub species_index: BTreeMap<String, usize>,
}

impl VectorModel {
    /// Constructs a `VectorModel`, populating `per_host_cfg.species_params` and consuming 1 `MasterRng` stream.
    pub fn new(
        ento: &Entomology,
        spec: &VectorSpec,
        population_size: usize,
        clock: &SimClock,
        per_host_cfg: &mut PerHostConfig,
        options: &ModelOptions,
        master_rng: &mut MasterRng,
    ) -> Result<Self, TransmissionError> {
        if spec.anopheles.is_empty() {
            return Err(TransmissionError::Scenario(
                "Can't use Vector model without data for at least one anopheles species!".into(),
            ));
        }
        if options.get(OptionCode::VectorLifeCycleModel) {
            return Err(TransmissionError::Scenario(
                "VECTOR_LIFE_CYCLE_MODEL not yet implemented. Use VECTOR_SIMPLE_MPD_MODEL instead."
                    .into(),
            ));
        }

        let use_simple_mpd = options.get(OptionCode::VectorSimpleMpdModel);
        let use_exact_nv0 = options.get(OptionCode::UseExactNv0Solver);
        let intervention_mode = SimulationMode::from_schema(ento.mode);

        // Sort `<anopheles>` descending by `annualEIR` (`transmission.h:339`).
        let mut anoph_list = spec.anopheles.clone();
        anoph_list.sort_by(|a, b| {
            let ea = a.seasonality.annual_eir.unwrap_or(0.0);
            let eb = b.seasonality.annual_eir.unwrap_or(0.0);
            eb.total_cmp(&ea)
        });

        let spy = clock.steps_per_year();
        let mut initialisation_eir = vec![0.0_f64; spy];
        let mut species = Vec::with_capacity(anoph_list.len());
        let mut estimators = Vec::with_capacity(anoph_list.len());
        let mut species_index = BTreeMap::new();
        per_host_cfg.species_params.clear();

        for (i, anoph) in anoph_list.iter().enumerate() {
            if species_index.contains_key(&anoph.mosquito) {
                return Err(TransmissionError::Scenario(format!(
                    "Duplicate anopheles mosquito species: {}",
                    anoph.mosquito
                )));
            }
            let mut ph_anoph = PerHostAnophParams::new(&anoph.mosq, options)?;
            let (init_eir_365, fs_coeffic, rotate_angle) =
                parse_seasonality(anoph, intervention_mode)?;

            let m = &anoph.mosq;
            let rest_duration = m.mosq_rest_duration;
            let eip_duration = m.extrinsic_incubation_period;
            if 1 > rest_duration || rest_duration * 2 >= eip_duration {
                return Err(TransmissionError::Scenario(
                    "Code expects EIPDuration > 2*mosqRestDuration >= 2".into(),
                ));
            }
            let mosq_params = MosquitoParams {
                name: anoph.mosquito.clone(),
                laid_eggs_same_day_proportion: m.mosq_laid_eggs_same_day_proportion,
                survival_feeding_cycle_probability: m.mosq_survival_feeding_cycle_probability,
                human_blood_index: m.mosq_human_blood_index,
                prob_biting: m.mosq_prob_biting.mean,
                prob_find_rest_site: m.mosq_prob_find_rest_site.mean,
                prob_resting: m.mosq_prob_resting.mean,
                prob_ovipositing: m.mosq_prob_ovipositing,
                seeking_duration: m.mosq_seeking_duration,
                prob_mosq_survival_ovipositing: m.mosq_prob_ovipositing,
                min_infected_threshold: m.min_infected_threshold,
                seeking_death_rate: f64::NAN,
                rest_duration,
                eip_duration,
            };

            let nhhs: Vec<NhhParams> = anoph
                .non_human_hosts
                .iter()
                .map(|x| NhhParams {
                    name: x.name.clone(),
                    mosq_relative_ento_availability: x.mosq_relative_ento_availability,
                    mosq_prob_biting: x.mosq_prob_biting,
                    mosq_prob_find_rest_site: x.mosq_prob_find_rest_site,
                    mosq_prob_resting: x.mosq_prob_resting,
                    host_fecundity_factor: x.host_fecundity_factor.unwrap_or(1.0),
                })
                .collect();

            let mpd_spec = if use_simple_mpd {
                Some(anoph.simple_mpd.as_ref().ok_or_else(|| {
                    TransmissionError::Scenario(
                        "VECTOR_SIMPLE_MPD_MODEL requires <simpleMPD> for each anopheles species"
                            .into(),
                    )
                })?)
            } else {
                None
            };

            for (d, &v) in init_eir_365.iter().enumerate() {
                let step = mod_nn(clock.in_steps(d as i32), spy as i32) as usize;
                initialisation_eir[step] += v;
            }

            let anoph_model = AnophelesModel::new(
                mosq_params,
                mpd_spec,
                &nhhs,
                population_size,
                init_eir_365,
                fs_coeffic,
                rotate_angle,
                PROP_INFECTIOUS_INIT,
                PROP_INFECTED_INIT,
                clock,
                &mut ph_anoph,
            )?;
            let estimator = if use_exact_nv0 {
                EmergenceEstimator::new_exact(population_size)
            } else {
                EmergenceEstimator::new_adaptive(&anoph_model)
            };

            per_host_cfg.species_params.push(ph_anoph);
            species_index.insert(anoph.mosquito.clone(), i);
            species.push(anoph_model);
            estimators.push(estimator);
        }

        // Consumes exactly 1 LocalRng stream from `MasterRng` (`VectorModel.cpp:195`).
        let rng = LocalRng::from_master(master_rng);
        let base = TransmissionBase::new(
            initialisation_eir,
            intervention_mode,
            spy,
            per_host_cfg.adult_age,
            options,
        );
        let mut vm = Self {
            base,
            rng,
            init_iterations: 0,
            mean_avail: 1.0,
            species,
            estimators,
            species_index,
        };
        if let Some(scaled) = ento.scaled_annual_eir {
            let factor = scaled / vm.base.annual_eir;
            vm.scale_eir(factor);
        }
        Ok(vm)
    }

    /// Scales EIR across all species and `base` (`VectorModel::scaleEIR`).
    pub fn scale_eir(&mut self, factor: f64) {
        for sp in &mut self.species {
            sp.scale_eir(factor);
        }
        self.base.scale_eir(factor);
    }

    /// Second-stage initialization after initial humans are created (`VectorModel::init2`).
    pub fn init2<'a, I>(
        &mut self,
        clock: &SimClock,
        per_host_cfg: &PerHostConfig,
        genotypes: &GenotypeRegistry,
        hosts: I,
    ) where
        I: IntoIterator<Item = (&'a PerHostState, f64)> + Clone,
    {
        let mut sum_rel = 0.0;
        let mut pop_size = 0_usize;
        for (_, age_years) in hosts.clone() {
            sum_rel += per_host_cfg.relative_availability_age(age_years);
            pop_size += 1;
        }
        if pop_size > 0 {
            self.mean_avail = sum_rel / (pop_size as f64);
        }

        for (i, sp) in self.species.iter_mut().enumerate() {
            let (mut sum_avail, mut sigma_f, mut sigma_df, mut sigma_dff) = (0.0, 0.0, 0.0, 0.0);
            for (host, age_years) in hosts.clone() {
                let mut prod = host.ento_availability_full(per_host_cfg, clock, i, age_years);
                sum_avail += prod;
                prod *= host.prob_mosq_biting(per_host_cfg, clock, i);
                sigma_f += prod;
                let rest = host.prob_mosq_resting(per_host_cfg, clock, i);
                sigma_df += prod * rest;
                sigma_dff += prod * rest * host.rel_mosq_fecundity(per_host_cfg, clock, i);
            }
            sp.init2(
                pop_size,
                self.mean_avail,
                sum_avail,
                sigma_f,
                sigma_df,
                sigma_dff,
                genotypes,
            );
        }
        self.base.simulation_mode = SimulationMode::ForcedEir;
    }

    /// Iterative emergence fitting (`VectorModel::initIterate`).
    pub fn init_iterate(&mut self) -> Result<SimTime, TransmissionError> {
        if self.base.intervention_mode != SimulationMode::DynamicEir {
            return Ok(0);
        }
        if self.init_iterations < 0 {
            self.base.simulation_mode = SimulationMode::DynamicEir;
            return Ok(0);
        }
        self.init_iterations += 1;
        if self.init_iterations > 30 {
            return Err(TransmissionError::VectorWarmup(
                "Transmission warmup exceeded 30 iterations!".into(),
            ));
        }

        let mut need_iterate = false;
        for i in 0..self.species.len() {
            need_iterate = self.estimators[i].estimate(
                &mut self.species[i],
                &self.base.lagged_kappa,
                self.mean_avail,
            )?;
            self.species[i].on_init_iterate();
            if need_iterate {
                break;
            }
        }
        if need_iterate {
            Ok(DAYS_IN_YEAR + SimClock::from_years_i(5))
        } else {
            self.init_iterations = -1;
            Ok(DAYS_IN_YEAR)
        }
    }

    /// Per-host contribution passed into [`VectorModel::vector_update_from_aggregates`].
    #[allow(clippy::too_many_arguments)]
    pub fn vector_update_from_aggregates(
        &mut self,
        clock: &SimClock,
        n_genotypes: usize,
        sum_avail: &[f64],
        sigma_df: &[f64],
        sigma_dif_i: &mut [Vec<f64>],
        sigma_dif_l: &mut [Vec<f64>],
        sigma_dff: &[f64],
    ) -> Result<(), TransmissionError> {
        let is_dynamic = self.base.simulation_mode == SimulationMode::DynamicEir;
        for (s, sp) in self.species.iter_mut().enumerate() {
            sp.advance_period(
                clock,
                n_genotypes,
                sum_avail[s],
                sigma_df[s],
                &mut sigma_dif_i[s],
                &mut sigma_dif_l[s],
                sigma_dff[s],
                is_dynamic,
            )?;
        }
        Ok(())
    }

    /// Updates `host` ITNs and computes per-genotype EIR (`VectorModel::calculateEIR`).
    #[allow(clippy::too_many_arguments)]
    pub fn calculate_eir(
        &self,
        clock: &SimClock,
        host_rng: &mut LocalRng,
        host: &mut PerHostState,
        per_host_cfg: &PerHostConfig,
        age_years: f64,
        n_genotypes: usize,
        mon: &mut MonitoringState,
        mon_ctx: HostMonCtx,
        expired_cohorts: &mut Vec<ComponentId>,
        eir_i: &mut Vec<f64>,
        eir_l: &mut Vec<f64>,
    ) {
        host.update(host_rng, clock, per_host_cfg, expired_cohorts);
        match self.base.simulation_mode {
            SimulationMode::TransientEirKnown => {
                eir_i.assign_val(1, 0.0);
                eir_l.assign_val(1, 0.0);
                let age_fac = host.relative_availability_age(per_host_cfg, age_years);
                let step_idx = clock.in_steps(clock.interv_time()) as usize;
                for (i, sp) in self.species.iter().enumerate() {
                    let init_part = sp.intervention_eir[step_idx] / sp.init_avail;
                    let eir = init_part
                        * age_fac
                        * host.ento_availability_het_vec_itv(per_host_cfg, clock, i);
                    mon.record_host_stat(Measure::InnoculationsPerAgeGroup, mon_ctx, eir, 0, 0, 0);
                    mon.record_host_stat(Measure::InnoculationsPerVector, mon_ctx, eir, i, 0, 0);
                    eir_l[0] += eir;
                }
            }
            SimulationMode::ForcedEir => {
                eir_i.assign_val(1, 0.0);
                eir_l.assign_val(1, 0.0);
                let age_fac = host.relative_availability_age(per_host_cfg, age_years);
                let tmod = clock.modulo_year_steps(clock.ts0());
                for (i, sp) in self.species.iter().enumerate() {
                    let init_part = sp.partial_init_eir[tmod] / sp.init_avail;
                    let eir = init_part
                        * age_fac
                        * host.ento_availability_het_vec_itv(per_host_cfg, clock, i);
                    mon.record_host_stat(Measure::InnoculationsPerAgeGroup, mon_ctx, eir, 0, 0, 0);
                    mon.record_host_stat(Measure::InnoculationsPerVector, mon_ctx, eir, i, 0, 0);
                    eir_l[0] += eir;
                }
            }
            SimulationMode::DynamicEir => {
                eir_i.assign_val(n_genotypes, 0.0);
                eir_l.assign_val(n_genotypes, 0.0);
                let age_fac = host.relative_availability_age(per_host_cfg, age_years);
                for (i, sp) in self.species.iter().enumerate() {
                    let ento_fac = age_fac * host.avail_bite(per_host_cfg, clock, i);
                    for g in 0..n_genotypes {
                        let hi = sp.partial_eir_i[g] * ento_fac;
                        let hl = sp.partial_eir_l[g] * ento_fac;
                        mon.record_host_stat(
                            Measure::InnoculationsPerAgeGroup,
                            mon_ctx,
                            hi + hl,
                            0,
                            g,
                            0,
                        );
                        mon.record_host_stat(
                            Measure::InnoculationsPerVector,
                            mon_ctx,
                            hi + hl,
                            i,
                            g,
                            0,
                        );
                        eir_i[g] += hi;
                        eir_l[g] += hl;
                    }
                }
            }
        }
    }
}

trait VecAssignVal {
    fn assign_val(&mut self, len: usize, val: f64);
}

impl VecAssignVal for Vec<f64> {
    #[inline]
    fn assign_val(&mut self, len: usize, val: f64) {
        self.clear();
        self.resize(len, val);
    }
}
