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

#ifndef HMOD_IO_XML_WITHIN_HOST
#define HMOD_IO_XML_WITHIN_HOST

#include "core/config/within_host.h"

#include <vector>

namespace scnXml { // NOLINT(readability-identifier-naming)
class Diagnostic;
class Diagnostics;
class HypnozoiteReleaseDistribution;
class ParasiteGenetics;
class Scenario;
class Surveys;
class Vivax;
class Weight;
}

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

config::Diagnostic to_config(const scnXml::Diagnostic& diagnostic);
std::vector<config::Diagnostic> to_config(const scnXml::Diagnostics& diagnostics);
config::SurveyDiagnostic survey_diagnostic(const scnXml::Surveys& surveys);
config::ParasiteGenetics to_config(const scnXml::ParasiteGenetics& genetics);
config::HypnozoiteReleaseDistribution to_config(const scnXml::HypnozoiteReleaseDistribution& distribution);
config::Vivax to_config(const scnXml::Vivax& vivax);
config::HumanWeight to_config(const scnXml::Weight& weight);
config::WithinHost within_host_config(const scnXml::Scenario& scenario);

}

#endif
