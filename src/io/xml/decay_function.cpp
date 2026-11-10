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

#include "io/xml/decay_function.h"

#include "io/xml/optional_attribute.h"
#include "io/xml/time.h"
#include "schema/util.h"

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::DecayFunction to_config(const scnXml::DecayFunction& decay, const LoadOptions& options) {
    config::DecayFunction out{
        .function = decay.getFunction(),
        .k = decay.getK(),
        .cv = decay.getCV(),
        .increasing = decay.getIncreasing(),
        .initial_efficacy = decay.getInitialEfficacy(),
        .initial_concentration = optional_attribute(decay.getInitialConcentration()),
        .emax = optional_attribute(decay.getEmax()),
        .slope = optional_attribute(decay.getSlope()),
        .ic50 = optional_attribute(decay.getIC50()),
    };
    if (decay.getL().present())
        out.l = parse_fractional_duration("decay function: L", decay.getL().get(), DefaultUnit::Years, options);
    out.decay.reserve(decay.getDecay().size());
    for (const scnXml::DecayFunction& child : decay.getDecay())
        out.decay.push_back(to_config(child, options));
    return out;
}

}
