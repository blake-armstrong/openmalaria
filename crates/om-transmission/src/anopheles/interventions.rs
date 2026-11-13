//! Vector population interventions, traps, NHH modifications, and monitoring summaries
//! for [`AnophelesModel`] (`model/Transmission/Anopheles/AnophelesModel.cpp`).

use std::collections::BTreeMap;

use om_core::{DAYS_IN_YEAR, DecayFunction, DecaySpec, SimClock, SimTime, mod_nn};
use om_monitoring::{Measure, MonitoringState};
use om_rng::LocalRng;
use om_schema::entomology::NonVectorSpec;
use om_schema::interventions::{NonHumanModAnoph, VectorSpeciesInterv, VectorTrapDesc};

use crate::anopheles::{AnophelesModel, SimpleDecayingValue, TrapData, TrapParams, VecStat};
use crate::error::TransmissionError;
use crate::non_vector::average_eir;
use crate::per_host::PerHostAnophParams;

impl AnophelesModel {
    /// Configures a `<vectorPop>` intervention instance (`AnophelesModel::initVectorInterv`).
    pub fn init_vector_interv(
        &mut self,
        elt: &VectorSpeciesInterv,
        instance: usize,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        let ensure = |v: &mut Vec<SimpleDecayingValue>| {
            if v.len() <= instance {
                v.resize_with(instance + 1, SimpleDecayingValue::default);
            }
        };
        ensure(&mut self.emergence_reduction);
        ensure(&mut self.prob_additional_death_sugar_feeding_intervs);
        ensure(&mut self.seeking_death_rate_intervs);
        ensure(&mut self.prob_death_ovipositing_intervs);

        if let Some(e) = &elt.emergence_reduction {
            if e.initial > 1.0 {
                return Err(TransmissionError::Scenario(
                    "emergenceReduction intervention: initial effect must be <= 1".into(),
                ));
            }
            self.emergence_reduction[instance] =
                SimpleDecayingValue::configured(e.initial, &e.decay, clock, "emergenceReduction")?;
        }
        if let Some(e) = &elt.prob_additional_death_sugar_feeding {
            if e.initial < -1.0 {
                return Err(TransmissionError::Scenario(
                    "probAdditionalDeathSugarFeeding: initial effect must be >= -1".into(),
                ));
            }
            self.prob_additional_death_sugar_feeding_intervs[instance] =
                SimpleDecayingValue::configured(
                    e.initial,
                    &e.decay,
                    clock,
                    "seekingDeathRateIncrease",
                )?;
        }
        if let Some(e) = &elt.seeking_death_rate_increase {
            if e.initial < -1.0 {
                return Err(TransmissionError::Scenario(
                    "seekingDeathRateIncrease: initial effect must be >= -1".into(),
                ));
            }
            self.seeking_death_rate_intervs[instance] = SimpleDecayingValue::configured(
                e.initial,
                &e.decay,
                clock,
                "seekingDeathRateIncrease",
            )?;
        }
        if let Some(e) = &elt.prob_death_ovipositing {
            if !(0.0..=1.0).contains(&e.initial) {
                return Err(TransmissionError::Scenario(
                    "probDeathOvipositing: initial effect must be in [0,1]".into(),
                ));
            }
            self.prob_death_ovipositing_intervs[instance] = SimpleDecayingValue::configured(
                e.initial,
                &e.decay,
                clock,
                "probDeathOvipositing",
            )?;
        }
        Ok(())
    }

    /// Configures a `<vectorTrap>` description (`AnophelesModel::initVectorTrap`).
    pub fn init_vector_trap(
        &mut self,
        desc: &VectorTrapDesc,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        self.trap_params.push(TrapParams {
            rel_avail: desc.relative_availability,
            avail_decay: DecayFunction::from_spec(
                &desc.decay_of_availability,
                Some(clock),
                "decayOfAvailability",
            )?,
        });
        Ok(())
    }

