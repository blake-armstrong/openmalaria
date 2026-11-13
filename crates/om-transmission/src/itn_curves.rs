//! ITN survival, attacking, and deterrency response curves (`factors::*` in `model/interventions/ITN.cpp`).

use om_schema::interventions_human::{
    ItnDeterrencyMode, ItnEffectLogit, ItnEffectMode, ItnEnteringMode, ItnKillingEffect,
};
use serde::{Deserialize, Serialize};

use crate::error::TransmissionError;

/// Exponential vs logit survival/attacking curve (`factors::SurvivalFactor` in `ITN.cpp`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub enum ItnSurvivalFactor {
    Exponential {
        bf: f64,
        hf: f64,
        pf: f64,
        if_int: f64,
        hole_scaling: f64,
        insecticide_scaling: f64,
        inv_base_survival: f64,
    },
    Logit {
        bf: f64,
        hf: f64,
        pf: f64,
        if_int: f64,
        h_max: f64,
        inv_base_effect: f64,
    },
}

impl ItnSurvivalFactor {
    /// Neutral identity factor (`1.0` survival).
    #[must_use]
    pub const fn identity() -> Self {
        Self::Exponential {
            bf: 0.0,
            hf: 0.0,
            pf: 0.0,
            if_int: 0.0,
            hole_scaling: 0.0,
            insecticide_scaling: 0.0,
            inv_base_survival: 1.0,
        }
    }

    fn from_exp(
        elt: &ItnKillingEffect,
        max_insecticide: f64,
        elt_name: &str,
        is_deterrent: bool,
    ) -> Result<Self, TransmissionError> {
        let (bf, hf, pf, if_int) = (
            elt.base_factor,
            elt.hole_factor,
            elt.insecticide_factor,
            elt.interaction_factor,
        );
        if !(0.0..1.0).contains(&bf) {
            return Err(TransmissionError::Scenario(format!(
                "{elt_name}: expected baseFactor to be in range [0,1)"
            )));
        }
        if !(elt.hole_scaling_factor >= 0.0 && elt.insecticide_scaling_factor >= 0.0) {
            return Err(TransmissionError::Scenario(format!(
                "{elt_name}: expected scaling factors to be non-negative"
            )));
        }
        let pmax = 1.0 - (-max_insecticide * elt.insecticide_scaling_factor).exp();
        if is_deterrent {
            if !(bf + hf >= 0.0 && bf + pf * pmax >= 0.0 && bf + hf + (pf + if_int) * pmax >= 0.0)
            {
                return Err(TransmissionError::Scenario(format!(
                    "{elt_name}: deterrent bounds not met"
                )));
            }
        } else if !(bf + hf <= 1.0
            && hf >= 0.0
            && bf + pf * pmax <= 1.0
            && pf >= 0.0
            && bf + hf + (pf + if_int) * pmax <= 1.0
            && hf + (pf + if_int) * pmax >= 0.0)
        {
            return Err(TransmissionError::Scenario(format!(
                "{elt_name}: survival bounds not met"
            )));
        }
        Ok(Self::Exponential {
            bf,
            hf,
            pf,
            if_int,
            hole_scaling: elt.hole_scaling_factor,
            insecticide_scaling: elt.insecticide_scaling_factor,
            inv_base_survival: 1.0 / (1.0 - bf),
        })
    }

    fn from_logit(
        elt: &ItnEffectLogit,
        hole_index_max: Option<f64>,
        elt_name: &str,
        is_deterrent: bool,
    ) -> Result<Self, TransmissionError> {
        let h_max_raw = hole_index_max.unwrap_or(0.0);
        if h_max_raw == 0.0 {
            return Err(TransmissionError::Scenario(format!(
                "{elt_name}: holeIndexMax required when using logit ITN effect"
            )));
        }
        let h_max = (h_max_raw + 1.0).ln();
        let x = (elt.base_factor + elt.hole_factor * h_max).exp();
        let inv_base_effect = if is_deterrent { (x + 1.0) / x } else { x + 1.0 };
        Ok(Self::Logit {
            bf: elt.base_factor,
            hf: elt.hole_factor,
            pf: elt.insecticide_factor,
            if_int: elt.interaction_factor,
            h_max,
            inv_base_effect,
        })
    }

    pub(crate) fn from_mode(
        mode: &ItnEffectMode,
        max_insecticide: f64,
        hole_index_max: Option<f64>,
        elt_name: &str,
        is_deterrent: bool,
    ) -> Result<Self, TransmissionError> {
        match mode {
            ItnEffectMode::Exponential(e) => {
                Self::from_exp(e, max_insecticide, elt_name, is_deterrent)
            }
            ItnEffectMode::Logit(l) => {
                Self::from_logit(l, hole_index_max, elt_name, is_deterrent)
            }
        }
    }

    /// Relative probability of attacking (`SurvivalFactor::rel_pAtt`).
    #[inline]
    #[must_use]
    pub fn rel_p_att(&self, hole_index: f64, insecticide_content: f64) -> f64 {
        match *self {
            Self::Exponential {
                bf,
                hf,
                pf,
                if_int,
                hole_scaling,
                insecticide_scaling,
                ..
            } => {
                let h = (-hole_index * hole_scaling).exp();
                let p = 1.0 - (-insecticide_content * insecticide_scaling).exp();
                (bf + hf * h + pf * p + if_int * h * p) / bf
            }
            Self::Logit {
                bf,
                hf,
                pf,
                if_int,
                h_max,
                inv_base_effect,
            } => {
                let h = (hole_index + 1.0).ln().min(h_max);
                let p = (insecticide_content + 1.0).ln();
                let x = (bf + hf * h + pf * p + if_int * h * p).exp();
                (x / (x + 1.0)) * inv_base_effect
            }
        }
    }

