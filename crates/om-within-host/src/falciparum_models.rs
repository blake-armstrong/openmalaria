//! 5-day empirical *P. falciparum* `DescriptiveWithinHost` model (`DescriptiveWithinHost.cpp`).

use crate::diagnostics::Diagnostic;
use crate::error::WithinHostError;
use crate::falciparum::{FalciparumConfig, WHFalciparumBase};
use crate::genotypes::GenotypeRegistry;
use crate::incidence::MAX_INFECTIONS;
use crate::infection::{
    DescriptiveConfig, DescriptiveInfection, InfectionOrigin, get_infection_origin,
};
use crate::treatments::ClearStage;
use crate::vaccine_state::{PerHumanVaccine, VaccineKind, VaccineRegistry};
use om_core::{SimClock, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_rng::{OmRng, RngCore};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

/// Scenario-level config for `DescriptiveWithinHost` (`DescriptiveWithinHost.cpp`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DescriptiveWhConfig {
    pub base: FalciparumConfig,
    pub infection: DescriptiveConfig,
    pub opt_vaccine_genotype: bool,
    pub report_patent_infected: bool,
}

/// 5-day empirical *P. falciparum* within-host state (`DescriptiveWithinHostModel`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DescriptiveWithinHost {
    pub base: WHFalciparumBase,
    pub infections: Vec<DescriptiveInfection>,
}

