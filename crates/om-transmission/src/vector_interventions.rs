//! Seasonality parsing, vector interventions, and monitoring hooks for [`VectorModel`]
//! (`model/Transmission/transmission.h`, `model/Transmission/VectorModel.cpp`).

use om_core::fourier::{exp_idft, log_fourier_coefficients};
use om_core::{DAYS_IN_YEAR, DecaySpec, SimClock, SimTime, mod_nn};
use om_monitoring::MonitoringState;
use om_schema::entomology::{AnophelesParams, NonVectorSpec, SeasonalityBody};
use om_schema::interventions::{
    AddNonHumanAnoph, NonHumanModAnoph, VectorSpeciesInterv, VectorTrapDesc,
};

use crate::anopheles::{Nhh, VecStat};
use crate::base::SimulationMode;
use crate::error::{TransmissionError, map_by_species};
use crate::per_host::PerHostConfig;
use crate::vector::VectorModel;

pub(crate) fn parse_seasonality(
    anoph: &AnophelesParams,
    intervention_mode: SimulationMode,
) -> Result<(Vec<f64>, Vec<f64>, f64), TransmissionError> {
    let seas = &anoph.seasonality;
    if seas.input != "EIR" {
        return Err(TransmissionError::Scenario(
            "entomology.anopheles.seasonality.input: must be EIR".into(),
        ));
    }
    let target_eir = seas.annual_eir.ok_or_else(|| {
        TransmissionError::Scenario(
            "entomology.anopheles.seasonality.annualEIR is required".into(),
        )
    })?;

    let mut init_eir_365 = vec![0.0_f64; DAYS_IN_YEAR as usize];
    let mut fs_coeffic = Vec::new();
    let mut rotate_angle = 0.0;

    match &seas.body {
        SeasonalityBody::FourierSeries {
            eir_rotate_angle,
            coeffs,
        } => {
            fs_coeffic.reserve(2 * coeffs.len() + 1);
            fs_coeffic.push(0.0);
            for c in coeffs {
                fs_coeffic.push(c.a);
                fs_coeffic.push(c.b);
            }
            rotate_angle = eir_rotate_angle.unwrap_or(0.0);
            exp_idft(&mut init_eir_365, &fs_coeffic, rotate_angle)?;
            let sum: f64 = init_eir_365.iter().sum();
            fs_coeffic[0] += (target_eir / sum).ln();
            exp_idft(&mut init_eir_365, &fs_coeffic, rotate_angle)?;
        }
        SeasonalityBody::MonthlyValues {
            smoothing,
            eir_rotate_angle,
            values,
        } => {
            if smoothing == "fourier" {
                if values.len() != 12 {
                    return Err(TransmissionError::Scenario(
                        "monthlyValues requires 12 values".into(),
                    ));
                }
                let mut months = vec![0.0_f64; 12];
                // Preserves `transmission.h:165-177` (`maxEIR` starts at `0.0` and `months[i] += min`).
                let mut max_eir = months[0];
                for (i, &v) in values.iter().enumerate() {
                    months[i] = v;
                    if v > max_eir {
                        max_eir = v;
                    }
                }
                let min_floor = max_eir / 100.0;
                for m in &mut months {
                    if *m < min_floor {
                        *m += min_floor;
                    }
                }
                fs_coeffic.resize(5, 0.0);
                log_fourier_coefficients(&months, &mut fs_coeffic)?;
                rotate_angle = eir_rotate_angle.unwrap_or(0.0);
                exp_idft(&mut init_eir_365, &fs_coeffic, rotate_angle)?;
                let sum: f64 = init_eir_365.iter().sum();
                fs_coeffic[0] += (target_eir / sum).ln();
                exp_idft(&mut init_eir_365, &fs_coeffic, rotate_angle)?;
            } else if intervention_mode != SimulationMode::ForcedEir {
                return Err(TransmissionError::Scenario(format!(
                    "monthlyValues smoothing=\"{smoothing}\" is not allowed in dynamic mode"
                )));
            }
        }
        SeasonalityBody::DailyValues { values } => {
            if intervention_mode != SimulationMode::ForcedEir {
                return Err(TransmissionError::Scenario(
                    "dailyValues are only allowed with forced EIR".into(),
                ));
            }
            if (values.len() as i32) < DAYS_IN_YEAR {
                return Err(TransmissionError::Scenario(
                    "dailyValues insufficient daily data for a year".into(),
                ));
            }
            let avg = values.iter().sum::<f64>() / (values.len() as f64);
            let min_eir = 0.01 * avg;
            let mut n_days = vec![0_i32; DAYS_IN_YEAR as usize];
            for (d, &val) in values.iter().enumerate() {
                let idx = mod_nn(d as i32, DAYS_IN_YEAR) as usize;
                n_days[idx] += 1;
                init_eir_365[idx] += val.max(min_eir);
            }
            for d in 0..(DAYS_IN_YEAR as usize) {
                init_eir_365[d] /= f64::from(n_days[d]);
            }
        }
    }
    Ok((init_eir_365, fs_coeffic, rotate_angle))
}

