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

// The includes here are more for documentation than required.
#include "components/interventions/Interfaces.h"
#include "components/interventions/InterventionManager.h"
#include "core/util/ModelOptions.h"
#include "components/clinical/ESCaseManagement.h"
#include "components/clinical/ImmediateOutcomes.h"
#include "components/host/Human.h"
#include "components/transmission/TransmissionModel.h"
#include "components/within_host/Diagnostic.h"
#include "core/config/interventions.h"
#include "components/pkpd/PkPdParams.h"
#include "monitoring/Monitoring.h"
#include "core/util/random.h"

#include <algorithm>

namespace OM::interventions {
using Host::Human;
using WithinHost::Diagnostic;

// ———  Derivatives of HumanInterventionComponent  ———

class RecruitmentOnlyComponent : public HumanInterventionComponent {
public:
    RecruitmentOnlyComponent(ComponentId id) : HumanInterventionComponent(id) {}
    ~RecruitmentOnlyComponent() override = default;

    /// Reports to monitoring, nothing else
    void deploy(Host::Human& human, mon::DeployMethod method, VaccineLimits) const override {
        mon::record_deploy(mon::measure("nMassRecruitOnly"), mon::measure("nCtsRecruitOnly"), human, method);
    }

    component_types::Type component_type() const override { return component_types::RecruitOnly; }

    void print_details(std::ostream& out) const override { out << id().id << "\tRecruit only"; }
};

class ScreenComponent : public HumanInterventionComponent {
public:
    ScreenComponent(ComponentId id, const config::Screen& elt, const InterventionManager& manager,
                    const WithinHost::DiagnosticRegistry& diagnostics)
        : HumanInterventionComponent(id), diagnostic(diagnostics.get(elt.diagnostic)), positive(elt.positive, manager),
          negative(elt.negative, manager) {}

    void deploy(Human& human, mon::DeployMethod method, VaccineLimits vacc_limits) const override {
        mon::record_deploy(mon::measure("nMassScreenings"), mon::measure("nCtsScreenings"), human, method);
        if (human.within_host_model->diagnostic_result(human.intervention_rng, diagnostic)) {
            positive.deploy(human, method, vacc_limits);
        } else {
            negative.deploy(human, method, vacc_limits);
        }
    }

    component_types::Type component_type() const override { return component_types::SCREEN; }

    void print_details(std::ostream& out) const override { out << id().id << "\tScreen"; }

private:
    const Diagnostic& diagnostic;
    HumanIntervention positive, negative;
};

/// Simple treatment: no PK/PD, just remove parasites
class TreatSimpleComponent : public HumanInterventionComponent {
public:
    TreatSimpleComponent(ComponentId id, const config::dt::TreatSimple& elt, const util::ModelOptionFlags& options,
                         const Clock& clock, const util::CommandLineOptions& command_line)
        : HumanInterventionComponent(id) {
        //NOTE: this code is currently identical to that in CMDTTreatSimple
        try {
            SimTime dur_l = unit_parse::read_short_duration(elt.duration_liver, unit_parse::NONE, clock, command_line),
                    dur_b = unit_parse::read_short_duration(elt.duration_blood, unit_parse::NONE, clock, command_line);
            const SimTime neg1 = -clock.one_ts();
            if (dur_l < neg1 || dur_b < neg1) {
                throw util::XmlScenarioError("treatSimple: cannot have durationBlood or durationLiver less than -1");
            }
            if (options.option(util::VivaxSimpleModel)) {
                if (dur_l != Sim::zero() || dur_b != neg1)
                    throw util::UnimplementedException("vivax model only supports timestepsLiver=0, timestepsBlood=-1");
                // Actually, the model ignores these parameters; we just don't want somebody thinking it doesn't.
            }
            time_liver = dur_l;
            time_blood = dur_b;
        } catch (const util::FormatError& e) {
            throw util::XmlScenarioError(string("treatSimple: ").append(e.message()));
        }
    }

    void deploy(Human& human, mon::DeployMethod method, VaccineLimits) const override {
        mon::record_deploy(mon::measure("nMDAs"), mon::measure("nCtsMDA"), human, method);
        human.within_host_model->treat_simple(human, time_liver, time_blood);
    }

    component_types::Type component_type() const override { return component_types::TreatSimple; }

    void print_details(std::ostream& out) const override { out << id().id << "\ttreatSimple"; }

private:
    SimTime time_liver, time_blood;
};

//NOTE: this is similar to CMDTTreatPKPD, but supporting only a single "treatment"
class TreatPKPDComponent : public HumanInterventionComponent {
public:
    TreatPKPDComponent(ComponentId id, const config::dt::TreatPkpd& elt, const pk_pd::PkPdParams& pk_pd)
        : HumanInterventionComponent(id), schedule(pk_pd.courses.find_schedule(elt.schedule)),
          dosage(pk_pd.courses.find_dosages(elt.dosage)), delay_d(elt.delay_h / 24.0 /* convert to days */) {}

    void deploy(Human& human, mon::DeployMethod method, VaccineLimits) const override {
        mon::record_deploy(mon::measure("nMDAs"), mon::measure("nCtsMDA"), human, method);
        const double age = Sim::in_years(human.age(human.clock().now_or_ts1()));
        human.within_host_model->treat_pk_pd(schedule, dosage, age, delay_d);
    }

    component_types::Type component_type() const override { return component_types::TreatPkpd; }

    void print_details(std::ostream& out) const override { out << id().id << "\ttreatPKPD"; }

private:
    size_t schedule; // index of the schedule
    size_t dosage;   // name of the dosage table
    double delay_d;  // delay in days
};

class DecisionTreeComponent : public HumanInterventionComponent {
public:
    DecisionTreeComponent(ComponentId id, const config::DecisionTree& elt,
                          Clinical::DecisionTreeLibrary& decision_trees)
        : HumanInterventionComponent(id), tree(decision_trees.create(elt, false)) {}

    void deploy(Human& human, mon::DeployMethod method, VaccineLimits) const override {
        const Clinical::CMDTOut out = tree.exec(
            Clinical::CMHostData(human, human.intervention_rng, Sim::in_years(human.age(human.clock().now_or_ts1())),
                                 human.clinical_model->get_latest_state()));
        if (out.treated) {
            mon::record_deploy(mon::measure("nMDAs"), mon::measure("nCtsMDA"), human, method);
        }
        if (out.screened) {
            mon::record_deploy(mon::measure("nMassScreenings"), mon::measure("nCtsScreenings"), human, method);
        }
    }

    component_types::Type component_type() const override { return component_types::CmDt; }

    void print_details(std::ostream& out) const override { out << id().id << "\tDecision tree"; }

private:
    const Clinical::CMDecisionTree& tree;
};

class ClearImmunityComponent : public HumanInterventionComponent {
public:
    ClearImmunityComponent(ComponentId id) : HumanInterventionComponent(id) {}

    void deploy(Human& human, mon::DeployMethod method, VaccineLimits) const override {
        human.within_host_model->clear_immunity();
        //NOTE: not reported
    }

    component_types::Type component_type() const override { return component_types::ClearImmunity; }

    void print_details(std::ostream& out) const override { out << id().id << "\tclear immunity"; }
};

}
