//! Scenario-level `EventSchedulerConfig` compilation (`EventScheduler.cpp`, `ESCaseManagement.cpp`).

use crate::error::{ClinicalError, ComponentResolver};
use crate::tree::CmDecisionTree;
use om_core::{
    AgeGroupInterpolator, ModelOptions, OptionCode, Parameter, Parameters, SIM_NEVER, SimClock,
    SimTime,
};
use om_pkpd::DrugRegistry;
use om_schema::health_system::{ClinicalSpec, HsEventScheduler};
use om_within_host::{DiagnosticRegistry, age_interp_from_schema};
use serde::{Deserialize, Serialize};

/// Scenario-level config for `ClinicalEventScheduler` (`EventScheduler.cpp` + `ESCaseManagement.cpp`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct EventSchedulerConfig {
    pub uncomplicated: CmDecisionTree,
    pub complicated: CmDecisionTree,
    pub max_uc_seeking_memory: SimTime,
    pub uncomplicated_case_duration: SimTime,
    pub complicated_case_duration: SimTime,
    pub extra_days_at_risk: SimTime,
    pub cum_daily_pr_imm_ucts: Vec<f64>,
    pub neg_v: f64,
    pub alpha: f64,
    pub opt_non_malaria_fevers: bool,
    pub nmf_need_antibiotic: Option<AgeGroupInterpolator>,
    pub mf_need_antibiotic: Option<AgeGroupInterpolator>,
    pub severe_nmf_mortality: Option<AgeGroupInterpolator>,
    pub log_odds_ab_base: f64,
    pub log_odds_ab_neg_test: f64,
    pub log_odds_ab_pos_test: f64,
    pub log_odds_ab_need: f64,
    pub log_odds_ab_informal: f64,
    pub one_minus_efficacy_ab: f64,
}

impl EventSchedulerConfig {
    /// Initializes static `ClinicalEventScheduler` parameters and compiles `HSEventScheduler` trees.
    #[allow(clippy::too_many_arguments)]
    pub fn from_schema(
        es: &HsEventScheduler,
        parameters: &Parameters,
        options: &ModelOptions,
        clinical: &ClinicalSpec,
        hs_memory: SimTime,
        clock: &SimClock,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        cfr_curve: &mut AgeGroupInterpolator,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        if clock.one_ts() != 1 {
            return Err(ClinicalError::Scenario(
                "ClinicalEventScheduler is only designed for a 1-day time step.".into(),
            ));
        }
        let alpha = (-parameters.try_get(Parameter::CfrNegLogAlpha)?).exp();
        if !(0.0..=1.0).contains(&alpha) {
            return Err(ClinicalError::Scenario(
                "Clinical outcomes: propDeathsFirstDay should be within range [0,1]".into(),
            ));
        }
        let neg_v = -parameters.try_get(Parameter::CfrScaleFactor)?;
        let opt_non_malaria_fevers = options.get(OptionCode::NonMalariaFevers);

        let (nmf_need_antibiotic, mf_need_antibiotic) = if opt_non_malaria_fevers {
            let nmf_c = clinical.non_malaria_fevers.as_ref().ok_or_else(|| {
                ClinicalError::Scenario("NonMalariaFevers element of model->clinical required".into())
            })?;
            let pr_nmf = nmf_c.pr_need_treatment_nmf.as_ref().ok_or_else(|| {
                ClinicalError::Scenario(
                    "prNeedTreatmentMF and prNeedTreatmentNMF elements required in model->clinical->NonMalariaFevers"
                        .into(),
                )
            })?;
            let pr_mf = nmf_c.pr_need_treatment_mf.as_ref().ok_or_else(|| {
                ClinicalError::Scenario(
                    "prNeedTreatmentMF and prNeedTreatmentNMF elements required in model->clinical->NonMalariaFevers"
                        .into(),
                )
            })?;
            (
                Some(age_interp_from_schema(pr_nmf, clock, "prNeedTreatmentNMF")?),
                Some(age_interp_from_schema(pr_mf, clock, "prNeedTreatmentMF")?),
            )
        } else {
            (None, None)
        };

        let mut cfg = Self {
            uncomplicated: CmDecisionTree::NoTreatment,
            complicated: CmDecisionTree::NoTreatment,
            max_uc_seeking_memory: SIM_NEVER,
            uncomplicated_case_duration: SIM_NEVER,
            complicated_case_duration: SIM_NEVER,
            extra_days_at_risk: SIM_NEVER,
            cum_daily_pr_imm_ucts: Vec::new(),
            neg_v,
            alpha,
            opt_non_malaria_fevers,
            nmf_need_antibiotic,
            mf_need_antibiotic,
            severe_nmf_mortality: None,
            log_odds_ab_base: f64::NAN,
            log_odds_ab_neg_test: f64::NAN,
            log_odds_ab_pos_test: f64::NAN,
            log_odds_ab_need: f64::NAN,
            log_odds_ab_informal: f64::NAN,
            one_minus_efficacy_ab: f64::NAN,
        };
        cfg.set_health_system(es, hs_memory, clock, diags, drugs, cfr_curve, resolve)?;
        Ok(cfg)
    }

