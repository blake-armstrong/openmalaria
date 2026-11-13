//! Complete 89-entry `OutMeasures` table, dimension flags, and condition validity rules
//! (`model/mon/OutMeasures.h`).

use serde::{Deserialize, Serialize};

/// Categorisation dimension bitflags for survey `OutMeasure`s (`OM::mon::Dim`).
pub mod dim {
    /// Single scalar per survey (no breakdown).
    pub const NONE: u8 = 0;
    /// Breakdown by `<monitoring><ageGroup>` bracket.
    pub const AGE: u8 = 1 << 0;
    /// Breakdown by `<monitoring><cohorts>` bitmask combination.
    pub const COHORT: u8 = 1 << 1;
    /// Breakdown by `<entomology><vector><anopheles>` species.
    pub const SPECIES: u8 = 1 << 2;
    /// Breakdown by `<parasiteGenetics>` genotype index.
    pub const GENOTYPE: u8 = 1 << 3;
    /// Breakdown by `<pharmacology><drugs><drug>` index.
    pub const DRUG: u8 = 1 << 4;
}

/// All 90 monitoring measures in exact `OutMeasures.h::defs[]` index order (`0..90`).
#[repr(u16)]
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum Measure {
    NHost = 0,
    NInfect = 1,
    NInfectImported = 2,
    NInfectIntroduced = 3,
    NInfectIndigenous = 4,
    NExpectd = 5,
    NPatent = 6,
    NPatentImported = 7,
    NPatentIntroduced = 8,
    NPatentIndigenous = 9,
    SumLogPyrogenThres = 10,
    SumlogDens = 11,
    TotalInfs = 12,
    TotalInfsImported = 13,
    TotalInfsIntroduced = 14,
    TotalInfsIndigenous = 15,
    NTransmit = 16,
    TotalPatentInf = 17,
    TotalPatentInfImported = 18,
    TotalPatentInfIntroduced = 19,
    TotalPatentInfIndigenous = 20,
    SumPyrogenThresh = 21,
    NTreatments1 = 22,
    NTreatments2 = 23,
    NTreatments3 = 24,
    NUncomp = 25,
    NUncompImported = 26,
    NUncompIntroduced = 27,
    NUncompIndigenous = 28,
    NSevere = 29,
    NSeq = 30,
    NHospitalDeaths = 31,
    NIndDeaths = 32,
    NDirDeaths = 33,
    NEpiVaccinations = 34,
    AllCauseImr = 35,
    NMassVaccinations = 36,
    NHospitalRecovs = 37,
    NHospitalSeqs = 38,
    AnnAvgK = 39,
    NNmFever = 40,
    InnoculationsPerAgeGroup = 41,
    VectorNv0 = 42,
    VectorNv = 43,
    VectorOv = 44,
    VectorSv = 45,
    InputEir = 46,
    SimulatedEir = 47,
    SimulatedEirIntroduced = 48,
    SimulatedEirIndigenous = 49,
    ClinicalFirstDayDeaths = 50,
    ClinicalHospitalFirstDayDeaths = 51,
    NNewInfections = 52,
    NNewInfectionsImported = 53,
    NNewInfectionsIntroduced = 54,
    NNewInfectionsIndigenous = 55,
    NMassItns = 56,
    NEpiItns = 57,
    NMassIrs = 58,
    NMdas = 59,
    NNmfDeaths = 60,
    NMassScreenings = 61,
    NMassGvi = 62,
    NCtsIrs = 63,
    NCtsGvi = 64,
    NCtsMda = 65,
    NCtsScreenings = 66,
    NSubPopRemovalTooOld = 67,
    NSubPopRemovalFirstEvent = 68,
    NLiverStageTreatments = 69,
    NTreatDiagnostics = 70,
    NMassRecruitOnly = 71,
    NCtsRecruitOnly = 72,
    NTreatDeployments = 73,
    SumAge = 74,
    NInfectByGenotype = 75,
    NPatentByGenotype = 76,
    LogDensByGenotype = 77,
    NHostDrugConcNonZero = 78,
    SumLogDrugConcNonZero = 79,
    ExpectedDirectDeaths = 80,
    ExpectedHospitalDeaths = 81,
    ExpectedIndirectDeaths = 82,
    ExpectedSequelae = 83,
    ExpectedSevere = 84,
    InnoculationsPerVector = 85,
    NCmdtReport = 86,
    NSevereWithoutComorbidities = 87,
    ExpectedSevereWithoutComorbidities = 88,
    NNmfTreatments = 89,
}

