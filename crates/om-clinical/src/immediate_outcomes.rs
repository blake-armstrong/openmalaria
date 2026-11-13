//! 5-day `ImmediateOutcomesConfig` and `DecisionTree5DayConfig` schema compilation
//! (`ImmediateOutcomes.cpp`, `DecisionTree5Day.cpp`).

use crate::cm_5day::Cm5DayCommonConfig;
use crate::error::{ClinicalError, ComponentResolver};
use crate::tree::CmDecisionTree;
use crate::triggered::ResolvedSimpleTreatment;
use om_core::{ModelOptions, OptionCode, SimClock, SimTime};
use om_pkpd::DrugRegistry;
use om_schema::health_system::{
    HsDecisionTree5Day, HsImmediateOutcomes, TreatmentActions, TreatmentDetails, TreatmentOption,
};
use om_within_host::DiagnosticRegistry;
use serde::{Deserialize, Serialize};

fn acr_by_name(td: &TreatmentDetails, drug: &str) -> Result<f64, ClinicalError> {
    let val = match drug {
        "CQ" => td.cq.unwrap_or(0.0),
        "SP" => td.sp.unwrap_or(0.0),
        "AQ" => td.aq.unwrap_or(0.0),
        "SPAQ" => td.spaq.unwrap_or(0.0),
        "ACT" => td.act.unwrap_or(0.0),
        "QN" => td.qn.unwrap_or(0.0),
        "selfTreatment" => td.self_treatment,
        _ => {
            return Err(ClinicalError::Scenario(
                "healthSystem.drugRegimen: firstLine / secondLine / inpatient has bad value".into(),
            ));
        }
    };
    if !(0.0..=1.0).contains(&val) {
        return Err(ClinicalError::Scenario(format!(
            "healthSystem initialACR/compliance/nonCompliersEffective: {drug} value must be in range [0,1]"
        )));
    }
    Ok(val)
}

fn treatment_opt_by_name<'a>(
    acts: &'a TreatmentActions,
    drug: &str,
) -> Result<&'a TreatmentOption, ClinicalError> {
    let opt = match drug {
        "CQ" => acts.cq.as_ref(),
        "SP" => acts.sp.as_ref(),
        "AQ" => acts.aq.as_ref(),
        "SPAQ" => acts.spaq.as_ref(),
        "ACT" => acts.act.as_ref(),
        "QN" => acts.qn.as_ref(),
        _ => {
            return Err(ClinicalError::Scenario(
                "healthSystem.drugRegimen: firstLine / secondLine / inpatient has bad value".into(),
            ));
        }
    };
    opt.ok_or_else(|| {
        ClinicalError::Scenario(format!(
            "healthSystem.treatmentActions: description required for {drug}"
        ))
    })
}

/// 5-day `<ImmediateOutcomes>` configuration (`OM::Clinical::ImmediateOutcomes`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ImmediateOutcomesConfig {
    pub common: Cm5DayCommonConfig,
    pub cure_rate_uc_official: [f64; 2],
    pub cure_rate_uc_self_treat: [f64; 2],
    pub treatment_uc: [ResolvedSimpleTreatment; 2],
    pub use_diagnostic_uc: bool,
}

