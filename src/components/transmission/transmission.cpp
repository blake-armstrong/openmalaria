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
#include "components/transmission/transmission.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/vectors.h"

#include <cassert>
#include <memory>
#include <string_view>
#include <variant>

namespace OM::Transmission {

namespace {

std::unique_ptr<TransmissionModel> make_non_vector(const TransmissionSetup& setup, const PerHostParams& per_host_params,
                                                   util::MasterRng& /*transmission_rng*/, mon::CtsColumns& continuous) {
    const util::ModelOptionFlags& options = *setup.options;
    if (options.option(util::VectorLifeCycleModel) || options.option(util::VectorSimpleMpdModel))
        throw util::XmlScenarioError(
            "VECTOR_*_MODEL is only compatible with the vector model (and non-vector data is present).");
    const Clock& clock = *setup.clock;
    return create_non_vector_model(*setup.entomology, setup.genotypes->count(), per_host_params.adult_age(clock),
                                   options.option(util::VaccineGenotype), clock, continuous);
}

std::unique_ptr<TransmissionModel> make_vector(const TransmissionSetup& setup, const PerHostParams& per_host_params,
                                               util::MasterRng& transmission_rng, mon::CtsColumns& continuous) {
    return create_vector_model(*setup.entomology, setup.population_size, per_host_params, transmission_rng,
                               *setup.genotypes, *setup.options, *setup.clock, *setup.command_line, continuous);
}

}

std::vector<config::AnophelesParams> sorted_anopheles(const config::Vector& vector) {
    std::vector<config::AnophelesParams> anopheles = vector.anopheles;
    if (anopheles.empty())
        throw util::XmlScenarioError("Can't use Vector model without data for at least one anopheles species!");
    if (std::ranges::any_of(
            anopheles, [](const config::AnophelesParams& anoph) { return !anoph.seasonality.annual_eir.has_value(); }))
        throw util::XmlScenarioError("entomology.anopheles.seasonality.annualEIR is required at the moment");
    std::ranges::sort(anopheles, anopheles_compare);
    return anopheles;
}

PerHostParams make_per_host_params(const config::AgeGroupValues& availability_to_mosquitoes,
                                   const config::Entomology& entomology, int population_size,
                                   const util::ModelOptionFlags& options, const TimeSettings& clock,
                                   const util::CommandLineOptions& command_line) {
    std::vector<PerHostAnophParams> species;
    std::map<std::string, size_t> species_index;
    if (const auto* vector = std::get_if<config::Vector>(&entomology.data)) {
        for (const config::AnophelesParams& anoph : sorted_anopheles(*vector)) {
            species_index[anoph.mosquito] = species.size();
            PerHostAnophParams& params = species.emplace_back(anoph.mosq, options);
            params.ento_availability_factor =
                Anopheles::availability_rates(mosquito_params(anoph), nhh_params(anoph)).human_factor(population_size);
        }
    }
    return {availability_to_mosquitoes, clock, command_line, std::move(species), std::move(species_index)};
}

std::string_view model_name(const config::Entomology& entomology) {
    if (std::holds_alternative<config::Vector>(entomology.data)) {
        return "vector";
    }
    return "non_vector";
}

void register_transmission_models(TransmissionModelRegistry& registry) {
    registry.add<TransmissionSetup>("non_vector", make_non_vector);
    registry.add<TransmissionSetup>("vector", make_vector);
}

std::unique_ptr<TransmissionModel> create_transmission_model(const TransmissionModelRegistry& registry,
                                                             const TransmissionSetup& setup,
                                                             const PerHostParams& per_host_params,
                                                             util::MasterRng& transmission_rng,
                                                             mon::CtsColumns& continuous) {
    const config::Entomology& entomology = *setup.entomology;
    std::unique_ptr<TransmissionModel> model =
        registry.create(model_name(entomology), setup, per_host_params, transmission_rng, continuous);

    if (entomology.scaled_annual_eir.has_value()) {
        model->scale_eir(*entomology.scaled_annual_eir / model->annual_eir);
        assert(util::vectors::approx_equal(model->annual_eir, *entomology.scaled_annual_eir));
    }

    if (setup.command_line->option(util::CommandLine::PrintAnnualEir)) {
        logging::info("Total annual EIR: {:g}", model->annual_eir);
    }

    return model;
}

}
