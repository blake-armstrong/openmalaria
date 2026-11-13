//! Treatment, update, morbidity, and survey operations on [`WithinHostState`].

use om_core::{SimClock, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_pkpd::DrugRegistry;
use om_rng::{LocalRng, OmRng, RngCore};

use crate::diagnostics::Diagnostic;
use crate::error::WithinHostError;
use crate::genotypes::GenotypeRegistry;
use crate::model::{WithinHostConfig, WithinHostState};
use crate::pathogenesis::StatePair;
use crate::treatments::ClearStage;
use crate::vaccine_state::{PerHumanVaccine, VaccineRegistry};

impl WithinHostState {
    /// Applies simple liver/blood-stage clearance (`WHInterface::treatSimple`); returns `true` if blood treated.
    #[allow(clippy::too_many_arguments)]
    pub fn treat_simple<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &WithinHostConfig,
        clock: &SimClock,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        time_liver: SimTime,
        time_blood: SimTime,
    ) -> Result<bool, WithinHostError> {
        let (now_or_ts1, latest_ts0) = (clock.now_or_ts1(), clock.latest_ts0());
        match (self, cfg) {
            (Self::Descriptive(m), _) => {
                if time_liver != 0 {
                    if time_liver < 0 {
                        m.clear_infections(ClearStage::Liver, latest_ts0);
                    } else {
                        m.base.treat_expiry_liver =
                            m.base.treat_expiry_liver.max(now_or_ts1 + time_liver);
                    }
                    mon.record_host_event(Measure::NLiverStageTreatments, *host, 1.0, None);
                }
                if time_blood < 0 {
                    m.clear_infections(ClearStage::Blood, latest_ts0);
                } else if time_blood > 0 {
                    m.base.treat_expiry_blood =
                        m.base.treat_expiry_blood.max(now_or_ts1 + time_blood);
                }
                Ok(time_blood != 0)
            }
            (Self::Common(m), _) => {
                if time_liver != 0 {
                    if time_liver < 0 {
                        m.clear_infections(ClearStage::Liver, latest_ts0);
                    } else {
                        m.base.treat_expiry_liver =
                            m.base.treat_expiry_liver.max(now_or_ts1 + time_liver);
                    }
                    mon.record_host_event(Measure::NLiverStageTreatments, *host, 1.0, None);
                }
                if time_blood < 0 {
                    m.clear_infections(ClearStage::Blood, latest_ts0);
                } else if time_blood > 0 {
                    m.base.treat_expiry_blood =
                        m.base.treat_expiry_blood.max(now_or_ts1 + time_blood);
                }
                Ok(time_blood != 0)
            }
            (Self::Vivax(m), WithinHostConfig::Vivax(vcfg)) => {
                m.treat_simple(rng, vcfg, now_or_ts1, mon, host, time_liver, time_blood)
            }
            _ => unreachable!(),
        }
    }

    /// Prescribes a PK/PD drug schedule (`WHInterface::treatPkPd`).
    pub fn treat_pkpd(
        &mut self,
        cfg: &WithinHostConfig,
        drug_registry: &DrugRegistry,
        schedule: usize,
        dosage: usize,
        age_years: f64,
        delay_d: f64,
    ) -> Result<(), WithinHostError> {
        match (self, cfg) {
            (Self::Common(m), WithinHostConfig::Common(ccfg)) => {
                m.treat_pkpd(ccfg, drug_registry, schedule, dosage, age_years, delay_d)
            }
            (Self::Descriptive(_), _) => Err(WithinHostError::Unimplemented(
                "feature not available with the \"descriptive\" within-host model".into(),
            )),
            _ => Err(WithinHostError::Unimplemented(
                "feature not available in Vivax model".into(),
            )),
        }
    }

    /// Optional Primaquine liver-stage clearance (`WHInterface::optionalPqTreatment`).
    pub fn optional_pq_treatment<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &WithinHostConfig,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) {
        if let (Self::Vivax(m), WithinHostConfig::Vivax(vcfg)) = (self, cfg) {
            m.optional_pq_treatment(rng, vcfg, mon, host);
        }
    }

    /// Resets acquired immunity (`WHInterface::clearImmunity`).
    pub fn clear_immunity(&mut self) -> Result<(), WithinHostError> {
        match self {
            Self::Descriptive(m) => {
                m.clear_immunity();
                Ok(())
            }
            Self::Common(m) => {
                m.clear_immunity();
                Ok(())
            }
            Self::Vivax(_) => Err(WithinHostError::Unimplemented(
                "vivax model does not include immune suppression".into(),
            )),
        }
    }

    /// Imports an exogenous infection (`WHInterface::importInfection`).
    pub fn import_infection(
        &mut self,
        rng: &mut LocalRng,
        cfg: &WithinHostConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
    ) -> Result<(), WithinHostError> {
        match (self, cfg) {
            (Self::Descriptive(m), _) => {
                m.import_infection(rng, clock, genotypes);
                Ok(())
            }
            (Self::Common(m), WithinHostConfig::Common(ccfg)) => {
                m.import_infection(rng, ccfg, clock, genotypes);
                Ok(())
            }
            (Self::Vivax(m), WithinHostConfig::Vivax(vcfg)) => m.import_infection(rng, vcfg, clock),
            _ => unreachable!(),
        }
    }

    /// Updates infections for one simulation time step (`WHInterface::update`).
    #[allow(clippy::too_many_arguments)]
    pub fn update(
        &mut self,
        rng: &mut LocalRng,
        cfg: &WithinHostConfig,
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
        match (self, cfg) {
            (Self::Descriptive(m), WithinHostConfig::Descriptive(dcfg)) => m.update(
                rng,
                dcfg,
                clock,
                genotypes,
                vaccine,
                vaccine_registry,
                n_new_infs_i,
                n_new_infs_l,
                genotype_weights_i,
                genotype_weights_l,
                age_in_years,
            ),
            (Self::Common(m), WithinHostConfig::Common(ccfg)) => m.update(
                rng,
                ccfg,
                clock,
                genotypes,
                drug_registry,
                vaccine,
                vaccine_registry,
                n_new_infs_i,
                n_new_infs_l,
                genotype_weights_i,
                genotype_weights_l,
                age_in_years,
            ),
            (Self::Vivax(m), WithinHostConfig::Vivax(vcfg)) => {
                m.update(rng, vcfg, clock, *n_new_infs_i, *n_new_infs_l, age_in_years)
            }
            _ => unreachable!(),
        }
    }

    /// Evaluates morbidity and indirect mortality (`WHInterface::determineMorbidity`).
    pub fn determine_morbidity<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &WithinHostConfig,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        age_years: f64,
        is_doomed: bool,
    ) -> StatePair {
        match (self, cfg) {
            (Self::Descriptive(m), WithinHostConfig::Descriptive(d)) => {
                m.base
                    .determine_morbidity(rng, &d.base, mon, host, age_years, is_doomed)
            }
            (Self::Common(m), WithinHostConfig::Common(c)) => {
                m.base
                    .determine_morbidity(rng, &c.base, mon, host, age_years, is_doomed)
            }
            (Self::Vivax(m), _) => m.determine_morbidity(mon, host),
            _ => unreachable!(),
        }
    }

    /// Survey summarization (`WHInterface::summarize`); returns `true` if patent.
    #[allow(clippy::too_many_arguments)]
    pub fn summarize<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        cfg: &WithinHostConfig,
        clock: &SimClock,
        drug_registry: &DrugRegistry,
        mon_diag: &Diagnostic,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) -> bool {
        match (self, cfg) {
            (Self::Descriptive(m), WithinHostConfig::Descriptive(d)) => {
                m.summarize(rng, d, mon_diag, mon, host)
            }
            (Self::Common(m), WithinHostConfig::Common(c)) => {
                m.summarize(rng, c, drug_registry, mon_diag, mon, host)
            }
            (Self::Vivax(m), _) => m.summarize(clock.latest_ts0(), mon, host),
            _ => unreachable!(),
        }
    }
}