impl Measure {
    /// Total number of `Measure` variants (`90`).
    pub const COUNT: usize = 90;

    /// Returns the index (`0..90`) of this measure.
    #[inline]
    #[must_use]
    pub const fn idx(self) -> usize {
        self as usize
    }

    /// Returns the canonical `OutMeasure` metadata entry for this measure.
    #[inline]
    #[must_use]
    pub const fn def(self) -> OutMeasure {
        MEASURE_DEFS[self as usize]
    }
}

/// Static & runtime metadata for a survey measure (`OM::mon::OutMeasure`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct OutMeasure {
    /// XML `<option name="..."/>` identifier (skipped in checkpoint serialization).
    #[serde(skip)]
    pub name: &'static str,
    /// Integer measure ID written in column 3 of `output.txt`/`output.bin` (`-1` if internal).
    pub out_id: i32,
    /// `true` if stored/written as `f64`, `false` if stored/written as `i32`.
    pub is_double: bool,
    /// Active categorisation bitmask (`dim::*`).
    pub dims: u8,
    /// Resolved `Measure` enum discriminant.
    pub measure: Measure,
}

const fn m(name: &'static str, out_id: i32, is_double: bool, dims: u8, measure: Measure) -> OutMeasure {
    OutMeasure { name, out_id, is_double, dims, measure }
}

const AC: u8 = dim::AGE | dim::COHORT;
const ACG: u8 = dim::AGE | dim::COHORT | dim::GENOTYPE;
const ACD: u8 = dim::AGE | dim::COHORT | dim::DRUG;
const SG: u8 = dim::SPECIES | dim::GENOTYPE;

