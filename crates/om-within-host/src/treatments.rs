//! Simple liver/blood-stage clearance treatments (`Treatments.cpp`).

use crate::error::WithinHostError;
use om_core::unit_parse::{DefaultUnit, read_short_duration};
use om_core::{SimClock, SimTime};
use om_schema::common::TriggeredDeployGroup;
use om_schema::health_system::TreatmentOption;
use serde::{Deserialize, Serialize};

/// Parasite stages targeted by simple clearance (`Treatments::Stages`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum ClearStage {
    /// Clears liver-stage (pre-5-day) infections.
    Liver,
    /// Clears blood-stage (`> 5`-day) infections.
    Blood,
    /// Clears both liver- and blood-stage infections.
    Both,
}

impl ClearStage {
    /// Parses `"liver"`, `"blood"`, or `"both"` (`Treatments.cpp::stageFromString`).
    pub fn from_str_name(s: &str) -> Result<Self, WithinHostError> {
        match s {
            "liver" => Ok(Self::Liver),
            "blood" => Ok(Self::Blood),
            "both" => Ok(Self::Both),
            other => Err(WithinHostError::Scenario(format!(
                ".../clearInfections/timesteps: stage must be liver, blood or both, not {other}"
            ))),
        }
    }

    /// True if liver stages are affected.
    #[inline]
    #[must_use]
    pub const fn includes_liver(self) -> bool {
        matches!(self, Self::Liver | Self::Both)
    }

    /// True if blood stages are affected.
    #[inline]
    #[must_use]
    pub const fn includes_blood(self) -> bool {
        matches!(self, Self::Blood | Self::Both)
    }
}

/// Strongly typed index into [`SimpleTreatmentRegistry`] (`OM::WithinHost::TreatmentId`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct TreatmentId(pub usize);

/// Parsed `<treatmentOption>` clearance durations and triggered deployments (`OM::WithinHost::Treatments`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct SimpleTreatment {
    /// Liver-stage clearance duration (`0` = none, `-one_ts` = immediate retroactive, `>= one_ts` = forward).
    pub time_liver: SimTime,
    /// Blood-stage clearance duration (`0` = none, `-one_ts` = immediate retroactive, `>= one_ts` = forward).
    pub time_blood: SimTime,
    /// Triggered `<deploy>` blocks executed alongside this treatment option.
    pub deployments: Vec<TriggeredDeployGroup>,
}

impl SimpleTreatment {
    /// Parses a `<treatmentOption>` element (`Treatments::Treatments`).
    pub fn from_option(opt: &TreatmentOption, clock: &SimClock) -> Result<Self, WithinHostError> {
        let mut time_liver = 0;
        let mut time_blood = 0;
        for ci in &opt.clear_infections {
            let len = read_short_duration(clock, &ci.timesteps, DefaultUnit::Steps)
                .map_err(|e| {
                    WithinHostError::Scenario(format!(".../clearInfections/timesteps: {e}"))
                })?;
            if len < -clock.one_ts() || len == 0 {
                return Err(WithinHostError::Scenario(
                    ".../clearInfections/timesteps: timesteps must be >= 1 or have special value -1"
                        .into(),
                ));
            }
            let stage = ClearStage::from_str_name(&ci.stage)?;
            if stage.includes_liver() {
                if time_liver != 0 {
                    return Err(WithinHostError::Scenario(
                        ".../clearInfections/timesteps: multiple specification of liver stage effect"
                            .into(),
                    ));
                }
                time_liver = len;
            }
            if stage.includes_blood() {
                if time_blood != 0 {
                    return Err(WithinHostError::Scenario(
                        ".../clearInfections/timesteps: multiple specification of blood stage effect"
                            .into(),
                    ));
                }
                time_blood = len;
            }
        }
        Ok(Self {
            time_liver,
            time_blood,
            deployments: opt.deployments.clone(),
        })
    }
}

/// Instance-owned registry replacing `Treatments::treatments` static vector.
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct SimpleTreatmentRegistry {
    treatments: Vec<SimpleTreatment>,
}

impl SimpleTreatmentRegistry {
    /// Creates an empty treatment registry.
    #[must_use]
    pub const fn new() -> Self {
        Self {
            treatments: Vec::new(),
        }
    }

    /// Parses and appends a `TreatmentOption`, returning its [`TreatmentId`].
    pub fn add_option(
        &mut self,
        opt: &TreatmentOption,
        clock: &SimClock,
    ) -> Result<TreatmentId, WithinHostError> {
        let treat = SimpleTreatment::from_option(opt, clock)?;
        let id = TreatmentId(self.treatments.len());
        self.treatments.push(treat);
        Ok(id)
    }

    /// Appends a pre-built `SimpleTreatment`, returning its [`TreatmentId`].
    pub fn push(&mut self, treat: SimpleTreatment) -> TreatmentId {
        let id = TreatmentId(self.treatments.len());
        self.treatments.push(treat);
        id
    }

    /// Selects a treatment by [`TreatmentId`] (`Treatments::select`).
    #[inline]
    #[must_use]
    pub fn select(&self, id: TreatmentId) -> &SimpleTreatment {
        &self.treatments[id.0]
    }
}