impl VectorModel {
    /// Configures a `<vectorPop>` intervention (`VectorModel::initVectorInterv`).
    pub fn init_vector_interv(
        &mut self,
        list: &[VectorSpeciesInterv],
        instance: usize,
        name: &str,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        let mapped = map_by_species(
            name,
            &self.species_index,
            list.iter().map(|a| (a.mosquito.clone(), a)),
            |_, item| Ok(item),
        )?;
        for (s, anoph) in mapped.into_iter().enumerate() {
            self.species[s].init_vector_interv(anoph, instance, clock)?;
        }
        Ok(())
    }

    /// Configures a `<vectorTrap>` intervention (`VectorModel::initVectorTrap`).
    pub fn init_vector_trap(
        &mut self,
        list: &[VectorTrapDesc],
        instance: usize,
        name: Option<&str>,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        let fallback = format!("vector trap intervention {}", instance + 1);
        let label = name.unwrap_or(&fallback);
        let mapped = map_by_species(
            label,
            &self.species_index,
            list.iter().map(|a| (a.mosquito.clone(), a)),
            |_, item| Ok(item),
        )?;
        for (s, desc) in mapped.into_iter().enumerate() {
            self.species[s].init_vector_trap(desc, clock)?;
        }
        Ok(())
    }

    /// Configures `<nonHumanHostsModifications>` (`TimedNonHumanHostsDeployment` constructor).
    pub fn init_nhh_modification(
        &mut self,
        nhh_name: &str,
        instance: usize,
        list: &[NonHumanModAnoph],
        decay: &DecaySpec,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        let mapped = map_by_species(
            nhh_name,
            &self.species_index,
            list.iter().map(|a| (a.mosquito.clone(), a)),
            |_, item| Ok(item),
        )?;
        for (s, anoph) in mapped.into_iter().enumerate() {
            self.species[s].init_nhh_modification(nhh_name, instance, anoph, decay, clock)?;
        }
        Ok(())
    }

    /// Deploys `<vectorPop>` (`VectorModel::deployVectorPopInterv`).
    pub fn deploy_vector_pop_interv(
        &mut self,
        clock: &SimClock,
        instance: usize,
    ) -> Result<(), TransmissionError> {
        if self.base.intervention_mode != SimulationMode::DynamicEir {
            return Err(TransmissionError::Scenario(
                "vector interventions can only be used in dynamic transmission mode".into(),
            ));
        }
        let now = clock.now();
        for sp in &mut self.species {
            sp.deploy_vector_pop_interv(&mut self.rng, now, instance);
        }
        Ok(())
    }

    /// Deploys `<vectorTrap>` (`VectorModel::deployVectorTrap`).
    pub fn deploy_vector_trap(
        &mut self,
        clock: &SimClock,
        per_host_cfg: &PerHostConfig,
        instance: usize,
        number: f64,
        lifespan: SimTime,
    ) -> Result<(), TransmissionError> {
        if self.base.intervention_mode != SimulationMode::DynamicEir {
            return Err(TransmissionError::Scenario(
                "vector interventions can only be used in dynamic transmission mode".into(),
            ));
        }
        let now = clock.now();
        for (i, sp) in self.species.iter_mut().enumerate() {
            sp.deploy_vector_trap(
                &mut self.rng,
                now,
                &per_host_cfg.species_params[i],
                instance,
                number,
                lifespan,
            );
        }
        Ok(())
    }