/// Canonical 89-entry measure table matching `model/mon/OutMeasures.h::defs[]`.
pub const MEASURE_DEFS: [OutMeasure; Measure::COUNT] = [
    m("nHost", 0, false, AC, Measure::NHost),
    m("nInfect", 1, false, AC, Measure::NInfect),
    m("nInfect_Imported", 1001, false, AC, Measure::NInfectImported),
    m("nInfect_Introduced", 2001, false, AC, Measure::NInfectIntroduced),
    m("nInfect_Indigenous", 3001, false, AC, Measure::NInfectIndigenous),
    m("nExpectd", 2, true, AC, Measure::NExpectd),
    m("nPatent", 3, false, AC, Measure::NPatent),
    m("nPatent_Imported", 1003, false, AC, Measure::NPatentImported),
    m("nPatent_Introduced", 2003, false, AC, Measure::NPatentIntroduced),
    m("nPatent_Indigenous", 3003, false, AC, Measure::NPatentIndigenous),
    m("sumLogPyrogenThres", 4, true, AC, Measure::SumLogPyrogenThres),
    m("sumlogDens", 5, true, AC, Measure::SumlogDens),
    m("totalInfs", 6, false, ACG, Measure::TotalInfs),
    m("totalInfs_Imported", 1006, false, ACG, Measure::TotalInfsImported),
    m("totalInfs_Introduced", 2006, false, ACG, Measure::TotalInfsIntroduced),
    m("totalInfs_Indigenous", 3006, false, ACG, Measure::TotalInfsIndigenous),
    m("nTransmit", 7, true, dim::NONE, Measure::NTransmit),
    m("totalPatentInf", 8, false, ACG, Measure::TotalPatentInf),
    m("totalPatentInf_Imported", 1008, false, ACG, Measure::TotalPatentInfImported),
    m("totalPatentInf_Introduced", 2008, false, ACG, Measure::TotalPatentInfIntroduced),
    m("totalPatentInf_Indigenous", 3008, false, ACG, Measure::TotalPatentInfIndigenous),
    m("sumPyrogenThresh", 10, true, AC, Measure::SumPyrogenThresh),
    m("nTreatments1", 11, false, AC, Measure::NTreatments1),
    m("nTreatments2", 12, false, AC, Measure::NTreatments2),
    m("nTreatments3", 13, false, AC, Measure::NTreatments3),
    m("nUncomp", 14, false, AC, Measure::NUncomp),
    m("nUncomp_Imported", 1014, false, AC, Measure::NUncompImported),
    m("nUncomp_Introduced", 2014, false, AC, Measure::NUncompIntroduced),
    m("nUncomp_Indigenous", 3014, false, AC, Measure::NUncompIndigenous),
    m("nSevere", 15, false, AC, Measure::NSevere),
    m("nSeq", 16, false, AC, Measure::NSeq),
    m("nHospitalDeaths", 17, false, AC, Measure::NHospitalDeaths),
    m("nIndDeaths", 18, false, AC, Measure::NIndDeaths),
    m("nDirDeaths", 19, false, AC, Measure::NDirDeaths),
    m("nEPIVaccinations", 20, false, AC, Measure::NEpiVaccinations),
    m("allCauseIMR", 21, true, dim::NONE, Measure::AllCauseImr),
    m("nMassVaccinations", 22, false, AC, Measure::NMassVaccinations),
    m("nHospitalRecovs", 23, false, AC, Measure::NHospitalRecovs),
    m("nHospitalSeqs", 24, false, AC, Measure::NHospitalSeqs),
    m("annAvgK", 26, true, dim::NONE, Measure::AnnAvgK),
    m("nNMFever", 27, false, AC, Measure::NNmFever),
    m("innoculationsPerAgeGroup", 30, true, ACG, Measure::InnoculationsPerAgeGroup),
    m("Vector_Nv0", 31, true, dim::SPECIES, Measure::VectorNv0),
    m("Vector_Nv", 32, true, dim::SPECIES, Measure::VectorNv),
    m("Vector_Ov", 33, true, SG, Measure::VectorOv),
    m("Vector_Sv", 34, true, SG, Measure::VectorSv),
    m("inputEIR", 35, true, dim::NONE, Measure::InputEir),
    m("simulatedEIR", 36, true, dim::NONE, Measure::SimulatedEir),
    m("simulatedEIR_Introduced", 2036, true, dim::NONE, Measure::SimulatedEirIntroduced),
    m("simulatedEIR_Indigenous", 3036, true, dim::NONE, Measure::SimulatedEirIndigenous),
    m("Clinical_FirstDayDeaths", 41, false, AC, Measure::ClinicalFirstDayDeaths),
    m("Clinical_HospitalFirstDayDeaths", 42, false, AC, Measure::ClinicalHospitalFirstDayDeaths),
    m("nNewInfections", 43, false, AC, Measure::NNewInfections),
    m("nNewInfections_Imported", 1043, false, AC, Measure::NNewInfectionsImported),
    m("nNewInfections_Introduced", 2043, false, AC, Measure::NNewInfectionsIntroduced),
    m("nNewInfections_Indigenous", 3043, false, AC, Measure::NNewInfectionsIndigenous),
    m("nMassITNs", 44, false, AC, Measure::NMassItns),
    m("nEPI_ITNs", 45, false, AC, Measure::NEpiItns),
    m("nMassIRS", 46, false, AC, Measure::NMassIrs),
    m("nMDAs", 52, false, AC, Measure::NMdas),
    m("nNmfDeaths", 53, false, AC, Measure::NNmfDeaths),
    m("nMassScreenings", 55, false, AC, Measure::NMassScreenings),
    m("nMassGVI", 56, false, AC, Measure::NMassGvi),
    m("nCtsIRS", 57, false, AC, Measure::NCtsIrs),
    m("nCtsGVI", 58, false, AC, Measure::NCtsGvi),
    m("nCtsMDA", 59, false, AC, Measure::NCtsMda),
    m("nCtsScreenings", 60, false, AC, Measure::NCtsScreenings),
    m("nSubPopRemovalTooOld", 61, false, AC, Measure::NSubPopRemovalTooOld),
    m("nSubPopRemovalFirstEvent", 62, false, AC, Measure::NSubPopRemovalFirstEvent),
    m("nLiverStageTreatments", 63, false, AC, Measure::NLiverStageTreatments),
    m("nTreatDiagnostics", 64, false, AC, Measure::NTreatDiagnostics),
    m("nMassRecruitOnly", 65, false, AC, Measure::NMassRecruitOnly),
    m("nCtsRecruitOnly", 66, false, AC, Measure::NCtsRecruitOnly),
    m("nTreatDeployments", 67, false, AC, Measure::NTreatDeployments),
    m("sumAge", 68, true, AC, Measure::SumAge),
    m("nInfectByGenotype", 69, false, ACG, Measure::NInfectByGenotype),
    m("nPatentByGenotype", 70, false, ACG, Measure::NPatentByGenotype),
    m("logDensByGenotype", 71, true, ACG, Measure::LogDensByGenotype),
    m("nHostDrugConcNonZero", 72, false, ACD, Measure::NHostDrugConcNonZero),
    m("sumLogDrugConcNonZero", 73, true, ACD, Measure::SumLogDrugConcNonZero),
    m("expectedDirectDeaths", 74, true, AC, Measure::ExpectedDirectDeaths),
    m("expectedHospitalDeaths", 75, true, AC, Measure::ExpectedHospitalDeaths),
    m("expectedIndirectDeaths", 76, true, AC, Measure::ExpectedIndirectDeaths),
    m("expectedSequelae", 77, true, AC, Measure::ExpectedSequelae),
    m("expectedSevere", 78, true, AC, Measure::ExpectedSevere),
    m("innoculationsPerVector", 79, true, dim::SPECIES, Measure::InnoculationsPerVector),
    m("nCMDTReport", 80, false, AC, Measure::NCmdtReport),
    m("nSevereWithoutComorbidities", 81, false, AC, Measure::NSevereWithoutComorbidities),
    m("expectedSevereWithoutComorbidities", 82, true, AC, Measure::ExpectedSevereWithoutComorbidities),
    m("nNMFTreatments", -1, false, AC, Measure::NNmfTreatments),
];

