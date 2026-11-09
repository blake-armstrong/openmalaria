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

#include "components/clinical/CMDecisionTree.h"
#include "components/clinical/ClinicalModel.h"
#include "components/within_host/WHInterface.h"
#include "components/within_host/Diagnostic.h"
#include "components/pkpd/PkPdParams.h"
#include "core/util/random.h"
#include "core/util/errors.h"
#include "core/util/UnitParse.h"
#include "components/interventions/Interfaces.h"
#include "components/interventions/InterventionManager.h"

#include <limits>
#include <list>
#include <vector>
#include <map>
#include <variant>

namespace OM::Clinical {

using WithinHost::Diagnostic;
using namespace OM::util;
using std::map;
using std::vector;

// ———  special 'multiple' node  ———

/**
 * Branch out to multiple descendants.
 */
class CMDTMultiple : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Multiple& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTMultiple*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (children.size() != p->children.size())
            return false;
        for (size_t i = 0; i < children.size(); ++i) {
            if (children[i] != p->children[i])
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        CMDTOut result(false);
        for (auto it : children) {
            const CMDTOut r2 = it->exec(host_data);
            result.treated = result.treated || r2.treated;
            result.screened = result.screened || r2.screened;
        }
        return result;
    }

private:
    CMDTMultiple() = default;

    using ChildrenT = vector<const CMDecisionTree*>;
    ChildrenT children;
};

// ———  branching nodes  ———

/**
 * Should the patient recieve first or second line treatment?
 */
class CMDTCaseType : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::CaseType& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTCaseType*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (first_line != p->first_line)
            return false;
        if (second_line != p->second_line)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        // Uses of this in complicated cases should trigger an exception during initialisation.
        assert((host_data.pg_state & Episode::Sick) && !(host_data.pg_state & Episode::Complicated));

        if (host_data.pg_state & Episode::SecondCase)
            return second_line.exec(host_data);
        else
            return first_line.exec(host_data);
    }

private:
    CMDTCaseType(const CMDecisionTree& first_line, const CMDecisionTree& second_line)
        : first_line(first_line), second_line(second_line) {}

    const CMDecisionTree& first_line;
    const CMDecisionTree& second_line;
};

/**
 * Should the patient recieve a different treatment based on its infection type?
 */
class CMDTInfectionOrigin : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::InfectionOrigin& node,
                                        bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTInfectionOrigin*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (imported != p->imported)
            return false;
        if (introduced != p->introduced)
            return false;
        if (indigenous != p->indigenous)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        const WithinHost::InfectionOrigin infection_origin = host_data.within_host().infection_origin();
        if (infection_origin == WithinHost::InfectionOrigin::Imported)
            return imported.exec(host_data);
        else if (infection_origin == WithinHost::InfectionOrigin::Introduced)
            return introduced.exec(host_data);
        else
            return indigenous.exec(host_data);
    }

private:
    CMDTInfectionOrigin(const CMDecisionTree& imported, const CMDecisionTree& introduced,
                        const CMDecisionTree& indigenous)
        : imported(imported), introduced(introduced), indigenous(indigenous) {}

    const CMDecisionTree &imported, &introduced, &indigenous;
};

/**
 * Use a diagnostic, and call another decision tree based on the outcome.
 */
class CMDTDiagnostic : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Diagnostic& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTDiagnostic*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (diagnostic != p->diagnostic)
            return false;
        if (positive != p->positive)
            return false;
        if (negative != p->negative)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        CMDTOut result;

        if (host_data.within_host().diagnostic_result(host_data.rng, diagnostic))
            result = positive.exec(host_data);
        else
            result = negative.exec(host_data);
        result.screened = true;

        return result;
    }

private:
    CMDTDiagnostic(const Diagnostic& diagnostic, const CMDecisionTree& positive, const CMDecisionTree& negative)
        : diagnostic(diagnostic), positive(positive), negative(negative) {}

    const Diagnostic& diagnostic;
    const CMDecisionTree& positive;
    const CMDecisionTree& negative;
};