    /// Deploys `<nonHumanHostsModifications>` (`TimedNonHumanHostsDeployment::deploy`).
    pub fn deploy_nhh_modification(
        &mut self,
        clock: &SimClock,
        nhh_name: &str,
        instance: usize,
    ) -> Result<(), TransmissionError> {
        let now = clock.now();
        for sp in &mut self.species {
            if !sp.nhh_instances.contains_key(nhh_name) {
                return Err(TransmissionError::Scenario(format!(
                    "non human hosts type {nhh_name} not deployed"
                )));
            }
            sp.reduce_nhh_availability.get_mut(nhh_name).unwrap()[instance]
                .deploy(&mut self.rng, now);
            sp.reduce_p_b_i.get_mut(nhh_name).unwrap()[instance].deploy(&mut self.rng, now);
            sp.reduce_p_c_i.get_mut(nhh_name).unwrap()[instance].deploy(&mut self.rng, now);
            sp.reduce_p_d_i.get_mut(nhh_name).unwrap()[instance].deploy(&mut self.rng, now);
            sp.reduce_fecundity.get_mut(nhh_name).unwrap()[instance].deploy(&mut self.rng, now);
        }
        Ok(())
    }

    /// Deploys `<addNonHumanHosts>` (`TimedAddNonHumanHostsDeployment::deploy`).
    pub fn deploy_add_nhh(
        &mut self,
        clock: &SimClock,
        per_host_cfg: &PerHostConfig,
        nhh_name: &str,
        lifespan: SimTime,
        pop_size: f64,
        species_specs: &[AddNonHumanAnoph],
    ) -> Result<(), TransmissionError> {
        if self.base.intervention_mode != SimulationMode::DynamicEir {
            return Err(TransmissionError::Scenario(
                "vector interventions can only be used in dynamic transmission mode".into(),
            ));
        }
        let mapped = map_by_species(
            nhh_name,
            &self.species_index,
            species_specs.iter().map(|a| (a.mosquito.clone(), a)),
            |_, item| Ok(item),
        )?;
        let now = clock.now();
        for (i, p) in mapped.into_iter().enumerate() {
            let sp = &mut self.species[i];
            if sp.nhh_instances.contains_key(nhh_name) {
                return Err(TransmissionError::Scenario(format!(
                    "non human hosts type {nhh_name} already deployed"
                )));
            }
            let ph = &per_host_cfg.species_params[i];
            let adult_avail = ph.ento_availability.mean();
            let avail_i = ph.ento_availability_factor
                * pop_size
                * adult_avail
                * p.mosq_relative_availability_human;
            sp.nhh_instances.insert(
                nhh_name.to_owned(),
                Nhh {
                    avail_i,
                    p_b_i: p.mosq_prob_biting,
                    p_c_i: p.mosq_prob_find_rest_site,
                    p_d_i: p.mosq_prob_resting,
                    rel_fecundity: p.host_fecundity_factor,
                    expiry: now + lifespan,
                },
            );
        }
        Ok(())
    }

    /// Applies `<changeEIR>` in forced single-species Vector mode (`VectorModel::changeEIRIntervention`).
    pub fn change_eir_intervention(
        &mut self,
        clock: &SimClock,
        nv: &NonVectorSpec,
    ) -> Result<(), TransmissionError> {
        if self.base.simulation_mode != SimulationMode::ForcedEir
            && self.base.simulation_mode != SimulationMode::TransientEirKnown
        {
            return Err(TransmissionError::Scenario(
                "changeEIR intervention can only be used in forced EIR mode".into(),
            ));
        }
        self.base.simulation_mode = SimulationMode::TransientEirKnown;
        if self.species.len() != 1 {
            return Err(TransmissionError::Scenario(
                "changeEIR intervention can only be used with a single anopheles species".into(),
            ));
        }
        self.species[0].change_eir_intervention(clock, nv)
    }

    /// Uninfects all mosquito populations (`VectorModel::uninfectVectors`).
    pub fn uninfect_vectors(&mut self) {
        for sp in &mut self.species {
            sp.uninfect_vectors();
        }
    }

    /// Survey summary (`VectorModel::summarize`).
    pub fn summarize(&mut self, clock: &SimClock, n_genotypes: usize, mon: &mut MonitoringState) {
        self.base.summarize(clock, mon);
        for (i, sp) in self.species.iter().enumerate() {
            sp.summarize(clock, n_genotypes, i, mon);
        }
    }

    /// Species vector stat for continuous reporting (`ctsCb*`).
    #[must_use]
    pub fn species_vec_stat(
        &self,
        clock: &SimClock,
        n_genotypes: usize,
        s: usize,
        vs: VecStat,
    ) -> f64 {
        self.species[s].get_last_vec_stat(clock, n_genotypes, vs)
    }
}
