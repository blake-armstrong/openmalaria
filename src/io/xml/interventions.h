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

#ifndef HMOD_IO_XML_INTERVENTIONS
#define HMOD_IO_XML_INTERVENTIONS

#include "core/config/interventions.h"

namespace scnXml { // NOLINT(readability-identifier-naming)
class HumanInterventionComponent;
class Screen;
class VaccineDescription;
class ITNDescription;
class IRSDescription;
class GVIDescription;
class Interventions;
class HumanInterventions;
class ImportedInfections;
class NonHumanHosts2;
class NonHumanHostsIntervention;
class VectorTrap;
}

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::HumanComponent to_config(const scnXml::HumanInterventionComponent& component);
config::Screen to_config(const scnXml::Screen& screen);
config::Vaccine to_config(const scnXml::VaccineDescription& vaccine);
config::Itn to_config(const scnXml::ITNDescription& itn);
config::Irs to_config(const scnXml::IRSDescription& irs);
config::Gvi to_config(const scnXml::GVIDescription& gvi);
config::Interventions to_config(const scnXml::Interventions& interventions);
config::HumanInterventions to_config(const scnXml::HumanInterventions& human);
config::ImportedInfections to_config(const scnXml::ImportedInfections& imported);
config::NonHumanHosts to_config(const scnXml::NonHumanHosts2& hosts);
config::NonHumanHostsModification to_config(const scnXml::NonHumanHostsIntervention& modification);
config::VectorTrapIntervention vector_trap_intervention(const scnXml::VectorTrap& trap);

}

#endif