impl ImmediateOutcomesConfig {
    /// Compiles an `<ImmediateOutcomes>` specification (`ImmediateOutcomes::setHealthSystem`).
    pub fn from_schema(
        hs: &HsImmediateOutcomes,
        options: &ModelOptions,
        clock: &SimClock,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        if !options.get(OptionCode::VivaxSimpleModel) && hs.liver_stage_drug.is_some() {
            return Err(ClinicalError::Scenario(
                "health-system's liverStageDrug element only supported by vivax".into(),
            ));
        }
        let (access_uc_any, access_uc_self_treat) = Cm5DayCommonConfig::validate_access(
            hs.p_seek_official_care_uncomplicated_1,
            hs.p_seek_official_care_uncomplicated_2,
            hs.p_self_treat_uncomplicated,
            hs.p_seek_official_care_severe,
        )?;
        let (fl, sl, inp) = (
            hs.drug_regimen.first_line.as_str(),
            hs.drug_regimen.second_line.as_str(),
            hs.drug_regimen.inpatient.as_str(),
        );
        let comp_fl = acr_by_name(&hs.compliance, fl)?;
        let comp_sl = acr_by_name(&hs.compliance, sl)?;
        let acr_fl = acr_by_name(&hs.initial_acr, fl)?;
        let acr_sl = acr_by_name(&hs.initial_acr, sl)?;
        let nce_fl = acr_by_name(&hs.non_compliers_effective, fl)?;
        let nce_sl = acr_by_name(&hs.non_compliers_effective, sl)?;
        let comp_self = hs.compliance.self_treatment;
        let acr_self = hs.initial_acr.self_treatment;
        if !(0.0..=1.0).contains(&comp_self) || !(0.0..=1.0).contains(&acr_self) {
            return Err(ClinicalError::Scenario(
                "healthSystem initialACR/compliance/nonCompliersEffective: pSelfTreatment must be in range [0,1]"
                    .into(),
            ));
        }

        let cure_rate_uc_official = [
            comp_fl * acr_fl + (1.0 - comp_fl) * nce_fl,
            comp_sl * acr_sl + (1.0 - comp_sl) * nce_sl,
        ];
        let cure_rate_uc_self_treat = [comp_self * acr_self + (1.0 - comp_self) * nce_fl, 0.0];
        let cure_rate_severe = acr_by_name(&hs.initial_acr, inp)?;

        let t_fl = ResolvedSimpleTreatment::from_option(
            treatment_opt_by_name(&hs.treatment_actions, fl)?,
            clock,
            resolve,
        )?;
        let t_sl = if sl == fl {
            t_fl.clone()
        } else {
            ResolvedSimpleTreatment::from_option(
                treatment_opt_by_name(&hs.treatment_actions, sl)?,
                clock,
                resolve,
            )?
        };
        let treatment_severe = if inp == fl {
            t_fl.clone()
        } else if inp == sl {
            t_sl.clone()
        } else {
            ResolvedSimpleTreatment::from_option(
                treatment_opt_by_name(&hs.treatment_actions, inp)?,
                clock,
                resolve,
            )?
        };

        Ok(Self {
            common: Cm5DayCommonConfig {
                access_uc_any,
                access_uc_self_treat,
                access_severe: hs.p_seek_official_care_severe,
                cure_rate_severe,
                treatment_severe,
                cfr_pf_use_hospital: options.get(OptionCode::CfrPfUseHospital),
            },
            cure_rate_uc_official,
            cure_rate_uc_self_treat,
            treatment_uc: [t_fl, t_sl],
            use_diagnostic_uc: hs.use_diagnostic_uc,
        })
    }
}

/// 5-day `<DecisionTree5Day>` configuration (`OM::Clinical::DecisionTree5Day`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DecisionTree5DayConfig {
    pub common: Cm5DayCommonConfig,
    pub tree_uc_official: CmDecisionTree,
    pub tree_uc_self_treat: CmDecisionTree,
}

impl DecisionTree5DayConfig {
    /// Compiles a `<DecisionTree5Day>` specification (`DecisionTree5Day::setHealthSystem`).
    #[allow(clippy::too_many_arguments)]
    pub fn from_schema(
        hs: &HsDecisionTree5Day,
        options: &ModelOptions,
        hs_memory: SimTime,
        clock: &SimClock,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        if !options.get(OptionCode::VivaxSimpleModel) && hs.liver_stage_drug.is_some() {
            return Err(ClinicalError::Scenario(
                "health-system's liverStageDrug element only supported by vivax".into(),
            ));
        }
        let (access_uc_any, access_uc_self_treat) = Cm5DayCommonConfig::validate_access(
            hs.p_seek_official_care_uncomplicated_1,
            hs.p_seek_official_care_uncomplicated_2,
            hs.p_self_treat_uncomplicated,
            hs.p_seek_official_care_severe,
        )?;
        let tree_uc_official = CmDecisionTree::from_schema(
            &hs.tree_uc_official,
            true,
            hs_memory,
            clock,
            diags,
            drugs,
            resolve,
        )?;
        let tree_uc_self_treat = CmDecisionTree::from_schema(
            &hs.tree_uc_self_treat,
            true,
            hs_memory,
            clock,
            diags,
            drugs,
            resolve,
        )?;
        let treatment_severe =
            ResolvedSimpleTreatment::from_option(&hs.treatment_severe, clock, resolve)?;
        Ok(Self {
            common: Cm5DayCommonConfig {
                access_uc_any,
                access_uc_self_treat,
                access_severe: hs.p_seek_official_care_severe,
                cure_rate_severe: hs.cure_rate_severe,
                treatment_severe,
                cfr_pf_use_hospital: options.get(OptionCode::CfrPfUseHospital),
            },
            tree_uc_official,
            tree_uc_self_treat,
        })
    }
}
