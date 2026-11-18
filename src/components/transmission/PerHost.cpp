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

#include "components/transmission/PerHost.h"

#include <algorithm>
#include "components/transmission/VectorModel.h"
#include "components/interventions/InterventionManager.h"
#include "core/util/errors.h"
#include "core/util/checkpoint.h"

namespace OM::Transmission {
using namespace OM::util;

PerHostAnophParams::PerHostAnophParams(const config::Mosq& mosq, const util::ModelOptionFlags& options) {
    if (mosq.availability.distr != "const" && (options.option(NegativeBinomialMassAction) ||
                                               options.option(LognormalMassAction) || options.option(ComorbTransHet)))
        throw util::XmlScenarioError(
            "PerHostAnophParams::PerHostAnophParams(): ModelOptions NEGATIVE_BINOMIAL_MASS_ACTION, "
            "LOGNORMAL_MASS_ACTION, COMORB_TRANS_HET are not compatible with ento-availability heterogeneity "
            "distributions other than \"const\"");

    ento_availability = util::create_sampler(1.0, mosq.availability);
    prob_mosq_biting.set_params(mosq.prob_biting);
    prob_mosq_find_rest_site.set_params(mosq.prob_find_rest_site);
    prob_mosq_survival_resting.set_params(mosq.prob_resting);
}

PerHostParams::PerHostParams(const config::AgeGroupValues& availability_to_mosquitoes, const TimeSettings& clock,
                             const util::CommandLineOptions& command_line, std::vector<PerHostAnophParams> species,
                             std::map<std::string, size_t> species_index)
    : species(std::move(species)), species_indices(std::move(species_index)) {
    rel_avail_age.set(availability_to_mosquitoes, "availabilityToMosquitoes", clock, command_line);
    const int n_samples = 100000;
    std::vector<double> samples(n_samples, 0.0);

    // Using a different seed to make sure old results will not change
    // Does it really matter?
    util::MasterRng seed(0, 0);
    seed.seed(0, 0);

    util::LocalRng rng(seed);

    // Sample
    for (int i = 0; i < n_samples; i++) {
        double avail = 0.0;
        for (size_t s = 0; s < num_species(); ++s)
            avail += get(s).ento_availability_factor * get(s).ento_availability->sample(rng);
        samples[i] = avail;
    }

    // Sort samples
    std::ranges::sort(samples);

    ento_availability_percentiles.resize(100);

    // Calc percetiles threshold values
    for (int i = 0; i < 100; i++)
        ento_availability_percentiles[i] = samples[i * n_samples / 100];
    ento_availability_percentiles[0] = 0.0;
}

double PerHostParams::ento_availability_percentile(int p) const {
    if (p >= 0 && p < 100)
        return ento_availability_percentiles[p];
    else if (p == 100)
        return std::numeric_limits<double>::max();
    else
        throw util::XmlScenarioError(
            "Availability percentiles in intervention specifications can only be in [0 and 100]");
}

// -----  PerHost non-static -----

PerHost::PerHost() : relative_availability_het(std::numeric_limits<double>::signaling_NaN()) {}

void PerHost::initialise(const PerHostParams& per_host_params, LocalRng& rng, double availability_factor) {
    params = &per_host_params;
    relative_availability_het = availability_factor;
    anoph_ento_availability_raw.resize(params->num_species());
    anoph_ento_availability.resize(params->num_species());
    anoph_prob_mosq_biting.resize(params->num_species());
    anoph_prob_mosq_resting.resize(params->num_species());

    for (size_t i = 0; i < params->num_species(); ++i) {
        const PerHostAnophParams& base = params->get(i);
        anoph_ento_availability_raw[i] = base.ento_availability->sample(rng);
        anoph_ento_availability[i] =
            base.ento_availability_factor * anoph_ento_availability_raw[i] * availability_factor;
        anoph_prob_mosq_biting[i] = base.prob_mosq_biting.sample(rng);
        auto p_rest1 = base.prob_mosq_find_rest_site.sample(rng);
        auto p_rest2 = base.prob_mosq_survival_resting.sample(rng);
        anoph_prob_mosq_resting[i] = p_rest1 * p_rest2;
    }
}

void PerHost::update(interventions::InterventionHost& host) {
    for (auto& active_component : active_components) {
        active_component->update(host);
    }
}

void PerHost::deploy_component(LocalRng& rng, const HumanVectorInterventionComponent& params, SimTime now) {
    // This adds per-host per-intervention details to the host's data set.
    // This data is never removed since it can contain per-host heterogeneity samples.
    for (auto& active_component : active_components) {
        if (active_component->id() == params.id()) {
            // already have a deployment for that description; just update it
            active_component->redeploy(rng, params, now);
            return;
        }
    }
    // no deployment for that description: must make a new one
    active_components.push_back(params.make_human_part(rng, now));
}

// Note: in the case an intervention is not present, we can use the approximation
// of Weibull decay over the time span now - sim::never()
// (easily large enough for conceivable Weibull params that the value is 0.0 when
// rounded to a double. Performance-wise it's perhaps slightly slower than using
// an if() when interventions aren't present.
double PerHost::ento_availability_het_vec_itv(size_t species, SimTime now) const {
    double alpha_i = anoph_ento_availability[species];
    for (const auto& active_component : active_components) {
        alpha_i *= active_component->relative_attractiveness(species, now);
    }
    return alpha_i;
}
double PerHost::prob_mosq_biting(size_t species, SimTime now) const {
    double p_b_i = anoph_prob_mosq_biting[species];
    for (const auto& active_component : active_components) {
        p_b_i *= active_component->preprandial_survival_factor(species, now);
    }
    return p_b_i;
}
double PerHost::prob_mosq_resting(size_t species, SimTime now) const {
    double p_rest = anoph_prob_mosq_resting[species];
    for (const auto& active_component : active_components) {
        p_rest *= active_component->postprandial_survival_factor(species, now);
    }
    return p_rest;
}

double PerHost::rel_mosq_fecundity(size_t species, SimTime now) const {
    double rel_fecundity = 1.0;
    for (const auto& active_component : active_components) {
        rel_fecundity *= active_component->rel_fecundity(species, now);
    }
    return rel_fecundity;
}

bool PerHost::has_active_interv(interventions::component_types::Type type,
                                const interventions::InterventionManager& interventions) const {
    for (const auto& active_component : active_components) {
        if (active_component->is_deployed()) {
            if (interventions.get_component(active_component->id()).component_type() == type)
                return true;
        }
    }
    return false;
}

void PerHost::checkpoint_intervs(std::ostream& stream) {
    active_components.size() & stream;
    for (auto& active_component : active_components) {
        active_component & stream;
    }
}
void PerHost::checkpoint_intervs(std::istream& stream, const interventions::InterventionManager& interventions) {
    size_t l = 0;
    l & stream;
    validate_list_size(l);
    active_components.clear();
    for (size_t i = 0; i < l; ++i) {
        const interventions::ComponentId id(stream);
        try {
            const interventions::HumanInterventionComponent& gen_params = interventions.get_component(id); // may throw
            const auto* params = dynamic_cast<const HumanVectorInterventionComponent*>(&gen_params);
            if (params == nullptr)
                throw util::BaseException(""); // see catch block below
            active_components.push_back(params->make_human_part(stream, id));
        } catch (util::BaseException& e) {
            // two causes, both boil down to index being wrong
            throw util::CheckpointError("bad value in checkpoint file");
        }
    }
}

}
