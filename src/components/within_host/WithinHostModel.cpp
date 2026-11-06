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
#include "components/pkpd/PkPdParams.h"
#include "core/config/health_system.h"
#include "core/config/within_host.h"
#include "monitoring/Monitoring.h"
#include "core/util/UnitParse.h"
#include "core/util/errors.h"

#include <cassert>
#include <optional>
#include <string>
#include <utility>

namespace OM::WithinHost {

namespace {

SimTime read_latent_p(const std::optional<config::ModelParameters>& model_parameters, const Clock& clock,
                      const util::CommandLineOptions& command_line) {
    // Default value to use if no <parameters> element is present in XML.
    SimTime latent_p = unit_parse::read_short_duration("15d", unit_parse::DAYS, clock, command_line);
    try {
        if (model_parameters) {
            latent_p =
                unit_parse::read_short_duration(model_parameters->latent_p, unit_parse::NONE, clock, command_line);
        }
    } catch (const util::FormatError& e) {
        throw util::XmlScenarioError(std::string("model/parameters/latentP: ").append(e.message()));
    }
    return latent_p;
}

bool any_patent_infected_measure_used(const mon::MonitoringState& monitoring) {
    return mon::is_used(monitoring, mon::measure("totalPatentInf")) ||
           mon::is_used(monitoring, mon::measure("totalPatentInf_Imported")) ||
           mon::is_used(monitoring, mon::measure("totalPatentInf_Introduced")) ||
           mon::is_used(monitoring, mon::measure("totalPatentInf_Indigenous"));
}

Pathogenesis::PathogenesisSetup pathogenesis_setup(const WithinHostSetup& setup) {
    return {.parameters = setup.parameters,
            .options = setup.options,
            .clinical = setup.clinical,
            .clock = setup.clock,
            .command_line = setup.command_line};
}

void set_falciparum_params(WithinHostModel& model, const WithinHostSetup& setup,
                           const Pathogenesis::PathogenesisModelRegistry& pathogenesis) {
    model.falciparum = FalciparumParams(*setup.parameters, *setup.options, *setup.genotypes, *setup.diagnostics,
                                        *setup.monitoring, *setup.clock);
    model.pathogenesis = std::move(*pathogenesis.create(setup.pathogenesis, pathogenesis_setup(setup)));
    model.falciparum.latent_p = read_latent_p(*setup.model_parameters, *setup.clock, *setup.command_line);
}

std::unique_ptr<WithinHostModel> make_vivax(const WithinHostSetup& setup, const InfectionModelRegistry& /*infections*/,
                                            const Pathogenesis::PathogenesisModelRegistry& /*pathogenesis*/) {
    assert(setup.genotypes->count() == 1);
    auto model = std::make_unique<WithinHostModel>();
    model->kind = WithinHostModel::Kind::Vivax;
    model->vivax =
        VivaxParams(setup.within_host->vivax, read_latent_p(*setup.model_parameters, *setup.clock, *setup.command_line),
                    setup.command_line->option(util::CommandLine::DeprecationWarnings), *setup.clock);
    model->pathogenesis = Pathogenesis::nmf_params(pathogenesis_setup(setup));
    return model;
}

std::unique_ptr<WithinHostModel> make_descriptive(const WithinHostSetup& setup,
                                                  const InfectionModelRegistry& /*infections*/,
                                                  const Pathogenesis::PathogenesisModelRegistry& pathogenesis) {
    auto model = std::make_unique<WithinHostModel>();
    set_falciparum_params(*model, setup, pathogenesis);
    model->kind = WithinHostModel::Kind::Descriptive;
    model->descriptive.infection =
        DescriptiveInfectionParams(*setup.parameters, *setup.options, *setup.command_line, *setup.clock);
    model->descriptive.report_patent_infected = any_patent_infected_measure_used(*setup.monitoring);
    return model;
}

std::unique_ptr<WithinHostModel> make_common(const WithinHostSetup& setup, const InfectionModelRegistry& infections,
                                             const Pathogenesis::PathogenesisModelRegistry& pathogenesis) {
    auto model = std::make_unique<WithinHostModel>();
    set_falciparum_params(*model, setup, pathogenesis);
    model->kind = WithinHostModel::Kind::Common;
    model->common = CommonWithinHostParams(setup.within_host->weight, *infections.create(setup.infection, setup),
                                           *setup.monitoring, *setup.clock, *setup.command_line);
    model->common.pk_pd = pk_pd::PkPdParams(setup.within_host->pharmacology, *setup.genotypes, *setup.command_line);
    return model;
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
    registry.add<WithinHostSetup>("descriptive", make_descriptive);
    registry.add<WithinHostSetup>("common", make_common);
    registry.add<WithinHostSetup>("vivax", make_vivax);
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
