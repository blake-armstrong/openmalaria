//! Parasite genetics locus/allele Cartesian expansion and genotype sampling (`Genotypes.cpp`).

use crate::error::WithinHostError;
use om_rng::{OmRng, RngCore};
use om_schema::Scenario;
use om_schema::entomology::{EntomologyBackend, EntomologyMode};
use om_schema::scenario::ParasiteLocus;
use serde::{Deserialize, Serialize};
use std::collections::{BTreeSet, HashMap};

/// Sentinel returned by [`GenotypeRegistry::find_allele_code`] when a locus/allele is unknown.
pub const UNKNOWN_ALLELE: u32 = u32::MAX;

/// Sampling mode for new parasite genotypes (`Genotypes.cpp::SampleMode`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum SampleMode {
    /// Always returns genotype `0` without consuming RNG (`<parasiteGenetics>` absent).
    First = 0,
    /// Samples from initial allele-product frequencies (`1` `uniform_01` draw).
    Initial = 1,
    /// Samples proportionally to tracked vector transmission weights (`1` `uniform_01` draw).
    Tracking = 2,
}

/// Metadata for a single expanded multi-locus parasite genotype (`Genotypes::Genotype`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct GenotypeInfo {
    /// Ordered set of constituent allele codes across all loci.
    pub alleles: BTreeSet<u32>,
    /// Product of constituent allele initial frequencies (adjusted so sum == 1.0).
    pub init_freq: f64,
    /// Product of constituent allele fitness multipliers.
    pub fitness: f64,
    /// True if any constituent allele carries an HRP2 deletion (`hrp2_deletion="true"`).
    pub hrp2_deficient: bool,
}

impl GenotypeInfo {
    fn single(code: u32, init_freq: f64, fitness: f64, hrp2_deficient: bool) -> Self {
        let mut alleles = BTreeSet::new();
        alleles.insert(code);
        Self {
            alleles,
            init_freq,
            fitness,
            hrp2_deficient,
        }
    }

    fn cross(&self, other: &Self) -> Self {
        let mut alleles = self.alleles.clone();
        alleles.extend(other.alleles.iter().copied());
        Self {
            alleles,
            init_freq: self.init_freq * other.init_freq,
            fitness: self.fitness * other.fitness,
            hrp2_deficient: self.hrp2_deficient || other.hrp2_deficient,
        }
    }
}

/// Instance-owned parasite genotype registry replacing `OM::WithinHost::Genotypes` globals.
///
/// # Examples
/// ```
/// use om_within_host::GenotypeRegistry;
///
/// let reg = GenotypeRegistry::single();
/// assert_eq!(reg.n(), 1);
/// assert_eq!(reg.initial_freq(0), 1.0);
/// ```
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct GenotypeRegistry {
    genotypes: Vec<GenotypeInfo>,
    /// Sorted `(cum_prob, genotype_id)` pairs replicating `std::map<double, uint32_t>`.
    cum_initial_freqs: Vec<(f64, u32)>,
    allele_codes: HashMap<String, HashMap<String, u32>>,
    locus_names: Vec<String>,
    allele_labels: Vec<(String, String)>,
    current_mode: SampleMode,
    interv_mode: SampleMode,
}

impl GenotypeRegistry {
    /// Builds a single-genotype registry (used in unit tests or when `<parasiteGenetics>` is absent).
    #[must_use]
    pub fn single() -> Self {
        Self {
            genotypes: vec![GenotypeInfo::single(0, 1.0, 1.0, false)],
            cum_initial_freqs: vec![(1.0, 0)],
            allele_codes: HashMap::new(),
            locus_names: Vec::new(),
            allele_labels: Vec::new(),
            current_mode: SampleMode::First,
            interv_mode: SampleMode::First,
        }
    }

