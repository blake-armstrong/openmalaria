/* This file is part of OpenMalaria.
 * 
 * Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
 * Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
 * Copyright (C) 2020-2026 University of Basel
 * Copyright (C) 2025-2026 The Kids Research Institute Australia
 *
 * OpenMalaria is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef HMOD_LSTM_DRUG_TYPE
#define HMOD_LSTM_DRUG_TYPE

#include "core/Global.h"
#include "core/config/pharmacology.h"
#include "core/util/sampler.h"

#include <string>
#include <deque>
#include <vector>
#include <set>
#include <cassert>
#include <memory>
#include <map>

namespace OM {
namespace WithinHost {
class CommonInfection;
class GenotypeRegistry;
}
namespace util {
class CommandLineOptions;
}
namespace pk_pd {
using util::LocalRng;
using util::LognormalSampler;
using util::NormalSample;

class LSTMDrugType;
class LSTMDrug;
class DrugRegistry;

/** Drug PD parameters (specified per phenotype), as well as applicable
 * functions to calculate drug factors and concentrations.
 * 
 * Parasite genetics is specified elsewhere; we simply map genotype to
 * phenotype as well as describing phenotypes here. */
class LSTMDrugPD {
public:
    /// Construct
    explicit LSTMDrugPD(const config::pkpd::Phenotype& phenotype);

    /** Calculate a survival factor induced by a drug already in the blood.
     * It is expected that no drug doses are taken over the period for which
     * this function calculates a drug factor.
     * 
     * @param Kn IC50^slope, sampled per infection
     * @param neg_elim_rate -k (sampled)
     * @param conc Concentration of drug in blood at start of period. Will be
     *  updated to correct concentration at end of period. Units: mg/l
     * @param duration Timespan over which the factor is being calculated. Units: days.
     * @return survival factor (unitless)
     */
    double calc_factor(double kn, double neg_elim_rate, double& conc, double duration) const;

    inline double slope() const { return n; }
    double ic50_pow_slope(LocalRng& rng, size_t index, WithinHost::CommonInfection* inf) const;
    inline double ic50_pow_slope(NormalSample normal) const { return pow(ic50->sample(normal), n); }
    inline double max_killing_rate() const { return v; }

private:
    /// Slope of the dose response curve (no unit)
    double n; // slope
    /// Concentration with 50% of the maximal parasite killing
    std::unique_ptr<LognormalSampler> ic50; // IC50
    /// Maximal drug killing rate per day (units: 1/days)
    double v; // max_killing_rate;
};

/** Drug PK & PD parameters (one instance per drug type).
 * 
 * None of this data is checkpointed, because it is loaded from XML data by
 * DrugRegistry. (Although if it cannot be reproduced by reloading it should
 * be checkpointed.) */
class LSTMDrugType {
public:
    /** Create a new DrugType.
     *
     * @param index     Index of drug in internal list
     * @param drugData Scenario data for this drug (PK params, PD params per phenotype)
     * @param registry The registry being built, which already holds any metabolite
     * @param genotypes Parasite genotypes, mapped to phenotypes
     * @param print_genotypes Print the genotype to phenotype mapping
     */
    LSTMDrugType(size_t index, const config::pkpd::Drug& drug_data, DrugRegistry& registry,
                 const WithinHost::GenotypeRegistry& genotypes, bool print_genotypes);
    ~LSTMDrugType();

    LSTMDrugType(const LSTMDrugType&) = delete;
    LSTMDrugType& operator=(const LSTMDrugType&) = delete;
    LSTMDrugType(LSTMDrugType&&) = default;
    LSTMDrugType& operator=(LSTMDrugType&&) = default;

    inline size_t get_index() const { return index; }
    inline double get_negligible_concentration() const { return negligible_concentration; }
    inline double neg_m_exponent() const { return neg_m_exp; }
    inline double molecular_weight_ratio() const { return mwr; }

    /// Generate IC50 sample of metabolite
    inline NormalSample ic50_correlated_sample(NormalSample parent, LocalRng& rng) const {
        return NormalSample::generate_correlated(parent, ic50_log_corr, ic50_corr_factor, rng);
    }

