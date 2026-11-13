//! Recursive clinical/intervention `CmDecisionTree` schema compilation (`CMDecisionTree.cpp`).

use crate::error::{ClinicalError, ComponentResolver};
use crate::triggered::resolve_and_sort_components;
use om_core::unit_parse::{DefaultUnit, read_short_duration};
use om_core::{SimClock, SimTime};
use om_monitoring::ComponentId;
use om_pkpd::DrugRegistry;
use om_schema::decision_tree::{DecisionTree, DecisionTreeNode};
use om_within_host::{Diagnostic, DiagnosticRegistry};
use serde::{Deserialize, Serialize};

/// Output returned by [`CmDecisionTree::exec`] (`OM::Clinical::CMDTOut`).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct CmDtOut {
    pub treated: bool,
    pub screened: bool,
}

/// Resolved PK/PD prescription inside `CMDTTreatPKPD` (`TreatInfo`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct PkPdTreatInfo {
    pub schedule: usize,
    pub dosage: usize,
    pub delay_h: f64,
}

/// Compiled case-management / intervention decision tree (`OM::Clinical::CMDecisionTree`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum CmDecisionTree {
    Multiple(Vec<CmDecisionTree>),
    CaseType {
        first_line: Box<CmDecisionTree>,
        second_line: Box<CmDecisionTree>,
    },
    InfectionOrigin {
        imported: Box<CmDecisionTree>,
        introduced: Box<CmDecisionTree>,
        indigenous: Box<CmDecisionTree>,
    },
    Diagnostic {
        diagnostic: Diagnostic,
        positive: Box<CmDecisionTree>,
        negative: Box<CmDecisionTree>,
    },
    Uncomplicated {
        memory: SimTime,
        positive: Box<CmDecisionTree>,
        negative: Box<CmDecisionTree>,
    },
    Severe {
        positive: Box<CmDecisionTree>,
        negative: Box<CmDecisionTree>,
    },
    Cohort {
        component: ComponentId,
        positive: Box<CmDecisionTree>,
        negative: Box<CmDecisionTree>,
    },
    Random {
        branches: Vec<(f64, CmDecisionTree)>,
    },
    Age {
        branches: Vec<(f64, CmDecisionTree)>,
    },
    NoTreatment,
    TreatFailure,
    Report(Vec<i32>),
    TreatPkPd(Vec<PkPdTreatInfo>),
    TreatSimple(Vec<(SimTime, SimTime)>),
    Deploy(Vec<ComponentId>),
}

impl CmDecisionTree {
    /// Compiles a schema [`DecisionTree`] (`CMDecisionTree::create` in `CMDecisionTree.cpp:641`).
    #[allow(clippy::too_many_arguments)]
    pub fn from_schema(
        tree: &DecisionTree,
        is_uc: bool,
        hs_memory: SimTime,
        clock: &SimClock,
        diagnostics: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        if tree.items.is_empty() {
            return Err(ClinicalError::Scenario("unterminated decision tree".into()));
        }
        if tree.items.iter().all(|n| matches!(n, DecisionTreeNode::Report { .. })) {
            let ids = tree
                .items
                .iter()
                .filter_map(|n| match n {
                    DecisionTreeNode::Report { output_number, .. } => Some(*output_number),
                    _ => None,
                })
                .collect();
            return Ok(Self::Report(ids));
        }
        if tree.items.iter().all(|n| matches!(n, DecisionTreeNode::TreatPkPd { .. })) {
            return Self::compile_pkpd(&tree.items, drugs);
        }
        if tree.items.iter().all(|n| matches!(n, DecisionTreeNode::TreatSimple { .. })) {
            return Self::compile_simple(&tree.items, clock);
        }
        if tree.items.iter().all(|n| matches!(n, DecisionTreeNode::Deploy { .. })) {
            let names = tree.items.iter().filter_map(|n| match n {
                DecisionTreeNode::Deploy { component } => Some(component.as_str()),
                _ => None,
            });
            return Ok(Self::Deploy(resolve_and_sort_components(names, resolve)?));
        }
        Self::from_node(&tree.items[0], is_uc, hs_memory, clock, diagnostics, drugs, resolve)
    }