class CMDTUncomplicated : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Uncomplicated& node,
                                        bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTUncomplicated*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (memory != p->memory)
            return false;
        if (positive != p->positive)
            return false;
        if (negative != p->negative)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        const Clinical::Episode& latest = host_data.human.clinical_model->get_latest_report();

        if (((host_data.pg_state & Episode::Sick) && !(host_data.pg_state & Episode::Complicated)) ||
            (host_data.pg_state & Episode::Malaria)) {
            if (latest.time + memory >= host_data.human.clock().now_or_ts0())
                return positive.exec(host_data);
            else
                return negative.exec(host_data);
        } else
            return negative.exec(host_data);
    }

private:
    CMDTUncomplicated(const SimTime memory, SimTime health_system_memory, const CMDecisionTree& positive,
                      const CMDecisionTree& negative)
        : memory(memory), positive(positive), negative(negative) {
        if (memory > health_system_memory)
            throw util::XmlScenarioError("<uncomplicated> memory parameter must be less than or equal to the "
                                         "healthsystem memory (hsmemory parameter)");
    }

    const SimTime memory;
    const CMDecisionTree& positive;
    const CMDecisionTree& negative;
};

class CMDTSevere : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Severe& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTSevere*>(&that);
        if (p == nullptr)
            return false; // different type of node
        // if( diagnostic != p->diagnostic ) return false;
        if (positive != p->positive)
            return false;
        if (negative != p->negative)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        CMDTOut result;

        if (host_data.pg_state & Episode::Complicated)
            result = positive.exec(host_data);
        else
            result = negative.exec(host_data);

        // result.screened = true;
        return result;
    }

private:
    CMDTSevere(const CMDecisionTree& positive, const CMDecisionTree& negative)
        : positive(positive), negative(negative) {}

    const CMDecisionTree& positive;
    const CMDecisionTree& negative;
};

/**
 * Choose a branch randomly.
 * 
 * TODO(optimisation): can we re-order the trees such that this can be abstracted out or
 * used only once?
 */
class CMDTRandom : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Random& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTRandom*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (branches.size() != p->branches.size())
            return false;
        for (auto it1 = branches.begin(), it2 = p->branches.begin(); it1 != branches.end(); ++it1, ++it2) {
            if (it1->first != it2->first)
                return false;
            if (it1->second != it2->second)
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        auto it = branches.upper_bound(host_data.rng.uniform_01());
        assert(it != branches.end());
        return it->second->exec(host_data);
    }

private:
    CMDTRandom() = default;

    // keys are cumulative probabilities; last entry should equal 1
    using BranchesT = map<double, const CMDecisionTree*>;
    BranchesT branches;
};

/**
 * Choose what to do based on the patient's age.
 */
class CMDTAge : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Age& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTAge*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (branches.size() != p->branches.size())
            return false;
        for (auto it1 = branches.begin(), it2 = p->branches.begin(); it1 != branches.end(); ++it1, ++it2) {
            if (it1->first != it2->first)
                return false;
            if (it1->second != it2->second)
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        // age is that of human at start of time step (i.e. may be as low as 0)
        auto it = branches.upper_bound(host_data.age_years);
        if (it == branches.end())
            throw TRACED_EXCEPTION("bad age-based decision tree switch", util::error::PkPd);
        return it->second->exec(host_data);
    }

private:
    CMDTAge() = default;

    // keys are upper bounds of age categories
    using BranchesT = map<double, const CMDecisionTree*>;
    BranchesT branches;
};

// ———  action nodes  ———

/** Do nothing. **/
class CMDTNoTreatment : public CMDecisionTree {
protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTNoTreatment*>(&that);
        return p != nullptr; // same type: is equivalent
    }

    CMDTOut exec(CMHostData host_data) const override { return CMDTOut(false); }
};

