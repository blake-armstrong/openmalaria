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

#ifndef HMOD_CONFIG_MODEL_SETUP
#define HMOD_CONFIG_MODEL_SETUP

#include "core/config/time.h"
#include <optional>
#include <string>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct ModelParameter {
    int number = 0;
    double value = 0.0;
    bool operator==(const ModelParameter&) const = default;
};

struct ModelParameters {
    int interval = 0;
    Duration latent_p;
    std::vector<ModelParameter> values;
    bool operator==(const ModelParameters&) const = default;
};

struct ModelOption {
    std::string name;
    bool value = true;
    bool operator==(const ModelOption&) const = default;
};

struct ModelSetup {
    std::optional<std::string> name;
    std::optional<ModelParameters> parameters;
    std::vector<ModelOption> options;
    int iseed = 0;
    bool operator==(const ModelSetup&) const = default;
};

struct ExpandedModelSetup {
    int interval = 0;
    std::vector<ModelParameter> preset_parameters;
    std::vector<ModelOption> options;
    bool operator==(const ExpandedModelSetup&) const = default;
};

ExpandedModelSetup expand_named_model(const ModelSetup& setup);

}

#endif
