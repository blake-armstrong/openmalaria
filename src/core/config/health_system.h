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

#ifndef HMOD_CONFIG_HEALTH_SYSTEM
#define HMOD_CONFIG_HEALTH_SYSTEM

#include "core/config/time.h"
#include "core/config/age_group_values.h"
#include "core/config/decision_tree.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct TriggeredDeploy {
    std::vector<std::string> components;
    double min_age = 0.0;
    std::optional<double> max_age;
    double p = 1.0;
    bool operator==(const TriggeredDeploy&) const = default;
};

struct ClearInfections {
    Duration timesteps;
    std::string stage;
    bool operator==(const ClearInfections&) const = default;
};

struct TreatmentOption {
    std::vector<TriggeredDeploy> deploy;
    std::vector<ClearInfections> clear_infections;
    bool operator==(const TreatmentOption&) const = default;
};

struct LiverStageDrug {
    double p_human_cannot_receive = 0.0;
    std::optional<bool> ignore_cannot_receive;
    std::optional<double> p_use_uncomplicated;
    double effectiveness_on_use = 0.0;
    bool operator==(const LiverStageDrug&) const = default;
};

struct TreatmentDetails {
    std::optional<double> cq;
    std::optional<double> sp;
    std::optional<double> aq;
    std::optional<double> spaq;
    std::optional<double> act;
    std::optional<double> qn;
    double self_treatment = 0.0;
    bool operator==(const TreatmentDetails&) const = default;
};

struct TreatmentActions {
    std::optional<TreatmentOption> cq;
    std::optional<TreatmentOption> sp;
    std::optional<TreatmentOption> aq;
    std::optional<TreatmentOption> spaq;
    std::optional<TreatmentOption> act;
    std::optional<TreatmentOption> qn;
    bool operator==(const TreatmentActions&) const = default;
};

struct DrugRegimen {
    std::string first_line;
    std::string second_line;
    std::string inpatient;
    bool operator==(const DrugRegimen&) const = default;
};

struct ImmediateOutcomes {
    DrugRegimen drug_regimen;
    TreatmentDetails initial_acr;
    TreatmentDetails compliance;
    TreatmentDetails non_compliers_effective;
    TreatmentActions treatment_actions;
    double p_seek_official_care_uncomplicated1 = 0.0;
    double p_self_treat_uncomplicated = 0.0;
    double p_seek_official_care_uncomplicated2 = 0.0;
    double p_seek_official_care_severe = 0.0;
    std::optional<LiverStageDrug> liver_stage_drug;
    bool use_diagnostic_uc = false;
    bool operator==(const ImmediateOutcomes&) const = default;
};

struct DecisionTree5Day {
    double p_seek_official_care_uncomplicated1 = 0.0;
    double p_self_treat_uncomplicated = 0.0;
    double p_seek_official_care_uncomplicated2 = 0.0;
    double p_seek_official_care_severe = 0.0;
    std::optional<LiverStageDrug> liver_stage_drug;
    DecisionTree tree_uc_official;
    DecisionTree tree_uc_self_treat;
    double cure_rate_severe = 0.0;
    TreatmentOption treatment_severe;
    bool operator==(const DecisionTree5Day&) const = default;
};

struct ClinicalOutcomes {
    int max_uc_seeking_memory = 0;
    int uncomplicated_case_duration = 0;
    int complicated_case_duration = 0;
    int complicated_risk_duration = 0;
    std::vector<double> daily_pr_imm_ucts;
    bool operator==(const ClinicalOutcomes&) const = default;
};

struct EventSchedulerNmf {
    double pr_treatment = 0.0;
    double effect_negative_test = 0.0;
    double effect_positive_test = 0.0;
    double effect_need = 0.0;
    double effect_informal = 0.0;
    AgeGroupValues cfr;
    double treatment_efficacy = 0.0;
    bool operator==(const EventSchedulerNmf&) const = default;
};

struct EventScheduler {
    DecisionTree uncomplicated;
    DecisionTree complicated;
    ClinicalOutcomes clinical_outcomes;
    std::optional<EventSchedulerNmf> non_malaria_fevers;
    bool operator==(const EventScheduler&) const = default;
};

struct HealthSystem {
    std::variant<EventScheduler, ImmediateOutcomes, DecisionTree5Day> model;
    AgeGroupValues cfr;
    AgeGroupValues p_sequelae_inpatient;
    bool operator==(const HealthSystem&) const = default;
};

struct ClinicalNmf {
    AgeGroupValues incidence;
    std::optional<AgeGroupValues> pr_need_treatment_nmf;
    std::optional<AgeGroupValues> pr_need_treatment_mf;
    bool operator==(const ClinicalNmf&) const = default;
};

struct Clinical {
    Duration health_system_memory;
    std::optional<std::string> neonatal_mortality_diagnostic;
    std::optional<ClinicalNmf> non_malaria_fevers;
    bool operator==(const Clinical&) const = default;
};

}

#endif