class CMDTReport : public CMDecisionTree {
public:
    explicit CMDTReport(const std::vector<config::dt::Report>& seq) {
        out_ids.reserve(seq.size());
        for (const config::dt::Report& report_elt : seq) {
            out_ids.push_back(report_elt.output_number);
        }
        assert(out_ids.size() > 0); // CMDTTreatPKPD should not be used in this case
    }

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTReport*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (out_ids.size() != p->out_ids.size())
            return false;
        for (auto it1 = out_ids.begin(), it2 = p->out_ids.begin(); it1 != out_ids.end(); ++it1, ++it2) {
            if (*it1 != *it2)
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        for (const std::optional<int> out_id : out_ids) {
            mon::record_event(host_data.human.monitoring(), mon::measure("nCMDTReport"),
                              host_data.human.monitoring_key(), 1, out_id);
        }
        return CMDTOut(false);
    }

private:
    vector<std::optional<int>> out_ids;
};

/** Report treament without affecting parasites. **/
class CMDTTreatFailure : public CMDecisionTree {
protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTTreatFailure*>(&that);
        return p != nullptr; // same type: is equivalent
    }

    CMDTOut exec(CMHostData host_data) const override { return CMDTOut(true /*report treatment*/); }
};

/**
 * Deliver one or more treatments via the PK/PD model.
 */
class CMDTTreatPKPD : public CMDecisionTree {
public:
    CMDTTreatPKPD(const pk_pd::CourseRegistry& courses, const std::vector<config::dt::TreatPkpd>& seq) {
        treatments.reserve(seq.size());
        for (const config::dt::TreatPkpd& treat_elt : seq) {
            treatments.emplace_back(courses, treat_elt.schedule, treat_elt.dosage, treat_elt.delay_h);
        }
        assert(treatments.size() > 0); // CMDTTreatPKPD should not be used in this case
    }

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTTreatPKPD*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (treatments.size() != p->treatments.size())
            return false;
        for (auto it1 = treatments.begin(), it2 = p->treatments.begin(); it1 != treatments.end(); ++it1, ++it2) {
            if (*it1 != *it2)
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        for (const TreatInfo& treatment : treatments) {
            host_data.within_host().treat_pk_pd(treatment.schedule, treatment.dosage, host_data.age_years,
                                                treatment.delay_h / 24.0);
        }
        return CMDTOut(true);
    }

private:
    struct TreatInfo {
        TreatInfo(const pk_pd::CourseRegistry& courses, const std::string& s, const std::string& d, double h)
            : schedule(courses.find_schedule(s)), dosage(courses.find_dosages(d)), delay_h(h) {}
        inline bool operator!=(const TreatInfo& that) const {
            return schedule != that.schedule || dosage != that.dosage || delay_h != that.delay_h;
        }
        size_t schedule; // index of the schedule
        size_t dosage;   // name of the dosage table
        double delay_h;  // delay in hours
    };
    vector<TreatInfo> treatments;
};

/**
 * Deliver one or more simple treatments
 */
class CMDTTreatSimple : public CMDecisionTree {
public:
    CMDTTreatSimple(const std::vector<config::dt::TreatSimple>& elt, const Clock& clock,
                    const util::CommandLineOptions& command_line)
        : time_liver(Sim::zero()), time_blood(Sim::zero()) {
        for (const auto& treat_elt : elt) {
            //NOTE: this code is currently identical to that in SimpleTreatComponent
            try {
                SimTime dur_l = unit_parse::read_short_duration(treat_elt.duration_liver, unit_parse::NONE, clock,
                                                                command_line),
                        dur_b = unit_parse::read_short_duration(treat_elt.duration_blood, unit_parse::NONE, clock,
                                                                command_line);
                const SimTime neg1 = -clock.one_ts();
                if (dur_l < neg1 || dur_b < neg1) {
                    throw util::XmlScenarioError(
                        "treatSimple: cannot have durationBlood or durationLiver less than -1");
                }
                time_liver.push_back(dur_l);
                time_blood.push_back(dur_b);
            } catch (const util::FormatError& e) {
                throw util::XmlScenarioError(std::string("treatSimple: ").append(e.message()));
            }
        }
    }

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTTreatSimple*>(&that);
        if (p == nullptr)
            return false; // different type of node
        return time_liver == p->time_liver && time_blood == p->time_blood;
    }

    CMDTOut exec(CMHostData host_data) const override {
        bool bs_treatment = false;
        for (size_t i = 0; i < time_liver.size(); i++) {
            bs_treatment = host_data.within_host().treat_simple(host_data.human, time_liver[i], time_blood[i]);
        }
        return CMDTOut(bs_treatment);
    }

