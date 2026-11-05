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

#ifndef HMOD_WITHIN_HOST_MODEL
#define HMOD_WITHIN_HOST_MODEL

#include "core/Global.h"
#include "core/config/model_setup.h"
#include "components/within_host/CommonWithinHost.h"
#include "components/within_host/DescriptiveWithinHost.h"
#include "components/within_host/Genotypes.h"
#include "components/clinical/pathogenesis/PathogenesisModel.h"
#include "components/within_host/Treatments.h"
#include "components/within_host/WHFalciparum.h"
#include "components/within_host/WHInterface.h"
#include "components/within_host/WHVivax.h"
#include "core/Parameters.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "core/util/random.h"

#include <cstdint>
#include <memory>

namespace OM {
namespace config {
struct Clinical;
struct WithinHost;
}
namespace WithinHost {

struct WithinHostModel {
    enum class Kind : std::uint8_t { Descriptive, Common, Vivax };

    WithinHostModel() = default;
    WithinHostModel(const OM::Parameters& parameters, const util::ModelOptionFlags& options,
                    const util::CommandLineOptions& command_line, const GenotypeRegistry& genotypes,
                    const DiagnosticRegistry& diagnostics, const mon::MonitoringState& monitoring,
                    const config::WithinHost& within_host,
                    const std::optional<config::ModelParameters>& model_parameters, const config::Clinical& clinical,
                    const Clock& clock);

    std::unique_ptr<WHInterface> create(util::LocalRng& rng, double comorbidity_factor) const;

    Kind kind = Kind::Descriptive;
    FalciparumParams falciparum;
    CommonWithinHostParams common;
    DescriptiveWithinHostParams descriptive;
    VivaxParams vivax;
    Pathogenesis::PathogenesisParams pathogenesis;
    TreatmentRegistry treatments;
};

}
}

#endif
