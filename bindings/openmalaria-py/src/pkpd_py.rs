//! Standalone PyO3 bindings for `om-pkpd` (`DrugRegistry` and `PatientPkPd`).

use std::collections::{BTreeMap, BTreeSet};

use openmalaria::pkpd::{DrugRegistry, InfectionKnCache, PatientPkPd};
use openmalaria::schema::common::SampledValueLn;
use openmalaria::schema::pharmacology::{
    DosageMode, DoseStep, MedicateStep, PdPhenotype, PdSpec, PharmacologySpec, PkCompartmentPair,
    PkConversion, PkElimination, PkPdDosages, PkPdDrug, PkPdSchedule, PkSpec,
};
use pyo3::prelude::*;

use crate::rng_core_py::PyLocalRng;
use crate::sim_py::PyScenario;
use crate::val_err;

#[derive(FromPyObject)]
pub enum IndexOrName {
    Index(usize),
    Name(String),
}

/// Instance-owned PK/PD drug, schedule, and dosage registry (`om_pkpd::DrugRegistry`).
#[pyclass(name = "DrugRegistry", module = "openmalaria._core")]
#[derive(Clone, Debug)]
pub struct PyDrugRegistry {
    pub(crate) inner: DrugRegistry,
}

#[pymethods]
impl PyDrugRegistry {
    /// Builds a `DrugRegistry` from `<pharmacology>` and `<parasiteGenetics>` in a `Scenario`.
    #[staticmethod]
    pub fn from_scenario(scenario: &PyScenario) -> PyResult<Self> {
        let inner = DrugRegistry::from_scenario(&scenario.inner).map_err(val_err)?;
        Ok(Self { inner })
    }

    /// Programmatically builds a single 1-compartment drug, schedule, and unit dosage table.
    #[staticmethod]
    #[pyo3(signature = (abbrev, half_life_days, vol_dist_l_per_kg, max_killing_rate, ic50_mg_per_l, slope, negligible_conc=0.005, dose_mg=3000.0, schedule_name="single", dosage_name="unit"))]
    #[allow(clippy::too_many_arguments)]
    pub fn single_one_comp(
        abbrev: &str,
        half_life_days: f64,
        vol_dist_l_per_kg: f64,
        max_killing_rate: f64,
        ic50_mg_per_l: f64,
        slope: f64,
        negligible_conc: f64,
        dose_mg: f64,
        schedule_name: &str,
        dosage_name: &str,
    ) -> PyResult<Self> {
        let const_ln = |mean: f64| SampledValueLn {
            mean,
            cv: None,
            variance: None,
            truncate: None,
            distr: "const".into(),
        };
        let pharm = PharmacologySpec {
            schedules: vec![PkPdSchedule {
                name: schedule_name.to_owned(),
                medications: vec![MedicateStep {
                    drug: abbrev.to_owned(),
                    mg: dose_mg,
                    hour: 0.0,
                }],
            }],
            dosages: vec![PkPdDosages {
                name: dosage_name.to_owned(),
                mode: DosageMode::Age(vec![DoseStep {
                    lowerbound: 0.0,
                    dose_mult: 1.0,
                }]),
            }],
            drugs: vec![PkPdDrug {
                abbrev: abbrev.to_owned(),
                pd: PdSpec {
                    locus: None,
                    phenotypes: vec![PdPhenotype {
                        name: None,
                        restrictions: vec![],
                        max_killing_rate,
                        ic50: const_ln(ic50_mg_per_l),
                        slope,
                    }],
                },
                pk: PkSpec {
                    negligible_concentration: negligible_conc,
                    elimination: PkElimination::HalfLife(half_life_days),
                    k_a: None,
                    conversion: None,
                    vol_dist: const_ln(vol_dist_l_per_kg),
                    compartment2: None,
                    compartment3: None,
                },
            }],
        };
        let genotypes = [BTreeSet::from([0_u32])];
        let inner = DrugRegistry::new(Some(&pharm), &genotypes, |_, _| None).map_err(val_err)?;
        Ok(Self { inner })
    }

