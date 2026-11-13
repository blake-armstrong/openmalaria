//! Daily *P. falciparum* `CommonWithinHost` model with PK/PD pharmacology (`CommonWithinHost.cpp`).

use crate::diagnostics::Diagnostic;
use crate::error::{WithinHostError, age_interp_from_schema};
use crate::falciparum::{FalciparumConfig, WHFalciparumBase};
use crate::genotypes::GenotypeRegistry;
use crate::incidence::MAX_INFECTIONS;
use crate::infection::{
    CommonInfection, CommonInfectionConfig, InfectionOrigin, get_infection_origin,
};
use crate::treatments::ClearStage;
use crate::vaccine_state::{PerHumanVaccine, VaccineKind, VaccineRegistry};
use om_core::{AgeGroupInterpolator, ModelOptions, OptionCode, SimClock, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_pkpd::{DrugRegistry, PatientPkPd};
use om_rng::{LocalRng, OmRng, RngCore};
use om_schema::Scenario;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

/// Scenario-level config for `CommonWithinHost` (`CommonWithinHost.cpp`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct CommonWhConfig {
    pub base: FalciparumConfig,
    pub infection: CommonInfectionConfig,
    pub mass_by_age: AgeGroupInterpolator,
    pub het_mass_mult_std_dev: f64,
    pub min_het_mass_mult: f64,
    pub opt_vaccine_genotype: bool,
    pub report_infected_or_patent_infected: bool,
}

impl CommonWhConfig {
    /// Initializes `CommonWhConfig` including `<human><weight>` curve (`CommonWithinHost::init`).
    pub fn new(
        base: FalciparumConfig,
        infection: CommonInfectionConfig,
        options: &ModelOptions,
        clock: &SimClock,
        scenario: &Scenario,
        mon: &MonitoringState,
    ) -> Result<Self, WithinHostError> {
        let weight_spec = scenario.model.human.weight.as_ref().ok_or_else(|| {
            WithinHostError::Scenario(
                "model->human->weight element required by certain models".into(),
            )
        })?;
        let mass_by_age = age_interp_from_schema(&weight_spec.values, clock, "weight")?;
        let het_mass_mult_std_dev = weight_spec.mult_std_dev;
        let min_het_mass_mult = 0.5 / mass_by_age.eval(0.0);
        if het_mass_mult_std_dev == 0.0 && 1.0 < min_het_mass_mult {
            return Err(WithinHostError::Scenario(
                "model->human->weight: birth weight < 0.5 kg with multStdDev == 0".into(),
            ));
        }
        let report_infected_or_patent_infected =
            mon.is_used(Measure::TotalInfs) || mon.is_used(Measure::TotalPatentInf);
        Ok(Self {
            base,
            infection,
            mass_by_age,
            het_mass_mult_std_dev,
            min_het_mass_mult,
            opt_vaccine_genotype: options.get(OptionCode::VaccineGenotype),
            report_infected_or_patent_infected,
        })
    }
}

/// Daily *P. falciparum* within-host state with PK/PD pharmacology (`CommonWithinHost`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct CommonWithinHost {
    pub base: WHFalciparumBase,
    pub het_mass_multiplier: f64,
    pub pkpd: PatientPkPd,
    pub infections: Vec<CommonInfection>,
}