private:
    vector<SimTime> time_liver, time_blood;
};

/**
 * Deploy one or more interventions.
 */
/*NOTE: we use interventions::HumanIntervention to read and sort the list of
 * interventions to be deployed, though we don't use pointers it finds. */
class CMDTDeploy : public CMDecisionTree, interventions::HumanIntervention {
public:
    CMDTDeploy(const std::vector<config::dt::Deploy>& seq, const interventions::InterventionManager& interventions)
        : HumanIntervention(seq, interventions) {}

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTDeploy*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (components.size() != p->components.size())
            return false;
        for (auto it1 = components.begin(), it2 = p->components.begin(); it1 != components.end(); ++it1, ++it2) {
            // here we can compare pointers since components are always de-duplicated
            if (*it1 != *it2)
                return false;
        }
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        deploy(host_data.human, mon::DeployMethod::Treat,
               interventions::VaccineLimits(/*default initialise: no limits*/));

        //NOTE: it's not intuitively obvious what value should be returned here
        // in the case of intervention deployment. This at least means that
        // repeat seekers get second-line treatment.
        return CMDTOut(false);
    }
};

class CMDTCohort : public CMDecisionTree {
public:
    static const CMDecisionTree& create(DecisionTreeLibrary& library, const config::dt::Cohort& node, bool is_uc);

protected:
    bool operator==(const CMDecisionTree& that) const override {
        if (this == &that)
            return true; // short cut: same object thus equivalent
        const auto* p = dynamic_cast<const CMDTCohort*>(&that);
        if (p == nullptr)
            return false; // different type of node
        if (!(component == p->component))
            return false;
        if (positive != p->positive)
            return false;
        if (negative != p->negative)
            return false;
        return true; // no tests failed; must be the same
    }

    CMDTOut exec(CMHostData host_data) const override {
        CMDTOut result;

        // Rely on the health system memory to not count the same episode twice
        if (host_data.human.is_in_sub_pop(component))
            result = positive.exec(host_data);
        else
            result = negative.exec(host_data);

        // result.screened = true;
        return result;
    }

private:
    CMDTCohort(const interventions::InterventionManager& interventions, const std::string& component,
               const CMDecisionTree& positive, const CMDecisionTree& negative)
        : component(interventions.get_component_id(component)), positive(positive), negative(negative) {}

    interventions::ComponentId component;
    const CMDecisionTree& positive;
    const CMDecisionTree& negative;
};

// ———  library  ———

// Saves a decision to the library, making it const.
// Also optimises away duplicates
const CMDecisionTree& DecisionTreeLibrary::save(std::unique_ptr<CMDecisionTree> decision) {
    // We search the library for a duplicate, and delete this one if there is
    // a duplicate. Note that this is not implemented efficiently, but a little
    // wasted time at start up is hardly a concern.
    for (auto& d : decisions) {
        if (*d == *decision) {
            return *d;
        }
    }

    // No match: add to the library.
    decisions.push_back(std::move(decision));
    return *decisions.back();
}

namespace {
template <class T> const T* non_empty(const config::DecisionTree::Node& node) {
    const auto* alternative = std::get_if<T>(&node);
    return alternative != nullptr && !alternative->empty() ? alternative : nullptr;
}
}