    #[allow(clippy::too_many_arguments)]
    fn from_node(
        node: &DecisionTreeNode,
        is_uc: bool,
        hs_memory: SimTime,
        clock: &SimClock,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        resolve: ComponentResolver<'_>,
    ) -> Result<Self, ClinicalError> {
        match node {
            DecisionTreeNode::Multiple { children, .. } => {
                // Replicates XSD tag-order grouping in CMDTMultiple::create (CMDecisionTree.cpp:668-704)
                let mut out = Vec::new();
                for tag_rank in 0..8u8 {
                    for ch in children {
                        let m = matches!(
                            (tag_rank, ch),
                            (0, DecisionTreeNode::CaseType { .. })
                                | (1, DecisionTreeNode::InfectionOrigin { .. })
                                | (2, DecisionTreeNode::Diagnostic { .. })
                                | (3, DecisionTreeNode::Uncomplicated { .. })
                                | (4, DecisionTreeNode::Severe { .. })
                                | (5, DecisionTreeNode::Random { .. })
                                | (6, DecisionTreeNode::Age { .. })
                                | (7, DecisionTreeNode::Cohort { .. })
                        );
                        if m {
                            out.push(Self::from_node(ch, is_uc, hs_memory, clock, diags, drugs, resolve)?);
                        }
                    }
                }
                if children.iter().any(|c| matches!(c, DecisionTreeNode::TreatPkPd { .. })) {
                    out.push(Self::compile_pkpd(children, drugs)?);
                }
                if children.iter().any(|c| matches!(c, DecisionTreeNode::TreatSimple { .. })) {
                    out.push(Self::compile_simple(children, clock)?);
                }
                let reports: Vec<i32> = children
                    .iter()
                    .filter_map(|c| match c {
                        DecisionTreeNode::Report { output_number, .. } => Some(*output_number),
                        _ => None,
                    })
                    .collect();
                if !reports.is_empty() {
                    out.push(Self::Report(reports));
                }
                let deploys: Vec<&str> = children
                    .iter()
                    .filter_map(|c| match c {
                        DecisionTreeNode::Deploy { component } => Some(component.as_str()),
                        _ => None,
                    })
                    .collect();
                if !deploys.is_empty() {
                    out.push(Self::Deploy(resolve_and_sort_components(deploys, resolve)?));
                }
                Ok(Self::Multiple(out))
            }
            DecisionTreeNode::CaseType { first_line, second_line, .. } => {
                if !is_uc {
                    return Err(ClinicalError::Scenario(
                        "decision tree: caseType can only be used for uncomplicated cases".into(),
                    ));
                }
                Ok(Self::CaseType {
                    first_line: Box::new(Self::from_schema(first_line, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                    second_line: Box::new(Self::from_schema(second_line, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                })
            }
            DecisionTreeNode::InfectionOrigin { imported, introduced, indigenous, .. } => Ok(Self::InfectionOrigin {
                imported: Box::new(Self::from_schema(imported, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                introduced: Box::new(Self::from_schema(introduced, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                indigenous: Box::new(Self::from_schema(indigenous, is_uc, hs_memory, clock, diags, drugs, resolve)?),
            }),
            DecisionTreeNode::Diagnostic { diagnostic, positive, negative, .. } => Ok(Self::Diagnostic {
                diagnostic: *diags.get(diagnostic)?,
                positive: Box::new(Self::from_schema(positive, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                negative: Box::new(Self::from_schema(negative, is_uc, hs_memory, clock, diags, drugs, resolve)?),
            }),
            DecisionTreeNode::Uncomplicated { memory, positive, negative, .. } => {
                let mem = read_short_duration(clock, memory, DefaultUnit::Steps)?;
                if mem > hs_memory {
                    return Err(ClinicalError::Scenario(
                        "<uncomplicated> memory parameter must be less than or equal to the healthsystem memory (hsmemory parameter)".into(),
                    ));
                }
                Ok(Self::Uncomplicated {
                    memory: mem,
                    positive: Box::new(Self::from_schema(positive, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                    negative: Box::new(Self::from_schema(negative, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                })
            }
            DecisionTreeNode::Severe { positive, negative, .. } => Ok(Self::Severe {
                positive: Box::new(Self::from_schema(positive, true, hs_memory, clock, diags, drugs, resolve)?),
                negative: Box::new(Self::from_schema(negative, true, hs_memory, clock, diags, drugs, resolve)?),
            }),
            DecisionTreeNode::Cohort { component, positive, negative, .. } => {
                let (cid, _) = resolve(component)?;
                Ok(Self::Cohort {
                    component: cid,
                    positive: Box::new(Self::from_schema(positive, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                    negative: Box::new(Self::from_schema(negative, is_uc, hs_memory, clock, diags, drugs, resolve)?),
                })
            }
            DecisionTreeNode::Random { outcomes, .. } => {
                let mut cum_p = 0.0;
                let mut branches = Vec::with_capacity(outcomes.len());
                for o in outcomes {
                    cum_p += o.p;
                    branches.push((cum_p, Self::from_schema(&o.tree, is_uc, hs_memory, clock, diags, drugs, resolve)?));
                }
                if !(1.0..=1.001).contains(&cum_p) {
                    return Err(ClinicalError::Scenario(format!(
                        "decision tree (random node): expected probability sum to be 1.0 but found {cum_p}"
                    )));
                }
                Ok(Self::Random { branches })
            }
            DecisionTreeNode::Age { branches: raw_b, .. } => {
                let mut branches = Vec::with_capacity(raw_b.len());
                let mut last_age = f64::NAN;
                let mut last_tree: Option<CmDecisionTree> = None;
                for b in raw_b {
                    if last_age.is_nan() {
                        if b.lb != 0.0 {
                            return Err(ClinicalError::Scenario(
                                "decision tree age switch must have first lower bound equal 0".into(),
                            ));
                        }
                    } else {
                        if b.lb <= last_age {
                            return Err(ClinicalError::Scenario(
                                "decision tree age switch must list age groups in increasing order".into(),
                            ));
                        }
                        if let Some(prev) = last_tree.take() {
                            branches.push((b.lb, prev));
                        }
                    }
                    last_tree = Some(Self::from_schema(&b.tree, is_uc, hs_memory, clock, diags, drugs, resolve)?);
                    last_age = b.lb;
                }
                let tail = last_tree.ok_or_else(|| ClinicalError::Scenario("empty age switch".into()))?;
                branches.push((f64::INFINITY, tail));
                Ok(Self::Age { branches })
            }
            DecisionTreeNode::NoTreatment { .. } => Ok(Self::NoTreatment),
            DecisionTreeNode::TreatFailure { .. } => Ok(Self::TreatFailure),
            DecisionTreeNode::Report { output_number, .. } => Ok(Self::Report(vec![*output_number])),
            DecisionTreeNode::TreatPkPd { .. } => Self::compile_pkpd(std::slice::from_ref(node), drugs),
            DecisionTreeNode::TreatSimple { .. } => Self::compile_simple(std::slice::from_ref(node), clock),
            DecisionTreeNode::Deploy { component } => {
                Ok(Self::Deploy(resolve_and_sort_components([component.as_str()], resolve)?))
            }
        }
    }

    fn compile_pkpd(nodes: &[DecisionTreeNode], drugs: &DrugRegistry) -> Result<Self, ClinicalError> {
        let mut out = Vec::new();
        for n in nodes {
            if let DecisionTreeNode::TreatPkPd { schedule, dosage, delay_h } = n {
                out.push(PkPdTreatInfo {
                    schedule: drugs.find_schedule(schedule)?,
                    dosage: drugs.find_dosages(dosage)?,
                    delay_h: *delay_h,
                });
            }
        }
        Ok(Self::TreatPkPd(out))
    }

    fn compile_simple(nodes: &[DecisionTreeNode], clock: &SimClock) -> Result<Self, ClinicalError> {
        let mut out = Vec::new();
        let neg1 = -clock.one_ts();
        for n in nodes {
            if let DecisionTreeNode::TreatSimple { duration_liver, duration_blood } = n {
                let dl = read_short_duration(clock, duration_liver, DefaultUnit::None)
                    .map_err(|e| ClinicalError::Scenario(format!("treatSimple: {e}")))?;
                let db = read_short_duration(clock, duration_blood, DefaultUnit::None)
                    .map_err(|e| ClinicalError::Scenario(format!("treatSimple: {e}")))?;
                if dl < neg1 || db < neg1 {
                    return Err(ClinicalError::Scenario(
                        "treatSimple: cannot have durationBlood or durationLiver less than -1".into(),
                    ));
                }
                out.push((dl, db));
            }
        }
        Ok(Self::TreatSimple(out))
    }
}