    inline double sample_vd(LocalRng& rng) const { return vol_dist->sample(rng); }
    inline double sample_elim_rate(LocalRng& rng) const { return elimination_rate->sample(rng); }
    inline double sample_conv_rate(LocalRng& rng) const { return conversion_rate->sample(rng); }
    inline double sample_k12(LocalRng& rng) const { return k12->sample(rng); }
    inline double sample_k21(LocalRng& rng) const { return k21->sample(rng); }
    inline double sample_k13(LocalRng& rng) const { return k13->sample(rng); }
    inline double sample_k31(LocalRng& rng) const { return k31->sample(rng); }
    inline double sample_ka(LocalRng& rng) const { return absorption_rate->sample(rng); }

    /** Return reference to correct drug-phenotype data. */
    const LSTMDrugPD& get_pd(uint32_t genotype) const;

private:
    /** The drug index in drugTypes and a unique identifier for the drug type.
     * Stored here since LTSMDrug stores a pointer to this struct object, not the index. */
    size_t index;

    /// Index of metabolite
    size_t metabolite{0};

    /** A mapping from genotype codes to phenotypes for this drug. */
    std::vector<uint32_t> genotype_mapping;

    // TODO: at the moment we're storing all PK & PD data regardless of which
    // model is used. Evaluate whether this is sensible or not.

    /* PD parameters (may vary based on infection genotype). */
    std::vector<LSTMDrugPD> pd_params;

    /*PK parameters required - varies with humans age and severity of disease*/
    /** Concentration, below which drug is deemed not to have an effect and is
     * removed for performance reasons. (mg/l) */
    double negligible_concentration;

    // Used to calculate elimination rate
    double neg_m_exp;
    double mwr; // set for parent, not metabolite
    double ic50_log_corr;
    double ic50_corr_factor;

    /// Volume of distribution (l/kg)
    std::unique_ptr<LognormalSampler> vol_dist;

    /// Absorbtion rate
    std::unique_ptr<LognormalSampler> absorption_rate;

    /** Terminal elimination rate constant (k). Equals ln(2)/half_life.
     * Units: (1 / days) */
    std::unique_ptr<LognormalSampler> elimination_rate;

    /// Convertion rate
    std::unique_ptr<LognormalSampler> conversion_rate;

    /// Parameters for absorption rates in two- and three-compartment models.
    std::unique_ptr<LognormalSampler> k12, k21, k13, k31;

    // Allow LSTMDrug to access private members
    friend class LSTMDrugPD;
    friend class DrugRegistry;
    friend inline double drug_effect(const LSTMDrugType& drug_type, double& concentration, double duration,
                                     double weight_kg, double dose_mg);
};

/** The list of all available drug types. */
class DrugRegistry {
public:
    DrugRegistry() = default;
    /** Load the drug types from the scenario. */
    DrugRegistry(const std::vector<config::pkpd::Drug>& data, const WithinHost::GenotypeRegistry& genotypes,
                 const util::CommandLineOptions& command_line);

    /** Find a DrugType by its abbreviation, and returns its index.
     *
     * Throws if the drug isn't found, so you can rely on it returning a valid
     * index if it doesn't throw. Marks the drug and its metabolite as in use. */
    size_t find_drug(const std::string& abbreviation);

    /** Get a reference to drug type data for some index. */
    const LSTMDrugType& get(size_t index) const { return drug_types.at(index); }

    size_t size() const { return drug_types.size(); }

    /** Get a list of all drug types which are (possibly) being used. */
    const std::vector<size_t>& drugs_in_use() const { return in_use; }

    /** Create a per-human drug module for a given drug index. */
    std::unique_ptr<LSTMDrug> create_instance(LocalRng& rng, size_t index) const;

private:
    void drug_is_used(size_t index);

    // Not checkpointed.
    std::vector<LSTMDrugType> drug_types;
    std::map<std::string, size_t> drug_type_names;
    // List of all indices of drugs being used
    std::vector<size_t> in_use;
};

}
}
#endif
