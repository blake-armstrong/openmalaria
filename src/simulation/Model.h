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

#ifndef H_OM_SIMULATION_MODEL
#define H_OM_SIMULATION_MODEL

#include "components/clinical/CMDecisionTree.h"
#include "components/clinical/ClinicalParams.h"
#include "components/host/InfectionIncidenceModel.h"
#include "components/host/PopulationAgeStructure.h"
#include "components/interventions/InterventionManager.h"
#include "components/registries.h"
#include "components/transmission/PerHost.h"
#include "components/within_host/Diagnostic.h"
#include "components/within_host/Genotypes.h"
#include "components/within_host/WithinHostModel.h"
#include "core/Clock.h"
#include "core/Global.h"
#include "core/Parameters.h"
#include "core/config/scenario.h"
#include "core/monitoring/surveys.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace OM {

class Model {
public:
    Model(const config::Scenario& scenario, util::CommandLineOptions options);
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&&) = delete;
    Model& operator=(Model&&) = delete;
    ~Model();

    const util::CommandLineOptions& command_line() const { return parts.command_line; }
    const ComponentRegistries& registries() const { return parts.registries; }
    const mon::Surveys& surveys() const { return parts.surveys; }
    const TimeSettings& time_settings() const { return parts.time_settings; }
    const util::ModelOptionFlags& options() const { return parts.options; }
    const Parameters& parameters() const { return parts.parameters; }
    const WithinHost::GenotypeRegistry& genotypes() const { return parts.genotypes; }
    const WithinHost::DiagnosticRegistry& diagnostics() const { return parts.diagnostics; }
    const WithinHost::WithinHostModel& within_host() const { return parts.within_host; }
    const Clinical::DecisionTreeLibrary& decision_trees() const { return parts.decision_trees; }
    const Clinical::ClinicalParams& clinical() const { return parts.clinical; }
    const WithinHost::Diagnostic& neonatal_diagnostic() const { return *parts.neonatal_diagnostic; }
    const Host::InfectionIncidenceParams& infection_incidence() const { return parts.infection_incidence; }
    const AgeStructure& age_structure() const { return parts.age_structure; }
    const Transmission::PerHostParams& per_host_params() const { return parts.per_host_params; }
    const interventions::InterventionManager& interventions() const { return parts.interventions; }
    const config::Entomology& entomology() const { return parts.entomology; }
    const std::optional<config::Continuous>& continuous() const { return parts.continuous; }
    size_t population_size() const { return parts.population_size; }
    uint64_t seed() const { return parts.seed; }
    bool survey_only_new_episode() const { return parts.only_new_episode; }
    double annual_eir() const { return parts.annual_eir; }
    SimTime human_warmup_length() const { return parts.warmup_length; }

private:
    struct Parts {
        util::CommandLineOptions command_line;
        ComponentRegistries registries;
        mon::Surveys surveys;
        TimeSettings time_settings;
        util::ModelOptionFlags options;
        Parameters parameters;
        WithinHost::GenotypeRegistry genotypes;
        WithinHost::DiagnosticRegistry diagnostics;
        WithinHost::WithinHostModel within_host;
        Clinical::DecisionTreeLibrary decision_trees;
        Clinical::ClinicalParams clinical;
        const WithinHost::Diagnostic* neonatal_diagnostic = nullptr;
        Host::InfectionIncidenceParams infection_incidence;
        AgeStructure age_structure;
        Transmission::PerHostParams per_host_params;
        interventions::InterventionManager interventions;
        config::Entomology entomology;
        std::optional<config::Continuous> continuous;
        size_t population_size = 0;
        uint64_t seed = 0;
        bool only_new_episode = false;
        double annual_eir = 0.0;
        SimTime warmup_length = 0;
    };

    Parts parts;
};

}

#endif
