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

#include "components/within_host/WithinHostModel.h"

#include "components/within_host/Genotypes.h"
#include "components/infection/CommonInfectionModel.h"
#include "components/infection/DescriptiveInfection.h"
#include "components/clinical/pathogenesis/PathogenesisModel.h"
#include "components/model_parts.h"
#include "components/pkpd/PkPdParams.h"
#include "core/config/health_system.h"
#include "core/config/scenario.h"
#include "core/config/within_host.h"
#include "core/monitoring/surveys.h"
#include "core/util/errors.h"

#include <cassert>
#include <optional>
#include <string>
#include <utility>

namespace OM::WithinHost {

namespace {

SimTime read_latent_p(const std::optional<config::ModelParameters>& model_parameters, const TimeSettings& clock) {
    constexpr config::Duration WithoutParameters{.value = 15.0, .unit = config::DurationUnit::Days};
    return clock.to_steps(model_parameters ? model_parameters->latent_p : WithoutParameters);
}

bool any_patent_infected_measure_used(const mon::Surveys& surveys) {
    return mon::measure_reported(surveys, mon::measure("totalPatentInf")) ||
           mon::measure_reported(surveys, mon::measure("totalPatentInf_Imported")) ||
           mon::measure_reported(surveys, mon::measure("totalPatentInf_Introduced")) ||
           mon::measure_reported(surveys, mon::measure("totalPatentInf_Indigenous"));
}

void set_falciparum_params(WithinHostModel& within_host, const config::Scenario& scenario, const ModelParts& model) {
    within_host.falciparum = FalciparumParams(model.parameters, model.options, model.genotypes, model.diagnostics,
                                              model.surveys, model.time_settings);
    within_host.pathogenesis =
        std::move(*model.registries.pathogenesis.create(Pathogenesis::model_name(model.options), scenario, model));
    within_host.falciparum.latent_p = read_latent_p(scenario.model_setup.parameters, model.time_settings);
}

std::unique_ptr<WithinHostModel> make_vivax(const config::Scenario& scenario, const ModelParts& model) {
    assert(model.genotypes.count() == 1);
    auto within_host = std::make_unique<WithinHostModel>();
    within_host->kind = WithinHostModel::Kind::Vivax;
    within_host->vivax =
        VivaxParams(scenario.within_host.vivax, read_latent_p(scenario.model_setup.parameters, model.time_settings),
                    model.time_settings);
    within_host->pathogenesis = Pathogenesis::nmf_params(scenario.clinical, model);
    return within_host;
}

std::unique_ptr<WithinHostModel> make_descriptive(const config::Scenario& scenario, const ModelParts& model) {
    auto within_host = std::make_unique<WithinHostModel>();
    set_falciparum_params(*within_host, scenario, model);
    within_host->kind = WithinHostModel::Kind::Descriptive;
    within_host->descriptive.infection =
        DescriptiveInfectionParams(model.parameters, model.options, model.command_line, model.time_settings);
    within_host->descriptive.report_patent_infected = any_patent_infected_measure_used(model.surveys);
    return within_host;
}

std::unique_ptr<WithinHostModel> make_common(const config::Scenario& scenario, const ModelParts& model) {
    auto within_host = std::make_unique<WithinHostModel>();
    set_falciparum_params(*within_host, scenario, model);
    within_host->kind = WithinHostModel::Kind::Common;
    within_host->common = CommonWithinHostParams(
        scenario.within_host.weight,
        *model.registries.infections.create(model_names(model.options).infection, scenario, model), model.surveys,
        model.time_settings, model.command_line);
    within_host->common.pk_pd =
        pk_pd::PkPdParams(scenario.within_host.pharmacology, model.genotypes, model.command_line);
    return within_host;
}

}

WithinHostModelNames model_names(const util::ModelOptionFlags& options) {
    if (options.option(util::VivaxSimpleModel)) {
        return {.within_host = "vivax", .infection = {}};
    }
    if (options.option(util::DummyWithinHostModel)) {
        return {.within_host = "common", .infection = "dummy"};
    }
    if (options.option(util::EmpiricalWithinHostModel)) {
        return {.within_host = "common", .infection = "empirical"};
    }
    if (options.option(util::MolineauxWithinHostModel)) {
        return {.within_host = "common", .infection = "molineaux"};
    }
    if (options.option(util::PennyWithinHostModel)) {
        return {.within_host = "common", .infection = "penny"};
    }
    return {.within_host = "descriptive", .infection = {}};
}

void register_within_host_models(WithinHostModelRegistry& registry) {
    registry.add<config::Scenario>("descriptive", make_descriptive);
    registry.add<config::Scenario>("common", make_common);
    registry.add<config::Scenario>("vivax", make_vivax);
}

std::unique_ptr<WHInterface> WithinHostModel::create(util::LocalRng& rng, double comorbidity_factor) const {
    switch (kind) {
    case Kind::Vivax:
        return std::make_unique<WHVivax>(vivax, pathogenesis, treatments, rng, comorbidity_factor);
    case Kind::Common:
        return std::make_unique<CommonWithinHost>(falciparum, pathogenesis, treatments, common, rng,
                                                  comorbidity_factor);
    case Kind::Descriptive:
        return std::make_unique<DescriptiveWithinHostModel>(falciparum, pathogenesis, treatments, descriptive, rng,
                                                            comorbidity_factor);
    }
    throw TRACED_EXCEPTION_DEFAULT("unknown within-host model kind");
}

}
