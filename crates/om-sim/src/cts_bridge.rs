//! [`ContinuousSource`] adapter evaluating all 31 continuous reporting metrics (`ctsout.txt`)
//! (`model/Population.cpp`, `model/Host/InfectionIncidenceModel.cpp`, `model/Transmission/VectorModel.cpp`).

use om_core::{SIM_NEVER, SimClock, in_years};
use om_monitoring::{CTS_DEMOG_AGE_GROUPS, ContinuousSource, CtsMetric, CtsValue};
use om_transmission::{HumanVectorInterv, PerHostConfig, TransmissionModel, VecStat};
use om_within_host::Diagnostic;

use crate::population::Population;

/// Mutable view into engine state used during Step 1 (`ContinuousReporter::update`).
pub struct EngineCtsSource<'a> {
    pub clock: &'a SimClock,
    pub population: &'a mut Population,
    pub cts_new_infections: &'a mut i64,
    pub transmission: &'a TransmissionModel,
    pub per_host_cfg: &'a PerHostConfig,
    pub mon_diag: &'a Diagnostic,
    pub n_genotypes: usize,
}

impl ContinuousSource for EngineCtsSource<'_> {
    fn eval_metric(&mut self, metric: CtsMetric, out: &mut Vec<CtsValue>) {
        let now = self.clock.now();
        let pop_size = self.population.size;
        let pop_f = pop_size as f64;

        match metric {
            CtsMetric::Hosts => {
                out.push(CtsValue::Int(pop_size as i64));
            }
            CtsMetric::HostDemography => {
                // Reverse scan from youngest (`rbegin`) matching `Population.cpp:157-167`.
                let mut rev_idx = self.population.humans.len();
                let mut cum_count = 0_i64;
                for ubound in CTS_DEMOG_AGE_GROUPS {
                    while rev_idx > 0
                        && in_years(self.population.humans[rev_idx - 1].age(now)) < ubound
                    {
                        cum_count += 1;
                        rev_idx -= 1;
                    }
                    out.push(CtsValue::Int(cum_count));
                }
            }
            CtsMetric::RecentBirths => {
                out.push(CtsValue::Int(self.population.recent_births));
                self.population.reset_recent_births();
            }
            CtsMetric::PatentHosts => {
                let latest_ts0 = self.clock.latest_ts0();
                let mut patent = 0_i64;
                for human in &mut self.population.humans {
                    if human
                        .within_host
                        .diagnostic_result(&mut human.rng, self.mon_diag, latest_ts0)
                    {
                        patent += 1;
                    }
                }
                out.push(CtsValue::Int(patent));
            }
            CtsMetric::ImmunityH => {
                let mut sum = 0.0;
                for human in &self.population.humans {
                    sum += human.within_host.cumulative_h().unwrap_or(f64::NAN);
                }
                out.push(CtsValue::Float(sum / pop_f));
            }
            CtsMetric::ImmunityY => {
                let mut sum = 0.0;
                for human in &self.population.humans {
                    sum += human.within_host.cumulative_y().unwrap_or(f64::NAN);
                }
                out.push(CtsValue::Float(sum / pop_f));
            }
            CtsMetric::MedianImmunityY => {
                let mut list: Vec<f64> = self
                    .population
                    .humans
                    .iter()
                    .map(|h| h.within_host.cumulative_y().unwrap_or(f64::NAN))
                    .collect();
                list.sort_by(f64::total_cmp);
                let val = if list.is_empty() {
                    f64::NAN
                } else if pop_size.is_multiple_of(2) {
                    let i = pop_size / 2;
                    0.5 * (list[i - 1] + list[i])
                } else {
                    list[pop_size / 2]
                };
                out.push(CtsValue::Float(val));
            }
            CtsMetric::HumanAgeAvailability => {
                let mut n_humans = 0_i64;
                let mut avail = 0.0;
                for human in &self.population.humans {
                    if !human.per_host.outside_transmission {
                        n_humans += 1;
                        avail += self
                            .per_host_cfg
                            .relative_availability_age(in_years(human.age(now)));
                    }
                }
                out.push(CtsValue::Float(avail / (n_humans as f64)));
            }
            CtsMetric::ItnCoverage => {
                let n_active = self
                    .population
                    .humans
                    .iter()
                    .filter(|h| {
                        h.per_host.active_components.iter().any(|c| {
                            matches!(c, HumanVectorInterv::Itn(itn) if itn.deploy_time > SIM_NEVER)
                        })
                    })
                    .count();
                out.push(CtsValue::Float((n_active as f64) / pop_f));
            }
            CtsMetric::IrsCoverage => {
                let n_active = self
                    .population
                    .humans
                    .iter()
                    .filter(|h| {
                        h.per_host.active_components.iter().any(|c| {
                            matches!(c, HumanVectorInterv::Irs(irs) if irs.deploy_time > SIM_NEVER)
                        })
                    })
                    .count();
                out.push(CtsValue::Float((n_active as f64) / pop_f));
            }
            CtsMetric::GviCoverage => {
                let n_active = self
                    .population
                    .humans
                    .iter()
                    .filter(|h| {
                        h.per_host.active_components.iter().any(|c| {
                            matches!(c, HumanVectorInterv::Gvi(gvi) if gvi.deploy_time > SIM_NEVER)
                        })
                    })
                    .count();
                out.push(CtsValue::Float((n_active as f64) / pop_f));
            }
            CtsMetric::NewInfections => {
                out.push(CtsValue::Int(*self.cts_new_infections));
                *self.cts_new_infections = 0;
            }
            CtsMetric::InputEir => {
                out.push(CtsValue::Float(self.transmission.base().cts_input_eir(self.clock)));
            }
            CtsMetric::SimulatedEir => {
                out.push(CtsValue::Float(self.transmission.base().cts_simulated_eir()));
            }
            CtsMetric::HumanInfectiousness => {
                out.push(CtsValue::Float(self.transmission.base().cts_kappa(self.clock)));
            }
            CtsMetric::NumTransmittingHumans => {
                out.push(CtsValue::Int(i64::from(
                    self.transmission.base().cts_num_transmitting_humans(),
                )));
            }
            CtsMetric::NV0 => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    for sp in &vm.species {
                        out.push(CtsValue::Float(sp.get_last_n_v0(self.clock)));
                    }
                }
            }
            CtsMetric::PA
            | CtsMetric::PAmu
            | CtsMetric::PA1
            | CtsMetric::PAh
            | CtsMetric::PDf
            | CtsMetric::PDif
            | CtsMetric::NV
            | CtsMetric::OV
            | CtsMetric::SV => {
                let vs = match metric {
                    CtsMetric::PA => VecStat::Pa,
                    CtsMetric::PAmu => VecStat::PaMu,
                    CtsMetric::PA1 => VecStat::Pa1,
                    CtsMetric::PAh => VecStat::Pah,
                    CtsMetric::PDf => VecStat::Pdf,
                    CtsMetric::PDif => VecStat::Pdif,
                    CtsMetric::NV => VecStat::Nv,
                    CtsMetric::OV => VecStat::Ov,
                    CtsMetric::SV => VecStat::Sv,
                    _ => unreachable!(),
                };
                if let TransmissionModel::Vector(vm) = self.transmission {
                    for sp in &vm.species {
                        out.push(CtsValue::Float(sp.get_last_vec_stat(
                            self.clock,
                            self.n_genotypes,
                            vs,
                        )));
                    }
                }
            }
            CtsMetric::Alpha => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    let denom = self.population.humans.len() as f64;
                    for s in 0..vm.species.len() {
                        let total: f64 = self
                            .population
                            .humans
                            .iter()
                            .map(|h| {
                                h.per_host.ento_availability_full(
                                    self.per_host_cfg,
                                    self.clock,
                                    s,
                                    in_years(h.age(now)),
                                )
                            })
                            .sum();
                        out.push(CtsValue::Float(total / denom));
                    }
                }
            }
            CtsMetric::PB => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    let denom = self.population.humans.len() as f64;
                    for s in 0..vm.species.len() {
                        let total: f64 = self
                            .population
                            .humans
                            .iter()
                            .map(|h| h.per_host.prob_mosq_biting(self.per_host_cfg, self.clock, s))
                            .sum();
                        out.push(CtsValue::Float(total / denom));
                    }
                }
            }
            CtsMetric::Pcd => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    let denom = self.population.humans.len() as f64;
                    for s in 0..vm.species.len() {
                        let total: f64 = self
                            .population
                            .humans
                            .iter()
                            .map(|h| {
                                h.per_host
                                    .prob_mosq_resting(self.per_host_cfg, self.clock, s)
                            })
                            .sum();
                        out.push(CtsValue::Float(total / denom));
                    }
                }
            }
            CtsMetric::ResourceAvailability => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    for sp in &vm.species {
                        let val = sp
                            .simple_mpd
                            .as_ref()
                            .map_or(f64::NAN, |mpd| mpd.get_res_availability(self.clock));
                        out.push(CtsValue::Float(val));
                    }
                }
            }
            CtsMetric::ResourceRequirements => {
                if let TransmissionModel::Vector(vm) = self.transmission {
                    for _ in &vm.species {
                        out.push(CtsValue::Float(f64::NAN));
                    }
                }
            }
        }
    }
}
