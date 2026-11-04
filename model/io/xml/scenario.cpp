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

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::Scenario to_config(const scnXml::Scenario& scenario) {
    const scnXml::Model& model = scenario.getModel();
    config::Scenario out{
        .model_setup = model_setup_config(model),
        .analysis_no = optional_attribute(scenario.getAnalysisNo()),
        .demography = to_config(scenario.getDemography()),
        .entomology = to_config(scenario.getEntomology()),
        .monitoring = to_config(scenario.getMonitoring()),
        .availability_to_mosquitoes = to_config(model.getHuman().getAvailabilityToMosquitoes()),
        .clinical = to_config(model.getClinical()),
        .within_host = within_host_config(scenario),
        .health_system = to_config(scenario.getHealthSystem()),
        .interventions = to_config(scenario.getInterventions()),
    };
    if (scenario.getParasiteGenetics().present())
        out.parasite_genetics = to_config(scenario.getParasiteGenetics().get());
    if (scenario.getDiagnostics().present())
        out.diagnostics = to_config(scenario.getDiagnostics().get());
    return out;
}

}
