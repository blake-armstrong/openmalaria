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

#include "components/model_parts.h"
#include "core/config/scenario.h"
#include "core/util/CommandLine.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace OM {

struct InterpolationSamples {
    std::string name;
    std::vector<std::pair<double, double>> samples;
};

class Model {
public:
    Model(const config::Scenario& scenario, util::CommandLineOptions options);
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&&) = delete;
    Model& operator=(Model&&) = delete;
    ~Model();

    const ModelParts& parts() const { return model; }
    const mon::Surveys& surveys() const { return model.surveys; }
    const TimeSettings& time_settings() const { return model.time_settings; }
    const util::ModelOptionFlags& options() const { return model.options; }
    uint64_t seed() const { return model.seed; }
    double annual_eir() const { return total_annual_eir; }
    const std::vector<Transmission::SpeciesEir>& species_annual_eir() const { return species_eir; }
    std::vector<std::string> genotype_table() const { return model.genotypes.table(); }
    std::vector<std::string> phenotype_mappings() const {
        return model.within_host.common.pk_pd.drugs.phenotype_mappings();
    }
    std::vector<std::string> intervention_description() const { return model.interventions.description(); }
    std::vector<InterpolationSamples> interpolation_samples() const;

private:
    ModelParts model;
    double total_annual_eir = 0.0;
    std::vector<Transmission::SpeciesEir> species_eir;
};

}

#endif
