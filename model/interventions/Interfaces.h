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

#ifndef OM_INTERVENTIONS_INTERFACES
#define OM_INTERVENTIONS_INTERFACES

#include "Global.h"
#include "config/decision_tree.h"
#include "config/health_system.h"
#include "mon/Monitoring.h"
#include <schema/interventions.h>
#include <limits>

namespace scnXml {
class DeploymentBase;
}

namespace OM {
class Clock;
namespace Host {
class Human;
}
namespace interventions {

class InterventionManager;

/** Enumeration of all available components, in the order that these should be
 * deployed in within a single intervention. */
namespace component_types {
enum Type {
    RecruitOnly,   // selection for a sub-population (without other effects)
    SCREEN,        // screening, e.g. as part of MSAT
    TreatSimple,   // treatment using the simple model (e.g. for MDA)
    TreatPkpd,     // treatment using the PK/PD model (e.g. MDA)
    CmDt,          // execute a "case management" decision tree (e.g. MSAT or more complicated things)
    PEV,           // pre-erythrocytic vaccine
    BSV,           // blood-stage vaccine
    TBV,           // transmission-blocking vaccine
    IPT,           // intermittent preventative treatment
    ITN,           // insecticide treated net
    IRS,           // indoor residual spraying
    GVI,           // generic vector intervention
    ClearImmunity, // reset accumulated immunity to zero
};
}

/** Specifies limits on the number of existing doses when deciding whether to
 * vaccinate a human. */
struct VaccineLimits {
    VaccineLimits() : max_cum_doses(numeric_limits<uint32_t>::max()) {}
    void set(const scnXml::DeploymentBase&);
    uint32_t min_prev_doses{0}, max_cum_doses;
};

/** Essentially just an integer, used as a vector index.
 * 
 * This class wraps the integer to guard against unintended conversions to or
 * from an integer (which could be mis-use). */
struct ComponentId {
    explicit inline ComponentId(size_t id) : id(id) {}
    explicit inline ComponentId(istream& stream) { id & stream; }
    inline void operator&(istream& stream) { id & stream; }
    inline void operator&(ostream& stream) const { id & stream; }
    inline bool operator==(const ComponentId that) const { return id == that.id; }
    inline bool operator<(const ComponentId that) const { return id < that.id; }

    /// Special value indicating the whole population
    static ComponentId whole_pop() { return ComponentId{numeric_limits<uint32_t>::max()}; }

    size_t id{};
};

/** A description of one component of a human intervention.
 * 
 * Note that one component can have several "actions", but that deployment and
 * decay of these "actions" is usually related.
 * 
 * This is a base class. */
class HumanInterventionComponent {
public:
    virtual ~HumanInterventionComponent() = default;
    /** Don't copy (this may be possible but shouldn't be needed). */
    HumanInterventionComponent(const HumanInterventionComponent&) = delete;
    HumanInterventionComponent& operator=(const HumanInterventionComponent&) = delete;
    HumanInterventionComponent(HumanInterventionComponent&&) = delete;
    HumanInterventionComponent& operator=(HumanInterventionComponent&&) = delete;

    /** Deploy the component to a pre-selected human.
     * 
     * This may be called between updates (usual intervention deployment time)
     * or from case management. It should use time sim::nowOrTs1().
     * 
     * @param human Individual receiving the intervention
     * @param method Channel of deployment (mass, continuous)
     */
    virtual void deploy(Host::Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const = 0;

    /** Get the component identifier. */
    inline ComponentId id() const { return component_id; }

    /** Get the duration. */
    inline SimTime duration() const { return cohort_duration; }

    /** Returns the appropriate descriptor from the Component::Type enum.
     * 
     * This is only used a small number of times during setup, so doesn't need
     * to be fast. */
    virtual component_types::Type component_type() const = 0;

    virtual void print_details(std::ostream& out) const = 0;

    // Only for use by InterventionManager:
    inline void set_expire_after(SimTime duration) { cohort_duration = duration; }

protected:
    /** Construct (from a derived class).
     * 
     * @param id Component identifier; used as an identifier for cumulative
     *  deployment as well as to match human-specific components to general
     *  parameters (i.e. objects of the class extending this one).
     */
    explicit HumanInterventionComponent(ComponentId id) : component_id(id) {}

private:
    ComponentId component_id;
    SimTime cohort_duration = Sim::never();
};

/** A description of a human intervention (as a list of components). */
class HumanIntervention {
public:
    //NOTE: it would be preferable to use named constructors rather than rely
    // on selection of the correct overloaded constructor here, but doing so
    // would result in an extra copy without C++11's move semantics.

    /** Create from a list of XML elements: list of intervention components
     * with unconditional deployment (for triggered deployments). **/
    HumanIntervention(const xsd::cxx::tree::sequence<scnXml::Component>& component_list,
                      const InterventionManager& manager);
    /** Create from a list of XML elements: list of intervention components
     * and list of conditions of deployment. **/
    HumanIntervention(const xsd::cxx::tree::sequence<scnXml::Component>& component_list,
                      const xsd::cxx::tree::sequence<scnXml::Condition>& condition_list,
                      const InterventionManager& manager, mon::MonitoringState& monitoring);
    /** Create from a list of XML elements: list of intervention components
     * with unconditional deployment (for triggered deployments). **/
    HumanIntervention(const std::vector<config::dt::Deploy>& component_list, const InterventionManager& manager);
    HumanIntervention(const std::vector<std::string>& component_ids, const InterventionManager& manager);

    /** Deploy all components to a pre-selected human. */
    void deploy(Host::Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const;

    void print_details(std::ostream& out) const;

protected:
    // List of pointers to components. Does not manage memory (InterventionManager's humanComponents does that).
    vector<const HumanInterventionComponent*> components;
    // List of conditions of deployment. All must be satisfied to deploy.
    vector<size_t> conditions;
};

//TODO: this class is likely more complicated than it needs to be (e.g. SubList
// could just store ComponentId instead of inheriting HumanIntervention)
class TriggeredDeployments {
public:
    TriggeredDeployments(const std::vector<config::TriggeredDeploy>& deploy, const InterventionManager& manager,
                         const Clock& clock);

    void deploy(Host::Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const;

private:
    struct SubList : protected HumanIntervention {
        SubList(const config::TriggeredDeploy& elt, const InterventionManager& manager, const Clock& clock);

        // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
        void deploy(Host::Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const;

        // Deployment restrictions:
        SimTime min_age, max_age;
        double coverage;
    };

    vector<SubList> lists;
};

}
}
#endif
