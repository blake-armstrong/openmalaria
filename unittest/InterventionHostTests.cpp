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
#include "components/interventions/HumanComponents.h"
#include "components/interventions/InterventionManager.h"
#include "components/interventions/Vaccine.h"
#include "components/model_parts.h"
#include "components/interventions/intervention_host.h"
#include "components/registries.h"
#include "core/Clock.h"
#include "core/config/demography.h"
#include "core/config/monitoring.h"
#include "core/util/ModelOptions.h"
#include "core/monitoring/recorder.h"
#include "time_values.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace {

using interventions::ComponentId;
using interventions::HumanInterventionComponent;
using interventions::InterventionHost;
using interventions::VaccineLimits;

struct Deployment {
    mon::Measure timed;
    mon::Measure cts;
    mon::DeployMethod method;
    bool operator==(const Deployment&) const = default;
};

struct HostLog {
    std::vector<Deployment> deployments;
    std::vector<mon::Measure> events;
    std::vector<std::pair<SimTime, SimTime>> simple_treatments;
    int immunity_clears = 0;
};

class FakeHost final : public InterventionHost {
public:
    FakeHost(const Clock& clock, HostLog& log) : sim_clock(&clock), host_log(&log) {}

    SimTime age(SimTime time) const override { return time - Sim::zero(); }
    const Clock& clock() const override { return *sim_clock; }
    const mon::Recorder& recorder() const override { return recorder_state; }
    util::LocalRng& rng() override { return random; }

    bool is_in_sub_pop(ComponentId id) const override { return false; }
    void add_to_cohort(ComponentId id, SimTime duration) override {}
    void remove_from_cohort(ComponentId id) override {}

    void record_deploy(mon::Measure timed_measure, mon::Measure cts_measure, mon::DeployMethod method) override {
        host_log->deployments.push_back({.timed = timed_measure, .cts = cts_measure, .method = method});
    }
    void record_event(mon::Measure measure) override { host_log->events.push_back(measure); }

    bool diagnostic_result(const WithinHost::Diagnostic& diagnostic) override { return false; }
    void treat_simple(SimTime time_liver, SimTime time_blood) override {
        host_log->simple_treatments.emplace_back(time_liver, time_blood);
    }
    void treat_pk_pd(std::size_t schedule, std::size_t dosage, double age_years, double delay_d) override {}
    void clear_immunity() override { ++host_log->immunity_clears; }
    Clinical::CMDTOut run_decision_tree(const Clinical::CMDecisionTree& tree) override { return {}; }

    interventions::PerHumanVaccine& per_human_vaccine() override { return vaccine; }
    void deploy_vector_component(const Transmission::HumanVectorInterventionComponent& component) override {}

    std::span<const double> ento_availability() const override { return {}; }
    std::span<const double> ento_availability_raw() const override { return {}; }
    std::map<ComponentId, double>& copula_gaussian_samples() override { return copula_samples; }
    std::uint32_t& next_continuous_deployment() override { return next_deployment; }

private:
    const Clock* sim_clock;
    HostLog* host_log;
    mon::Recorder recorder_state;
    util::LocalRng random{1, 0};
    interventions::PerHumanVaccine vaccine;
    std::map<ComponentId, double> copula_samples;
    std::uint32_t next_deployment = 0;
};

Clock five_day_clock() {
    Clock clock;
    clock.init(config::Monitoring{}, 5, config::Demography{.maximum_age_years = 90.0});
    return clock;
}

void set_up(ModelParts& model, const TimeSettings& clock) {
    register_default_components(model.registries);
    model.time_settings = clock;
}

TEST_CASE("recruitment-only reports one deployment to the host", "[interventions][host]") {
    const Clock clock = five_day_clock();
    ModelParts model;
    set_up(model, clock);
    const std::unique_ptr<HumanInterventionComponent> component =
        interventions::create_human_component(config::RecruitmentOnly{}, ComponentId(0), model, model.decision_trees);
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Cts, VaccineLimits());

    CHECK(log.deployments == std::vector<Deployment>{{.timed = mon::measure("nMassRecruitOnly"),
                                                      .cts = mon::measure("nCtsRecruitOnly"),
                                                      .method = mon::DeployMethod::Cts}});
    CHECK(log.events.empty());
}