const CMDecisionTree& DecisionTreeLibrary::create(const config::DecisionTree& tree, bool is_uc) {
    const config::DecisionTree::Node& node = tree.node;
    if (const auto* n = std::get_if<config::dt::Multiple>(&node))
        return CMDTMultiple::create(*this, *n, is_uc);
    // branching nodes
    if (const auto* n = std::get_if<config::dt::CaseType>(&node))
        return CMDTCaseType::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::InfectionOrigin>(&node))
        return CMDTInfectionOrigin::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Diagnostic>(&node))
        return CMDTDiagnostic::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Uncomplicated>(&node))
        return CMDTUncomplicated::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Severe>(&node))
        return CMDTSevere::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Random>(&node))
        return CMDTRandom::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Age>(&node))
        return CMDTAge::create(*this, *n, is_uc);
    if (const auto* n = std::get_if<config::dt::Cohort>(&node))
        return CMDTCohort::create(*this, *n, is_uc);

    // action nodes
    if (std::holds_alternative<config::dt::NoTreatment>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTNoTreatment()));
    if (const auto* n = non_empty<std::vector<config::dt::Report>>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTReport(*n)));
    if (std::holds_alternative<config::dt::TreatFailure>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTTreatFailure()));
    if (const auto* n = non_empty<std::vector<config::dt::TreatPkpd>>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTTreatPKPD(pk_pd().courses, *n)));
    if (const auto* n = non_empty<std::vector<config::dt::TreatSimple>>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTTreatSimple(*n, clock(), command_line())));
    if (const auto* n = non_empty<std::vector<config::dt::Deploy>>(node))
        return save(std::unique_ptr<CMDecisionTree>(new CMDTDeploy(*n, *manager)));
    throw XmlScenarioError("unterminated decision tree");
}

const CMDecisionTree& CMDTMultiple::create(DecisionTreeLibrary& library, const config::dt::Multiple& node, bool is_uc) {
    std::unique_ptr<CMDTMultiple> self(new CMDTMultiple());
    for (const config::dt::CaseType& sn : node.case_type) {
        self->children.push_back(&CMDTCaseType::create(library, sn, is_uc));
    }
    for (const config::dt::InfectionOrigin& sn : node.infection_origin) {
        self->children.push_back(&CMDTInfectionOrigin::create(library, sn, is_uc));
    }
    for (const config::dt::Diagnostic& sn : node.diagnostic) {
        self->children.push_back(&CMDTDiagnostic::create(library, sn, is_uc));
    }
    for (const config::dt::Uncomplicated& sn : node.uncomplicated) {
        self->children.push_back(&CMDTUncomplicated::create(library, sn, is_uc));
    }
    for (const config::dt::Severe& sn : node.severe) {
        self->children.push_back(&CMDTSevere::create(library, sn, is_uc));
    }
    for (const config::dt::Random& sn : node.random) {
        self->children.push_back(&CMDTRandom::create(library, sn, is_uc));
    }
    for (const config::dt::Age& sn : node.age) {
        self->children.push_back(&CMDTAge::create(library, sn, is_uc));
    }
    for (const config::dt::Cohort& sn : node.cohort) {
        self->children.push_back(&CMDTCohort::create(library, sn, is_uc));
    }
    if (!node.treat_pkpd.empty()) {
        self->children.push_back(&library.save(
            std::unique_ptr<CMDecisionTree>(new CMDTTreatPKPD(library.pk_pd().courses, node.treat_pkpd))));
    }
    if (!node.treat_simple.empty()) {
        self->children.push_back(&library.save(std::unique_ptr<CMDecisionTree>(
            new CMDTTreatSimple(node.treat_simple, library.clock(), library.command_line()))));
    }
    if (!node.report.empty()) {
        self->children.push_back(&library.save(std::unique_ptr<CMDecisionTree>(new CMDTReport(node.report))));
    }
    if (!node.deploy.empty()) {
        self->children.push_back(&library.save(
            std::unique_ptr<CMDecisionTree>(new CMDTDeploy(node.deploy, library.intervention_manager()))));
    }
    return library.save(std::move(self));
}

const CMDecisionTree& CMDTCaseType::create(DecisionTreeLibrary& library, const config::dt::CaseType& node, bool is_uc) {
    if (!is_uc) {
        throw util::XmlScenarioError("decision tree: caseType can only be used for uncomplicated cases");
    }
    return library.save(std::unique_ptr<CMDecisionTree>(
        new CMDTCaseType(library.create(*node.first_line, is_uc), library.create(*node.second_line, is_uc))));
}

