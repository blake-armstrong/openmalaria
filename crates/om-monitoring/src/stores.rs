//! Survey cell storage types (`ReportVec`, `MeasureStore`, `Condition`)
//! (`model/mon/Monitoring.h`, `model/mon/Monitoring.cpp`).

use serde::{Deserialize, Serialize};

use crate::measures::{Measure, OutMeasure};
pub use crate::state::MonitoringState;

/// Typed flat buffer storing accumulated integer (`i32`) or floating-point (`f64`) survey cells.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub enum ReportVec {
    /// Exact integer counters (`is_double == false`).
    Int(Vec<i32>),
    /// Floating-point sums/expectations (`is_double == true`).
    Double(Vec<f64>),
}

impl ReportVec {
    /// Number of flat cells across all reported surveys.
    #[inline]
    #[must_use]
    pub fn len(&self) -> usize {
        match self {
            Self::Int(v) => v.len(),
            Self::Double(v) => v.len(),
        }
    }

    /// Returns `true` if no cells are allocated.
    #[inline]
    #[must_use]
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// Reads cell `index` as an `f64`.
    #[inline]
    #[must_use]
    pub fn get_f64(&self, index: usize) -> f64 {
        match self {
            Self::Int(v) => f64::from(v[index]),
            Self::Double(v) => v[index],
        }
    }
}

/// Multi-dimensional accumulator for one enabled `OutMeasure` (`OM::mon::internal::MeasureStore`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct MeasureStore {
    pub output: OutMeasure,
    pub n_ages: usize,
    pub n_cohorts: usize,
    pub n_species: usize,
    pub n_genotypes: usize,
    pub n_drugs: usize,
    pub reports: ReportVec,
}

impl MeasureStore {
    /// Cells per single survey (`n_ages * n_cohorts * n_species * n_genotypes * n_drugs`).
    #[inline]
    #[must_use]
    pub const fn size(&self) -> usize {
        self.n_ages * self.n_cohorts * self.n_species * self.n_genotypes * self.n_drugs
    }

    /// Number of age groups emitted to output (`n_ages - 1` when age-stratified, excluding overflow bin `K`).
    #[inline]
    #[must_use]
    pub const fn output_age_groups(&self) -> usize {
        if self.n_ages == 1 { 1 } else { self.n_ages - 1 }
    }

    /// Flat within-survey offset matching `MeasureStore::index` in `Monitoring.cpp`.
    #[inline]
    #[must_use]
    pub const fn index(&self, a: usize, c: usize, sp: usize, g: usize, d: usize) -> usize {
        (d % self.n_drugs)
            + self.n_drugs
                * ((g % self.n_genotypes)
                    + self.n_genotypes
                        * ((sp % self.n_species)
                            + self.n_species
                                * ((c % self.n_cohorts) + self.n_cohorts * (a % self.n_ages))))
    }
}

/// Deployment `<condition>` predicate evaluated at `conclude_survey` (`OM::mon::internal::Condition`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct Condition {
    pub value: bool,
    pub measure: Measure,
    pub min: f64,
    pub max: f64,
}