impl DescriptiveWithinHost {
    /// Constructs a newborn `DescriptiveWithinHost`.
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &DescriptiveWhConfig,
        n_genotypes: usize,
        comorbidity_factor: f64,
    ) -> Self {
        Self {
            base: WHFalciparumBase::new(rng, &cfg.base, n_genotypes, comorbidity_factor),
            infections: Vec::new(),
        }
    }

    /// Clears liver, blood, or both stages (`DescriptiveWithinHostModel::clearInfections`).
    pub fn clear_infections(&mut self, stage: ClearStage, latest_ts0: SimTime) {
        self.infections.retain(|inf| {
            let bs = inf.base.blood_stage(latest_ts0);
            !(stage == ClearStage::Both
                || (stage == ClearStage::Liver && !bs)
                || (stage == ClearStage::Blood && bs))
        });
        self.base.num_infs = self.infections.len() as i32;
    }

    /// Resets host and clone acquired immunity (`DescriptiveWithinHostModel::clearImmunity`).
    pub fn clear_immunity(&mut self) {
        for inf in &mut self.infections {
            inf.base.clear_immunity();
        }
        self.base.cumulative_h = 0.0;
        self.base.cumulative_y_lag = 0.0;
    }

    /// Imports an exogenous infection (`DescriptiveWithinHostModel::importInfection`).
    pub fn import_infection<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
    ) {
        if self.base.num_infs < MAX_INFECTIONS {
            self.base.cumulative_h += 1.0;
            self.base.num_infs += 1;
            let g = genotypes.sample_genotype(rng, &[]);
            self.infections.push(DescriptiveInfection::new(
                rng,
                clock.one_ts(),
                clock.now_or_ts0(),
                g,
                InfectionOrigin::Imported,
            ));
        }
    }

    /// Updates densities across one 5-day time step (`DescriptiveWithinHostModel::update`).
    #[allow(clippy::too_many_arguments)]
    pub fn update<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &DescriptiveWhConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
        vaccine: &PerHumanVaccine,
        vaccine_registry: &VaccineRegistry,
        n_new_infs_i: &mut i32,
        n_new_infs_l: &mut i32,
        genotype_weights_i: &[f64],
        genotype_weights_l: &[f64],
        age_in_years: f64,
    ) -> Result<(), WithinHostError> {
        let orig_i = *n_new_infs_i;
        let orig_l = *n_new_infs_l;
        *n_new_infs_l = (*n_new_infs_l).min(MAX_INFECTIONS - self.base.num_infs);
        *n_new_infs_i = (*n_new_infs_i).min(MAX_INFECTIONS - self.base.num_infs - *n_new_infs_l);

        let mut add_batch = |count: i32, weights: &[f64], origin: InfectionOrigin| {
            self.base.num_infs += count;
            for _ in 0..count {
                let g = genotypes.sample_genotype(rng, weights);
                let keep = if cfg.opt_vaccine_genotype {
                    let vf = vaccine.get_factor(vaccine_registry, VaccineKind::Pev, g, clock.ts1());
                    vf == 1.0 || rng.bernoulli(vf)
                } else {
                    true
                };
                if keep {
                    self.infections.push(DescriptiveInfection::new(
                        rng,
                        clock.one_ts(),
                        clock.now_or_ts0(),
                        g,
                        origin,
                    ));
                }
            }
        };
        add_batch(*n_new_infs_i, genotype_weights_i, InfectionOrigin::Introduced);
        add_batch(*n_new_infs_l, genotype_weights_l, InfectionOrigin::Indigenous);

        self.base.update_immune_status(&cfg.base);
        self.base.total_density = 0.0;
        self.base.hrp2_density = 0.0;
        self.base.time_step_max_density = 0.0;

        let treat_liver = self.base.treat_expiry_liver > clock.ts0();
        let treat_blood = self.base.treat_expiry_blood > clock.ts0();
        let latest_ts0 = clock.latest_ts0();
        let geno_slice = genotypes.genotypes();

        let mut i = 0;
        while i < self.infections.len() {
            let expired = self.infections[i].expired(clock.ts0())
                || if self.infections[i].base.blood_stage(latest_ts0) {
                    treat_blood
                } else {
                    treat_liver
                };
            if expired {
                self.infections.remove(i);
                self.base.num_infs -= 1;
                continue;
            }

            let mut inf_step_max = self.base.time_step_max_density;
            let imm_surv = self.base.immunity_survival_factor(
                &cfg.base,
                age_in_years,
                self.infections[i].base.cumulative_exposure_j,
            )?;
            let bsv_g = if cfg.opt_vaccine_genotype {
                self.infections[i].base.genotype
            } else {
                0
            };
            let bsv_factor =
                vaccine.get_factor(vaccine_registry, VaccineKind::Bsv, bsv_g, clock.ts1());

            self.infections[i].determine_densities(
                rng,
                &cfg.infection,
                clock,
                cfg.base.latent_p,
                self.base.cumulative_h,
                &mut inf_step_max,
                imm_surv,
                self.base.innate_imm_surv_fact,
                bsv_factor,
            );
            if cfg.infection.bugfix_max_dens {
                inf_step_max = inf_step_max.max(self.base.time_step_max_density);
            }
            self.base.time_step_max_density = inf_step_max;

            let dens = self.infections[i].base.density;
            self.base.total_density += dens;
            if !geno_slice[self.infections[i].base.genotype as usize].hrp2_deficient {
                self.base.hrp2_density += dens;
            }
            i += 1;
        }

        self.base.cumulative_h += f64::from(*n_new_infs_i + *n_new_infs_l);
        self.base.cumulative_y += f64::from(clock.one_ts()) * self.base.total_density;

        self.base.record_y_lag(
            &cfg.base,
            clock,
            genotypes.n(),
            self.infections
                .iter()
                .map(|inf| (inf.base.origin, inf.base.genotype, inf.base.density)),
        );

        // Exact legacy parity quirk (DescriptiveWithinHost.cpp:234-238)
        if !cfg.opt_vaccine_genotype {
            *n_new_infs_i = orig_i;
            *n_new_infs_l = orig_l;
        }
        Ok(())
    }

    /// Survey summarization (`DescriptiveWithinHostModel::summarize`); returns `true` if patent.
    pub fn summarize<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        cfg: &DescriptiveWhConfig,
        mon_diag: &Diagnostic,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) -> bool {
        self.base
            .pathogenesis
            .summarize(&cfg.base.pathogenesis, mon, host);
        let h = *host;
        let inf_type = get_infection_origin(self.infections.iter().map(|i| i.base.origin));

        if !self.infections.is_empty() {
            mon.record_host_stat(Measure::NInfect, h, 1.0, 0, 0, 0);
            let origin_m = match inf_type {
                InfectionOrigin::Indigenous => Measure::NInfectIndigenous,
                InfectionOrigin::Introduced => Measure::NInfectIntroduced,
                InfectionOrigin::Imported => Measure::NInfectImported,
            };
            mon.record_host_stat(origin_m, h, 1.0, 0, 0, 0);

            let (mut n_imp, mut n_int, mut n_ind) = (0i32, 0i32, 0i32);
            for inf in &self.infections {
                match inf.base.origin {
                    InfectionOrigin::Indigenous => n_ind += 1,
                    InfectionOrigin::Introduced => n_int += 1,
                    InfectionOrigin::Imported => n_imp += 1,
                }
            }
            mon.record_host_stat(Measure::TotalInfs, h, self.infections.len() as f64, 0, 0, 0);
            mon.record_host_stat(Measure::TotalInfsImported, h, f64::from(n_imp), 0, 0, 0);
            mon.record_host_stat(Measure::TotalInfsIntroduced, h, f64::from(n_int), 0, 0, 0);
            mon.record_host_stat(Measure::TotalInfsIndigenous, h, f64::from(n_ind), 0, 0, 0);

            if cfg.report_patent_infected {
                for inf in &self.infections {
                    if mon_diag.is_positive(rng, inf.base.density, f64::NAN) {
                        mon.record_host_stat(Measure::TotalPatentInf, h, 1.0, 0, 0, 0);
                        let m = match inf.base.origin {
                            InfectionOrigin::Indigenous => Measure::TotalPatentInfIndigenous,
                            InfectionOrigin::Introduced => Measure::TotalPatentInfIntroduced,
                            InfectionOrigin::Imported => Measure::TotalPatentInfImported,
                        };
                        mon.record_host_stat(m, h, 1.0, 0, 0, 0);
                    }
                }
            }

            if cfg.base.report_infections_by_genotype {
                let mut dens_by_g: BTreeMap<u32, f64> = BTreeMap::new();
                for inf in &self.infections {
                    *dens_by_g.entry(inf.base.genotype).or_insert(0.0) += inf.base.density;
                }
                for (g, dens) in dens_by_g {
                    let gu = g as usize;
                    mon.record_host_stat(Measure::NInfectByGenotype, h, 1.0, 0, gu, 0);
                    if mon_diag.is_positive(rng, dens, f64::NAN) {
                        mon.record_host_stat(Measure::NPatentByGenotype, h, 1.0, 0, gu, 0);
                        mon.record_host_stat(Measure::LogDensByGenotype, h, dens.ln(), 0, gu, 0);
                    }
                }
            }
        }

        if mon_diag.is_positive(rng, self.base.total_density, f64::NAN) {
            mon.record_host_stat(Measure::NPatent, h, 1.0, 0, 0, 0);
            let pm = match inf_type {
                InfectionOrigin::Imported => Measure::NPatentImported,
                InfectionOrigin::Introduced => Measure::NPatentIntroduced,
                InfectionOrigin::Indigenous => Measure::NPatentIndigenous,
            };
            mon.record_host_stat(pm, h, 1.0, 0, 0, 0);
            if self.base.total_density > 1e-10 {
                mon.record_host_stat(Measure::SumlogDens, h, self.base.total_density.ln(), 0, 0, 0);
            }
            return true;
        }
        false
    }
}
