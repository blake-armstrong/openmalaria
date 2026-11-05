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

#ifndef HMOD_CONFIG_INTERVENTIONS
#define HMOD_CONFIG_INTERVENTIONS

#include "core/config/decay_function.h"
#include "core/config/decision_tree.h"
#include "core/config/entomology.h"
#include "core/config/health_system.h"
#include "core/config/pharmacology.h"
#include "core/config/sampled_value.h"
#include "core/config/vector_intervention.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace OM::config { // NOLINT(readability-identifier-naming)

struct SubPopRemoval {
    bool on_first_bout = false;
    bool on_first_infection = false;
    bool on_first_treatment = false;
    std::optional<double> after_years;
    bool operator==(const SubPopRemoval&) const = default;
};

struct Screen {
    std::string diagnostic;
    std::vector<std::string> positive;
    std::vector<std::string> negative;
    bool operator==(const Screen&) const = default;
};

struct VaccinePhenotype {
    std::optional<std::string> name;
    std::vector<pkpd::Restriction> restrictions;
    std::vector<double> initial_efficacy;
    bool operator==(const VaccinePhenotype&) const = default;
};

struct Vaccine {
    DecayFunction decay;
    double efficacy_b = 0.0;
    std::vector<double> initial_efficacy;
    std::vector<VaccinePhenotype> phenotypes;
    bool operator==(const Vaccine&) const = default;
};

struct Pev : Vaccine {
    bool operator==(const Pev&) const = default;
};

struct Bsv : Vaccine {
    bool operator==(const Bsv&) const = default;
};

struct Tbv : Vaccine {
    bool operator==(const Tbv&) const = default;
};

struct IrsDeterrency {
    double insecticide_factor = 0.0;
    double insecticide_scaling_factor = 0.0;
    bool operator==(const IrsDeterrency&) const = default;
};

struct IrsKillingEffect {
    double base_factor = 0.0;
    double insecticide_factor = 0.0;
    double insecticide_scaling_factor = 0.0;
    bool operator==(const IrsKillingEffect&) const = default;
};

struct ItnDeterrency {
    double hole_factor = 0.0;
    double insecticide_factor = 0.0;
    double interaction_factor = 0.0;
    double hole_scaling_factor = 0.0;
    double insecticide_scaling_factor = 0.0;
    bool operator==(const ItnDeterrency&) const = default;
};

struct ItnKillingEffect {
    double base_factor = 0.0;
    double hole_factor = 0.0;
    double insecticide_factor = 0.0;
    double interaction_factor = 0.0;
    double hole_scaling_factor = 0.0;
    double insecticide_scaling_factor = 0.0;
    bool operator==(const ItnKillingEffect&) const = default;
};

struct ItnEffectLogit {
    double base_factor = 0.0;
    double hole_factor = 0.0;
    double insecticide_factor = 0.0;
    double interaction_factor = 0.0;
    bool operator==(const ItnEffectLogit&) const = default;
};

struct ItnEnteringDeterrencyLogit {
    double base_factor = 0.0;
    double insecticide_factor = 0.0;
    bool operator==(const ItnEnteringDeterrencyLogit&) const = default;
};

using ItnEffect = std::variant<ItnKillingEffect, ItnEffectLogit>;

struct ItnTwoStageDeterrency {
    std::variant<IrsDeterrency, ItnEnteringDeterrencyLogit> entering;
    ItnEffect attacking;
    bool operator==(const ItnTwoStageDeterrency&) const = default;
};

struct ItnAnopheles {
    std::string mosquito;
    double prop_active = 1.0;
    std::optional<double> hole_index_max;
    std::variant<ItnDeterrency, ItnTwoStageDeterrency> deterrency;
    ItnEffect preprandial_killing_effect;
    ItnEffect postprandial_killing_effect;
    std::optional<ItnEffect> fecundity_reduction;
    bool operator==(const ItnAnopheles&) const = default;
};

struct Itn {
    std::optional<double> usage;
    SampledValueLN hole_rate;
    SampledValueLN rip_rate;
    double rip_factor = 0.0;
    SampledValueN initial_insecticide;
    DecayFunction insecticide_decay;
    DecayFunction attrition_of_nets;
    std::vector<ItnAnopheles> anopheles_params;
    bool operator==(const Itn&) const = default;
};

struct IrsAnopheles {
    std::string mosquito;
    double prop_active = 1.0;
    IrsDeterrency deterrency;
    IrsKillingEffect preprandial_killing_effect;
    IrsKillingEffect postprandial_killing_effect;
    std::optional<IrsKillingEffect> fecundity_reduction;
    bool operator==(const IrsAnopheles&) const = default;
};

struct Irs {
    std::optional<double> usage;
    SampledValueN initial_insecticide;
    DecayFunction insecticide_decay;
    std::vector<IrsAnopheles> anopheles_params;
    bool operator==(const Irs&) const = default;
};

struct GviAnopheles {
    std::string mosquito;
    double prop_active = 1.0;
    std::optional<double> deterrency;
    std::optional<double> preprandial_killing_effect;
    std::optional<double> postprandial_killing_effect;
    std::optional<double> fecundity_reduction;
    bool operator==(const GviAnopheles&) const = default;
};

struct Gvi {
    std::optional<double> usage;
    DecayFunction decay;
    std::vector<GviAnopheles> anopheles_params;
    bool operator==(const Gvi&) const = default;
};

struct RecruitmentOnly {
    bool operator==(const RecruitmentOnly&) const = default;
};

struct ClearImmunity {
    bool operator==(const ClearImmunity&) const = default;
};

