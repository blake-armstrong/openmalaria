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

#include "io/xml/scenario.h"
#include "io/xml/age_group_values.h"
#include "io/xml/demography.h"
#include "io/xml/entomology.h"
#include "io/xml/health_system.h"
#include "io/xml/interventions.h"
#include "io/xml/model_setup.h"
#include "io/xml/monitoring.h"
#include "io/xml/optional_attribute.h"
#include "io/xml/within_host.h"
#include "schema/scenario.h"
#include "core/Parameters.h"
#include "core/util/ModelOptions.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/version.h"

#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

std::optional<std::string> schema_file_named_in(const std::string& path) {
    std::ifstream file_stream(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(file_stream), std::istreambuf_iterator<char>()};
    static const std::regex SchemaLocation(R"(schemaLocation\s*=\s*"[^"]*\s([^\s"]+)\s*")");
    std::smatch match;
    if (!std::regex_search(text, match, SchemaLocation))
        return std::nullopt;
    return match[1].str();
}

std::unique_ptr<scnXml::Scenario> parse_scenario(const std::string& path) {
    // Opening by filename causes a schema lookup in the scenario file's dir,
    // which does always work. Opening with a stream uses the working directory.

    // Note that the schema location can be set manually by passing properties,
    // but we won't necessarily have the right schema version associated with
    // the XML file in that case.
    std::ifstream file_stream(path, std::ios::binary);
    if (!file_stream.good()) {
        throw util::XmlScenarioError("Error: unable to open " + path);
    }
    std::unique_ptr<scnXml::Scenario> scenario;
    try {
        scenario = scnXml::parseScenario(file_stream);
    } catch (const ::xsd::cxx::tree::exception<char>&) {
        const std::optional<std::string> schema_file = schema_file_named_in(path);
        if (schema_file.has_value() && !std::filesystem::exists(*schema_file))
            throw util::SchemaFileMissing(*schema_file);
        throw;
    }
    file_stream.close();

    const int scenario_version = scenario->getSchemaVersion();

    if (scenario_version < util::SCHEMA_VERSION) {
        // Don't bother aborting. Mostly if something really is incompatible
        // loading will not succeed anyway.
        logging::warn("Warning: {} uses an old schema version (latest is {}).", path, util::SCHEMA_VERSION);
    } else if (scenario_version > util::SCHEMA_VERSION)
        throw util::XmlScenarioError("Error: new schema version unsupported");

    return scenario;
}

bool option_enabled(const std::vector<config::ModelOption>& options, std::string_view name) {
    bool enabled = false;
    for (const config::ModelOption& option : options) {
        if (option.name == name)
            enabled = option.value;
    }
    return enabled;
}

const config::LiverStageDrug* five_day_liver_stage_drug(const config::HealthSystem& health_system) {
    if (const auto* outcomes = std::get_if<config::ImmediateOutcomes>(&health_system.model))
        return outcomes->liver_stage_drug ? &*outcomes->liver_stage_drug : nullptr;
    if (const auto* tree = std::get_if<config::DecisionTree5Day>(&health_system.model))
        return tree->liver_stage_drug ? &*tree->liver_stage_drug : nullptr;
    return nullptr;
}

void warn_if_drug_used_for_uncomplicated(const config::HealthSystem& health_system) {
    const config::LiverStageDrug* drug = five_day_liver_stage_drug(health_system);
    if (drug != nullptr && drug->p_use_uncomplicated.value_or(0.0) > 0.0) {
        logging::warn("Deprecation warning: pUseUncomplicated is deprecated; it is "
                      "suggested to use the liver stage simple treatment option instead.");
    }
}