    /// Configures `<nonHumanHostsModifications>` (`TimedNonHumanHostsDeployment` constructor).
    pub fn init_nhh_modification(
        &mut self,
        nhh_name: &str,
        instance: usize,
        anoph: &NonHumanModAnoph,
        decay: &DecaySpec,
        clock: &SimClock,
    ) -> Result<(), TransmissionError> {
        let ensure = |m: &mut BTreeMap<String, Vec<SimpleDecayingValue>>| {
            let v = m.entry(nhh_name.to_owned()).or_default();
            if v.len() <= instance {
                v.resize_with(instance + 1, SimpleDecayingValue::default);
            }
        };
        ensure(&mut self.reduce_nhh_availability);
        ensure(&mut self.reduce_p_b_i);
        ensure(&mut self.reduce_p_c_i);
        ensure(&mut self.reduce_p_d_i);
        ensure(&mut self.reduce_fecundity);

        if let Some(v) = anoph.availability_reduction {
            if v > 1.0 {
                return Err(TransmissionError::Scenario(
                    "availabilityReduction: initial effect must be <= 1".into(),
                ));
            }
            self.reduce_nhh_availability.get_mut(nhh_name).unwrap()[instance] =
                SimpleDecayingValue::configured(v, decay, clock, "availabilityReduction")?;
        }
        let set01 = |opt: Option<f64>,
                     map: &mut BTreeMap<String, Vec<SimpleDecayingValue>>,
                     tag: &str|
         -> Result<(), TransmissionError> {
            if let Some(v) = opt {
                if !(0.0..=1.0).contains(&v) {
                    return Err(TransmissionError::Scenario(format!(
                        "{tag}: initial effect must be in [0, 1]"
                    )));
                }
                map.get_mut(nhh_name).unwrap()[instance] =
                    SimpleDecayingValue::configured(v, decay, clock, tag)?;
            }
            Ok(())
        };
        set01(anoph.preprandial_killing_effect, &mut self.reduce_p_b_i, "reduceP_B_I")?;
        set01(anoph.postprandial_killing_effect, &mut self.reduce_p_c_i, "reduceP_C_I")?;
        set01(anoph.resting_killing_effect, &mut self.reduce_p_d_i, "reduceP_D_I")?;
        set01(anoph.fecundity_reduction, &mut self.reduce_fecundity, "reduceFecundity")?;
        Ok(())
    }

    /// Deploys `<vectorPop>` in exact C++ RNG draw order (`AnophelesModel.cpp:445-454`).
    pub fn deploy_vector_pop_interv(&mut self, rng: &mut LocalRng, now: SimTime, instance: usize) {
        self.emergence_reduction[instance].deploy(rng, now);
        self.prob_additional_death_sugar_feeding_intervs[instance].deploy(rng, now);
        self.seeking_death_rate_intervs[instance].deploy(rng, now);
        self.prob_death_ovipositing_intervs[instance].deploy(rng, now);
    }

    /// Deploys `<vectorTrap>` (`AnophelesModel::deployVectorTrap`).
    pub fn deploy_vector_trap(
        &mut self,
        rng: &mut LocalRng,
        now: SimTime,
        anoph_params: &PerHostAnophParams,
        instance: usize,
        number: f64,
        lifespan: SimTime,
    ) {
        let adult_avail =
            anoph_params.ento_availability.mean() * anoph_params.ento_availability_factor;
        let tp = &self.trap_params[instance];
        let avail_het = tp.avail_decay.het_sample(rng);
        self.baited_traps.push(TrapData {
            instance,
            initial_avail: number * adult_avail * tp.rel_avail,
            avail_het,
            deploy_time: now,
            expiry: now + lifespan,
        });
    }