const CMDecisionTree& CMDTInfectionOrigin::create(DecisionTreeLibrary& library, const config::dt::InfectionOrigin& node,
                                                  bool is_uc) {
    return library.save(std::unique_ptr<CMDecisionTree>(
        new CMDTInfectionOrigin(library.create(*node.imported, is_uc), library.create(*node.introduced, is_uc),
                                library.create(*node.indigenous, is_uc))));
}

const CMDecisionTree& CMDTDiagnostic::create(DecisionTreeLibrary& library, const config::dt::Diagnostic& node,
                                             bool is_uc) {
    return library.save(std::unique_ptr<CMDecisionTree>(new CMDTDiagnostic(library.diagnostics().get(node.diagnostic),
                                                                           library.create(*node.positive, is_uc),
                                                                           library.create(*node.negative, is_uc))));
}

const CMDecisionTree& CMDTUncomplicated::create(DecisionTreeLibrary& library, const config::dt::Uncomplicated& node,
                                                bool is_uc) {
    return library.save(std::unique_ptr<CMDecisionTree>(new CMDTUncomplicated(
        unit_parse::read_short_duration(node.memory, unit_parse::STEPS, library.clock(), library.command_line()),
        library.health_system_memory(), library.create(*node.positive, is_uc), library.create(*node.negative, is_uc))));
}

const CMDecisionTree& CMDTSevere::create(DecisionTreeLibrary& library, const config::dt::Severe& node, bool is_uc) {
    return library.save(std::unique_ptr<CMDecisionTree>(
        new CMDTSevere(library.create(*node.positive, is_uc), library.create(*node.negative, is_uc))));
}

const CMDecisionTree& CMDTCohort::create(DecisionTreeLibrary& library, const config::dt::Cohort& node, bool is_uc) {
    return library.save(std::unique_ptr<CMDecisionTree>(new CMDTCohort(library.intervention_manager(), node.component,
                                                                       library.create(*node.positive, is_uc),
                                                                       library.create(*node.negative, is_uc))));
}

const CMDecisionTree& CMDTRandom::create(DecisionTreeLibrary& library, const config::dt::Random& node, bool is_uc) {
    std::unique_ptr<CMDTRandom> result(new CMDTRandom());

    double cum_p = 0.0;
    for (const config::dt::Outcome& outcome : node.outcomes) {
        cum_p += outcome.p;
        result->branches.insert(std::make_pair(cum_p, &library.create(*outcome.tree, is_uc)));
    }

    // Test cum_p is approx. 1.0 in case the input tree is wrong. We require no
    // less than one to make sure generated random numbers are not greater than
    // the last option.
    if (cum_p < 1.0 || cum_p > 1.001) {
        throw util::XmlScenarioError("decision tree (random node): expected probability sum to be 1.0 but found " +
                                     std::to_string(cum_p));
    }

    return library.save(std::move(result));
}

const CMDecisionTree& CMDTAge::create(DecisionTreeLibrary& library, const config::dt::Age& node, bool is_uc) {
    std::unique_ptr<CMDTAge> result(new CMDTAge());

    double last_age = std::numeric_limits<double>::quiet_NaN();
    const CMDecisionTree* last_node = nullptr;
    for (const config::dt::AgeGroup& age : node.groups) {
        if (last_age != last_age) {
            if (age.lower_bound != 0.0)
                throw util::XmlScenarioError("decision tree age switch must have first lower bound equal 0");
        } else {
            if (age.lower_bound <= last_age) {
                throw util::XmlScenarioError("decision tree age switch must list age groups in increasing order");
            }
            const double lb = age.lower_bound;
            result->branches.insert(std::make_pair(lb, last_node));
        }
        last_node = &library.create(*age.tree, is_uc);
        last_age = age.lower_bound;
    }
    const double no_lb = std::numeric_limits<double>::infinity();
    result->branches.insert(std::make_pair(no_lb, last_node));

    return library.save(std::move(result));
}

}
