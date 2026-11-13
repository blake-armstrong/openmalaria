//! Per-human *Plasmodium vivax* within-host model (`WHVivax.cpp`).

use crate::error::WithinHostError;
use crate::infection::InfectionOrigin;
use crate::pathogenesis::{PathogenesisState, StatePair};
use crate::vivax_config::{VivaxBrood, VivaxConfig};
use om_core::{SIM_NEVER, SimClock, SimTime};
use om_monitoring::{HostMonCtx, Measure, MonitoringState};
use om_rng::{LocalRng, OmRng, RngCore};
use serde::{Deserialize, Serialize};

/// Per-human *P. vivax* within-host state (`OM::WithinHost::WHVivax`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct WHVivax {
    pub infections: Vec<VivaxBrood>,
    pub no_pq: bool,
    pub morbidity: PathogenesisState,
    pub cum_prim_inf: u32,
    pub treat_expiry_liver: SimTime,
    pub treat_expiry_blood: SimTime,
    pub p_severe: f64,
}

impl WHVivax {
    /// Creates a newborn `WHVivax` host (`WHVivax::WHVivax`).
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &VivaxConfig,
        comorbidity_factor: f64,
    ) -> Result<Self, WithinHostError> {
        if (comorbidity_factor - 1.0).abs() > 0.0 {
            return Err(WithinHostError::Scenario(
                "This vivax model cannot be used with comorbidity heterogeneity".into(),
            ));
        }
        let no_pq = cfg.hs.p_het_no_pq > 0.0 && rng.bernoulli(cfg.hs.p_het_no_pq);
        Ok(Self {
            infections: Vec::new(),
            no_pq,
            morbidity: PathogenesisState::NONE,
            cum_prim_inf: 0,
            treat_expiry_liver: 0,
            treat_expiry_blood: 0,
            p_severe: 0.0,
        })
    }

    /// Infectiousness to mosquitoes (`WHVivax::probTransmissionToMosquito`).
    #[must_use]
    pub fn prob_transmission_to_mosquito(&self, cfg: &VivaxConfig, latest_ts0: SimTime) -> f64 {
        if self.infections.iter().any(|b| b.is_patent(latest_ts0)) {
            cfg.prob_blood_stage_infectious_to_mosq
        } else {
            0.0
        }
    }

    /// Imports one new *P. vivax* brood (`WHVivax::importInfection`).
    pub fn import_infection(
        &mut self,
        rng: &mut LocalRng,
        cfg: &VivaxConfig,
        clock: &SimClock,
    ) -> Result<(), WithinHostError> {
        self.infections
            .push(VivaxBrood::new(rng, cfg, clock, InfectionOrigin::Imported)?);
        Ok(())
    }

    /// Updates broods and clinical morbidity for one time step (`WHVivax::update`).
    pub fn update(
        &mut self,
        rng: &mut LocalRng,
        cfg: &VivaxConfig,
        clock: &SimClock,
        n_new_infs_i: i32,
        n_new_infs_l: i32,
        age_in_years: f64,
    ) -> Result<(), WithinHostError> {
        self.p_severe = 0.0;
        for _ in 0..n_new_infs_i {
            self.infections.push(VivaxBrood::new(
                rng,
                cfg,
                clock,
                InfectionOrigin::Introduced,
            )?);
        }
        for _ in 0..n_new_infs_l {
            self.infections.push(VivaxBrood::new(
                rng,
                cfg,
                clock,
                InfectionOrigin::Indigenous,
            )?);
        }

        self.morbidity = PathogenesisState::NONE;
        let old_cum_inf = self.cum_prim_inf;
        let treat_liver = self.treat_expiry_liver > clock.ts0();
        let treat_blood = self.treat_expiry_blood > clock.ts0();
        let mat_imm_clin = 1.0 - (0.90 * (-2.53 * age_in_years).exp());

        let mut i = 0;
        while i < self.infections.len() {
            if treat_liver {
                self.infections[i].release_dates.clear();
            }
            if treat_blood {
                self.infections[i].blood_stage_clear_date = SIM_NEVER;
            }
            let res = self.infections[i].update(rng, cfg, clock);
            if res.new_primary_bs {
                self.cum_prim_inf += 1;
            }
            if res.new_bs {
                let clinical_event = if res.new_primary_bs {
                    let p = mat_imm_clin
                        * cfg.p_primary_a
                        * (-cfg.p_primary_b * f64::from(old_cum_inf)).exp();
                    let ev = rng.bernoulli(p);
                    self.infections[i].had_event = ev;
                    ev
                } else {
                    let prev_u32 = old_cum_inf.wrapping_sub(1);
                    if res.new_relapse_bs || (res.new_relapseb_bs && !cfg.is_option_b) {
                        let p = mat_imm_clin
                            * cfg.p_relapse_one_a
                            * (-cfg.p_relapse_one_b * f64::from(prev_u32)).exp();
                        let ev = rng.bernoulli(p);
                        self.infections[i].had_relapse = ev;
                        ev
                    } else {
                        let p = mat_imm_clin
                            * cfg.p_relapse_two_a
                            * (-cfg.p_relapse_two_b * f64::from(prev_u32)).exp();
                        let ev = rng.bernoulli(p);
                        if res.new_relapseb_bs {
                            self.infections[i].had_relapse = ev;
                        }
                        ev
                    }
                };

                if clinical_event {
                    self.p_severe += (1.0 - self.p_severe) * cfg.p_event_is_severe;
                    if rng.bernoulli(cfg.p_event_is_severe) {
                        self.morbidity |= PathogenesisState::STATE_SEVERE;
                    } else {
                        self.morbidity |= PathogenesisState::STATE_MALARIA;
                    }
                }
            }

            if res.is_finished {
                self.infections.remove(i);
            } else {
                i += 1;
            }
        }

        if self.morbidity == PathogenesisState::NONE {
            self.morbidity = cfg.pathogenesis.sample_nmf(rng, age_in_years);
        }
        Ok(())
    }

    /// Optional Primaquine liver-stage clearance (`WHVivax::optionalPqTreatment`).
    pub fn optional_pq_treatment<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &VivaxConfig,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) {
        if cfg.hs.p_receive_pq > 0.0
            && (cfg.hs.ignore_no_pq || !self.no_pq)
            && rng.bernoulli(cfg.hs.p_receive_pq)
        {
            if rng.bernoulli(cfg.hs.effectiveness_pq) {
                for brood in &mut self.infections {
                    brood.release_dates.clear();
                }
            }
            mon.record_host_event(Measure::NLiverStageTreatments, *host, 1.0, None);
        }
    }

    /// Simple liver/blood-stage clearance (`WHVivax::treatSimple`).
    #[allow(clippy::too_many_arguments)]
    pub fn treat_simple<R: RngCore>(
        &mut self,
        rng: &mut OmRng<R>,
        cfg: &VivaxConfig,
        now_or_ts1: SimTime,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
        time_liver: SimTime,
        time_blood: SimTime,
    ) -> Result<bool, WithinHostError> {
        if time_liver != 0 {
            if cfg.hs.p_receive_pq > 0.0 {
                return Err(WithinHostError::Scenario(
                    "simple treatment for vivax liver stages is incompatible with case-management pUseUncomplicated"
                        .into(),
                ));
            }
            if (cfg.hs.ignore_no_pq || !self.no_pq)
                && (cfg.hs.effectiveness_pq == 1.0 || rng.bernoulli(cfg.hs.effectiveness_pq))
            {
                if time_liver >= 0 {
                    self.treat_expiry_liver = self.treat_expiry_liver.max(now_or_ts1 + time_liver);
                } else {
                    for brood in &mut self.infections {
                        brood.release_dates.clear();
                    }
                }
            }
            mon.record_host_event(Measure::NLiverStageTreatments, *host, 1.0, None);
        }
        if time_blood != 0 {
            if time_blood < 0 {
                for brood in &mut self.infections {
                    brood.blood_stage_clear_date = SIM_NEVER;
                }
            } else {
                self.treat_expiry_blood = self.treat_expiry_blood.max(now_or_ts1 + time_blood);
            }
            return Ok(true);
        }
        Ok(false)
    }

    /// Survey summarization (`WHVivax::summarize`); returns `true` if patent.
    pub fn summarize(
        &self,
        latest_ts0: SimTime,
        mon: &mut MonitoringState,
        host: &HostMonCtx,
    ) -> bool {
        if self.infections.is_empty() {
            return false;
        }
        let h = *host;
        mon.record_host_stat(Measure::NInfect, h, 1.0, 0, 0, 0);
        mon.record_host_stat(Measure::TotalInfs, h, self.infections.len() as f64, 0, 0, 0);
        let mut patent_host = false;
        for brood in &self.infections {
            if brood.is_patent(latest_ts0) {
                mon.record_host_stat(Measure::TotalPatentInf, h, 1.0, 0, 0, 0);
                patent_host = true;
            }
        }
        if patent_host {
            mon.record_host_stat(Measure::NPatent, h, 1.0, 0, 0, 0);
        }
        patent_host
    }

    /// Reports `expectedSevere` and returns stored morbidity (`WHVivax::determineMorbidity`).
    pub fn determine_morbidity(&self, mon: &mut MonitoringState, host: &HostMonCtx) -> StatePair {
        mon.record_host_stat(Measure::ExpectedSevere, *host, self.p_severe, 0, 0, 0);
        StatePair {
            state: self.morbidity,
            indirect_mortality: false,
        }
    }
}