    /// Replaces EIR schedule in forced Vector mode (`AnophelesModel::changeEIRIntervention`).
    pub fn change_eir_intervention(
        &mut self,
        clock: &SimClock,
        nv: &NonVectorSpec,
    ) -> Result<(), TransmissionError> {
        let min_eir = 0.01 * average_eir(nv)?;
        if (nv.eir_daily.len() as i32) < DAYS_IN_YEAR {
            return Err(TransmissionError::Scenario(
                "insufficient daily data for a year".into(),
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
        for (mpcday, item) in nv.eir_daily.iter().enumerate() {
            let eir_daily = item.value.max(min_eir);
            let istep = clock.in_steps(mpcday as i32) as usize;
            n_days[istep] += 1;
            self.intervention_eir[istep] += eir_daily;
        }
        for (eir_step, &nd) in self.intervention_eir.iter_mut().zip(&n_days) {
            *eir_step *= f64::from(clock.one_ts()) / f64::from(nd);
        }
        Ok(())
    }

    /// Clears all mosquito infections (`AnophelesModel::uninfectVectors`).
    pub fn uninfect_vectors(&mut self) {
        self.o_v_i.fill(0.0);
        self.o_v_l.fill(0.0);
        self.s_v_i.fill(0.0);
        self.s_v_l.fill(0.0);
        self.p_dif_i.fill(0.0);
        self.p_dif_l.fill(0.0);
    }

    /// Mean emergence per day over the last step (`AnophelesModel::getLastN_v0`).
    #[inline]
    #[must_use]
    pub fn get_last_n_v0(&self, clock: &SimClock) -> f64 {
        self.time_step_n_v0 / f64::from(clock.one_ts())
    }

    /// Mean vector statistic over the last step (`AnophelesModel::getLastVecStat`).
    #[must_use]
    pub fn get_last_vec_stat(&self, clock: &SimClock, n_genotypes: usize, vs: VecStat) -> f64 {
        let end = clock.now() + 1 + self.n_v_length;
        let ts = clock.one_ts();
        let sum1 = |arr: &[f64]| -> f64 {
            ((end - ts)..end)
                .map(|d1| arr[mod_nn(d1, self.n_v_length) as usize])
                .sum::<f64>()
                / f64::from(ts)
        };
        let sum2 = |arr: &[f64]| -> f64 {
            ((end - ts)..end)
                .map(|d1| {
                    let i1 = mod_nn(d1, self.n_v_length) as usize;
                    arr[i1 * n_genotypes..(i1 + 1) * n_genotypes]
                        .iter()
                        .sum::<f64>()
                })
                .sum::<f64>()
                / f64::from(ts)
        };
        match vs {
            VecStat::Pa => sum1(&self.p_a),
            VecStat::Pdf => sum1(&self.p_df),
            VecStat::Pdif => sum2(&self.p_dif_i) + sum2(&self.p_dif_l),
            VecStat::Nv => sum1(&self.n_v),
            VecStat::Ov => sum2(&self.o_v_i) + sum2(&self.o_v_l),
            VecStat::Sv => sum2(&self.s_v_i) + sum2(&self.s_v_l),
            VecStat::PaMu => sum1(&self.p_amu),
            VecStat::Pa1 => sum1(&self.p_a1),
            VecStat::Pah => sum1(&self.p_ah),
        }
    }

    /// Writes `Vector_Nv0`, `Vector_Nv`, `Vector_Ov`, and `Vector_Sv` (`AnophelesModel::summarize`).
    pub fn summarize(
        &self,
        clock: &SimClock,
        n_genotypes: usize,
        species: usize,
        mon: &mut MonitoringState,
    ) {
        let end = clock.now() + 1 + self.n_v_length;
        let ts = clock.one_ts();
        mon.record_stat(Measure::VectorNv0, self.get_last_n_v0(clock), species, 0);
        mon.record_stat(
            Measure::VectorNv,
            self.get_last_vec_stat(clock, n_genotypes, VecStat::Nv),
            species,
            0,
        );
        let sum3 = |arr: &[f64], g: usize| -> f64 {
            ((end - ts)..end)
                .map(|d1| arr[(mod_nn(d1, self.n_v_length) as usize) * n_genotypes + g])
                .sum::<f64>()
                / f64::from(ts)
        };
        for g in 0..n_genotypes {
            mon.record_stat(
                Measure::VectorOv,
                sum3(&self.o_v_i, g) + sum3(&self.o_v_l, g),
                species,
                g,
            );
            mon.record_stat(
                Measure::VectorSv,
                sum3(&self.s_v_i, g) + sum3(&self.s_v_l, g),
                species,
                g,
            );
        }
    }
}
