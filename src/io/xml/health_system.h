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

#ifndef HMOD_IO_XML_HEALTH_SYSTEM
#define HMOD_IO_XML_HEALTH_SYSTEM

#include "core/config/health_system.h"
#include "io/xml/load_options.h"

namespace scnXml { // NOLINT(readability-identifier-naming)
class Clinical;
class HealthSystem;
class LiverStageDrug;
class TreatmentOption;
}

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::HealthSystem to_config(const scnXml::HealthSystem& health_system, const LoadOptions& options);
config::Clinical to_config(const scnXml::Clinical& clinical, const LoadOptions& options);
config::TreatmentOption to_config(const scnXml::TreatmentOption& option, const LoadOptions& options);
config::LiverStageDrug to_config(const scnXml::LiverStageDrug& drug);

}

#endif
