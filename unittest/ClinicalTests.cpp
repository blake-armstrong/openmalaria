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

#include "components/clinical/ClinicalModel.h"
#include "components/clinical/ClinicalParams.h"
#include "components/clinical/DecisionTree5Day.h"
#include "components/clinical/EventScheduler.h"
#include "components/clinical/ImmediateOutcomes.h"
#include "core/config/age_group_values.h"
#include "core/config/health_system.h"
#include "core/util/AgeGroupInterpolation.h"
#include "core/util/CommandLine.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <new>
#include <vector>

namespace {

using OM::Clinical::ClinicalParams;
using OM::Clinical::CurrentHealthSystem;
using OM::Clinical::Episode;

constexpr std::byte Poison{0xA5};

template <class Model> Episode::State latest_state_in_poisoned_storage(const CurrentHealthSystem& health_system) {
    OM::mon::Recorder monitoring;
    alignas(Model) std::array<std::byte, sizeof(Model)> storage{};
    storage.fill(Poison);
    auto* model = ::new (storage.data()) Model(health_system, 1.0, monitoring);
    const Episode::State state = model->get_latest_state();
    std::destroy_at(model);
    return state;
}

TEST_CASE("a new clinical model's latest state is None, whatever its memory held", "[clinical][F60]") {
    const ClinicalParams params;
    const OM::Clock clock;
    const CurrentHealthSystem health_system(params, clock);
    CHECK(latest_state_in_poisoned_storage<OM::Clinical::DecisionTree5Day>(health_system) == Episode::None);
    CHECK(latest_state_in_poisoned_storage<OM::Clinical::ImmediateOutcomes>(health_system) == Episode::None);
    CHECK(latest_state_in_poisoned_storage<OM::Clinical::ClinicalEventScheduler>(health_system) == Episode::None);
}

TEST_CASE("each kind of clinical model from CurrentHealthSystem::create_model starts in state None",
          "[clinical][F60]") {
    using Kind = ClinicalParams::Kind;
    ClinicalParams params;
    const OM::Clock clock;
    const CurrentHealthSystem health_system(params, clock);
    OM::mon::Recorder monitoring;
    for (const Kind kind : {Kind::DecisionTree5Day, Kind::ImmediateOutcomes, Kind::EventScheduler}) {
        CAPTURE(static_cast<int>(kind));
        params.kind = kind;
        CHECK(health_system.create_model(1.0, monitoring)->get_latest_state() == Episode::None);
    }
}

TEST_CASE("a changeHS selects one of the health systems built at setup", "[clinical][H1b]") {
    ClinicalParams params;
    params.health_systems.resize(3);
    params.health_systems[1].five_day.access_severe = 0.5;
    params.health_systems[2].five_day.access_severe = 0.25;
    const OM::Clock clock;
    CurrentHealthSystem health_system(params, clock);
    CHECK(&health_system.get() == params.health_systems.data());
    health_system.select(2);
    CHECK(health_system.get().five_day.access_severe == 0.25);
    health_system.select(1);
    CHECK(health_system.get().five_day.access_severe == 0.5);
}

OM::config::EventScheduler event_scheduler(std::initializer_list<double> daily_pr_imm_ucts) {
    return {.clinical_outcomes = {.max_uc_seeking_memory = 3,
                                  .uncomplicated_case_duration = 3,
                                  .complicated_case_duration = 6,
                                  .complicated_risk_duration = 6,
                                  .daily_pr_imm_ucts = daily_pr_imm_ucts}};
}

OM::util::AgeGroupInterpolator case_fatality_rate(const OM::Clock& clock,
                                                  const OM::util::CommandLineOptions& command_line) {
    const OM::config::AgeGroupValues values{.interpolation = "none", .groups = {{.lower_bound = 0.0, .value = 0.1}}};
    OM::util::AgeGroupInterpolator cfr;
    cfr.set(values, "CFR", clock, command_line);
    return cfr;
}

TEST_CASE("each health system has its own event scheduler dailyPrImmUCTS", "[clinical][F59]") {
    const OM::util::CommandLineOptions command_line;
    const OM::Clock clock;
    OM::util::AgeGroupInterpolator cfr = case_fatality_rate(clock, command_line);
    const OM::Clinical::EventSchedulerParams params;

    CHECK(params.parameters(event_scheduler({1.0}), cfr, clock, command_line).cum_daily_pr_imm_ucts ==
          std::vector<double>{1.0});
    CHECK(params.parameters(event_scheduler({0.2, 0.8}), cfr, clock, command_line).cum_daily_pr_imm_ucts ==
          std::vector<double>{0.2, 1.0});
    CHECK(params.parameters(event_scheduler({1.0}), cfr, clock, command_line).cum_daily_pr_imm_ucts ==
          std::vector<double>{1.0});
}

} // namespace
