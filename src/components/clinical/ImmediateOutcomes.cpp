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

#include "components/clinical/ImmediateOutcomes.h"
#include "core/config/health_system.h"

#include <cmath>
#include "components/within_host/WithinHostModel.h"
#include "core/util/errors.h"
#include "core/util/ModelOptions.h"
#include "core/util/random.h"

namespace OM::Clinical {
using namespace ::OM::util;

// ———  static, utility functions  ———

double get_health_system_acr_by_name(const config::TreatmentDetails& td, const std::string& drug) {
    double val = NAN;
    if (drug == "CQ")
        val = td.cq.value_or(0);
    else if (drug == "SP")
        val = td.sp.value_or(0);
    else if (drug == "AQ")
        val = td.aq.value_or(0);
    else if (drug == "SPAQ")
        val = td.spaq.value_or(0);
    else if (drug == "ACT")
        val = td.act.value_or(0);
    else if (drug == "QN")
        val = td.qn.value_or(0);
    else if (drug == "selfTreatment")
        val = td.self_treatment;
    else {
        throw util::XmlScenarioError("healthSystem.drugRegimen: firstLine / secondLine / inpatient has bad value");
    }

    if (!(val >= 0.0 && val <= 1.0)) {
        throw util::XmlScenarioError(std::string("healthSystem initialACR/compliance/nonCompliersEffective: ")
                                         .append(drug)
                                         .append(" value must be in range [0,1]"));
    }
    return val;
}

const std::optional<config::TreatmentOption>&
get_health_system_treatment_optional(const config::TreatmentActions& treat_acts, const std::string& drug) {
    if (drug == "CQ")
        return treat_acts.cq;
    if (drug == "SP")
        return treat_acts.sp;
    if (drug == "AQ")
        return treat_acts.aq;
    if (drug == "SPAQ")
        return treat_acts.spaq;
    if (drug == "ACT")
        return treat_acts.act;
    if (drug == "QN")
        return treat_acts.qn;
    throw util::XmlScenarioError("healthSystem.drugRegimen: firstLine / secondLine / inpatient has bad value");
}
WithinHost::TreatmentId get_health_system_treatment_by_name(const config::TreatmentActions& treat_acts,
                                                            const std::string& drug,
                                                            WithinHost::WithinHostModel& within_host,
                                                            const interventions::InterventionManager& interventions,
                                                            const TimeSettings& clock) {
    const std::optional<config::TreatmentOption>& elt = get_health_system_treatment_optional(treat_acts, drug);
    if (!elt.has_value())
        throw util::XmlScenarioError(
            std::string("healthSystem.treatmentActions: description required for ").append(drug));
    return within_host.treatments.add(*elt, interventions, clock);
}

// ———  static, init  ———

void ClinicalParams::set_immediate_outcomes(HealthSystemParams& out, const config::ImmediateOutcomes& hs_description,
                                            WithinHost::WithinHostModel& within_host,
                                            const interventions::InterventionManager& interventions,
                                            const TimeSettings& clock) const {
    const std::string &first_line = hs_description.drug_regimen.first_line,
                      &second_line = hs_description.drug_regimen.second_line,
                      &inpatient = hs_description.drug_regimen.inpatient;

    // ———  calculate probability of getting treatment  ———

    const double access_uc_official1 = hs_description.p_seek_official_care_uncomplicated1;
    const double access_uc_official2 = hs_description.p_seek_official_care_uncomplicated2;
    // Note: this asymmetry is historical, and probably matters little:
    out.five_day.access_uc_self_treat[FirstLine] = hs_description.p_self_treat_uncomplicated;
    out.five_day.access_uc_self_treat[SecondLine] = 0.0;
    out.five_day.access_uc_any[FirstLine] = access_uc_official1 + out.five_day.access_uc_self_treat[FirstLine];
    out.five_day.access_uc_any[SecondLine] = access_uc_official1 + out.five_day.access_uc_self_treat[SecondLine];
    out.five_day.access_severe = hs_description.p_seek_official_care_severe;

    if (access_uc_official1 < 0.0 || out.five_day.access_uc_self_treat[FirstLine] < 0.0 ||
        out.five_day.access_uc_any[FirstLine] > 1.0 || access_uc_official2 < 0.0 ||
        out.five_day.access_uc_self_treat[SecondLine] < 0.0 || out.five_day.access_uc_any[SecondLine] > 1.0 ||
        out.five_day.access_severe < 0.0 || out.five_day.access_severe > 1.0) {
        throw util::XmlScenarioError("healthSystem: "
                                     "pSeekOfficialCareUncomplicated1 and pSelfTreatUncomplicated must be"
                                     " at least 0 and their sum must be at most 1, and"
                                     "pSeekOfficialCareUncomplicated2 and pSeekOfficialCareSevere must "
                                     "be in range [0,1]");
    }

    // ———  calculate probability of clearing parasites  ———

    const double compliance_first_line = get_health_system_acr_by_name(hs_description.compliance, first_line);
    const double compliance_second_line = get_health_system_acr_by_name(hs_description.compliance, second_line);

    const double cure_rate_first_line = get_health_system_acr_by_name(hs_description.initial_acr, first_line);
    const double cure_rate_second_line = get_health_system_acr_by_name(hs_description.initial_acr, second_line);

    const double non_compliers_effective_first_line =
        get_health_system_acr_by_name(hs_description.non_compliers_effective, first_line);
    const double non_compliers_effective_second_line =
        get_health_system_acr_by_name(hs_description.non_compliers_effective, second_line);

    const double compliance_self_treatment = hs_description.compliance.self_treatment;
    const double cure_rate_self_treatment = hs_description.initial_acr.self_treatment;
    if (!(compliance_self_treatment >= 0.0 && compliance_self_treatment <= 1.0 && cure_rate_self_treatment >= 0.0 &&
          cure_rate_self_treatment <= 1.0)) {
        throw util::XmlScenarioError(
            "healthSystem initialACR/compliance/nonCompliersEffective: pSelfTreatment must be in range [0,1]");
    }

    out.immediate_outcomes.cure_rate_uc_official[FirstLine] =
        compliance_first_line * cure_rate_first_line + (1 - compliance_first_line) * non_compliers_effective_first_line;
    out.immediate_outcomes.cure_rate_uc_official[SecondLine] =
        compliance_second_line * cure_rate_second_line +
        (1 - compliance_second_line) * non_compliers_effective_second_line;
    out.immediate_outcomes.cure_rate_uc_self_treat[FirstLine] =
        compliance_self_treatment * cure_rate_self_treatment +
        (1 - compliance_self_treatment) * non_compliers_effective_first_line;
    out.immediate_outcomes.cure_rate_uc_self_treat[SecondLine] = 0.0; // as with access, this is a historical asymmetry

    out.five_day.cure_rate_severe = get_health_system_acr_by_name(hs_description.initial_acr, inpatient);

    out.immediate_outcomes.treatment_uc[FirstLine] = get_health_system_treatment_by_name(
        hs_description.treatment_actions, first_line, within_host, interventions, clock);

    if (second_line == first_line)
        out.immediate_outcomes.treatment_uc[SecondLine] = out.immediate_outcomes.treatment_uc[FirstLine];
    else
        out.immediate_outcomes.treatment_uc[SecondLine] = get_health_system_treatment_by_name(
            hs_description.treatment_actions, second_line, within_host, interventions, clock);

    if (inpatient == first_line)
        out.five_day.treatment_severe = out.immediate_outcomes.treatment_uc[FirstLine];
    else if (inpatient == second_line)
        out.five_day.treatment_severe = out.immediate_outcomes.treatment_uc[SecondLine];
    else
        out.five_day.treatment_severe = get_health_system_treatment_by_name(hs_description.treatment_actions, inpatient,
                                                                            within_host, interventions, clock);

    out.immediate_outcomes.use_diagnostic_uc = hs_description.use_diagnostic_uc;

    if (vivax_simple_model) {
        out.vivax = within_host.vivax.add_health_system(
            hs_description.liver_stage_drug.has_value() ? &*hs_description.liver_stage_drug : nullptr);
    } else if (hs_description.liver_stage_drug.has_value()) {
        throw util::XmlScenarioError("health-system's liverStageDrug element only supported by vivax");
    }
}

// ———  per-human, update  ———

void ImmediateOutcomes::uncomplicated_event(Human& human, Episode::State pg_state) {
    const ImmediateOutcomesParams& io = health_system().immediate_outcomes;
    // If last treatment prescribed was in recent memory, consider second line.
    CaseType regimen = FirstLine;
    if (t_last_treatment + params().health_system_memory > clock().ts0()) {
        pg_state = Episode::State(pg_state | Episode::SecondCase);
        regimen = SecondLine;
    }

    latest_report.update(human, Episode::State(pg_state));

    const double x = human.clinical_rng.uniform_01();
    if (x < health_system().five_day.access_uc_any[regimen] * treatment_seeking_factor) {
        // UC1: official care OR self treatment
        // UC2: official care only

        if (io.use_diagnostic_uc) {
            mon::record_event(human.recorder(), mon::measure("nTreatDiagnostics"), human.monitoring_key());
            auto diag = params().diagnostics->monitoring_diagnostic();
            if (!human.within_host_model->diagnostic_result(human.clinical_rng, clock(), diag))
                return; // negative outcome: no treatment
        }

        t_last_treatment = clock().ts0();
        mon::record_event(human.recorder(), TreatmentMeasures[regimen], human.monitoring_key());

        const double p = (x < health_system().five_day.access_uc_self_treat[regimen] * treatment_seeking_factor)
                             ? io.cure_rate_uc_self_treat[regimen]
                             : io.cure_rate_uc_official[regimen];
        if (human.clinical_rng.bernoulli(p)) {
            // Could report Episode::Recovery to latestReport,
            // but we don't report out-of-hospital recoveries anyway.
            human.within_host_model->treatment(human, io.treatment_uc[regimen]);
        } else {
            // No change in parasitological status: treated outside of hospital
        }

        human.within_host_model->optional_pq_treatment(human);
    } else {
        // No change in parasitological status: non-treated
    }
}

}