void warn_of_deprecated_features(const config::Scenario& scenario) {
    const config::ModelSetup& setup = scenario.model_setup;
    if (setup.parameters.has_value()) {
        for (const config::ModelParameter& parameter : setup.parameters->values) {
            if (!Parameters::is_known_number(parameter.number))
                logging::warn("Deprecation warning: <parameter> index{} is no longer used", parameter.number);
        }
    }
    for (const config::ModelOption& option : setup.options) {
        if (util::is_ignored_model_option(option.name))
            logging::warn("Deprecation warning: model option {} is no longer used", option.name);
    }
    const bool vivax = option_enabled(setup.options, "VIVAX_SIMPLE_MODEL");
    const bool event_scheduler = option_enabled(setup.options, "CLINICAL_EVENT_SCHEDULER");
    const config::SurveyDiagnostic& survey_diagnostic = scenario.monitoring.surveys.diagnostic;
    if (!vivax && survey_diagnostic.detection_limit.has_value() && !survey_diagnostic.diagnostic.has_value()) {
        logging::warn("Deprecation warning: monitoring/surveys: "
                      "specification of \"diagnostic\" is suggested over \"detectionLimit\"");
    }
    if (!event_scheduler && std::holds_alternative<config::ImmediateOutcomes>(scenario.health_system.model)) {
        logging::warn("Deprecation warning: healthSystem: use of ImmediateOutcomes can be replaced by the more "
                      "flexible DecisionTree5Day (optional)");
    }
    if (!scenario.clinical.neonatal_mortality_diagnostic.has_value()) {
        logging::warn("Deprecation warning: specification of the diagnostic "
                      "used by the Neonatal Mortality model is recommended "
                      "(model/clinical/neonatalMortality)");
    }
    if (vivax && !event_scheduler) {
        warn_if_drug_used_for_uncomplicated(scenario.health_system);
        for (const config::TimedChangeHealthSystem& change : scenario.interventions.change_hs)
            warn_if_drug_used_for_uncomplicated(change.health_system);
    }
}

void check_model_options_and_params(const scnXml::Model& model) {
    const bool model_name = model.getModelName().present();
    const bool parameters = model.getParameters().present();
    const bool model_options = model.getModelOptions().present();
    if (!model_name && (!parameters || !model_options)) {
        throw util::XmlScenarioError(
            "If a model name is not specified then both <ModelOptions> and <parameters> must be specified");
    }
}

config::ResourceFile read_resource(const std::string& resource_path, const std::string& name) {
    config::ResourceFile file{.path = resource_path + name, .text = {}};
    const std::ifstream stream(file.path, std::ios::binary);
    if (stream.good()) {
        std::ostringstream text;
        text << stream.rdbuf();
        file.text = std::move(text).str();
    }
    return file;
}

}

config::Scenario to_config(const scnXml::Scenario& scenario, const LoadOptions& options) {
    const scnXml::Model& model = scenario.getModel();
    config::Scenario out{
        .model_setup = model_setup_config(model, options),
        .analysis_no = optional_attribute(scenario.getAnalysisNo()),
        .demography = to_config(scenario.getDemography()),
        .entomology = to_config(scenario.getEntomology()),
        .monitoring = to_config(scenario.getMonitoring(), options),
        .availability_to_mosquitoes = to_config(model.getHuman().getAvailabilityToMosquitoes()),
        .clinical = to_config(model.getClinical(), options),
        .within_host = within_host_config(scenario),
        .health_system = to_config(scenario.getHealthSystem(), options),
        .interventions = to_config(scenario.getInterventions(), options),
    };
    if (scenario.getParasiteGenetics().present())
        out.parasite_genetics = to_config(scenario.getParasiteGenetics().get());
    if (scenario.getDiagnostics().present())
        out.diagnostics = to_config(scenario.getDiagnostics().get());
    if (options.deprecation_warnings)
        warn_of_deprecated_features(out);
    return out;
}

config::Scenario load_scenario(const std::string& path, const LoadOptions& options) {
    const std::unique_ptr<scnXml::Scenario> scenario = parse_scenario(path);
    check_model_options_and_params(scenario->getModel());
    config::Scenario out = to_config(*scenario, options);
    out.within_host.descriptive_densities = read_resource(options.resource_path, "densities.csv");
    out.within_host.empirical_auto_regression = read_resource(options.resource_path, "autoRegressionParameters.csv");
    return out;
}

}
