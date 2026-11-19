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

#include "simulation/Model.h"
#include "simulation/Simulation.h"
#include "core/monitoring/OutMeasures.h"
#include "core/util/CommandLine.h"
#include "core/util/errors.h"
#include "io/xml/scenario.h"
#include "monitoring/file_reporters.h"
#include "monitoring/memory_reporter.h"
#include "temp_dir.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

using namespace OM;

namespace {

constexpr int SmallPopulation = 20;

class WorkingDirectory {
public:
    explicit WorkingDirectory(const std::filesystem::path& path) : previous(std::filesystem::current_path()) {
        std::filesystem::current_path(path);
    }
    WorkingDirectory(const WorkingDirectory&) = delete;
    WorkingDirectory& operator=(const WorkingDirectory&) = delete;
    WorkingDirectory(WorkingDirectory&&) = delete;
    WorkingDirectory& operator=(WorkingDirectory&&) = delete;
    ~WorkingDirectory() { std::filesystem::current_path(previous); }

private:
    std::filesystem::path previous;
};

util::CommandLineOptions command_line(const std::string& scenario) {
    std::vector<std::string> args{"openMalaria", "--resource-path",
                                  OM_TEST_DIR,   "--no-deprecation-warnings",
                                  "--scenario",  "scenario" + scenario + ".xml"};
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (std::string& arg : args)
        argv.push_back(arg.data());
    return util::CommandLine::parse(argv);
}

const config::Scenario& small_scenario(const std::string& scenario) {
    static std::map<std::string, config::Scenario> loaded;
    if (const auto found = loaded.find(scenario); found != loaded.end())
        return found->second;
    const TempDir dir;
    std::filesystem::create_symlink(std::filesystem::path(OM_SCHEMA_DIR) / "scenario_current.xsd",
                                    dir.path() / "scenario_current.xsd");
    const WorkingDirectory cwd(dir.path());
    const util::CommandLineOptions options = command_line(scenario);
    config::Scenario config = io::xml::load_scenario(
        options.scenario_path(), {.deprecation_warnings = false, .resource_path = options.resource_directory()});
    config.demography.pop_size = std::min(config.demography.pop_size, SmallPopulation);
    return loaded.emplace(scenario, std::move(config)).first->second;
}

class ScenarioDir {
public:
    std::string file(const std::string& name) const { return dir.file(name); }

    void run(const std::string& scenario, const std::vector<mon::Reporter*>& reporters,
             const CheckpointOptions& checkpointing = {}) const {
        run(model(scenario), reporters, checkpointing);
    }

    std::shared_ptr<const Model> model(const std::string& scenario) const {
        const config::Scenario& config = small_scenario(scenario);
        const WorkingDirectory cwd(dir.path());
        return std::make_shared<const Model>(config, command_line(scenario));
    }

    void run(const std::shared_ptr<const Model>& model, const std::vector<mon::Reporter*>& reporters,
             const CheckpointOptions& checkpointing = {}, std::optional<uint64_t> seed = {}) const {
        const WorkingDirectory cwd(dir.path());
        Simulation simulation(model, seed.value_or(model->seed()));
        for (mon::Reporter* reporter : reporters)
            simulation.add_reporter(*reporter);
        simulation.run(checkpointing);
    }

private:
    TempDir dir;
};

using RowKey = std::tuple<int, int, int>;

RowKey row_key(const mon::SurveyTable& table, size_t row) {
    const mon::SurveyMeasure& measure = table.measures[table.measure[row]];
    const int survey = static_cast<int>(table.survey[row]) + 1;
    if (measure.dims & mon::Dim::Species)
        return {survey, static_cast<int>(table.species[row] + 1 + 1000000 * table.genotype[row]), measure.out_id};
    const uint32_t age = table.age_group[row] + ((measure.dims & mon::Dim::Age) ? 1 : 0);
    const uint32_t last = (measure.dims & mon::Dim::Drug) ? table.drug[row] + 1 : table.genotype[row];
    return {survey, static_cast<int>(age + 1000 * table.cohort[row] + 1000000 * last), measure.out_id};
}

int imr_out_id() { return mon::Defs[mon::measure("allCauseIMR")].out_id; }

std::string expected_output_text(const mon::SurveyTable& table) {
    std::ostringstream out;
    for (size_t row = 0; row < table.size(); ++row) {
        const auto [survey, column, measure] = row_key(table, row);
        out << survey << '\t' << column << '\t' << measure << '\t';
        if (table.measures[table.measure[row]].is_double)
            out << table.value[row];
        else
            out << static_cast<long long>(table.value[row]);
        out << '\n';
    }
    if (table.all_cause_imr.has_value())
        out << "1\t1\t" << imr_out_id() << '\t' << *table.all_cause_imr << '\n';
    return out.str();
}

std::string expected_ctsout_text(const mon::CtsoutTable& table) {
    std::ostringstream out;
    const bool during_init = !table.simulation_step.empty();
    out << "##\t##\n";
    if (during_init)
        out << "simulation time\t";
    out << "timestep";
    for (const mon::CtsoutSeries& column : table.columns)
        out << '\t' << column.title;
    out << '\n';
    for (size_t row = 0; row < table.size(); ++row) {
        if (during_init)
            out << table.simulation_step[row] << '\t';
        if (const std::optional<int>& step = table.intervention_step[row]; step.has_value())
            out << *step;
        else
            out << "nan";
        for (const mon::CtsoutSeries& column : table.columns)
            std::visit([&](const auto& values) { out << '\t' << values[row]; }, column.values);
        out << '\n';
    }
    return out.str();
}

class BinaryReader {
public:
    explicit BinaryReader(std::string bytes) : bytes(std::move(bytes)) {}

