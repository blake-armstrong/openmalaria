//! Unified within-host model enum (`WithinHostConfig`, `WithinHostState`) replacing `WHInterface`.

use std::path::Path;

use om_core::{ModelOptions, OptionCode, Parameters, SimClock, SimTime};
use om_monitoring::{Measure, MonitoringState};
use om_rng::{OmRng, RngCore};
use om_schema::Scenario;
use om_schema::health_system::{HealthSystemVariant, LiverStageDrugSpec};
use serde::{Deserialize, Serialize};

use crate::common_wh::{CommonWhConfig, CommonWithinHost};
use crate::diagnostics::Diagnostic;
use crate::error::WithinHostError;
use crate::falciparum::FalciparumConfig;
use crate::falciparum_models::{DescriptiveWhConfig, DescriptiveWithinHost};
use crate::genotypes::GenotypeRegistry;
use crate::infection::{
    CommonInfectionConfig, DescriptiveConfig, EmpiricalConfig, InfectionOrigin, MolineauxConfig,
    PennyConfig, get_infection_origin,
};
use crate::vivax::WHVivax;
use crate::vivax_config::{VivaxConfig, VivaxHsParams};

/// Unified scenario-level within-host configuration (`WHInterface::init`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum WithinHostConfig {
    Descriptive(Box<DescriptiveWhConfig>),
    Common(Box<CommonWhConfig>),
    Vivax(Box<VivaxConfig>),
}

impl WithinHostConfig {
    /// Initializes the active within-host backend from the scenario (`WHInterface::init`).
    pub fn new(
        parameters: &Parameters,
        options: &ModelOptions,
        clock: &SimClock,
        scenario: &Scenario,
        mon: &MonitoringState,
        resource_dir: Option<&Path>,
    ) -> Result<Self, WithinHostError> {
        if options.get(OptionCode::VivaxSimpleModel) {
            let hs_drug: Option<&LiverStageDrugSpec> = match &scenario.health_system.variant {
                HealthSystemVariant::ImmediateOutcomes(io) => io.liver_stage_drug.as_ref(),
                HealthSystemVariant::DecisionTree5Day(dt) => dt.liver_stage_drug.as_ref(),
                HealthSystemVariant::EventScheduler(_) => None,
            };
            let vcfg = VivaxConfig::new(parameters, options, clock, &scenario.model, hs_drug)?;
            return Ok(Self::Vivax(Box::new(vcfg)));
        }

        let fbase = FalciparumConfig::new(parameters, options, clock, &scenario.model, mon)?;
        let common_inf = if options.get(OptionCode::DummyWithinHostModel) {
            Some(CommonInfectionConfig::Dummy)
        } else if options.get(OptionCode::EmpiricalWithinHostModel) {
            Some(CommonInfectionConfig::Empirical(Box::new(
                EmpiricalConfig::new(resource_dir)?,
            )))
        } else if options.get(OptionCode::MolineauxWithinHostModel) {
            Some(CommonInfectionConfig::Molineaux(MolineauxConfig::new(
                parameters, options,
            )?))
        } else if options.get(OptionCode::PennyWithinHostModel) {
            Some(CommonInfectionConfig::Penny(PennyConfig::new(options)))
        } else {
            None
        };

        if let Some(inf_cfg) = common_inf {
            let ccfg = CommonWhConfig::new(fbase, inf_cfg, options, clock, scenario, mon)?;
            Ok(Self::Common(Box::new(ccfg)))
        } else {
            let dcfg = DescriptiveConfig::new(parameters, options, clock, resource_dir)?;
            let report_patent_infected = mon.is_used(Measure::TotalPatentInf)
                || mon.is_used(Measure::TotalPatentInfImported)
                || mon.is_used(Measure::TotalPatentInfIntroduced)
                || mon.is_used(Measure::TotalPatentInfIndigenous);
            Ok(Self::Descriptive(Box::new(DescriptiveWhConfig {
                base: fbase,
                infection: dcfg,
                opt_vaccine_genotype: options.get(OptionCode::VaccineGenotype),
                report_patent_infected,
            })))
        }
    }

    /// Updates Vivax Primaquine parameters on a `changeHS` intervention (`WHVivax::setHSParameters`).
    pub fn update_vivax_hs(
        &mut self,
        hs_drug: Option<&LiverStageDrugSpec>,
    ) -> Result<(), WithinHostError> {
        if let Self::Vivax(vcfg) = self {
            vcfg.hs = VivaxHsParams::from_spec(hs_drug, Some(vcfg.hs))?;
        }
        Ok(())
    }
}

