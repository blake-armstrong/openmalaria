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

#include "core/Clock.h"
#include "core/config/monitoring.h"
#include "core/monitoring/OutMeasures.h"
#include "core/monitoring/continuous.h"
#include "core/monitoring/recorder.h"
#include "core/monitoring/reporter.h"
#include "core/monitoring/surveys.h"
#include "core/util/CommandLine.h"
#include "core/util/errors.h"
#include "monitoring/file_reporters.h"

#include <catch2/catch_test_macros.hpp>
#include <gzstream/gzstream.h>

#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <string>

using namespace OM;

namespace {

class TempDir {
public:
    TempDir()
        : path(std::filesystem::temp_directory_path() / std::format("om-reporter-tests-{}", std::random_device{}())) {
        std::filesystem::create_directory(path);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;
    ~TempDir() { std::filesystem::remove_all(path); }

    std::string file(const std::string& name) const { return (path / name).string(); }

private:
    std::filesystem::path path;
};

std::string contents(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string gunzipped(const std::string& path) {
    igzstream in(path.c_str());
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

mon::CtsLayout ctsout_layout(bool during_init) {
    return {.enabled = true, .during_init = during_init, .titles = {"hosts", "N_v(gambiae)"}};
}

struct SurveyFixture {
    SurveyFixture() {
        surveys.n_surveys = 1;
        surveys.report_imr = mon::Defs[mon::measure("allCauseIMR")].out_id;
        mon::OutMeasure n_host = mon::Defs[mon::measure("nHost")];
        n_host.measure = mon::measure("nHost");
        mon::init_stores(recorder, {n_host}, mon::StoreDims{.n_surveys = 1, .n_ages = 2});
        recorder.stat_survey = 0;
        mon::record_stat(recorder, mon::measure("nHost"), mon::HostKey{}, 5.0);
    }

    mon::SurveyResults results() const { return {.surveys = &surveys, .recorder = &recorder, .all_cause_imr = 0.25}; }

    mon::Surveys surveys;
    mon::Recorder recorder;
};

} // namespace

TEST_CASE("the ctsout file reporter writes the header and rows as the stream did", "[monitoring][reporter]") {
    const TempDir dir;
    const mon::Surveys surveys;
    mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
    reporter.begin({.surveys = &surveys, .ctsout = ctsout_layout(false)}, false);
    reporter.ctsout_row({.simulation_step = {}, .intervention_step = 3, .values = {std::int64_t{1234567}, 0.1234567}});
    CHECK(contents(dir.file("ctsout.txt")) == "##\t##\ntimestep\thosts\tN_v(gambiae)\n3\t1234567\t0.123457\n");
}

TEST_CASE("the ctsout file reporter writes the simulation time and nan during init", "[monitoring][reporter]") {
    const TempDir dir;
    const mon::Surveys surveys;
    mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
    reporter.begin({.surveys = &surveys, .ctsout = ctsout_layout(true)}, false);
    reporter.ctsout_row({.simulation_step = 5, .intervention_step = {}, .values = {std::int64_t{7}, std::nan("")}});
    reporter.ctsout_row({.simulation_step = 6, .intervention_step = 0, .values = {std::int64_t{8}, 1.5}});
    CHECK(contents(dir.file("ctsout.txt")) ==
          "##\t##\nsimulation time\ttimestep\thosts\tN_v(gambiae)\n5\tnan\t7\tnan\n6\t0\t8\t1.5\n");
}

TEST_CASE("the ctsout file reporter resumes at the checkpointed offset", "[monitoring][reporter][checkpoint]") {
    const TempDir dir;
    const mon::Surveys surveys;
    const mon::ReportLayout layout{.surveys = &surveys, .ctsout = ctsout_layout(false)};
    std::stringstream checkpoint;
    {
        mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
        reporter.begin(layout, false);
        reporter.ctsout_row({.simulation_step = {}, .intervention_step = 1, .values = {std::int64_t{1}, 0.5}});
        reporter.checkpoint(static_cast<std::ostream&>(checkpoint));
        reporter.ctsout_row({.simulation_step = {}, .intervention_step = 2, .values = {std::int64_t{2}, 0.5}});
    }
    mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
    reporter.begin(layout, true);
    reporter.checkpoint(static_cast<std::istream&>(checkpoint));
    reporter.ctsout_row({.simulation_step = {}, .intervention_step = 2, .values = {std::int64_t{3}, 0.5}});
    CHECK(contents(dir.file("ctsout.txt")) == "##\t##\ntimestep\thosts\tN_v(gambiae)\n1\t1\t0.5\n2\t3\t0.5\n");
}

TEST_CASE("the ctsout file reporter writes nothing when ctsout is disabled", "[monitoring][reporter]") {
    const TempDir dir;
    const mon::Surveys surveys;
    mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
    reporter.begin({.surveys = &surveys, .ctsout = {}}, false);
    std::stringstream checkpoint;
    reporter.checkpoint(static_cast<std::ostream&>(checkpoint));
    CHECK_FALSE(std::filesystem::exists(dir.file("ctsout.txt")));
    CHECK(checkpoint.str().empty());
}

TEST_CASE("the ctsout file reporter cannot resume without its file", "[monitoring][reporter][checkpoint]") {
    const TempDir dir;
    const mon::Surveys surveys;
    mon::CtsoutFileReporter reporter(dir.file("ctsout.txt"));
    CHECK_THROWS_AS(reporter.begin({.surveys = &surveys, .ctsout = ctsout_layout(false)}, true), util::CheckpointError);
}

TEST_CASE("the survey file reporter writes text, gzip and binary", "[monitoring][reporter]") {
    const TempDir dir;
    const SurveyFixture fixture;
    const std::string imr_id = std::to_string(fixture.surveys.report_imr);
    const std::string text = "1\t1\t0\t5\n1\t1\t" + imr_id + "\t0.25\n";

    mon::SurveyFileReporter(dir.file("output.txt"), mon::SurveyFormat::Text, false).end(fixture.results());
    CHECK(contents(dir.file("output.txt")) == text);

    mon::SurveyFileReporter(dir.file("output.txt.gz"), mon::SurveyFormat::Text, true).end(fixture.results());
    CHECK(contents(dir.file("output.txt.gz")).starts_with("\x1f\x8b"));
    CHECK(gunzipped(dir.file("output.txt.gz")) == text);

    mon::SurveyFileReporter(dir.file("output.bin"), mon::SurveyFormat::Binary, false).end(fixture.results());
    const std::string binary = contents(dir.file("output.bin"));
    CHECK(binary.starts_with("OMOUTBIN"));
    CHECK(binary.size() == 28 + 3 * 2 * 4 + 4 + 8);
}

TEST_CASE("ctsout columns are evaluated when a row is due, with or without reporters", "[monitoring][reporter]") {
    Clock clock;
    clock.init(config::Monitoring{.surveys = {.times = {{.time = "1t"}}}}, 5,
               config::Demography{.maximum_age_years = 90.0});
    clock.reset_time();
    clock.start_intervention_period();
    std::int64_t calls = 0;
    mon::CtsColumns columns;
    columns.add_column("calls", [&calls](mon::CtsValues& row) { row.emplace_back(++calls); });
    mon::Continuous continuous;
    continuous.init(config::Continuous{.period = "1t", .during_init = {}, .options = {{.name = "calls"}}}, columns,
                    clock, util::CommandLineOptions{});

    continuous.update({});
    CHECK(calls == 1);
}