    template <class T> T read() {
        REQUIRE(position + sizeof(T) <= bytes.size());
        T value{};
        const std::span<const char> source = std::span<const char>(bytes).subspan(position, sizeof(T));
        std::memcpy(&value, source.data(), source.size());
        position += sizeof(T);
        return value;
    }

    template <class T> std::vector<T> read(size_t count) {
        std::vector<T> values(count);
        for (T& value : values)
            value = read<T>();
        return values;
    }

    bool at_end() const { return position == bytes.size(); }

private:
    std::string bytes;
    size_t position = 0;
};

void check_binary(const mon::SurveyTable& table, const std::string& path) {
    std::vector<RowKey> keys;
    std::vector<int32_t> integers;
    std::vector<double> doubles;
    for (const bool is_double : {false, true}) {
        for (size_t row = 0; row < table.size(); ++row) {
            if (table.measures[table.measure[row]].is_double != is_double)
                continue;
            keys.push_back(row_key(table, row));
            if (is_double)
                doubles.push_back(table.value[row]);
            else
                integers.push_back(static_cast<int32_t>(table.value[row]));
        }
    }
    if (table.all_cause_imr.has_value()) {
        keys.emplace_back(1, 1, imr_out_id());
        doubles.push_back(*table.all_cause_imr);
    }

    BinaryReader reader(contents(path));
    CHECK(reader.read<char>(8) == std::vector<char>{'O', 'M', 'O', 'U', 'T', 'B', 'I', 'N'});
    CHECK(reader.read<uint32_t>() == 2);
    REQUIRE(reader.read<uint64_t>() == integers.size());
    REQUIRE(reader.read<uint64_t>() == doubles.size());
    const std::vector<int32_t> surveys = reader.read<int32_t>(keys.size());
    const std::vector<int32_t> columns = reader.read<int32_t>(keys.size());
    const std::vector<int32_t> measures = reader.read<int32_t>(keys.size());
    std::vector<RowKey> file_keys;
    file_keys.reserve(keys.size());
    for (size_t i = 0; i < keys.size(); ++i)
        file_keys.emplace_back(surveys[i], columns[i], measures[i]);
    CHECK(file_keys == keys);
    CHECK(reader.read<int32_t>(integers.size()) == integers);
    CHECK(reader.read<double>(doubles.size()) == doubles);
    CHECK(reader.at_end());
}

template <class T> bool same_values(const std::vector<T>& a, const std::vector<T>& b) {
    if constexpr (std::is_same_v<T, double>)
        return std::ranges::equal(
            a, b, [](double x, double y) { return std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(y); });
    else
        return a == b;
}

void check_same(const mon::SurveyTable& a, const mon::SurveyTable& b) {
    CHECK(a.measures == b.measures);
    CHECK(a.measure == b.measure);
    CHECK(a.survey == b.survey);
    CHECK(a.survey_date == b.survey_date);
    CHECK(a.age_group == b.age_group);
    CHECK(a.cohort == b.cohort);
    CHECK(a.species == b.species);
    CHECK(a.genotype == b.genotype);
    CHECK(a.drug == b.drug);
    CHECK(same_values(a.value, b.value));
    CHECK(a.all_cause_imr == b.all_cause_imr);
}

void check_same(const mon::CtsoutTable& a, const mon::CtsoutTable& b) {
    CHECK(a.simulation_step == b.simulation_step);
    CHECK(a.intervention_step == b.intervention_step);
    REQUIRE(a.columns.size() == b.columns.size());
    for (size_t i = 0; i < a.columns.size(); ++i) {
        CAPTURE(a.columns[i].title);
        CHECK(a.columns[i].title == b.columns[i].title);
        REQUIRE(a.columns[i].values.index() == b.columns[i].values.index());
        std::visit(
            [&](const auto& values) {
                CHECK(same_values(values, std::get<std::decay_t<decltype(values)>>(b.columns[i].values)));
            },
            a.columns[i].values);
    }
}

void check_ctsout_types(const mon::CtsoutTable& table) {
    for (const mon::CtsoutSeries& column : table.columns) {
        CAPTURE(column.title);
        std::visit([&](const auto& values) { CHECK(values.size() == table.size()); }, column.values);
        if (column.title == "new infections" || column.title == "patent hosts" || column.title == "recent births")
            CHECK(std::holds_alternative<std::vector<std::int64_t>>(column.values));
        if (column.title == "input EIR" || column.title == "simulated EIR")
            CHECK(std::holds_alternative<std::vector<double>>(column.values));
    }
    if (!table.simulation_step.empty())
        CHECK(table.simulation_step.size() == table.size());
}

} // namespace

