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

void check_model_options_and_params(const scnXml::Model& model) {
    const bool model_name = model.getModelName().present();
    const bool parameters = model.getParameters().present();
    const bool model_options = model.getModelOptions().present();
    if (!model_name && (!parameters || !model_options)) {
        throw util::XmlScenarioError(
            "If a model name is not specified then both <ModelOptions> and <parameters> must be specified");
    }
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
    return out;
}

config::Scenario load_scenario(const std::string& path, const LoadOptions& options) {
    const std::unique_ptr<scnXml::Scenario> scenario = parse_scenario(path);
    check_model_options_and_params(scenario->getModel());
    return to_config(*scenario, options);
}

}
