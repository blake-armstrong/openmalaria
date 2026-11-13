//! Vaccine component parameterizations and per-human vaccine state (`Vaccine.cpp`).

use crate::error::WithinHostError;
use crate::genotypes::{GenotypeRegistry, UNKNOWN_ALLELE};
use om_core::{DecayFunction, DecaySample, ModelOptions, OptionCode, SimClock, SimTime};
use om_monitoring::ComponentId;
use om_rng::LocalRng;
use om_schema::interventions_human::VaccineDesc;
use serde::{Deserialize, Serialize};

/// Type of malaria vaccine (`interventions::Vaccine::Types`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum VaccineKind {
    /// Pre-erythrocytic vaccine reducing liver-stage infection incidence.
    Pev = 0,
    /// Blood-stage vaccine attenuating asexual blood-stage multiplication/density.
    Bsv = 1,
    /// Transmission-blocking vaccine reducing infectiousness to mosquitoes.
    Tbv = 2,
}

/// Dose limits applied when deploying a vaccine (`interventions::VaccineLimits`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct VaccineLimits {
    /// Minimum number of previously administered doses required (`0` by default).
    pub min_prev_doses: u32,
    /// Exclusive upper bound on cumulative doses (`u32::MAX` by default).
    pub max_cum_doses: u32,
}

impl Default for VaccineLimits {
    fn default() -> Self {
        Self {
            min_prev_doses: 0,
            max_cum_doses: u32::MAX,
        }
    }
}

/// Parameterization for one `<PEV>`, `<BSV>`, or `<TBV>` component (`VaccineComponent`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct VaccineComponentDef {
    /// Component identifier in `InterventionManager`.
    pub component: ComponentId,
    /// Vaccine target stage.
    pub kind: VaccineKind,
    /// Efficacy decay function over time since last deployment.
    pub decay_func: DecayFunction,
    /// Beta distribution parameter `b` (`efficacyB`).
    pub efficacy_b: f64,
    /// `[genotype][dose]` mean initial efficacy table.
    pub per_genotype_initial_mean_efficacy: Vec<Vec<f64>>,
}

impl VaccineComponentDef {
    /// Builds a `VaccineComponentDef` from schema `VaccineDesc` (`VaccineComponent::VaccineComponent`).
    pub fn from_desc(
        component: ComponentId,
        desc: &VaccineDesc,
        kind: VaccineKind,
        clock: &SimClock,
        options: &ModelOptions,
        genotypes: &GenotypeRegistry,
    ) -> Result<Self, WithinHostError> {
        if kind == VaccineKind::Bsv && options.get(OptionCode::VivaxSimpleModel) {
            return Err(WithinHostError::Unimplemented(
                "blood stage vaccines (BSV) cannot be used with vivax model".into(),
            ));
        }
        let opt_vaccine_genotype = options.get(OptionCode::VaccineGenotype);
        let decay_func = DecayFunction::from_spec(&desc.decay, Some(clock), "decay")?;

        if !opt_vaccine_genotype && desc.initial_efficacy.is_empty() {
            return Err(WithinHostError::Scenario(
                "Vaccine: initialEfficacy is required but is missing".into(),
            ));
        }
        if opt_vaccine_genotype && !desc.initial_efficacy.is_empty() {
            return Err(WithinHostError::Scenario(
                "Vaccine: initialEfficacy outside of phenotype definition with VACCINE_GENOTYPE option enabled is not allowed"
                    .into(),
            ));
        }

        let n_genotypes = genotypes.n();
        let per_genotype_initial_mean_efficacy = if opt_vaccine_genotype {
            let mut table = vec![Vec::new(); n_genotypes];
            for phen in &desc.phenotypes {
                for restr in &phen.restrictions {
                    let allele_code =
                        genotypes.find_allele_code(&restr.on_locus, &restr.to_allele);
                    if allele_code == UNKNOWN_ALLELE {
                        return Err(WithinHostError::Scenario(format!(
                            "phenotype has restriction on locus {} allele {} but this locus/allele \
                             has not been defined in parasiteGenetics section",
                            restr.on_locus, restr.to_allele
                        )));
                    }
                    let idx = allele_code as usize;
                    if idx >= n_genotypes {
                        return Err(WithinHostError::Scenario(format!(
                            "Vaccine phenotype: Invalid Locus {} and allele {}",
                            restr.on_locus, restr.to_allele
                        )));
                    }
                    if !table[idx].is_empty() {
                        return Err(WithinHostError::Scenario(format!(
                            "Vaccine phenotype: there are multiple restrictions locus {} and allele {}",
                            restr.on_locus, restr.to_allele
                        )));
                    }
                    if phen.initial_efficacy.is_empty() {
                        return Err(WithinHostError::Scenario(format!(
                            "Vaccine phenotype: initialEfficacy is required but is missing for phenotype: {} {}",
                            restr.on_locus, restr.to_allele
                        )));
                    }
                    table[idx] = phen.initial_efficacy.clone();
                }
            }
            if table.iter().any(Vec::is_empty) {
                return Err(WithinHostError::Scenario(
                    "Vaccine phenotype: missing restriction for at least one locus and allele pair"
                        .into(),
                ));
            }
            table
        } else {
            vec![desc.initial_efficacy.clone()]
        };

        Ok(Self {
            component,
            kind,
            decay_func,
            efficacy_b: desc.efficacy_b,
            per_genotype_initial_mean_efficacy,
        })
    }

