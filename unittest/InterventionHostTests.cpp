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
#include "components/interventions/intervention_host.h"
#include "components/registries.h"
#include "core/Clock.h"
#include "core/config/demography.h"
#include "core/config/monitoring.h"
#include "core/util/CommandLine.h"
#include "core/util/ModelOptions.h"
#include "monitoring/Monitoring.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace {

using interventions::ComponentId;
using interventions::ComponentSetup;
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
    const mon::MonitoringState& monitoring() const override { return monitoring_state; }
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
    mon::MonitoringState monitoring_state;
    util::LocalRng random{1, 0};
    interventions::PerHumanVaccine vaccine;
    std::map<ComponentId, double> copula_samples;
    std::uint32_t next_deployment = 0;
};

Clock five_day_clock() {
    Clock clock;
    clock.init(config::Monitoring{.surveys = {.times = {{.time = "1t"}}}}, 5,
               config::Demography{.maximum_age_years = 90.0});
    return clock;
}

ComponentRegistries default_registries() {
    ComponentRegistries registries;
    register_default_components(registries);
    return registries;
}

TEST_CASE("recruitment-only reports one deployment to the host", "[interventions][host]") {
    const ComponentRegistries registries = default_registries();
    ComponentSetup setup;
    const std::unique_ptr<HumanInterventionComponent> component = interventions::create_human_component(
        registries.human_components, config::RecruitmentOnly{}, ComponentId(0), setup);
    const Clock clock = five_day_clock();
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Cts, VaccineLimits());

    CHECK(log.deployments == std::vector<Deployment>{{.timed = mon::measure("nMassRecruitOnly"),
                                                      .cts = mon::measure("nCtsRecruitOnly"),
                                                      .method = mon::DeployMethod::Cts}});
    CHECK(log.events.empty());
}

TEST_CASE("clear-immunity clears the host's immunity and reports nothing", "[interventions][host]") {
    const ComponentRegistries registries = default_registries();
    ComponentSetup setup;
    const std::unique_ptr<HumanInterventionComponent> component = interventions::create_human_component(
        registries.human_components, config::ClearImmunity{}, ComponentId(0), setup);
    const Clock clock = five_day_clock();
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Timed, VaccineLimits());

    CHECK(log.immunity_clears == 1);
    CHECK(log.deployments.empty());
}

TEST_CASE("treat-simple reports an MDA and passes its durations to the host", "[interventions][host]") {
    const ComponentRegistries registries = default_registries();
    const Clock clock = five_day_clock();
    const util::ModelOptionFlags options;
    const util::CommandLineOptions command_line;
    ComponentSetup setup{.options = &options, .command_line = &command_line, .clock = &clock};
    const std::unique_ptr<HumanInterventionComponent> component = interventions::create_human_component(
        registries.human_components, config::dt::TreatSimple{.duration_liver = "1t", .duration_blood = "-1t"},
        ComponentId(0), setup);
    HostLog log;
    FakeHost host(clock, log);

    component->deploy(host, mon::DeployMethod::Timed, VaccineLimits());

    CHECK(log.deployments ==
          std::vector<Deployment>{
              {.timed = mon::measure("nMDAs"), .cts = mon::measure("nCtsMDA"), .method = mon::DeployMethod::Timed}});
    CHECK(log.simple_treatments == std::vector<std::pair<SimTime, SimTime>>{{clock.from_ts(1), clock.from_ts(-1)}});
}

TEST_CASE("a vaccine doses the host's vaccine state within the dose limits", "[interventions][host]") {
    const ComponentRegistries registries = default_registries();
    const Clock clock = five_day_clock();
    const util::ModelOptionFlags options;
    const WithinHost::GenotypeRegistry genotypes;
    const util::CommandLineOptions command_line;
    ComponentSetup setup{.genotypes = &genotypes, .options = &options, .command_line = &command_line, .clock = &clock};
    config::Bsv bsv;
    bsv.decay.function = "constant";
    bsv.initial_efficacy = {1.0};
    const std::unique_ptr<HumanInterventionComponent> component =
        interventions::create_human_component(registries.human_components, bsv, ComponentId(0), setup);
    HostLog log;
    FakeHost host(clock, log);
    VaccineLimits one_dose;
    one_dose.max_cum_doses = 1;

    REQUIRE(host.per_human_vaccine().get_factor(interventions::vaccines::BSV) == 1.0);
    component->deploy(host, mon::DeployMethod::Treat, one_dose);
    CHECK(host.per_human_vaccine().get_factor(interventions::vaccines::BSV) == 0.0);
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

}

}
