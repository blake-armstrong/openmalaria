//! Struct-of-Arrays (SoA) and Array-of-Structs (AoS) vector transmission and `kappa` sweeps
//! (`model/Transmission/VectorModel.cpp:454-494`, `model/Transmission/TransmissionModel.h:261-324`).

use om_core::{SimClock, in_years};
use om_transmission::{PerHostConfig, TransmissionModel};
use om_within_host::{GenotypeRegistry, VaccineKind, VaccineRegistry, WithinHostConfig};

use crate::error::SimError;
use crate::population::Population;

/// Contiguous Struct-of-Arrays (SoA) scratch workspace for SIMD-friendly vector transmission
/// and `kappa` sweeps when compiled with the default `soa` feature.
#[cfg(feature = "soa")]
#[derive(Clone, Debug, Default)]
pub struct SoaTransmissionScratch {
    pub age_years: Vec<f64>,
    pub rel_avail_age: Vec<f64>,
    pub rel_avail_het: Vec<f64>,
    pub p_transmit: Vec<f64>,
    pub prob_trans_i: Vec<f64>,
    pub prob_trans_l: Vec<f64>,
    pub tbv_factor: Vec<f64>,
    pub sum_avail: Vec<f64>,
    pub sigma_df: Vec<f64>,
    pub sigma_dff: Vec<f64>,
    pub sigma_dif_i: Vec<Vec<f64>>,
    pub sigma_dif_l: Vec<Vec<f64>>,
}

/// Fallback zero-sized workspace when `soa` is disabled (`--no-default-features`).
#[cfg(not(feature = "soa"))]
#[derive(Clone, Debug, Default)]
pub struct SoaTransmissionScratch;

