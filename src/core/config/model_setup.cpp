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

#include "core/config/model_setup.h"
#include "core/util/errors.h"

namespace OM::config { // NOLINT(readability-identifier-naming)

namespace {

ExpandedModelSetup base_model() {
    return {.interval = 5,
            .preset_parameters = {{.number = 1, .value = 0.050736},
                                  {.number = 2, .value = 0.03247},
                                  {.number = 3, .value = 0.138161050830301},
                                  {.number = 4, .value = 1514.385853233699891},
                                  {.number = 5, .value = 2.03692533424484},
                                  {.number = 6, .value = 10.173598698525799},
                                  {.number = 7, .value = 35158523.31132510304451},
                                  {.number = 8, .value = 97.334652723897705},
                                  {.number = 9, .value = 2.33031045876193},
                                  {.number = 10, .value = 2.53106547375805},
                                  {.number = 11, .value = 0.655747311168152},
                                  {.number = 12, .value = 0.916181104713054},
                                  {.number = 13, .value = 6502.26335600001039},
                                  {.number = 14, .value = 142601.912520000012591},
                                  {.number = 15, .value = 0.177378570987455},
                                  {.number = 16, .value = 1.0},
                                  {.number = 17, .value = 0.736202},
                                  {.number = 18, .value = 0.018777338},
                                  {.number = 19, .value = 49.539046599999999},
                                  {.number = 20, .value = 4.79610772546704},
                                  {.number = 21, .value = 784455.599999999976717},
                                  {.number = 22, .value = 1},
                                  {.number = 23, .value = 0},
                                  {.number = 24, .value = 0.0968},
                                  {.number = 25, .value = 0.275437402},
                                  {.number = 26, .value = 0.596539864},
                                  {.number = 27, .value = 0},
                                  {.number = 28, .value = 296.302437899999973},
                                  {.number = 30, .value = 0.117383}},
            .options = {{.name = "MAX_DENS_CORRECTION", .value = false},
                        {.name = "INNATE_MAX_DENS", .value = false},
                        {.name = "INDIRECT_MORTALITY_FIX", .value = false},
                        {.name = "HEALTH_SYSTEM_MEMORY_FIX", .value = false}}};
}

ExpandedModelSetup named_model(const std::optional<std::string>& name) {
    if (!name.has_value())
        return {};
    if (*name == "base")
        return base_model();
    throw util::XmlScenarioError("Unrecognized model name: " + *name);
}

}

ExpandedModelSetup expand_named_model(const ModelSetup& setup) {
    if (!setup.name.has_value() && !setup.parameters.has_value())
        throw util::XmlScenarioError("a model setup needs a model name or parameters");
    ExpandedModelSetup out = named_model(setup.name);
    if (setup.parameters.has_value())
        out.interval = setup.parameters->interval;
    out.options.insert(out.options.end(), setup.options.begin(), setup.options.end());
    return out;
}

}