impl CommonWithinHost {
    /// Samples `het_mass_multiplier >= min_het_mass_mult` (`CommonWithinHost::CommonWithinHost`).
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &CommonWhConfig,
        n_genotypes: usize,
        comorbidity_factor: f64,
    ) -> Self {
        let base = WHFalciparumBase::new(rng, &cfg.base, n_genotypes, comorbidity_factor);
        let het_mass_multiplier = loop {
            let m = rng.gauss(1.0, cfg.het_mass_mult_std_dev);
            if m >= cfg.min_het_mass_mult {
                break m;
            }
        };
        Self {
            base,
            het_mass_multiplier,
            pkpd: PatientPkPd::new(),
            infections: Vec::new(),
        }
    }

    /// Clears liver, blood, or both stages (`CommonWithinHost::clearInfections`).
    pub fn clear_infections(&mut self, stage: ClearStage, latest_ts0: SimTime) {
        self.infections.retain(|inf| {
            let bs = inf.base().blood_stage(latest_ts0);
            !(stage == ClearStage::Both
                || (stage == ClearStage::Liver && !bs)
                || (stage == ClearStage::Blood && bs))
        });
        self.base.num_infs = self.infections.len() as i32;
    }

    /// Prescribes a PK/PD drug schedule (`CommonWithinHost::treatPkPd`).
    pub fn treat_pkpd(
        &mut self,
        cfg: &CommonWhConfig,
        drug_registry: &DrugRegistry,
        schedule: usize,
        dosage: usize,
        age_years: f64,
        delay_d: f64,
    ) -> Result<(), WithinHostError> {
        let mass = cfg.mass_by_age.eval(age_years) * self.het_mass_multiplier;
        self.pkpd
            .prescribe(drug_registry, schedule, dosage, age_years, mass, delay_d)?;
        Ok(())
    }

    /// Resets host and clone acquired immunity (`CommonWithinHost::clearImmunity`).
    pub fn clear_immunity(&mut self) {
        for inf in &mut self.infections {
            inf.base_mut().clear_immunity();
        }
        self.base.cumulative_h = 0.0;
        self.base.cumulative_y_lag = 0.0;
    }

    /// Imports an exogenous infection (`CommonWithinHost::importInfection`).
    pub fn import_infection<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &CommonWhConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
    ) {
        if self.base.num_infs < MAX_INFECTIONS {
            self.base.cumulative_h += 1.0;
            self.base.num_infs += 1;
            let g = genotypes.sample_genotype(rng, &[]);
            self.infections.push(CommonInfection::create(
                &cfg.infection,
                rng,
                clock.now_or_ts0(),
                g,
                InfectionOrigin::Imported,
            ));
        }
    }

    /// Steps daily PK/PD medication, infection updates, and drug decay (`CommonWithinHost::update`).
    #[allow(clippy::too_many_arguments)]
    pub fn update(
        &mut self,
        rng: &mut LocalRng,
        cfg: &CommonWhConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
        drug_registry: &DrugRegistry,
        vaccine: &PerHumanVaccine,
        vaccine_registry: &VaccineRegistry,
        n_new_infs_i: &mut i32,
        n_new_infs_l: &mut i32,
        genotype_weights_i: &[f64],
        genotype_weights_l: &[f64],
        age_in_years: f64,
    ) -> Result<(), WithinHostError> {
        *n_new_infs_l = (*n_new_infs_l).min(MAX_INFECTIONS - self.base.num_infs);
        *n_new_infs_i = (*n_new_infs_i).min(MAX_INFECTIONS - self.base.num_infs - *n_new_infs_l);

        let mut add_batch = |count: &mut i32, weights: &[f64], origin: InfectionOrigin| {
            let mut discarded = 0;
            for _ in 0..*count {
                let g = genotypes.sample_genotype(rng, weights);
                let keep = if cfg.opt_vaccine_genotype {
                    let vf = vaccine.get_factor(vaccine_registry, VaccineKind::Pev, g, clock.ts1());
                    vf == 1.0 || rng.bernoulli(vf)
                } else {
                    true
                };
                if keep {
                    self.infections.push(CommonInfection::create(
                        &cfg.infection,
                        rng,
                        clock.now_or_ts0(),
                        g,
                        origin,
                    ));
                } else {
                    discarded += 1;
                }
            }
            *count -= discarded;
            self.base.num_infs += *count;
        };
        add_batch(n_new_infs_i, genotype_weights_i, InfectionOrigin::Introduced);
        add_batch(n_new_infs_l, genotype_weights_l, InfectionOrigin::Indigenous);

        self.base.update_immune_status(&cfg.base);
        self.base.total_density = 0.0;
        self.base.hrp2_density = 0.0;
        self.base.time_step_max_density = 0.0;

        let treat_liver = self.base.treat_expiry_liver > clock.ts0();
        let treat_blood = self.base.treat_expiry_blood > clock.ts0();
        let latest_ts0 = clock.latest_ts0();
        let body_mass = cfg.mass_by_age.eval(age_in_years) * self.het_mass_multiplier;
        let geno_slice = genotypes.genotypes();

        let mut now = clock.ts0();
        let end = clock.ts0() + clock.one_ts();
        while now < end {
            self.pkpd.medicate(rng, drug_registry)?;
            let mut idx = 0;
            while idx < self.infections.len() {
                let mut expires = if self.infections[idx].base().blood_stage(latest_ts0) {
                    treat_blood
                } else {
                    treat_liver
                };
                if !expires {
                    let (g_id, cum_j) = {
                        let b = self.infections[idx].base();
                        (b.genotype, b.cumulative_exposure_j)
                    };
                    let drug_factor = self.pkpd.get_drug_factor(
                        rng,
                        drug_registry,
                        g_id,
                        &mut self.infections[idx].base_mut().kn_cache,
                        body_mass,
                    )?;
                    let imm_factor =
                        self.base
                            .immunity_survival_factor(&cfg.base, age_in_years, cum_j)?;
                    let bsv_g = if cfg.opt_vaccine_genotype { g_id } else { 0 };
                    let bsv_factor =
                        vaccine.get_factor(vaccine_registry, VaccineKind::Bsv, bsv_g, clock.ts1());
                    let survival =
                        bsv_factor * self.base.innate_imm_surv_fact * imm_factor * drug_factor;
                    expires = self.infections[idx].update(
                        &cfg.infection,
                        rng,
                        survival,
                        now,
                        cfg.base.latent_p,
                        body_mass,
                    );
                }
                if expires {
                    self.infections.remove(idx);
                    self.base.num_infs -= 1;
                } else {
                    let b = self.infections[idx].base();
                    self.base.total_density += b.density;
                    if !geno_slice[b.genotype as usize].hrp2_deficient {
                        self.base.hrp2_density += b.density;
                    }
                    self.base.time_step_max_density =
                        self.base.time_step_max_density.max(b.density);
                    idx += 1;
                }
            }
            self.pkpd.decay_drugs(drug_registry, body_mass);
            now += 1;
        }

        self.base.cumulative_h += f64::from(*n_new_infs_i + *n_new_infs_l);
        self.base.cumulative_y += self.base.total_density;
        self.base.record_y_lag(
            &cfg.base,
            clock,
            genotypes.n(),
            self.infections
                .iter()
                .map(|inf| (inf.base().origin, inf.base().genotype, inf.base().density)),
        );
        Ok(())
    }

    /// Survey summarization (`CommonWithinHost::summarize`); returns `true` if patent.
    pub fn summarize<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        cfg: &CommonWhConfig,
        drug_registry: &DrugRegistry,
        mon_diag: &Diagnostic,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) -> bool {
        self.base
            .pathogenesis
            .summarize(&cfg.base.pathogenesis, mon, host);
        let h = *host;
        for (drug_idx, conc) in self.pkpd.non_zero_concentrations(drug_registry) {
            mon.record_host_stat(Measure::NHostDrugConcNonZero, h, 1.0, 0, 0, drug_idx);
            mon.record_host_stat(Measure::SumLogDrugConcNonZero, h, conc.ln(), 0, 0, drug_idx);
        }

        let inf_type = get_infection_origin(self.infections.iter().map(|i| i.base().origin));
        if !self.infections.is_empty() {
            mon.record_host_stat(Measure::NInfect, h, 1.0, 0, 0, 0);
            let om = match inf_type {
                InfectionOrigin::Indigenous => Measure::NInfectIndigenous,
                InfectionOrigin::Introduced => Measure::NInfectIntroduced,
                InfectionOrigin::Imported => Measure::NInfectImported,
            };
            mon.record_host_stat(om, h, 1.0, 0, 0, 0);

            if cfg.report_infected_or_patent_infected {
                for inf in &self.infections {
                    let b = inf.base();
                    let gu = b.genotype as usize;
                    mon.record_host_stat(Measure::TotalInfs, h, 1.0, 0, gu, 0);
                    let tim = match b.origin {
                        InfectionOrigin::Indigenous => Measure::TotalInfsIndigenous,
                        InfectionOrigin::Introduced => Measure::TotalInfsIntroduced,
                        InfectionOrigin::Imported => Measure::TotalInfsImported,
                    };
                    mon.record_host_stat(tim, h, 1.0, 0, gu, 0);
                    if mon_diag.is_positive(rng, b.density, f64::NAN) {
                        mon.record_host_stat(Measure::TotalPatentInf, h, 1.0, 0, gu, 0);
                        let tpm = match b.origin {
                            InfectionOrigin::Indigenous => Measure::TotalPatentInfIndigenous,
                            InfectionOrigin::Introduced => Measure::TotalPatentInfIntroduced,
                            InfectionOrigin::Imported => Measure::TotalPatentInfImported,
                        };
                        mon.record_host_stat(tpm, h, 1.0, 0, gu, 0);
                    }
                }
            }

            if cfg.base.report_infections_by_genotype {
                let mut dens_by_g: BTreeMap<u32, f64> = BTreeMap::new();
                for inf in &self.infections {
                    let b = inf.base();
                    *dens_by_g.entry(b.genotype).or_insert(0.0) += b.density;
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
            let log_d = if self.base.total_density == 0.0 {
                0.0
            } else {
                self.base.total_density.ln()
            };
            mon.record_host_stat(Measure::SumlogDens, h, log_d, 0, 0, 0);
            return true;
        }
        false
    }
}
