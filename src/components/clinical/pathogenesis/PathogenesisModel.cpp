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

#include "components/clinical/pathogenesis/Submodels.h"
#include "components/host/Human.h"
#include "core/monitoring/recorder.h"
#include "core/util/random.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"
#include "core/util/AgeGroupInterpolation.h"
#include "components/model_parts.h"
#include "core/Parameters.h"
#include "core/config/scenario.h"
#include "core/config/health_system.h"

#include <cmath>
using namespace std;

namespace OM::WithinHost::Pathogenesis {

using namespace OM::util;

PathogenesisParams nmf_params(const config::Clinical& clinical, const ModelParts& model) {
    PathogenesisParams params;
    if (model.options.option(util::NonMalariaFevers)) {
        if (!clinical.non_malaria_fevers) {
            throw util::XmlScenarioError("NonMalariaFevers element of model->clinical required");
        }
        params.nmf_incidence.set(clinical.non_malaria_fevers->incidence, "incidence", model.time_settings,
                                 model.command_line);
    }
    return params;
}

namespace {

std::unique_ptr<PathogenesisParams> falciparum_params(const config::Scenario& scenario, const ModelParts& model,
                                                      PathogenesisParams::Kind kind) {
    auto params = std::make_unique<PathogenesisParams>(nmf_params(scenario.clinical, model));
    const OM::Parameters& parameters = model.parameters;
    params->indir_risk_co_factor = 1 - exp(-parameters[Parameter::IndirectRiskCofactor]);
    params->severe_mal_threshold = parameters[Parameter::SevereMalariaThreshhold] + 1;
    params->comorb_intercept = 1 - exp(-parameters[Parameter::ComorbidityIntercept]);
    params->inv_crit_age_comorb = 1 / parameters[Parameter::CriticalAgeForComorbidity];
    params->kind = kind;
    return params;
}

std::unique_ptr<PathogenesisParams> make_pyrogen(const config::Scenario& scenario, const ModelParts& model) {
    auto params = falciparum_params(scenario, model, PathogenesisParams::Kind::Pyrogen);
    params->pyrogen = PyrogenParams(model.parameters, model.time_settings);
    return params;
}

std::unique_ptr<PathogenesisParams> make_mueller(const config::Scenario& scenario, const ModelParts& model) {
    auto params = falciparum_params(scenario, model, PathogenesisParams::Kind::Mueller);
    params->mueller = MuellerParams(model.parameters, model.time_settings);
    return params;
}

std::unique_ptr<PathogenesisParams> make_predetermined(const config::Scenario& scenario, const ModelParts& model) {
    auto params = falciparum_params(scenario, model, PathogenesisParams::Kind::Predetermined);
    params->pyrogen = PyrogenParams(model.parameters, model.time_settings);
    return params;
}

}

std::string_view model_name(const util::ModelOptionFlags& options) {
    if (options.option(util::PredeterminedEpisodes)) {
        return "predetermined";
    }
    if (options.option(util::MuellerPresentationModel)) {
        return "mueller";
    }
    return "pyrogen";
}

void register_pathogenesis_models(PathogenesisModelRegistry& registry) {
    registry.add<config::Scenario>("pyrogen", make_pyrogen);
    registry.add<config::Scenario>("mueller", make_mueller);
    registry.add<config::Scenario>("predetermined", make_predetermined);
}

std::unique_ptr<PathogenesisModel> PathogenesisParams::create(double comorbidity_factor) const {
    switch (kind) {
    case Kind::Predetermined:
        return std::make_unique<PredetPathogenesis>(*this, comorbidity_factor);
    case Kind::Mueller:
        return std::make_unique<MuellerPathogenesis>(*this, comorbidity_factor);
    case Kind::Pyrogen:
        return std::make_unique<PyrogenPathogenesis>(*this, comorbidity_factor);
    }
    throw TRACED_EXCEPTION_DEFAULT("unknown pathogenesis model kind");
}

Pathogenesis::State PathogenesisParams::sample_nmf(LocalRng& rng, double age_years) const {
    if (nmf_incidence.isSet()) {
        const double p_nmf = nmf_incidence.eval(age_years);
        if (rng.bernoulli(p_nmf))
            return Pathogenesis::StateNmf;
    }
    return Pathogenesis::None;
}

PathogenesisModel::PathogenesisModel(const PathogenesisParams& params, double comorbidity_factor)
    : comorbidity_factor(comorbidity_factor), pathogenesis_params(&params) {}

Pathogenesis::StatePair PathogenesisModel::determine_state(Host::Human& human, double age_years,
                                                           double time_step_max_density, double end_density,
                                                           bool is_doomed) {
    const double p_malaria_fever = get_p_episode(time_step_max_density, end_density);
    StatePair result;
    //TODO(performance): would using a single RNG sample and manipulating probabilities be faster?
    //Decide whether a clinical episode occurs and if so, which type
    if (human.host_rng.bernoulli(p_malaria_fever)) {
        const double pr_severe_episode =
            time_step_max_density / (time_step_max_density + params().severe_mal_threshold);
        const double comorb_factor = comorbidity_factor / (1.0 + age_years * params().inv_crit_age_comorb);
        const double p_coinfection = params().comorb_intercept * comorb_factor;

        // Expectation of a severe bout:
        const double ex_severe = pr_severe_episode + (1.0 - pr_severe_episode) * p_coinfection;
        mon::record_stat(human.recorder(), mon::measure("expectedSevere"), human.monitoring_key(), ex_severe);
        mon::record_stat(human.recorder(), mon::measure("expectedSevereWithoutComorbidities"), human.monitoring_key(),
                         pr_severe_episode);

        if (human.host_rng.bernoulli(pr_severe_episode))
            result.state = StateSevere;
        else {
            if (human.host_rng.bernoulli(p_coinfection))
                result.state = StateCoinfection;
            else
                result.state = StateMalaria;
        }

        // Indirect mortality:
        // IndirectRisk is the probability of dying from the indirect effects
        // of malaria conditional on not having an acute attack of malaria
        const double indirect_risk = params().indir_risk_co_factor * comorb_factor;
        if (!is_doomed) {
            mon::record_stat(human.recorder(), mon::measure("expectedIndirectDeaths"), human.monitoring_key(),
                             indirect_risk);
        }
        //NOTE: we could only evaluate indirectMortality if not already doomed,
        // except that (a) it affects random numbers, and (b) it affects
        // evaluation of uncomplicated cases with the 5-day HS when
        // indirectMortBugfix is not enabled.
        if (human.host_rng.bernoulli(indirect_risk))
            result.indirect_mortality = true;
    } else {
        result.state = params().sample_nmf(human.host_rng, age_years);
    }
    return result;
}

void PathogenesisModel::summarize(mon::Recorder&, mon::HostKey) {}

void PathogenesisModel::checkpoint(istream& stream) { comorbidity_factor & stream; }
void PathogenesisModel::checkpoint(ostream& stream) { comorbidity_factor & stream; }

}
