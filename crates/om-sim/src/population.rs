//! Simulated human population and demographic turnover
//! (`model/Population.cpp`, `model/Host/NeonatalMortality.cpp`).

use om_clinical::{ClinicalConfig, NeonatalMortality};
use om_core::{ModelOptions, SimClock};
use om_monitoring::MonitoringState;
use om_rng::MasterRng;
use om_transmission::PerHostConfig;
use om_within_host::{IncidenceConfig, WithinHostConfig};
use serde::{Deserialize, Serialize};

use crate::demography::AgeStructure;
use crate::error::SimError;
use crate::human::Human;

/// Fixed-size age-ordered human population (`OM::Population`).
///
/// Humans are maintained in non-increasing age order (oldest at index `0`, newborns appended at the tail),
/// matching `std::vector<Host::Human>` in C++ OpenMalaria.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Population {
    pub size: usize,
    pub recent_births: i64,
    pub humans: Vec<Human>,
}

impl Population {
    /// Creates an empty `Population` with target `size`.
    #[must_use]
    pub fn new(size: usize) -> Self {
        Self {
            size,
            recent_births: 0,
            humans: Vec::with_capacity(size),
        }
    }

    /// Populates `self.humans` at `t = 0` from oldest (`max_tsteps - 1`) to youngest (`0`)
    /// (`Population::createInitialHumans` in `Population.cpp:55-78`).
    #[allow(clippy::too_many_arguments)]
    pub fn create_initial_humans(
        &mut self,
        age_structure: &AgeStructure,
        clock: &SimClock,
        master_rng: &mut MasterRng,
        options: &ModelOptions,
        wh_cfg: &WithinHostConfig,
        n_genotypes: usize,
        incidence_cfg: &IncidenceConfig,
        per_host_cfg: &PerHostConfig,
        clinical_cfg: &ClinicalConfig,
    ) -> Result<(), SimError> {
        self.humans.clear();
        let mut cumulative_pop = 0_usize;
        let max_tsteps = age_structure.max_tsteps_per_life();
        for iage in (0..max_tsteps).rev() {
            let target_pop = age_structure.target_cum_pop(iage, self.size);
            while cumulative_pop < target_pop {
                let dob = -clock.from_ts(iage as i32);
                self.humans.push(Human::new(
                    dob,
                    master_rng,
                    options,
                    wh_cfg,
                    n_genotypes,
                    incidence_cfg,
                    per_host_cfg,
                    clinical_cfg,
                )?);
                cumulative_pop += 1;
            }
        }
        Ok(())
    }

    /// Removes dead or outmigrated individuals (flushing their pending clinical reports first,
    /// matching `ClinicalModel::~ClinicalModel`) and births replacements at `clock.ts1()`
    /// (`Population::update` in `Population.cpp:80-110`).
    #[allow(clippy::too_many_arguments)]
    pub fn update(
        &mut self,
        age_structure: &AgeStructure,
        clock: &SimClock,
        master_rng: &mut MasterRng,
        options: &ModelOptions,
        wh_cfg: &WithinHostConfig,
        n_genotypes: usize,
        incidence_cfg: &IncidenceConfig,
        per_host_cfg: &PerHostConfig,
        clinical_cfg: &ClinicalConfig,
        mon: &mut MonitoringState,
    ) -> Result<(), SimError> {
        let target_size = self.size;
        let ts1 = clock.ts1();
        let mut cum_pop = 0_usize;

        self.humans.retain_mut(|h| {
            let age_steps = clock.in_steps(h.age(ts1)).max(0) as usize;
            let outmigrate = cum_pop >= age_structure.target_cum_pop(age_steps, target_size);
            if h.dead || outmigrate {
                h.clinical.flush_reports(mon);
                false
            } else {
                cum_pop += 1;
                true
            }
        });

        let births = target_size.saturating_sub(cum_pop);
        self.recent_births += births as i64;
        while cum_pop < target_size {
            self.humans.push(Human::new(
                ts1,
                master_rng,
                options,
                wh_cfg,
                n_genotypes,
                incidence_cfg,
                per_host_cfg,
                clinical_cfg,
            )?);
            cum_pop += 1;
        }
        Ok(())
    }

    /// Resets `recent_births` to `0` (`Population::resetRecentBirths`).
    #[inline]
    pub fn reset_recent_births(&mut self) {
        self.recent_births = 0;
    }

    /// Updates maternal malaria prevalence in the `[20y, 25y)` age band (`NeonatalMortality::update`
    /// in `NeonatalMortality.cpp:94-137`).
    pub fn update_neonatal_mortality(&mut self, clock: &SimClock, neonatal: &mut NeonatalMortality) {
        let ts0 = clock.ts0();
        let latest_ts0 = clock.latest_ts0();
        let mut n_counter = 0_usize;
        let mut p_counter = 0_usize;

        for human in &mut self.humans {
            let age = human.age(ts0);
            if age >= neonatal.age_ub {
                continue;
            }
            if age < neonatal.age_lb {
                break;
            }
            n_counter += 1;
            if neonatal.test_mother_patent(&mut human.rng, &human.within_host, latest_ts0) {
                p_counter += 1;
            }
        }
        neonatal.update_from_counts(clock, n_counter, p_counter);
    }
}