TEST_CASE("clear-immunity clears the host's immunity and reports nothing", "[interventions][host]") {
    const Clock clock = five_day_clock();
    ModelParts model;
    set_up(model, clock);
    const std::unique_ptr<HumanInterventionComponent> component =
        interventions::create_human_component(config::ClearImmunity{}, ComponentId(0), model, model.decision_trees);
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Timed, VaccineLimits());

    CHECK(log.immunity_clears == 1);
    CHECK(log.deployments.empty());
}

TEST_CASE("treat-simple reports an MDA and passes its durations to the host", "[interventions][host]") {
    const Clock clock = five_day_clock();
    ModelParts model;
    set_up(model, clock);
    const std::unique_ptr<HumanInterventionComponent> component = interventions::create_human_component(
        config::dt::TreatSimple{.duration_liver = in_steps(1), .duration_blood = in_steps(-1)}, ComponentId(0), model,
        model.decision_trees);
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Timed, VaccineLimits());

    CHECK(log.deployments ==
          std::vector<Deployment>{
              {.timed = mon::measure("nMDAs"), .cts = mon::measure("nCtsMDA"), .method = mon::DeployMethod::Timed}});
    CHECK(log.simple_treatments == std::vector<std::pair<SimTime, SimTime>>{{clock.from_ts(1), clock.from_ts(-1)}});
}

TEST_CASE("a vaccine doses the host's vaccine state within the dose limits", "[interventions][host]") {
    Clock clock = five_day_clock();
    clock.start_update();
    ModelParts model;
    set_up(model, clock);
    config::Bsv bsv;
    bsv.decay.function = "constant";
    bsv.initial_efficacy = {1.0};
    const std::unique_ptr<HumanInterventionComponent> component =
        interventions::create_human_component(bsv, ComponentId(0), model, model.decision_trees);
    dynamic_cast<interventions::VaccineComponent&>(*component).report_deployments();
    HostLog log;
    FakeHost host(clock, log);
    VaccineLimits one_dose;
    one_dose.max_cum_doses = 1;

    REQUIRE(host.per_human_vaccine().get_factor(interventions::vaccines::BSV, clock.ts1()) == 1.0);
    component->deploy(host, mon::DeployMethod::Treat, one_dose);
    CHECK(host.per_human_vaccine().get_factor(interventions::vaccines::BSV, clock.ts1()) == 0.0);
    const Deployment vaccination{.timed = mon::measure("nMassVaccinations"),
                                 .cts = mon::measure("nEPIVaccinations"),
                                 .method = mon::DeployMethod::Treat};
    CHECK(log.deployments == std::vector<Deployment>{vaccination});
    CHECK(log.events == std::vector<mon::Measure>{mon::measure("nTreatDeployments")});

    component->deploy(host, mon::DeployMethod::Treat, one_dose);
    CHECK(log.deployments == std::vector<Deployment>{vaccination});
    CHECK(log.events ==
          std::vector<mon::Measure>{mon::measure("nTreatDeployments"), mon::measure("nTreatDeployments")});
}

TEST_CASE("the first vaccine the manager builds reports its deployments", "[interventions][host]") {
    Clock clock = five_day_clock();
    clock.start_update();
    ModelParts model;
    set_up(model, clock);
    config::Bsv bsv;
    bsv.decay.function = "constant";
    bsv.initial_efficacy = {1.0};
    config::Pev pev;
    pev.decay.function = "constant";
    pev.initial_efficacy = {1.0};
    config::Interventions interventions;
    interventions.human.components = {
        {.id = "recruit", .kind = config::RecruitmentOnly{}}, {.id = "bsv", .kind = bsv}, {.id = "pev", .kind = pev}};
    model.interventions.init(interventions, model, model.decision_trees, model.surveys);

    std::vector<std::size_t> reported;
    for (std::size_t index = 0; index < 3; ++index) {
        HostLog log;
        FakeHost host(clock, log);
        model.interventions.get_component(ComponentId(index)).deploy(host, mon::DeployMethod::Treat, VaccineLimits());
        if (std::ranges::any_of(log.deployments, [](const Deployment& deployment) {
                return deployment.timed == mon::measure("nMassVaccinations");
            }))
            reported.push_back(index);
    }
    CHECK(reported == std::vector<std::size_t>{1});
}

}

}