    /// Initializes the genotype registry from the scenario AST (`Genotypes::init`).
    pub fn new(scenario: &Scenario) -> Result<Self, WithinHostError> {
        let Some(ref genetics) = scenario.parasite_genetics else {
            return Ok(Self::single());
        };
        let interv_mode = match genetics.sampling_mode.as_str() {
            "initial" => SampleMode::Initial,
            "tracking" => {
                if !matches!(scenario.entomology.backend, EntomologyBackend::Vector(_)) {
                    return Err(WithinHostError::Scenario(
                        "incompatibility; either use entomology/vector (not nonVector) or set \
                         parasiteGenetics/samplingMode to \"initial\" (not \"tracking\")"
                            .into(),
                    ));
                }
                if scenario.entomology.mode != EntomologyMode::Dynamic {
                    return Err(WithinHostError::Scenario(
                        "incompatibility; either set entomology/mode to \"dynamic\" (not \"forced\") \
                         or set parasiteGenetics/samplingMode to \"initial\" (not \"tracking\")"
                            .into(),
                    ));
                }
                SampleMode::Tracking
            }
            other => {
                return Err(WithinHostError::Scenario(format!(
                    "parasiteGenetics/samplingMode: expected \"initial\" or \"tracking\", got \"{other}\""
                )));
            }
        };
        if genetics.loci.is_empty() {
            return Ok(Self::single());
        }

        let mut next_code = 0u32;
        let mut allele_codes: HashMap<String, HashMap<String, u32>> = HashMap::new();
        let mut locus_names = Vec::with_capacity(genetics.loci.len());
        let mut allele_labels = Vec::new();

        let mut build_locus = |locus: &ParasiteLocus| -> Result<Vec<GenotypeInfo>, WithinHostError> {
            let mut entries = Vec::with_capacity(locus.alleles.len());
            let mut cum_p = 0.0;
            locus_names.push(locus.name.clone());
            for allele in &locus.alleles {
                let code = next_code;
                next_code += 1;
                allele_codes
                    .entry(locus.name.clone())
                    .or_default()
                    .insert(allele.name.clone(), code);
                allele_labels.push((locus.name.clone(), allele.name.clone()));
                cum_p += allele.initial_frequency;
                entries.push(GenotypeInfo::single(
                    code,
                    allele.initial_frequency,
                    allele.fitness,
                    allele.hrp2_deletion,
                ));
            }
            if !(0.999..=1.001).contains(&cum_p) || entries.is_empty() {
                return Err(WithinHostError::Scenario(format!(
                    "expected sum of initial probabilities of alleles to be 1, but for the {} \
                     alleles under locus {} this is {cum_p}",
                    entries.len(),
                    locus.name
                )));
            }
            entries[0].init_freq += 1.0 - cum_p;
            Ok(entries)
        };

        let mut expanded = build_locus(&genetics.loci[0])?;
        for locus in &genetics.loci[1..] {
            let rhs = build_locus(locus)?;
            let mut crossed = Vec::with_capacity(expanded.len() * rhs.len());
            for g1 in &expanded {
                for g2 in &rhs {
                    crossed.push(g1.cross(g2));
                }
            }
            expanded = crossed;
        }

        let mut cum_map: Vec<(f64, u32)> = Vec::with_capacity(expanded.len() + 1);
        let mut cum_p = 0.0;
        for (idx, g) in expanded.iter().enumerate() {
            cum_p += g.init_freq;
            if cum_map.last().map(|(k, _)| (*k - cum_p).abs() > 0.0).unwrap_or(true) {
                cum_map.push((cum_p, idx as u32));
            }
        }
        if !(0.999..=1.001).contains(&cum_p) {
            return Err(WithinHostError::Scenario(format!(
                "decision tree (random node): expected probability sum to be 1.0 but found {cum_p}"
            )));
        }
        let last_id = (expanded.len() - 1) as u32;
        if let Some(pos) = cum_map.iter().position(|(k, _)| (*k - 1.0).abs() == 0.0) {
            cum_map[pos].1 = last_id;
        } else {
            cum_map.push((1.0, last_id));
            cum_map.sort_by(|a, b| a.0.total_cmp(&b.0));
        }

        Ok(Self {
            genotypes: expanded,
            cum_initial_freqs: cum_map,
            allele_codes,
            locus_names,
            allele_labels,
            current_mode: SampleMode::Initial,
            interv_mode,
        })
    }

    /// Switches `current_mode` to `interv_mode` at the end of warmup (`Genotypes::preMainSimInit`).
    pub fn pre_main_sim_init(&mut self) {
        self.current_mode = self.interv_mode;
    }

    /// Number of expanded genotypes (`>= 1`).
    #[inline]
    #[must_use]
    pub fn n(&self) -> usize {
        self.genotypes.len()
    }

    /// Slice of expanded genotype definitions.
    #[inline]
    #[must_use]
    pub fn genotypes(&self) -> &[GenotypeInfo] {
        &self.genotypes
    }

    /// Initial frequency of `genotype`.
    #[inline]
    #[must_use]
    pub fn initial_freq(&self, genotype: usize) -> f64 {
        self.genotypes.get(genotype).map_or(1.0, |g| g.init_freq)
    }

    /// Initial frequencies across all genotypes (`0..N`).
    #[must_use]
    pub fn initial_frequencies(&self) -> Vec<f64> {
        self.genotypes.iter().map(|g| g.init_freq).collect()
    }

    /// Finds the unique allele code for `(locus, allele)` or returns [`UNKNOWN_ALLELE`].
    #[must_use]
    pub fn find_allele_code(&self, locus: &str, allele: &str) -> u32 {
        self.allele_codes
            .get(locus)
            .and_then(|m| m.get(allele).copied())
            .unwrap_or(UNKNOWN_ALLELE)
    }

    /// Samples a genotype index (`Genotypes::sampleGenotype`).
    ///
    /// Pass `weights = &[]` to force sampling from initial frequencies (e.g. imported infections).
    pub fn sample_genotype<R: RngCore>(&self, rng: &mut OmRng<R>, weights: &[f64]) -> u32 {
        if self.current_mode == SampleMode::First {
            return 0;
        }
        if self.current_mode == SampleMode::Initial || weights.is_empty() {
            let u = rng.uniform_01();
            for &(cum, id) in &self.cum_initial_freqs {
                if cum > u {
                    return id;
                }
            }
            return (self.genotypes.len() - 1) as u32;
        }
        debug_assert_eq!(self.current_mode, SampleMode::Tracking);
        debug_assert_eq!(weights.len(), self.genotypes.len());
        let weight_sum: f64 = weights.iter().sum();
        let sample = rng.uniform_01() * weight_sum;
        let mut cum = 0.0;
        for (g, &w) in weights.iter().enumerate() {
            cum += w;
            if sample < cum {
                return g as u32;
            }
        }
        0
    }

    /// Formats the `--print-genotypes` inspection table.
    #[must_use]
    pub fn format_genotypes_table(&self) -> String {
        let mut out = String::from("|Genotype|init freq|fitness|\n|--------|---------|-------|\n");
        for (i, g) in self.genotypes.iter().enumerate() {
            out.push_str(&format!(
                "|{:>8}|{:>9.3}|{:>7.3}|\n",
                i * 100_000,
                g.init_freq,
                g.fitness
            ));
        }
        out
    }
}