/// Looks up a public survey measure by XML name (`OutMeasures.h::findOutMeasure`),
/// excluding internal measures with `out_id < 0`.
#[must_use]
pub fn find_out_measure(name: &str) -> Option<OutMeasure> {
    MEASURE_DEFS.iter().copied().find(|om| om.out_id >= 0 && om.name == name)
}

/// Returns `true` if `name` was removed in an older OpenMalaria schema (`isObsoleteMeasure`).
#[must_use]
pub fn is_obsolete_measure(name: &str) -> bool {
    matches!(
        name,
        "contrib"
            | "nIPTDoses"
            | "innoculationsPerDayOfYear"
            | "kappaPerDayOfYear"
            | "Clinical_RDTs"
            | "Clinical_DrugUsage"
            | "nMassVA"
            | "Clinical_Microscopy"
            | "Clinical_DrugUsageIV"
            | "nAddedToCohort"
            | "nRemovedFromCohort"
            | "nAntibioticTreatments"
    )
}

/// Returns `true` if `measure` may be referenced by an intervention `<condition>` (`isValidCondition`).
#[must_use]
pub const fn is_valid_condition(measure: Measure) -> bool {
    !matches!(
        measure,
        Measure::NSevere
            | Measure::NSevereWithoutComorbidities
            | Measure::NUncomp
            | Measure::NDirDeaths
            | Measure::NHospitalDeaths
            | Measure::ClinicalFirstDayDeaths
            | Measure::ClinicalHospitalFirstDayDeaths
            | Measure::NSeq
            | Measure::NHospitalSeqs
            | Measure::NHospitalRecovs
            | Measure::NNmFever
            | Measure::NNmfDeaths
            | Measure::NSubPopRemovalFirstEvent
            | Measure::InnoculationsPerAgeGroup
            | Measure::InnoculationsPerVector
            | Measure::InputEir
            | Measure::SimulatedEir
            | Measure::AllCauseImr
    )
}
