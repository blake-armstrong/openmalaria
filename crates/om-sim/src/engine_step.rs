//! Core 11-step OpenMalaria time-step kernel (`model/main.cpp:86-125`) and interactive stepping API.

use om_interventions::IntervHost;

use crate::cts_bridge::EngineCtsSource;
use crate::engine::SimulationEngine;
use crate::error::SimError;

impl SimulationEngine {
    /// Current intervention-phase time in days (`sim::intervTime()`).
    #[inline]
    #[must_use]
    pub const fn interv_days(&self) -> i32 {
        self.clock.interv_time()
    }

    /// Current internal simulation time in days (`sim::now()`).
    #[inline]
    #[must_use]
    pub const fn now_days(&self) -> i32 {
        self.clock.now()
    }

    /// Current active population size.
    #[inline]
    #[must_use]
    pub fn population_size(&self) -> usize {
        self.population.humans.len()
    }

    /// Latest human-to-mosquito infectiousness `kappa`.
    #[inline]
    #[must_use]
    pub fn current_kappa(&self) -> f64 {
        let base = self.transmission.base();
        let idx = self
            .clock
            .modulo_steps(self.clock.now(), base.lagged_kappa.len() as i32) as usize;
        base.lagged_kappa[idx]
    }

    /// Advances the active simulation phase by one time-step if `now() < end_time`, returning `true`
    /// when a step was executed or `false` when the phase has reached `end_time`.
    pub fn step(&mut self) -> Result<bool, SimError> {
        if self.clock.now() >= self.end_time {
            return Ok(false);
        }
        let survey_only_new_ep = self.mon.survey_only_new_episode();
        let max_human_age = self.clock.max_human_age();
        self.step_once(survey_only_new_ep, max_human_age)?;
        Ok(true)
    }

    pub(crate) fn run_phase(&mut self, phase: &str) -> Result<(), SimError> {
        if self.cfg.verbose {
            println!("Starting {phase}...");
        }
        let mut last_percent = -1_i64;
        let survey_only_new_ep = self.mon.survey_only_new_episode();
        let max_human_age = self.clock.max_human_age();

        while self.clock.now() < self.end_time {
            if self.cfg.verbose && self.clock.interv_date() > 0 {
                println!(
                    "Time step: {}, internal days: {} | {}, Intervention Date: {}",
                    self.clock.now() / self.clock.one_ts(),
                    self.clock.now(),
                    self.est_end_time,
                    self.clock.interv_date()
                );
            }

            self.step_once(survey_only_new_ep, max_human_age)?;

            if self.cfg.progress && self.est_end_time > 0 {
                let pct = (i64::from(self.clock.now()) * 100) / i64::from(self.est_end_time);
                if pct != last_percent {
                    last_percent = pct;
                    eprint!("\r{pct}%\t");
                }
            }
        }

        if self.cfg.verbose {
            println!("Finishing {phase}...");
        }
        Ok(())
    }

    #[inline]
    fn step_once(
        &mut self,
        survey_only_new_ep: bool,
        max_human_age: i32,
    ) -> Result<(), SimError> {
        // 1. Continuous reporting
        {
            let mut src = EngineCtsSource {
                clock: &self.clock,
                population: &mut self.population,
                cts_new_infections: &mut self.cts_new_infections,
                transmission: &self.transmission,
                per_host_cfg: &self.per_host_cfg,
                mon_diag: self.diags.monitoring_diagnostic(),
                n_genotypes: self.genotypes.n(),
            };
            self.continuous.update(&self.clock, &mut src);
        }

        // 2. Survey summarization
        if self.clock.interv_date() == self.mon.next_survey_date() {
            let mon_diag = *self.diags.monitoring_diagnostic();
            for human in &mut self.population.humans {
                human.summarize(
                    survey_only_new_ep,
                    &self.clock,
                    &self.wh_cfg,
                    &self.clinical_cfg,
                    &self.drugs,
                    &mon_diag,
                    &self.interventions.remove_at,
                    &mut self.mon,
                );
            }
            self.transmission
                .summarize(&self.clock, self.genotypes.n(), &mut self.mon);
            self.mon.conclude_survey();
        }

        // 3. Deploy interventions
        if self.clock.interv_time() >= 0 {
            let mut host_views: Vec<IntervHost<'_>> = self
                .population
                .humans
                .iter_mut()
                .map(|h| h.as_interv_host())
                .collect();
            self.interventions.deploy(
                &mut host_views,
                &self.clock,
                &self.options,
                &self.diags,
                &self.drugs,
                &self.genotypes,
                &mut self.per_host_cfg,
                &self.vaccine_reg,
                &mut self.wh_cfg,
                &mut self.clinical_cfg,
                &mut self.transmission,
                &mut self.mon,
            )?;
        }

        // 4. Advance clock (`ts1 += interval`)
        self.clock.start_update();

        // 5. Vector mosquito step
        self.population.vector_update(
            &self.clock,
            &mut self.transmission,
            &self.per_host_cfg,
            &self.wh_cfg,
            &self.genotypes,
            &self.vaccine_reg,
            &mut self.soa_scratch,
        )?;

        // 6. Maternal prevalence / neonatal mortality risk
        self.population
            .update_neonatal_mortality(&self.clock, &mut self.neonatal);

        // 7. Per-human step (with warmup lifespan skip optimization `main.cpp:113`)
        {
            let cohorts = self.mon.cohorts.clone();
            let interv_ctx = self.interventions.exec_ctx(
                &cohorts,
                &self.per_host_cfg,
                &self.vaccine_reg,
                self.genotypes.n(),
            );
            let hw_len = self.human_warmup_length;
            for human in &mut self.population.humans {
                if human.dob + max_human_age >= hw_len {
                    let new_infs = human.update(
                        &self.clock,
                        &mut self.transmission,
                        &self.per_host_cfg,
                        &self.incidence_cfg,
                        &self.wh_cfg,
                        &self.clinical_cfg,
                        &self.neonatal,
                        &mut self.infant_mortality,
                        &self.genotypes,
                        &self.diags,
                        &self.drugs,
                        &self.vaccine_reg,
                        &interv_ctx,
                        &mut self.mon,
                        &mut self.host_scratch,
                    )?;
                    self.cts_new_infections += i64::from(new_infs);
                }
            }
        }

        // 8. Population turnover (deaths, outmigration, replacement births)
        self.population.update(
            &self.age_structure,
            &self.clock,
            &mut self.master_rng,
            &self.options,
            &self.wh_cfg,
            self.genotypes.n(),
            &self.incidence_cfg,
            &self.per_host_cfg,
            &self.clinical_cfg,
            &mut self.mon,
        )?;

        // 9 & 10. Human-to-mosquito kappa & adult EIR survey
        self.population.update_kappa(
            &self.clock,
            &mut self.transmission,
            &self.per_host_cfg,
            &self.wh_cfg,
            &self.genotypes,
            &self.vaccine_reg,
            &mut self.soa_scratch,
        )?;
        self.transmission.survey_eir(&self.clock);

        // 11. End clock update (`t0 = t1`, `interv += interval`)
        self.clock.end_update();
        Ok(())
    }
}