    /// Updates trees, durations, CFR scale, and NMF parameters on initial setup or `changeHS`.
    #[allow(clippy::too_many_arguments)]
    pub fn set_health_system(
        &mut self,
        es: &HsEventScheduler,
        hs_memory: SimTime,
        clock: &SimClock,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        cfr_curve: &mut AgeGroupInterpolator,
        resolve: ComponentResolver<'_>,
    ) -> Result<(), ClinicalError> {
        self.uncomplicated = CmDecisionTree::from_schema(
            &es.uncomplicated,
            true,
            hs_memory,
            clock,
            diags,
            drugs,
            resolve,
        )?;
        self.complicated = CmDecisionTree::from_schema(
            &es.complicated,
            false,
            hs_memory,
            clock,
            diags,
            drugs,
            resolve,
        )?;

        let co = &es.clinical_outcomes;
        self.max_uc_seeking_memory = co.max_uc_seeking_memory;
        self.uncomplicated_case_duration = co.uncomplicated_case_duration;
        self.complicated_case_duration = co.complicated_case_duration;
        self.extra_days_at_risk = co.complicated_risk_duration - self.complicated_case_duration;
        if self.uncomplicated_case_duration < 1
            || self.complicated_case_duration < 1
            || self.max_uc_seeking_memory < 0
            || self.extra_days_at_risk + self.complicated_case_duration < 1
            || self.extra_days_at_risk > 0
        {
            return Err(ClinicalError::Scenario(
                "Clinical outcomes: constraints on case/risk/memory duration not met".into(),
            ));
        }

        let mut cum_p = 0.0;
        self.cum_daily_pr_imm_ucts.clear();
        for &p in &co.daily_pr_imm_ucts {
            cum_p += p;
            self.cum_daily_pr_imm_ucts.push(cum_p);
        }
        if !(0.999..=1.001).contains(&cum_p) || self.cum_daily_pr_imm_ucts.is_empty() {
            return Err(ClinicalError::Scenario(
                "Event scheduler: dailyPrImmUCTS seq must add up to 1".into(),
            ));
        }
        if let Some(last) = self.cum_daily_pr_imm_ucts.last_mut() {
            *last = 1.0;
        }
        cfr_curve.scale(self.alpha);

        if self.opt_non_malaria_fevers {
            let nmf = es.non_malaria_fevers.as_ref().ok_or_else(|| {
                ClinicalError::Scenario(
                    "NonMalariaFevers element of healthSystem->EventScheduler required".into(),
                )
            })?;
            let pt = nmf.pr_treatment;
            self.log_odds_ab_base = (pt / (1.0 - pt)).ln();
            self.log_odds_ab_neg_test = nmf.effect_negative_test.ln();
            self.log_odds_ab_pos_test = nmf.effect_positive_test.ln();
            self.log_odds_ab_need = nmf.effect_need.ln();
            self.log_odds_ab_informal = nmf.effect_informal.ln();
            self.one_minus_efficacy_ab = 1.0 - nmf.treatment_efficacy;
            self.severe_nmf_mortality = Some(age_interp_from_schema(&nmf.cfr, clock, "CFR")?);
        }
        Ok(())
    }
}
