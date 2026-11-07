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

#include "components/within_host/Diagnostic.h"
#include "core/Parameters.h"
#include "core/util/random.h"
#include "core/util/errors.h"
#include "core/util/ModelOptions.h"
#include "core/util/CommandLine.h"
#include "core/util/logging.h"
#include "core/config/within_host.h"
#include <limits>

namespace OM::WithinHost {

// ———  Diagnostic (non-static)  ———

Diagnostic::Diagnostic(const Parameters& parameters, const util::ModelOptionFlags& options,
                       const config::Diagnostic& diagnostic)
    : specificity(std::numeric_limits<double>::quiet_NaN()), dens_lim(std::numeric_limits<double>::quiet_NaN()) {
    if (options.option(util::VivaxSimpleModel)) {
        return; // both parameters NaN (set above)
    }

    if (const auto* deterministic = std::get_if<config::DeterministicDiagnostic>(&diagnostic.test)) {
        dens_lim = deterministic->min_density;
    } else {
        const auto& stochastic = std::get<config::StochasticDiagnostic>(diagnostic.test);
        dens_lim = stochastic.dens_50;
        if (dens_lim == 0.0) {
            // The equation used for stochastic diagnostics breaks down when
            // dens=dens_lim=0 and for other cases the deterministic model is
            // the same when dens_lim=0.
        } else {
            specificity = stochastic.specificity;
            if (specificity < 0.0 || specificity > 1.0) {
                throw util::XmlScenarioError(std::string("diagnostics/diagnostic(")
                                                 .append(diagnostic.name)
                                                 .append("): specificity must be in range [0,1]"));
            }
        }
    }
    if (dens_lim < 0.0) {
        throw util::XmlScenarioError(
            std::string("diagnostics/diagnostic(").append(diagnostic.name).append("): must have density ≥ 0"));
    }

    // We use a bias factor to adjust the "units" used to specify the density
    // of this diagnostic, since estimates from Garki and the standard
    // non-Garki sources are not equivalent to those from the Malariatherapy
    // data (which is used internally).
    if (!diagnostic.units) {
        if (options.option(util::GarkiDensityBias)) {
            // User must be explicit in this case, because presumably the Garki
            // bias is to be used for some diagnostics but likely not all
            // (e.g. neonatal mortality).
            throw util::XmlScenarioError(
                "diagnostics/diagnostic(*)/units: must specify this attribute when GARKI_DENSITY_BIAS is set");
        }
        // otherwise we assume "Other"
        dens_lim *= parameters[Parameter::DensityBiasNonGarki];
    } else if (*diagnostic.units == "Other") {
        dens_lim *= parameters[Parameter::DensityBiasNonGarki];
    } else if (*diagnostic.units == "Garki") {
        dens_lim *= parameters[Parameter::DensityBiasGarki];
    } else {
        assert(*diagnostic.units == "Malariatherapy");
        // in this case we don't need to use a bias factor
    }

    uses_hrp2 = diagnostic.mechanism == "HRP2";
}

Diagnostic::Diagnostic(double min_dens) : specificity(std::numeric_limits<double>::quiet_NaN()), dens_lim(min_dens) {}

bool Diagnostic::is_positive(LocalRng& rng, double dens, double dens_hrp2) const {
    if (uses_hrp2) {
        assert(dens_hrp2 == dens_hrp2); // monitoring diagnostic passes NaN; use of HRP2 is not supported
        dens = dens_hrp2;
    }
    if ((std::isnan)(specificity)) {
        // use deterministic test
        return dens >= dens_lim;
    } else {
        // dens_lim is dens_50 in this case
        const double p_positive = 1.0 + specificity * (dens / (dens + dens_lim) - 1.0);
        //         double pPositive = (dens + dens_lim - dens_lim * specificity) / (dens + dens_lim);       // equivalent
        return rng.bernoulli(p_positive);
    }
}

bool Diagnostic::allows_false_positives() const {
    if ((std::isnan)(specificity))
        return dens_lim <= 0.0;
    return specificity < 1.0;
}

// ———  DiagnosticRegistry  ———

DiagnosticRegistry::DiagnosticRegistry(const Parameters& parameters, const util::ModelOptionFlags& options,
                                       const util::CommandLineOptions& command_line,
                                       const std::vector<config::Diagnostic>& diagnostics,
                                       const config::SurveyDiagnostic& surveys, std::optional<int> analysis_no) {
    for (const config::Diagnostic& diagnostic : diagnostics) {
        const bool inserted =
            diagnostic_set.insert(make_pair(diagnostic.name, Diagnostic(parameters, options, diagnostic))).second;
        if (!inserted) {
            throw util::XmlScenarioError(
                std::string("diagnostic with this name already set: ").append(diagnostic.name));
        }
    }

    if (options.option(util::VivaxSimpleModel)) {
        // So far the implemented Vivax code does not produce parasite
        // densities, thus this diagnostic model cannot be used.
        monitoring = &make_deterministic(std::numeric_limits<double>::quiet_NaN());
    } else if (surveys.detection_limit) {
        if (surveys.diagnostic) {
            throw util::XmlScenarioError("monitoring/surveys: do not "
                                         "specify both detectionLimit and diagnostic");
        }
        if (command_line.option(util::CommandLine::DeprecationWarnings)) {
            logging::warn("Deprecation warning: monitoring/surveys: "
                          "specification of \"diagnostic\" is suggested over \"detectionLimit\"");
        }

        // This controls whether the detection limit is specified relative to
        // the Garki or other methods.
        double densitybias = std::numeric_limits<double>::quiet_NaN();
        if (options.option(util::GarkiDensityBias)) {
            densitybias = parameters[Parameter::DensityBiasGarki];
        } else {
            if (analysis_no) {
                if ((*analysis_no >= 22) && (*analysis_no <= 30)) {
                    logging::warn("Warning: these analysis numbers used to mean "
                                  "use Garki density bias. If you do want to use this, "
                                  "specify the option GARKI_DENSITY_BIAS; if not, nothing's wrong.");
                }
            }
            densitybias = parameters[Parameter::DensityBiasNonGarki];
        }
        const double detection_limit = *surveys.detection_limit * densitybias;
        monitoring = &make_deterministic(detection_limit);
    } else {
        if (!surveys.diagnostic) {
            throw util::XmlScenarioError("monitoring/surveys: require "
                                         "either detectionLimit or diagnostic");
        }
        if (options.option(util::GarkiDensityBias)) {
            throw util::XmlScenarioError("Use of GARKI_DENSITY_BIAS is not "
                                         "appropriate when monitoring/surveys/diagnostic is used.");
        }
        monitoring = &get(*surveys.diagnostic);
    }

    if (monitoring->uses_hrp2) {
        throw util::XmlScenarioError("the diagnostic used for "
                                     "monitoring may not use HRP2 as its mechanism");
    }
}

const Diagnostic& DiagnosticRegistry::get(const std::string& name) const {
    auto it = diagnostic_set.find(name);
    if (it == diagnostic_set.end()) {
        throw util::XmlScenarioError(std::string("diagnostic not found: ").append(name));
    }
    return it->second;
}

const Diagnostic& DiagnosticRegistry::make_deterministic(double min_dens) {
    std::string name = ""; // anything not matching an existing name is fine
    assert(diagnostic_set.count(name) ==
           0); // we shouldn't need to call make_deterministic more than once, so I think this will do
    auto ret = diagnostic_set.insert(make_pair(std::move(name), Diagnostic(min_dens)));
    assert(ret.second);
    return ret.first->second;
}

}
