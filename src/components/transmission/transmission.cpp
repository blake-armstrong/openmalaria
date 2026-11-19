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

#include "components/model_parts.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/vectors.h"

#include <cassert>
#include <memory>
#include <string_view>
#include <variant>

namespace OM::Transmission {

namespace {

std::unique_ptr<TransmissionModel> make_non_vector(const config::Entomology& entomology, const ModelParts& model,
                                                   const Clock& clock, util::MasterRng& /*transmission_rng*/,
                                                   mon::CtsColumns& continuous) {
    const util::ModelOptionFlags& options = model.options;
    if (options.option(util::VectorLifeCycleModel) || options.option(util::VectorSimpleMpdModel))
        throw util::XmlScenarioError(
            "VECTOR_*_MODEL is only compatible with the vector model (and non-vector data is present).");
    return create_non_vector_model(entomology, model.genotypes.count(), model.per_host_params.adult_age(clock),
                                   options.option(util::VaccineGenotype), clock, continuous);
}

std::unique_ptr<TransmissionModel> make_vector(const config::Entomology& entomology, const ModelParts& model,
                                               const Clock& clock, util::MasterRng& transmission_rng,
                                               mon::CtsColumns& continuous) {
    return create_vector_model(entomology, static_cast<int>(model.population_size), model.per_host_params,
                               transmission_rng, model.genotypes, model.options, clock, continuous);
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
    registry.add<config::Entomology>("non_vector", make_non_vector);
    registry.add<config::Entomology>("vector", make_vector);
}

std::unique_ptr<TransmissionModel> create_unscaled_transmission_model(const ModelParts& model, const Clock& clock,
                                                                      util::MasterRng& transmission_rng,
                                                                      mon::CtsColumns& continuous) {
    const config::Entomology& entomology = model.entomology;
    return model.registries.transmission.create(model_name(entomology), entomology, model, clock, transmission_rng,
                                                continuous);
}

std::vector<SpeciesEir> species_annual_eir(const TransmissionModel& transmission) {
    std::vector<SpeciesEir> out;
    if (const auto* vector = dynamic_cast<const VectorModel*>(&transmission)) {
        for (const auto& species : vector->species)
            out.push_back({.name = species->mosq.name, .annual_eir = util::vectors::sum(species->species_eir)});
    }
    return out;
}

void scale_eir_to_config(TransmissionModel& transmission, const config::Entomology& entomology) {
    if (entomology.scaled_annual_eir.has_value()) {
        transmission.scale_eir(*entomology.scaled_annual_eir / transmission.annual_eir);
        assert(util::vectors::approx_equal(transmission.annual_eir, *entomology.scaled_annual_eir));
    }
}

std::unique_ptr<TransmissionModel> create_transmission_model(const ModelParts& model, const Clock& clock,
                                                             util::MasterRng& transmission_rng,
                                                             mon::CtsColumns& continuous) {
    std::unique_ptr<TransmissionModel> transmission =
        create_unscaled_transmission_model(model, clock, transmission_rng, continuous);
    scale_eir_to_config(*transmission, model.entomology);
    return transmission;
}

}
