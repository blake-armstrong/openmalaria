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

#include "io/xml/model_setup.h"

#include "io/xml/time.h"
#include "schema/scenario.h"

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::ModelParameters to_config(const scnXml::Parameters& parameters, const LoadOptions& options) {
    config::ModelParameters out{.interval = parameters.getInterval(),
                                .latent_p = parse_whole_duration("model/parameters/latentP", parameters.getLatentp(),
                                                                 DefaultUnit::None, options)};
    for (const scnXml::Parameter& parameter : parameters.getParameter())
        out.values.push_back({.number = parameter.getNumber(), .value = parameter.getValue()});
    return out;
}

std::vector<config::ModelOption> to_config(const scnXml::OptionSet& options) {
    std::vector<config::ModelOption> out;
    for (const scnXml::Option& option : options.getOption())
        out.push_back({.name = option.getName(), .value = option.getValue()});
    return out;
}

config::ModelSetup model_setup_config(const scnXml::Model& model, const LoadOptions& options) {
    config::ModelSetup out{.iseed = model.getComputationParameters().getIseed()};
    if (model.getModelName().present())
        out.name = model.getModelName().get().getName();
    if (model.getParameters().present())
        out.parameters = to_config(model.getParameters().get(), options);
    if (model.getModelOptions().present())
        out.options = to_config(model.getModelOptions().get());
    return out;
}

}