TEST_CASE("the memory reporter agrees with the file reporters value for value", "[monitoring][reporter][scenario]") {
    const std::string scenario = GENERATE("SimpleMPDTest", "Cohort", "PkPdModels", "4", "MonitoringAll");
    CAPTURE(scenario);
    const ScenarioDir dir;
    mon::SurveyFileReporter text(dir.file("output.txt"), mon::SurveyFormat::Text, false);
    mon::SurveyFileReporter binary(dir.file("output.bin"), mon::SurveyFormat::Binary, false);
    mon::CtsoutFileReporter ctsout(dir.file("ctsout.txt"));
    mon::MemoryReporter memory;
    dir.run(scenario, {&text, &binary, &ctsout, &memory});

    const mon::SurveyTable& surveys = memory.surveys();
    REQUIRE(surveys.size() > 0);
    CHECK(contents(dir.file("output.txt")) == expected_output_text(surveys));
    check_binary(surveys, dir.file("output.bin"));
    check_ctsout_types(memory.ctsout());
    if (std::filesystem::exists(dir.file("ctsout.txt")))
        CHECK(contents(dir.file("ctsout.txt")) == expected_ctsout_text(memory.ctsout()));
    else
        CHECK(memory.ctsout().size() == 0);

    mon::MemoryReporter alone;
    const ScenarioDir alone_dir;
    alone_dir.run(scenario, {&alone});
    check_same(alone.surveys(), surveys);
    check_same(alone.ctsout(), memory.ctsout());
}

TEST_CASE("the memory reporter's tables survive a checkpoint stop and resume",
          "[monitoring][reporter][scenario][checkpoint]") {
    const std::string scenario = "SimpleMPDTest";
    mon::MemoryReporter uninterrupted;
    const ScenarioDir uninterrupted_dir;
    uninterrupted_dir.run(scenario, {&uninterrupted});

    const ScenarioDir dir;
    const CheckpointOptions checkpointing{
        .file_name = dir.file("checkpoint"), .enabled = true, .stop_after_write = true};
    mon::MemoryReporter stopped;
    CHECK_THROWS_AS(dir.run(scenario, {&stopped}, checkpointing), util::CmdException);
    mon::MemoryReporter resumed;
    dir.run(scenario, {&resumed}, checkpointing);

    REQUIRE(stopped.ctsout().size() > 0);
    check_same(resumed.surveys(), uninterrupted.surveys());
    check_same(resumed.ctsout(), uninterrupted.ctsout());
}

TEST_CASE("simulations share one Model and differ only by their seed", "[simulation][scenario]") {
    const std::string scenario = GENERATE("SimpleMPDTest", "Cohort");
    CAPTURE(scenario);
    const ScenarioDir dir;
    const std::shared_ptr<const Model> model = dir.model(scenario);

    mon::MemoryReporter own_model;
    dir.run(scenario, {&own_model});
    mon::MemoryReporter first;
    dir.run(model, {&first});
    mon::MemoryReporter second;
    dir.run(model, {&second});
    mon::MemoryReporter scenario_seed;
    dir.run(model, {&scenario_seed}, {}, model->seed());
    mon::MemoryReporter other_seed;
    dir.run(model, {&other_seed}, {}, model->seed() + 1);

    REQUIRE(first.surveys().size() > 0);
    check_same(first.surveys(), own_model.surveys());
    check_same(first.ctsout(), own_model.ctsout());
    check_same(second.surveys(), first.surveys());
    check_same(second.ctsout(), first.ctsout());
    check_same(scenario_seed.surveys(), first.surveys());
    CHECK(other_seed.surveys().value != first.surveys().value);
}

TEST_CASE("the Model raises the transmission model's input errors", "[simulation][scenario]") {
    config::Scenario config = small_scenario("1");
    auto& non_vector = std::get<config::NonVector>(config.entomology.data);
    non_vector.eir_daily.resize(10);
    CHECK_THROWS_AS(Model(config, command_line("1")), util::XmlScenarioError);
}