struct HumanComponent {
    using Kind = std::variant<std::monostate, Screen, dt::TreatSimple, dt::TreatPkpd, DecisionTree, Pev, Bsv, Tbv, Itn,
                              Irs, Gvi, RecruitmentOnly, ClearImmunity>;

    std::string id;
    std::optional<SubPopRemoval> sub_pop_removal;
    Kind kind;
    bool operator==(const HumanComponent&) const = default;
};

struct TimedChangeHealthSystem {
    std::string time;
    HealthSystem health_system;
    bool operator==(const TimedChangeHealthSystem&) const = default;
};

struct TimedChangeEir {
    std::string time;
    NonVector eir;
    bool operator==(const TimedChangeEir&) const = default;
};

struct Deployment {
    double coverage = 0.0;
    std::optional<int> vacc_min_prev_doses;
    std::optional<int> vacc_max_cum_doses;
    std::optional<int> min_availability;
    std::optional<int> max_availability;
    std::optional<double> coverage_corr;
    std::optional<double> coverage_var;
    bool operator==(const Deployment&) const = default;
};

struct MassDeployment : Deployment {
    std::string time;
    double min_age = 0.0;
    std::optional<double> max_age;
    std::optional<std::string> repeat_step;
    std::optional<std::string> repeat_end;
    bool operator==(const MassDeployment&) const = default;
};

struct ContinuousDeployment : Deployment {
    double target_age_yrs = 0.0;
    std::optional<std::string> begin;
    std::optional<std::string> end;
    bool operator==(const ContinuousDeployment&) const = default;
};

struct RestrictToSubPop {
    std::string id;
    bool complement = false;
    bool operator==(const RestrictToSubPop&) const = default;
};

struct ContinuousList {
    std::optional<RestrictToSubPop> restrict_to_sub_pop;
    std::vector<ContinuousDeployment> deploy;
    bool operator==(const ContinuousList&) const = default;
};

struct MassList {
    std::optional<RestrictToSubPop> restrict_to_sub_pop;
    std::optional<std::string> cumulative_coverage_component;
    std::vector<MassDeployment> deploy;
    bool operator==(const MassList&) const = default;
};

struct DeploymentCondition {
    std::string measure;
    std::optional<double> min_value;
    std::optional<double> max_value;
    bool initial_state = false;
    bool operator==(const DeploymentCondition&) const = default;
};

struct HumanDeployment {
    std::vector<std::string> components;
    std::vector<DeploymentCondition> conditions;
    std::vector<ContinuousList> continuous;
    std::vector<MassList> timed;
    bool operator==(const HumanDeployment&) const = default;
};

struct HumanInterventions {
    std::vector<HumanComponent> components;
    std::vector<HumanDeployment> deployments;
    bool operator==(const HumanInterventions&) const = default;
};

struct ImportedInfectionRate {
    std::string time;
    double value = 0.0;
    bool operator==(const ImportedInfectionRate&) const = default;
};

struct ImportedInfections {
    std::string period = "0";
    std::vector<ImportedInfectionRate> rates;
    bool operator==(const ImportedInfections&) const = default;
};

struct VectorPopIntervention {
    VectorIntervention intervention;
    std::optional<std::vector<std::string>> timed;
    bool operator==(const VectorPopIntervention&) const = default;
};

struct NonHumanHostsSpecies {
    std::string mosquito;
    double mosq_relative_availability_human = 0.0;
    double mosq_prob_biting = 0.0;
    double mosq_prob_find_rest_site = 0.0;
    double mosq_prob_resting = 0.0;
    double host_fecundity_factor = 0.0;
    bool operator==(const NonHumanHostsSpecies&) const = default;
};

struct NonHumanHostsDeploy {
    std::string time;
    std::string lifespan;
    bool operator==(const NonHumanHostsDeploy&) const = default;
};

struct NonHumanHosts {
    std::string name;
    std::vector<NonHumanHostsSpecies> anopheles;
    std::vector<NonHumanHostsDeploy> timed;
    bool operator==(const NonHumanHosts&) const = default;
};

struct NonHumanHostsSpeciesModification {
    std::string mosquito;
    std::optional<double> availability_reduction;
    std::optional<double> preprandial_killing_effect;
    std::optional<double> postprandial_killing_effect;
    std::optional<double> resting_killing_effect;
    std::optional<double> fecundity_reduction;
    bool operator==(const NonHumanHostsSpeciesModification&) const = default;
};

struct NonHumanHostsModification {
    std::string non_human_hosts_name;
    DecayFunction decay;
    std::vector<NonHumanHostsSpeciesModification> anopheles;
    std::optional<std::vector<std::string>> timed;
    bool operator==(const NonHumanHostsModification&) const = default;
};

struct VectorTrapDeploy {
    std::string time;
    double ratio_to_humans = 0.0;
    std::string lifespan;
    bool operator==(const VectorTrapDeploy&) const = default;
};

struct VectorTrapIntervention {
    VectorTrap trap;
    std::vector<VectorTrapDeploy> timed;
    bool operator==(const VectorTrapIntervention&) const = default;
};

struct Interventions {
    std::vector<TimedChangeHealthSystem> change_hs;
    std::vector<TimedChangeEir> change_eir;
    HumanInterventions human;
    std::optional<ImportedInfections> imported_infections;
    bool insert_r0_case = false;
    std::vector<std::string> uninfect_vectors;
    std::optional<std::vector<VectorPopIntervention>> vector_pop;
    std::optional<std::vector<NonHumanHosts>> add_non_human_hosts;
    std::optional<std::vector<NonHumanHostsModification>> non_human_hosts_modifications;
    std::optional<std::vector<VectorTrapIntervention>> vector_trap;
    bool operator==(const Interventions&) const = default;
};

}

#endif
