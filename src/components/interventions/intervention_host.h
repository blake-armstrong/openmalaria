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

#ifndef HMOD_INTERVENTIONS_INTERVENTION_HOST
#define HMOD_INTERVENTIONS_INTERVENTION_HOST

#include "components/interventions/Interfaces.h"
#include "core/Global.h"
#include "core/util/random.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>

namespace OM {         // NOLINT(readability-identifier-naming)
namespace WithinHost { // NOLINT(readability-identifier-naming)
class Diagnostic;
}
namespace Clinical {
class CMDecisionTree;
struct CMDTOut;
}
namespace Transmission { // NOLINT(readability-identifier-naming)
class HumanVectorInterventionComponent;
}

namespace interventions {

class PerHumanVaccine;

class InterventionHost {
public:
    virtual SimTime age(SimTime time) const = 0;
    virtual const Clock& clock() const = 0;
    virtual const mon::MonitoringState& monitoring() const = 0;
    virtual util::LocalRng& rng() = 0;

    virtual bool is_in_sub_pop(ComponentId id) const = 0;
    virtual void add_to_cohort(ComponentId id, SimTime duration) = 0;
    virtual void remove_from_cohort(ComponentId id) = 0;

    virtual void record_deploy(mon::Measure timed_measure, mon::Measure cts_measure, mon::DeployMethod method) = 0;
    virtual void record_event(mon::Measure measure) = 0;

    virtual bool diagnostic_result(const WithinHost::Diagnostic& diagnostic) = 0;
    virtual void treat_simple(SimTime time_liver, SimTime time_blood) = 0;
    virtual void treat_pk_pd(std::size_t schedule, std::size_t dosage, double age_years, double delay_d) = 0;
    virtual void clear_immunity() = 0;
    virtual Clinical::CMDTOut run_decision_tree(const Clinical::CMDecisionTree& tree) = 0;

    virtual PerHumanVaccine& per_human_vaccine() = 0;
    virtual void deploy_vector_component(const Transmission::HumanVectorInterventionComponent& component) = 0;

    virtual std::span<const double> ento_availability() const = 0;
    virtual std::span<const double> ento_availability_raw() const = 0;
    virtual std::map<ComponentId, double>& copula_gaussian_samples() = 0;
    virtual std::uint32_t& next_continuous_deployment() = 0;

protected:
    InterventionHost() = default;
    InterventionHost(const InterventionHost&) = default;
    InterventionHost(InterventionHost&&) = default;
    InterventionHost& operator=(const InterventionHost&) = default;
    InterventionHost& operator=(InterventionHost&&) = default;
    ~InterventionHost() = default;
};

}
}

#endif