impl Population {
    /// Runs `TransmissionModel::vectorUpdate` across the population (`VectorModel.cpp:454-494`).
    #[allow(clippy::too_many_arguments)]
    pub fn vector_update(
        &self,
        clock: &SimClock,
        transmission: &mut TransmissionModel,
        per_host_cfg: &PerHostConfig,
        wh_cfg: &WithinHostConfig,
        genotypes: &GenotypeRegistry,
        vaccine_reg: &VaccineRegistry,
        scratch: &mut SoaTransmissionScratch,
    ) -> Result<(), SimError> {
        let TransmissionModel::Vector(vm) = transmission else {
            return Ok(());
        };
        let n_species = vm.species.len();
        let n_genotypes = genotypes.n();
        let opt_vg = vm.base.opt_vaccine_genotype;
        let ts1 = clock.ts1();

        #[cfg(feature = "soa")]
        {
            let n_hosts = self.humans.len();
            scratch.age_years.resize(n_hosts, 0.0);
            scratch.rel_avail_age.resize(n_hosts, 0.0);
            scratch.prob_trans_i.assign_zero(n_hosts * n_genotypes);
            scratch.prob_trans_l.assign_zero(n_hosts * n_genotypes);
            scratch.tbv_factor.resize(n_hosts * n_genotypes, 1.0);

            for (h_idx, human) in self.humans.iter().enumerate() {
                let ay = in_years(human.age(ts1));
                scratch.age_years[h_idx] = ay;
                scratch.rel_avail_age[h_idx] = if human.per_host.outside_transmission {
                    0.0
                } else {
                    per_host_cfg.relative_availability_age(ay)
                };
                let base = h_idx * n_genotypes;
                human.within_host.prob_transmission_to_mosquito(
                    wh_cfg,
                    clock,
                    genotypes,
                    &mut scratch.prob_trans_i[base..base + n_genotypes],
                    &mut scratch.prob_trans_l[base..base + n_genotypes],
                );
                if opt_vg {
                    for g in 0..n_genotypes {
                        scratch.tbv_factor[base + g] =
                            human.vaccine.get_factor(vaccine_reg, VaccineKind::Tbv, g as u32, ts1);
                    }
                } else {
                    let f0 = human.vaccine.get_factor(vaccine_reg, VaccineKind::Tbv, 0, ts1);
                    scratch.tbv_factor[base..base + n_genotypes].fill(f0);
                }
            }

            scratch.sum_avail.assign_zero(n_species);
            scratch.sigma_df.assign_zero(n_species);
            scratch.sigma_dff.assign_zero(n_species);
            scratch.sigma_dif_i.resize_with(n_species, Vec::new);
            scratch.sigma_dif_l.resize_with(n_species, Vec::new);
            for s in 0..n_species {
                scratch.sigma_dif_i[s].assign_zero(n_genotypes);
                scratch.sigma_dif_l[s].assign_zero(n_genotypes);
            }

            for (h_idx, human) in self.humans.iter().enumerate() {
                let age_fac = scratch.rel_avail_age[h_idx];
                let base = h_idx * n_genotypes;
                for s in 0..n_species {
                    let avail = if age_fac == 0.0 {
                        0.0
                    } else {
                        human.per_host.ento_availability_het_vec_itv(per_host_cfg, clock, s)
                            * age_fac
                    };
                    scratch.sum_avail[s] += avail;
                    let df = avail
                        * human.per_host.prob_mosq_biting(per_host_cfg, clock, s)
                        * human.per_host.prob_mosq_resting(per_host_cfg, clock, s);
                    scratch.sigma_df[s] += df;
                    for g in 0..n_genotypes {
                        let fac = df * scratch.tbv_factor[base + g];
                        scratch.sigma_dif_i[s][g] += fac * scratch.prob_trans_i[base + g];
                        scratch.sigma_dif_l[s][g] += fac * scratch.prob_trans_l[base + g];
                    }
                    scratch.sigma_dff[s] +=
                        df * human.per_host.rel_mosq_fecundity(per_host_cfg, clock, s);
                }
            }

            vm.vector_update_from_aggregates(
                clock,
                n_genotypes,
                &scratch.sum_avail,
                &scratch.sigma_df,
                &mut scratch.sigma_dif_i,
                &mut scratch.sigma_dif_l,
                &scratch.sigma_dff,
            )?;
        }

        #[cfg(not(feature = "soa"))]
        {
            let _ = scratch;
            let mut prob_i = vec![0.0; n_genotypes];
            let mut prob_l = vec![0.0; n_genotypes];
            let mut sum_avail = vec![0.0; n_species];
            let mut sigma_df = vec![0.0; n_species];
            let mut sigma_dff = vec![0.0; n_species];
            let mut sigma_dif_i = vec![vec![0.0; n_genotypes]; n_species];
            let mut sigma_dif_l = vec![vec![0.0; n_genotypes]; n_species];

            for human in &self.humans {
                prob_i.fill(0.0);
                prob_l.fill(0.0);
                human.within_host.prob_transmission_to_mosquito(
                    wh_cfg,
                    clock,
                    genotypes,
                    &mut prob_i,
                    &mut prob_l,
                );
                let age_years = in_years(human.age(ts1));
                for s in 0..n_species {
                    let avail =
                        human
                            .per_host
                            .ento_availability_full(per_host_cfg, clock, s, age_years);
                    sum_avail[s] += avail;
                    let df = avail
                        * human.per_host.prob_mosq_biting(per_host_cfg, clock, s)
                        * human.per_host.prob_mosq_resting(per_host_cfg, clock, s);
                    sigma_df[s] += df;
                    for g in 0..n_genotypes {
                        let tbv = human.vaccine.get_factor(
                            vaccine_reg,
                            VaccineKind::Tbv,
                            if opt_vg { g as u32 } else { 0 },
                            ts1,
                        );
                        sigma_dif_i[s][g] += df * prob_i[g] * tbv;
                        sigma_dif_l[s][g] += df * prob_l[g] * tbv;
                    }
                    sigma_dff[s] += df * human.per_host.rel_mosq_fecundity(per_host_cfg, clock, s);
                }
            }

            vm.vector_update_from_aggregates(
                clock,
                n_genotypes,
                &sum_avail,
                &sigma_df,
                &mut sigma_dif_i,
                &mut sigma_dif_l,
                &sigma_dff,
            )?;
        }

        Ok(())
    }