/// Concrete per-human within-host model state (`WHInterface` replacement).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum WithinHostState {
    Descriptive(DescriptiveWithinHost),
    Common(CommonWithinHost),
    Vivax(WHVivax),
}

impl WithinHostState {
    /// Creates a newborn per-human within-host state (`WHInterface::createWithinHostModel`).
    pub fn new<R: RngCore>(
        rng: &mut OmRng<R>,
        cfg: &WithinHostConfig,
        n_genotypes: usize,
        comorbidity_factor: f64,
    ) -> Result<Self, WithinHostError> {
        match cfg {
            WithinHostConfig::Descriptive(d) => Ok(Self::Descriptive(DescriptiveWithinHost::new(
                rng,
                d,
                n_genotypes,
                comorbidity_factor,
            ))),
            WithinHostConfig::Common(c) => Ok(Self::Common(CommonWithinHost::new(
                rng,
                c,
                n_genotypes,
                comorbidity_factor,
            ))),
            WithinHostConfig::Vivax(v) => {
                Ok(Self::Vivax(WHVivax::new(rng, v, comorbidity_factor)?))
            }
        }
    }

    /// Total asexual parasite density (`0.0` for Vivax; `getTotalDensity_safe`).
    #[inline]
    #[must_use]
    pub fn total_density_safe(&self) -> f64 {
        match self {
            Self::Descriptive(m) => m.base.total_density,
            Self::Common(m) => m.base.total_density,
            Self::Vivax(_) => 0.0,
        }
    }

    /// Cumulative infection count `cumulative_h` (`getCumulative_h`).
    pub fn cumulative_h(&self) -> Result<f64, WithinHostError> {
        match self {
            Self::Descriptive(m) => Ok(m.base.cumulative_h),
            Self::Common(m) => Ok(m.base.cumulative_h),
            Self::Vivax(_) => Err(WithinHostError::Unimplemented(
                "feature not available in Vivax model".into(),
            )),
        }
    }

    /// Cumulative density exposure `cumulative_y` (`getCumulative_Y`).
    pub fn cumulative_y(&self) -> Result<f64, WithinHostError> {
        match self {
            Self::Descriptive(m) => Ok(m.base.cumulative_y),
            Self::Common(m) => Ok(m.base.cumulative_y),
            Self::Vivax(_) => Err(WithinHostError::Unimplemented(
                "feature not available in Vivax model".into(),
            )),
        }
    }

    /// Aggregated host-level [`InfectionOrigin`] (`WHInterface::getInfectionOrigin`).
    #[must_use]
    pub fn infection_origin(&self) -> InfectionOrigin {
        match self {
            Self::Descriptive(m) => get_infection_origin(m.infections.iter().map(|i| i.base.origin)),
            Self::Common(m) => get_infection_origin(m.infections.iter().map(|i| i.base().origin)),
            Self::Vivax(m) => get_infection_origin(m.infections.iter().map(|b| b.origin)),
        }
    }

    /// Evaluates a diagnostic test (`WHInterface::diagnosticResult`).
    pub fn diagnostic_result<R: RngCore>(
        &self,
        rng: &mut OmRng<R>,
        diagnostic: &Diagnostic,
        latest_ts0: SimTime,
    ) -> bool {
        match self {
            Self::Descriptive(m) => m.base.diagnostic_result(rng, diagnostic),
            Self::Common(m) => m.base.diagnostic_result(rng, diagnostic),
            Self::Vivax(m) => m.infections.iter().any(|b| b.is_patent(latest_ts0)),
        }
    }

    /// Infectiousness to mosquitoes (`WHInterface::probTransmissionToMosquito`).
    pub fn prob_transmission_to_mosquito(
        &self,
        cfg: &WithinHostConfig,
        clock: &SimClock,
        genotypes: &GenotypeRegistry,
        prob_i: &mut [f64],
        prob_l: &mut [f64],
    ) -> f64 {
        match (self, cfg) {
            (Self::Descriptive(m), WithinHostConfig::Descriptive(d)) => {
                m.base
                    .prob_transmission_to_mosquito(&d.base, clock, genotypes, prob_i, prob_l)
            }
            (Self::Common(m), WithinHostConfig::Common(c)) => {
                m.base
                    .prob_transmission_to_mosquito(&c.base, clock, genotypes, prob_i, prob_l)
            }
            (Self::Vivax(m), WithinHostConfig::Vivax(v)) => {
                m.prob_transmission_to_mosquito(v, clock.latest_ts0())
            }
            _ => unreachable!(),
        }
    }
}
