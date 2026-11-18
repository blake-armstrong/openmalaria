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

#include "simulation/Model.h"

#include "components/clinical/NeonatalMortality.h"
#include "components/transmission/transmission.h"
#include "core/monitoring/cts_columns.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/random.h"
#include "monitoring/init.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace OM {

namespace {

size_t species_count(const config::Entomology& entomology) {
    if (const auto* vector = std::get_if<config::Vector>(&entomology.data))
        return vector->anopheles.size();
    return 1;
}

size_t drug_count(const config::WithinHost& within_host) {
    return within_host.pharmacology.has_value() ? within_host.pharmacology->drugs.size() : 1;
}

}

Model::Model(const config::Scenario& scenario, util::CommandLineOptions options) {
    ModelParts& p = model;
    p.command_line = std::move(options);
    p.entomology = scenario.entomology;
    p.continuous = scenario.monitoring.continuous;
    p.seed = static_cast<uint64_t>(scenario.model_setup.iseed);
    p.only_new_episode = scenario.monitoring.survey_options.only_new_episode;
    register_default_components(p.registries);

    const config::Entomology& entomology = scenario.entomology;
    p.genotypes = WithinHost::GenotypeRegistry(scenario.parasite_genetics, entomology, p.command_line);
    const config::ModelSetup& model_setup = scenario.model_setup;
    const config::ExpandedModelSetup model = config::expand_named_model(model_setup);
    const config::Demography& demography = scenario.demography;
    const config::Monitoring& monitoring_config = scenario.monitoring;

    p.time_settings.init(monitoring_config, model.interval, demography);
    p.time_settings.set_end_date(mon::read_survey_dates(p.surveys, monitoring_config, p.time_settings, p.command_line));

    p.parameters = Parameters(model.preset_parameters, model_setup.parameters);
    p.options = util::ModelOptionFlags(model.options, p.command_line, p.time_settings.one_ts());

    p.diagnostics = WithinHost::DiagnosticRegistry(p.parameters, p.options, scenario.diagnostics,
                                                   monitoring_config.surveys.diagnostic, scenario.analysis_no);

    const config::WithinHost& within_host_config = scenario.within_host;
    mon::init_reporting(p.surveys, monitoring_config.survey_options, species_count(entomology),
                        drug_count(within_host_config), p.genotypes.count(),
                        p.diagnostics.monitoring_diagnostic().allows_false_positives());

    if (demography.pop_size < 1)
        throw util::XmlScenarioError("demography.popSize must be at least 1");
    p.population_size = static_cast<size_t>(demography.pop_size);
    const int population_size = demography.pop_size;

    p.per_host_params = Transmission::make_per_host_params(scenario.availability_to_mosquitoes, entomology,
                                                           population_size, p.options, p.time_settings, p.command_line);
    p.infection_incidence = Host::InfectionIncidenceParams(p.parameters, p.options, p.time_settings);
    const config::Clinical& clinical_config = scenario.clinical;
    const WithinHost::WithinHostModelNames within_host_names = WithinHost::model_names(p.options);
    p.within_host =
        std::move(*p.registries.within_host.create(within_host_names.within_host,
                                                   WithinHost::WithinHostSetup{
                                                       .parameters = &p.parameters,
                                                       .options = &p.options,
                                                       .command_line = &p.command_line,
                                                       .genotypes = &p.genotypes,
                                                       .diagnostics = &p.diagnostics,
                                                       .surveys = &p.surveys,
                                                       .within_host = &within_host_config,
                                                       .model_parameters = &model_setup.parameters,
                                                       .clinical = &clinical_config,
                                                       .clock = &p.time_settings,
                                                       .infection = within_host_names.infection,
                                                       .pathogenesis = WithinHost::Pathogenesis::model_name(p.options),
                                                   },
                                                   p.registries.infections, p.registries.pathogenesis));
    const config::HealthSystem& initial_health_system = scenario.health_system;
    const Clinical::ClinicalSetup clinical_setup{.parameters = &p.parameters,
                                                 .options = &p.options,
                                                 .command_line = &p.command_line,
                                                 .diagnostics = &p.diagnostics,
                                                 .clinical = &clinical_config,
                                                 .clock = &p.time_settings};
    p.clinical = std::move(
        *p.registries.clinical.create(Clinical::model_name(p.options, initial_health_system), clinical_setup));
    p.decision_trees = Clinical::DecisionTreeLibrary(p.diagnostics, p.within_host.common.pk_pd,
                                                     p.clinical.health_system_memory, p.interventions, p.time_settings);
    p.neonatal_diagnostic = &Host::neonatal_diagnostic(clinical_config, p.diagnostics);
    p.age_structure = AgeStructure(demography, p.time_settings);

    {
        const Clock clock(p.time_settings);
        util::MasterRngs rngs(p.seed);
        mon::CtsColumns columns;
        const std::unique_ptr<Transmission::TransmissionModel> transmission = Transmission::create_transmission_model(
            p.registries.transmission,
            Transmission::TransmissionSetup{.entomology = &p.entomology,
                                            .population_size = population_size,
                                            .genotypes = &p.genotypes,
                                            .options = &p.options,
                                            .clock = &clock,
                                            .print_annual_eir =
                                                p.command_line.option(util::CommandLine::PrintAnnualEir)},
            p.per_host_params, rngs.transmission, columns);
        p.annual_eir = transmission->annual_eir;
        if (p.command_line.option(util::CommandLine::PrintAnnualEir))
            logging::info("Total annual EIR: {:g}", p.annual_eir);

        SimTime warmup = p.time_settings.max_human_age();
        if (transmission->intervention_mode != Transmission::ForcedEir)
            warmup = std::max(warmup, Sim::from_years_i(55));
        p.warmup_length = Sim::from_years_i(static_cast<int>(std::ceil(Sim::in_years(warmup))));
    }

    const std::vector<const config::HealthSystem*> health_system_changes = p.interventions.init(
        scenario.interventions, p.registries.human_components, p.per_host_params, p.diagnostics, p.genotypes,
        p.within_host, p.decision_trees, p.options, p.command_line, p.time_settings, p.surveys);
    p.clinical.add_health_system(initial_health_system, p.decision_trees, p.within_host, p.interventions,
                                 p.time_settings, p.command_line);
    for (const config::HealthSystem* change : health_system_changes)
        p.clinical.add_health_system(*change, p.decision_trees, p.within_host, p.interventions, p.time_settings,
                                     p.command_line);
    mon::init_cohorts(p.surveys, monitoring_config,
                      [&p](const std::string& name) { return p.interventions.get_component_id(name).id; });
}

Model::~Model() = default;

}