    /// Runs `TransmissionModel::updateKappa` across the population (`TransmissionModel.h:261-324`).
    #[allow(clippy::too_many_arguments)]
    pub fn update_kappa(
        &self,
        clock: &SimClock,
        transmission: &mut TransmissionModel,
        per_host_cfg: &PerHostConfig,
        wh_cfg: &WithinHostConfig,
        genotypes: &GenotypeRegistry,
        vaccine_reg: &VaccineRegistry,
        scratch: &mut SoaTransmissionScratch,
    ) -> Result<f64, SimError> {
        let n_genotypes = genotypes.n();
        let opt_vg = transmission.base().opt_vaccine_genotype;
        let ts1 = clock.ts1();

        #[cfg(feature = "soa")]
        {
            let n_hosts = self.humans.len();
            scratch.rel_avail_het.resize(n_hosts, 0.0);
            scratch.p_transmit.resize(n_hosts, 0.0);
            let mut prob_i = vec![0.0; n_genotypes];
            let mut prob_l = vec![0.0; n_genotypes];

            for (idx, human) in self.humans.iter().enumerate() {
                let avail = human
                    .per_host
                    .relative_availability_het_age(per_host_cfg, in_years(human.age(ts1)));
                scratch.rel_avail_het[idx] = avail;
                prob_i.fill(0.0);
                prob_l.fill(0.0);
                let p_trans = human.within_host.prob_transmission_to_mosquito(
                    wh_cfg, clock, genotypes, &mut prob_i, &mut prob_l,
                );
                scratch.p_transmit[idx] = if !opt_vg {
                    avail
                        * p_trans
                        * human
                            .vaccine
                            .get_factor(vaccine_reg, VaccineKind::Tbv, 0, ts1)
                } else {
                    let mut sum_g = 0.0;
                    for g in 0..n_genotypes {
                        sum_g += (prob_i[g] + prob_l[g])
                            * human
                                .vaccine
                                .get_factor(vaccine_reg, VaccineKind::Tbv, g as u32, ts1);
                    }
                    sum_g * avail
                };
            }
            Ok(transmission.update_kappa(
                clock,
                scratch
                    .rel_avail_het
                    .iter()
                    .copied()
                    .zip(scratch.p_transmit.iter().copied()),
            )?)
        }

        #[cfg(not(feature = "soa"))]
        {
            let _ = scratch;
            let mut prob_i = vec![0.0; n_genotypes];
            let mut prob_l = vec![0.0; n_genotypes];
            let iter = self.humans.iter().map(|human| {
                let avail = human
                    .per_host
                    .relative_availability_het_age(per_host_cfg, in_years(human.age(ts1)));
                prob_i.fill(0.0);
                prob_l.fill(0.0);
                let p_trans = human.within_host.prob_transmission_to_mosquito(
                    wh_cfg, clock, genotypes, &mut prob_i, &mut prob_l,
                );
                let risk = if !opt_vg {
                    avail
                        * p_trans
                        * human
                            .vaccine
                            .get_factor(vaccine_reg, VaccineKind::Tbv, 0, ts1)
                } else {
                    let mut sum_g = 0.0;
                    for g in 0..n_genotypes {
                        sum_g += (prob_i[g] + prob_l[g])
                            * human
                                .vaccine
                                .get_factor(vaccine_reg, VaccineKind::Tbv, g as u32, ts1);
                    }
                    sum_g * avail
                };
                (avail, risk)
            });
            Ok(transmission.update_kappa(clock, iter)?)
        }
    }
}

#[cfg(feature = "soa")]
trait VecZeroAssign {
    fn assign_zero(&mut self, len: usize);
}

#[cfg(feature = "soa")]
impl VecZeroAssign for Vec<f64> {
    #[inline]
    fn assign_zero(&mut self, len: usize) {
        self.clear();
        self.resize(len, 0.0);
    }
}
