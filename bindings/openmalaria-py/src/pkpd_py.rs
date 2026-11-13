//! Standalone PyO3 bindings for `om-pkpd` (`DrugRegistry` and `PatientPkPd`).

use std::collections::{BTreeMap, BTreeSet};

use openmalaria::pkpd::{DrugRegistry, InfectionKnCache, PatientPkPd};
use openmalaria::schema::common::SampledValueLn;
use openmalaria::schema::pharmacology::{
    DosageMode, DoseStep, MedicateStep, PdPhenotype, PdSpec, PharmacologySpec, PkElimination,
    PkPdDosages, PkPdDrug, PkPdSchedule, PkSpec,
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