    /// Builds the 13-drug antimalarial compliance suite (`AR1`, `DHA_AR`, `AR`, `AS1`, `DHA_AS`,
    /// `AS`, `DHA`, `CQ`, `LF`, `MQ`, `PPQ`, `PPQ2`, `PPQ3`) from C++ `PkPdComplianceSuite.h`.
    #[staticmethod]
    #[pyo3(signature = (ic50_cv=0.0, ic50_corr=1.0))]
    pub fn pkpd_compliance_suite(ic50_cv: f64, ic50_corr: f64) -> PyResult<Self> {
        let cln = |mean: f64| SampledValueLn {
            mean,
            cv: None,
            variance: None,
            truncate: None,
            distr: "const".into(),
        };
        let ic50_ln = |mean: f64| {
            if ic50_cv > 0.0 {
                SampledValueLn {
                    mean,
                    cv: Some(ic50_cv),
                    variance: None,
                    truncate: None,
                    distr: "lognormal".into(),
                }
            } else {
                cln(mean)
            }
        };
        let pd = |vmax: f64, ic50: f64, slope: f64| PdSpec {
            locus: None,
            phenotypes: vec![PdPhenotype {
                name: None,
                restrictions: vec![],
                max_killing_rate: vmax,
                ic50: ic50_ln(ic50),
                slope,
            }],
        };
        let d_1c = |abbrev: &str, vd: f64, negl: f64, k: f64, me: f64, pd_spec: PdSpec| PkPdDrug {
            abbrev: abbrev.into(),
            pd: pd_spec,
            pk: PkSpec {
                negligible_concentration: negl,
                elimination: PkElimination::EliminationRate { k: cln(k), m_exponent: me },
                k_a: None,
                conversion: None,
                vol_dist: cln(vd),
                compartment2: None,
                compartment3: None,
            },
        };
        let d_hl = |abbrev: &str, vd: f64, negl: f64, hl: f64, pd_spec: PdSpec| PkPdDrug {
            abbrev: abbrev.into(),
            pd: pd_spec,
            pk: PkSpec {
                negligible_concentration: negl,
                elimination: PkElimination::HalfLife(hl),
                k_a: None,
                conversion: None,
                vol_dist: cln(vd),
                compartment2: None,
                compartment3: None,
            },
        };
        let d_conv = |abbrev: &str, vd: f64, negl: f64, ka: f64, met: &str, conv: f64, mwr: f64, pd_spec: PdSpec| PkPdDrug {
            abbrev: abbrev.into(),
            pd: pd_spec,
            pk: PkSpec {
                negligible_concentration: negl,
                elimination: PkElimination::EliminationRate { k: cln(0.0), m_exponent: 0.0 },
                k_a: Some(cln(ka)),
                conversion: Some(PkConversion {
                    metabolite: met.into(),
                    rate: cln(conv),
                    mol_ratio: mwr,
                    ic50_log_correlation: ic50_corr,
                }),
                vol_dist: cln(vd),
                compartment2: None,
                compartment3: None,
            },
        };
        let d_mc = |abbrev: &str, vd: f64, negl: f64, k: f64, me: f64, ka: f64, c2: (f64, f64), c3: Option<(f64, f64)>, pd_spec: PdSpec| PkPdDrug {
            abbrev: abbrev.into(),
            pd: pd_spec,
            pk: PkSpec {
                negligible_concentration: negl,
                elimination: PkElimination::EliminationRate { k: cln(k), m_exponent: me },
                k_a: Some(cln(ka)),
                conversion: None,
                vol_dist: cln(vd),
                compartment2: Some(PkCompartmentPair { k_in: cln(c2.0), k_out: cln(c2.1) }),
                compartment3: c3.map(|(k13, k31)| PkCompartmentPair { k_in: cln(k13), k_out: cln(k31) }),
            },
        };
        let pharm = PharmacologySpec {
            schedules: vec![PkPdSchedule {
                name: "sched1".into(),
                medications: vec![MedicateStep { drug: "MQ".into(), mg: 6.0, hour: 0.0 }],
            }],
            dosages: vec![PkPdDosages {
                name: "dosage1".into(),
                mode: DosageMode::Age(vec![
                    DoseStep { lowerbound: 0.0, dose_mult: 1.0 },
                    DoseStep { lowerbound: 5.0, dose_mult: 5.0 },
                ]),
            }],
            drugs: vec![
                d_1c("AR1", 17.4, 1e-17, 3.96, 0.0, pd(27.6, 0.0023, 4.0)),
                d_1c("DHA_AR", 15.0, 1e-17, 44.15, 0.0, pd(27.6, 0.009, 4.0)),
                d_conv("AR", 46.6, 1e-17, 23.98, "DHA_AR", 11.98, 0.9547587, pd(27.6, 0.0023, 4.0)),
                d_1c("AS1", 2.75, 1e-17, 16.6, 0.0, pd(27.6, 0.0016, 4.0)),
                d_1c("DHA_AS", 1.49, 1e-35, 25.4, 0.0, pd(27.6, 0.009, 4.0)),
                d_conv("AS", 7.1, 1e-45, 252.0, "DHA_AS", 30.96, 0.741155, pd(27.6, 0.0016, 4.0)),
                d_1c("DHA", 1.49, 1e-17, 19.8, 0.0, pd(27.6, 0.009, 4.0)),
                d_hl("CQ", 300.0, 0.00036, 30.006, pd(3.45, 0.02, 1.6)),
                d_1c("LF", 21.0, 0.00032, 0.16, 0.0, pd(3.45, 0.032, 4.0)),
                d_hl("MQ", 20.8, 0.005, 13.078, pd(3.45, 0.027, 5.0)),
                d_1c("PPQ", 150.0, 0.005, 0.03, 0.0, pd(3.45, 0.020831339, 6.0)),
                d_mc("PPQ2", 173.0, 0.005, 0.2452253, 0.25, 11.16, (0.2014864, 0.07870968), None, pd(3.45, 0.020831339, 6.0)),
                d_mc(
                    "PPQ3",
                    57.5625,
                    0.005,
                    16.314788273615637,
                    1.0,
                    3.4825,
                    (1.854166666666667, 1.1545945945945946),
                    Some((0.9027777777777778, 0.07948639559767655)),
                    pd(3.45, 0.020831339, 6.0),
                ),
            ],
        };
        let genotypes = [BTreeSet::from([0_u32])];
        let mut inner = DrugRegistry::new(Some(&pharm), &genotypes, |_, _| None).map_err(val_err)?;
        for abbrev in [
            "AR1", "DHA_AR", "AR", "AS1", "DHA_AS", "AS", "DHA", "CQ", "LF", "MQ", "PPQ", "PPQ2",
            "PPQ3",
        ] {
            inner.use_drug(abbrev).map_err(val_err)?;
        }
        Ok(Self { inner })
    }