    /// Survival multiplier (`SurvivalFactor::survivalFactor`).
    #[inline]
    #[must_use]
    pub fn survival_factor(&self, hole_index: f64, insecticide_content: f64) -> f64 {
        match *self {
            Self::Exponential {
                bf,
                hf,
                pf,
                if_int,
                hole_scaling,
                insecticide_scaling,
                inv_base_survival,
            } => {
                let h = (-hole_index * hole_scaling).exp();
                let p = 1.0 - (-insecticide_content * insecticide_scaling).exp();
                let k = bf + hf * h + pf * p + if_int * h * p;
                ((1.0 - k) * inv_base_survival).clamp(0.0, 1.0)
            }
            Self::Logit {
                bf,
                hf,
                pf,
                if_int,
                h_max,
                inv_base_effect,
            } => {
                let h = (hole_index + 1.0).ln().min(h_max);
                let p = (insecticide_content + 1.0).ln();
                let x = (bf + hf * h + pf * p + if_int * h * p).exp();
                (1.0 / (x + 1.0)) * inv_base_effect
            }
        }
    }
}

/// ITN deterrency curve (`factors::RelativeAttractiveness` in `ITN.cpp`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub enum ItnRelativeAttractiveness {
    SingleStage {
        l_hf: f64,
        l_pf: f64,
        l_if: f64,
        hole_scaling: f64,
        insecticide_scaling: f64,
    },
    TwoStage {
        l_pf_entering: f64,
        insecticide_scaling_entering: f64,
        attacking: ItnSurvivalFactor,
    },
    TwoStageLogit {
        ent_base_factor: f64,
        ent_insecticide_factor: f64,
        p_ent0_inv: f64,
        attacking: ItnSurvivalFactor,
    },
}

impl ItnRelativeAttractiveness {
    pub(crate) fn from_spec(
        spec: &ItnDeterrencyMode,
        max_insecticide: f64,
        hole_index_max: Option<f64>,
    ) -> Result<Self, TransmissionError> {
        match spec {
            ItnDeterrencyMode::SingleStage {
                insecticide_factor,
                insecticide_scaling_factor,
                hole_factor,
                interaction_factor,
                hole_scaling_factor,
            } => {
                if !(*hole_scaling_factor >= 0.0 && *insecticide_scaling_factor >= 0.0) {
                    return Err(TransmissionError::Scenario(
                        "ITN deterrency: expected scaling factors to be non-negative".into(),
                    ));
                }
                Ok(Self::SingleStage {
                    l_hf: hole_factor.ln(),
                    l_pf: insecticide_factor.ln(),
                    l_if: interaction_factor.ln(),
                    hole_scaling: *hole_scaling_factor,
                    insecticide_scaling: *insecticide_scaling_factor,
                })
            }
            ItnDeterrencyMode::TwoStage {
                entering,
                attacking,
            } => {
                let att = ItnSurvivalFactor::from_mode(
                    attacking,
                    max_insecticide,
                    hole_index_max,
                    "ITN.twoStageDeterrency.attacking",
                    true,
                )?;
                match *entering {
                    ItnEnteringMode::Exponential {
                        insecticide_factor,
                        insecticide_scaling_factor,
                    } => {
                        if insecticide_factor.is_nan() || insecticide_factor <= 0.0 {
                            return Err(TransmissionError::Scenario(
                                "ITN twoStageDeterrency.entering: insecticideFactor must be positive"
                                    .into(),
                            ));
                        }
                        Ok(Self::TwoStage {
                            l_pf_entering: insecticide_factor.ln(),
                            insecticide_scaling_entering: insecticide_scaling_factor,
                            attacking: att,
                        })
                    }
                    ItnEnteringMode::Logit {
                        base_factor,
                        insecticide_factor,
                    } => {
                        let e = base_factor.exp();
                        Ok(Self::TwoStageLogit {
                            ent_base_factor: base_factor,
                            ent_insecticide_factor: insecticide_factor,
                            p_ent0_inv: (e + 1.0) / e,
                            attacking: att,
                        })
                    }
                }
            }
        }
    }

    #[inline]
    #[must_use]
    pub fn eval(&self, hole_index: f64, insecticide_content: f64) -> f64 {
        match *self {
            Self::SingleStage {
                l_hf,
                l_pf,
                l_if,
                hole_scaling,
                insecticide_scaling,
            } => {
                let h = (-hole_index * hole_scaling).exp();
                let p = 1.0 - (-insecticide_content * insecticide_scaling).exp();
                (l_hf * h + l_pf * p + l_if * h * p).exp()
            }
            Self::TwoStage {
                l_pf_entering,
                insecticide_scaling_entering,
                attacking,
            } => {
                let p = 1.0 - (-insecticide_content * insecticide_scaling_entering).exp();
                let p_ent = (l_pf_entering * p).exp();
                p_ent * attacking.rel_p_att(hole_index, insecticide_content)
            }
            Self::TwoStageLogit {
                ent_base_factor,
                ent_insecticide_factor,
                p_ent0_inv,
                attacking,
            } => {
                let p = (insecticide_content + 1.0).ln();
                let q = (ent_base_factor + ent_insecticide_factor * p).exp();
                let factor = (q / (q + 1.0)) * p_ent0_inv;
                factor * attacking.rel_p_att(hole_index, insecticide_content)
            }
        }
    }
}
