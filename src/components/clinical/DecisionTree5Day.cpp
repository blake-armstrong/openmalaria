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

#include "components/clinical/DecisionTree5Day.h"
#include "components/clinical/CMDecisionTree.h"
#include "core/config/health_system.h"
#include "components/within_host/WithinHostModel.h"
#include "core/util/ModelOptions.h"
#include "core/util/random.h"
#include "core/util/errors.h"

namespace OM::Clinical {
using namespace ::OM::util;

// ———  static, init  ———

void ClinicalParams::set_decision_tree_5day(HealthSystemParams& out, const config::DecisionTree5Day& hs_description,
                                            DecisionTreeLibrary& decision_trees,
                                            WithinHost::WithinHostModel& within_host,
                                            const interventions::InterventionManager& interventions,
                                            const Clock& clock) const {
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

    out.decision_tree_5day.tree_uc_official = &decision_trees.create(hs_description.tree_uc_official, true);
    out.decision_tree_5day.tree_uc_self_treat = &decision_trees.create(hs_description.tree_uc_self_treat, true);

    out.five_day.cure_rate_severe = hs_description.cure_rate_severe;
    out.five_day.treatment_severe = within_host.treatments.add(hs_description.treatment_severe, interventions, clock);

    if (vivax_simple_model) {
        out.vivax = within_host.vivax.add_health_system(
            hs_description.liver_stage_drug.has_value() ? &*hs_description.liver_stage_drug : nullptr);
    } else if (hs_description.liver_stage_drug.has_value()) {
        throw util::XmlScenarioError("health-system's liverStageDrug element only supported by vivax");
    }
}

// ———  per-human, update  ———

void DecisionTree5Day::uncomplicated_event(Human& human, Episode::State pg_state) {
    // If last treatment prescribed was in recent memory, consider second line.
    CaseType regimen = FirstLine;
    if (t_last_treatment + params().health_system_memory > params().clock().ts0()) {
        pg_state = Episode::State(pg_state | Episode::SecondCase);
        regimen = SecondLine;
    }

    latest_report.update(human, Episode::State(pg_state));

    const double x = human.clinical_rng.uniform_01();
    if (x < health_system().five_day.access_uc_any[regimen] * treatment_seeking_factor) {
        const CMHostData host_data(human, human.clinical_rng, Sim::in_years(human.age(params().clock().ts0())),
                                   pg_state);

        // Run tree (which may deploy treatment)
        const CMDTOut output = (x < health_system().five_day.access_uc_self_treat[regimen] * treatment_seeking_factor)
                                   ? health_system().decision_tree_5day.tree_uc_self_treat->exec(host_data)
                                   : health_system().decision_tree_5day.tree_uc_official->exec(host_data);

        if (output.treated) { // if any treatment or intervention deployed
            t_last_treatment = params().clock().ts0();
            mon::record_event(human.recorder(), TreatmentMeasures[regimen], human.monitoring_key());
        }
        if (output.screened) {
            mon::record_event(human.recorder(), mon::measure("nTreatDiagnostics"), human.monitoring_key());
        }

        human.within_host_model->optional_pq_treatment(human);
    } else {
        // No care sought
    }
}

}