    #[getter]
    pub fn num_drug_types(&self) -> usize {
        self.inner.num_drug_types()
    }

    #[getter]
    pub fn num_schedules(&self) -> usize {
        self.inner.num_schedules()
    }

    #[getter]
    pub fn num_dosages(&self) -> usize {
        self.inner.num_dosages()
    }

    #[getter]
    pub fn drugs_in_use(&self) -> Vec<usize> {
        self.inner.drugs_in_use().to_vec()
    }

    pub fn find_drug(&self, abbrev: &str) -> PyResult<usize> {
        self.inner.find_drug(abbrev).map_err(val_err)
    }

    pub fn find_schedule(&self, name: &str) -> PyResult<usize> {
        self.inner.find_schedule(name).map_err(val_err)
    }

    pub fn find_dosages(&self, name: &str) -> PyResult<usize> {
        self.inner.find_dosages(name).map_err(val_err)
    }
}

/// Per-patient PK/PD compartment state and per-genotype `Kn` (`IC50^slope`) cache (`om_pkpd::PatientPkPd`).
#[pyclass(name = "PatientPkPd", module = "openmalaria._core")]
#[derive(Clone, Debug, Default)]
pub struct PyPatientPkPd {
    inner: PatientPkPd,
    kn_caches: BTreeMap<u32, InfectionKnCache>,
}