    /// Samples individual initial efficacy for dose `num_prev_doses` and `genotype` (`getInitialEfficacy`).
    pub fn sample_initial_efficacy(
        &self,
        rng: &mut LocalRng,
        mut num_prev_doses: usize,
        genotype: usize,
    ) -> f64 {
        let doses = &self.per_genotype_initial_mean_efficacy[genotype];
        if num_prev_doses >= doses.len() {
            num_prev_doses = doses.len() - 1;
        }
        let ime = doses[num_prev_doses];
        if ime == 0.0 {
            0.0
        } else if ime < 1.0 {
            rng.beta_with_mean(ime, self.efficacy_b)
        } else {
            1.0
        }
    }
}

/// Registry of all configured vaccine components indexed by `ComponentId` (`VaccineComponent::params`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct VaccineRegistry {
    params: Vec<Option<VaccineComponentDef>>,
    report_component: ComponentId,
}

impl Default for VaccineRegistry {
    fn default() -> Self {
        Self::new()
    }
}

impl VaccineRegistry {
    /// Creates an empty vaccine registry (`report_component = WHOLE_POP`).
    #[must_use]
    pub const fn new() -> Self {
        Self {
            params: Vec::new(),
            report_component: ComponentId::WHOLE_POP,
        }
    }

    /// Registers a `VaccineComponentDef`. The first registered vaccine becomes `report_component`.
    pub fn register(&mut self, def: VaccineComponentDef) {
        let idx = def.component.0 as usize;
        if self.params.len() <= idx {
            self.params.resize(idx + 1, None);
        }
        if self.report_component == ComponentId::WHOLE_POP {
            self.report_component = def.component;
        }
        self.params[idx] = Some(def);
    }

    /// Returns the component whose deployments report `nMassVaccinations` / `nEPIVaccinations`.
    #[inline]
    #[must_use]
    pub const fn report_component(&self) -> ComponentId {
        self.report_component
    }

    /// Looks up a registered vaccine component by `ComponentId`.
    #[inline]
    #[must_use]
    pub fn get(&self, id: ComponentId) -> Option<&VaccineComponentDef> {
        self.params.get(id.0 as usize).and_then(Option::as_ref)
    }
}

/// Per-component vaccine state on an individual host (`PerEffectPerHumanVaccine`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PerEffectPerHumanVaccine {
    pub component: ComponentId,
    pub num_doses_administered: u32,
    pub time_last_deployment: SimTime,
    pub het_sample: DecaySample,
    pub per_genotype_initial_efficacy: Vec<f64>,
}

/// Per-human vaccine state across all administered vaccine components (`PerHumanVaccine`).
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct PerHumanVaccine {
    effects: Vec<PerEffectPerHumanVaccine>,
}

impl PerHumanVaccine {
    /// Creates an unvaccinated `PerHumanVaccine` state.
    #[must_use]
    pub const fn new() -> Self {
        Self {
            effects: Vec::new(),
        }
    }

    /// Multiplicative survival/transmission factor `prod_i (1 - eff_i * decay(ts1 - t_deploy))`.
    #[must_use]
    pub fn get_factor(
        &self,
        registry: &VaccineRegistry,
        kind: VaccineKind,
        genotype: u32,
        ts1: SimTime,
    ) -> f64 {
        let mut factor = 1.0;
        for effect in &self.effects {
            if let Some(def) = registry.get(effect.component)
                && def.kind == kind
            {
                let age = ts1 - effect.time_last_deployment;
                let decay_factor = def.decay_func.eval(f64::from(age), effect.het_sample);
                let eff = effect
                    .per_genotype_initial_efficacy
                    .get(genotype as usize)
                    .copied()
                    .unwrap_or(0.0);
                factor *= 1.0 - eff * decay_factor;
            }
        }
        factor
    }

    /// Attempts to administer a dose (`PerHumanVaccine::possiblyVaccinate`), returning `true` if given.
    pub fn possibly_vaccinate(
        &mut self,
        rng: &mut LocalRng,
        registry: &VaccineRegistry,
        component_id: ComponentId,
        limits: VaccineLimits,
        n_genotypes: usize,
        now_or_ts1: SimTime,
    ) -> bool {
        let existing_idx = self
            .effects
            .iter()
            .position(|e| e.component == component_id);
        let num_doses = existing_idx.map_or(0, |i| self.effects[i].num_doses_administered);
        if num_doses < limits.min_prev_doses || num_doses >= limits.max_cum_doses {
            return false;
        }
        let Some(def) = registry.get(component_id) else {
            return false;
        };
        let idx = if let Some(i) = existing_idx {
            i
        } else {
            let het_sample = def.decay_func.het_sample(rng);
            self.effects.push(PerEffectPerHumanVaccine {
                component: component_id,
                num_doses_administered: 0,
                time_last_deployment: 0,
                het_sample,
                per_genotype_initial_efficacy: Vec::new(),
            });
            self.effects.len() - 1
        };

        let effect = &mut self.effects[idx];
        effect.per_genotype_initial_efficacy.resize(n_genotypes, 0.0);
        for g in 0..def.per_genotype_initial_mean_efficacy.len() {
            effect.per_genotype_initial_efficacy[g] =
                def.sample_initial_efficacy(rng, num_doses as usize, g);
        }
        effect.num_doses_administered = num_doses + 1;
        effect.time_last_deployment = now_or_ts1;
        true
    }
}