#[pymethods]
impl PyPatientPkPd {
    #[new]
    pub fn new() -> Self {
        Self::default()
    }

    #[pyo3(signature = (registry, schedule, dosages, age_years, body_mass_kg, delay_days=0.0))]
    pub fn prescribe(
        &mut self,
        registry: &PyDrugRegistry,
        schedule: IndexOrName,
        dosages: IndexOrName,
        age_years: f64,
        body_mass_kg: f64,
        delay_days: f64,
    ) -> PyResult<()> {
        let sched_idx = match schedule {
            IndexOrName::Index(i) => i,
            IndexOrName::Name(s) => registry.inner.find_schedule(&s).map_err(val_err)?,
        };
        let dos_idx = match dosages {
            IndexOrName::Index(i) => i,
            IndexOrName::Name(s) => registry.inner.find_dosages(&s).map_err(val_err)?,
        };
        self.inner
            .prescribe(
                &registry.inner,
                sched_idx,
                dos_idx,
                age_years,
                body_mass_kg,
                delay_days,
            )
            .map_err(val_err)
    }

    pub fn medicate(&mut self, rng: &mut PyLocalRng, registry: &PyDrugRegistry) -> PyResult<()> {
        self.inner
            .medicate(&mut rng.inner, &registry.inner)
            .map_err(val_err)
    }

    #[pyo3(signature = (rng, registry, drug, qty_mg, time_days=0.0))]
    pub fn medicate_drug(
        &mut self,
        rng: &mut PyLocalRng,
        registry: &PyDrugRegistry,
        drug: IndexOrName,
        qty_mg: f64,
        time_days: f64,
    ) -> PyResult<()> {
        let drug_idx = match drug {
            IndexOrName::Index(i) => i,
            IndexOrName::Name(s) => registry.inner.find_drug(&s).map_err(val_err)?,
        };
        self.inner
            .medicate_drug(&mut rng.inner, &registry.inner, drug_idx, qty_mg, time_days)
            .map_err(val_err)
    }

    pub fn drug_concentration(&self, registry: &PyDrugRegistry, drug: IndexOrName) -> PyResult<f64> {
        let drug_idx = match drug {
            IndexOrName::Index(i) => i,
            IndexOrName::Name(s) => registry.inner.find_drug(&s).map_err(val_err)?,
        };
        Ok(self.inner.drug_concentration(drug_idx))
    }

    #[pyo3(signature = (rng, registry, genotype_id=0, body_mass_kg=60.0))]
    pub fn get_drug_factor(
        &mut self,
        rng: &mut PyLocalRng,
        registry: &PyDrugRegistry,
        genotype_id: u32,
        body_mass_kg: f64,
    ) -> PyResult<f64> {
        let kn = self.kn_caches.entry(genotype_id).or_default();
        self.inner
            .get_drug_factor(&mut rng.inner, &registry.inner, genotype_id, kn, body_mass_kg)
            .map_err(val_err)
    }

    pub fn decay_drugs(&mut self, registry: &PyDrugRegistry, body_mass_kg: f64) {
        self.inner.decay_drugs(&registry.inner, body_mass_kg);
    }

    pub fn clear_kn_cache(&mut self) {
        self.kn_caches.clear();
    }
}
