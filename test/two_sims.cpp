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
#include "core/util/CommandLine.h"
#include "io/xml/scenario.h"
#include "monitoring/file_reporters.h"
#include "core/util/errors.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

std::vector<std::vector<char*>> split_runs(std::span<char*> args) {
    std::vector<std::vector<char*>> runs{{args.front()}};
    for (char* arg : args.subspan(1)) {
        if (std::string_view(arg) == "--next")
            runs.push_back({args.front()});
        else
            runs.back().push_back(arg);
    }
    return runs;
}

struct RunSpec {
    OM::util::CommandLineOptions command_line;
    std::shared_ptr<const OM::Model> model;
};

std::vector<RunSpec> load_runs(const std::vector<std::vector<char*>>& runs) {
    std::map<std::string, std::shared_ptr<const OM::Model>> models;
    std::vector<RunSpec> specs;
    specs.reserve(runs.size());
    for (const std::vector<char*>& args : runs) {
        OM::util::CommandLineOptions command_line = OM::util::CommandLine::parse(args);
        std::shared_ptr<const OM::Model>& model = models[command_line.scenario_path()];
        if (!model) {
            model = std::make_shared<const OM::Model>(
                OM::io::xml::load_scenario(
                    command_line.scenario_path(),
                    {.deprecation_warnings = command_line.option(OM::util::CommandLine::DeprecationWarnings),
                     .resource_path = command_line.resource_directory()}),
                command_line);
        }
        specs.push_back({.command_line = std::move(command_line), .model = model});
    }
    return specs;
}

OM::mon::SurveyFileReporter survey_reporter(const OM::util::CommandLineOptions& command_line) {
    const bool binary = command_line.output_format() == OM::util::CommandLine::OutputFormat::Bin;
    return {command_line.output_name(), binary ? OM::mon::SurveyFormat::Binary : OM::mon::SurveyFormat::Text,
            command_line.option(OM::util::CommandLine::CompressOutput)};
}

struct Run {
    explicit Run(const RunSpec& spec)
        : surveys(survey_reporter(spec.command_line)), ctsout(spec.command_line.ctsout_name()), simulation(spec.model) {
        simulation.add_reporter(surveys);
        simulation.add_reporter(ctsout);
    }

    OM::mon::SurveyFileReporter surveys;
    OM::mon::CtsoutFileReporter ctsout;
    OM::Simulation simulation;
};

void run_one(const RunSpec& spec) { Run(spec).simulation.run(OM::CheckpointOptions{}); }

void rethrow_first(const std::vector<std::exception_ptr>& errors) {
    for (const std::exception_ptr& error : errors) {
        if (error)
            std::rethrow_exception(error);
    }
}

class Turns {
public:
    explicit Turns(size_t count) : done(count, false) {}

    void wait(size_t index) {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return turn == index; });
    }

    void pass(size_t index) {
        std::unique_lock lock(mutex);
        give_on(index);
        changed.wait(lock, [&] { return turn == index; });
    }

    void finish(size_t index) {
        const std::scoped_lock lock(mutex);
        done[index] = true;
        give_on(index);
    }

private:
    void give_on(size_t index) {
        for (size_t step = 1; step <= done.size(); ++step) {
            const size_t next = (index + step) % done.size();
            if (!done[next]) {
                turn = next;
                break;
            }
        }
        changed.notify_all();
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::vector<bool> done;
    size_t turn = 0;
};

void run_interleaved(const std::vector<RunSpec>& runs) {
    Turns turns(runs.size());
    std::vector<std::exception_ptr> errors(runs.size());
    std::vector<std::thread> threads;
    threads.reserve(runs.size());
    for (size_t index = 0; index < runs.size(); ++index) {
        threads.emplace_back([&, index] {
            turns.wait(index);
            try {
                auto run = std::make_unique<Run>(runs[index]);
                run->simulation.set_step_hook([&](OM::SimTime, OM::SimTime) { turns.pass(index); });
                run->simulation.run(OM::CheckpointOptions{});
            } catch (...) {
                errors[index] = std::current_exception();
            }
            turns.finish(index);
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    rethrow_first(errors);
}

void run_parallel(const std::vector<RunSpec>& runs, size_t thread_count) {
    std::atomic<size_t> next = 0;
    std::vector<std::exception_ptr> errors(runs.size());
    std::vector<std::thread> threads;
    threads.reserve(thread_count);
    for (size_t thread = 0; thread < std::min(thread_count, runs.size()); ++thread) {
        threads.emplace_back([&] {
            for (size_t index = next++; index < runs.size(); index = next++) {
                try {
                    run_one(runs[index]);
                } catch (...) {
                    errors[index] = std::current_exception();
                }
            }
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    rethrow_first(errors);
}

}

int main(int argc, char* argv[]) {
    try {
        OM::util::set_gsl_handler();
        std::span<char*> args{argv, static_cast<size_t>(argc)};
        const std::string_view mode = args.size() > 1 ? args[1] : "";
        size_t thread_count = 0;
        if (mode == "--interleave") {
            args[1] = args[0];
            args = args.subspan(1);
        } else if (mode == "--parallel" && args.size() > 2) {
            thread_count = std::stoul(args[2]);
            args[2] = args[0];
            args = args.subspan(2);
        }
        const std::vector<RunSpec> runs = load_runs(split_runs(args));
        if (mode == "--interleave")
            run_interleaved(runs);
        else if (thread_count > 0)
            run_parallel(runs, thread_count);
        else {
            for (const RunSpec& spec : runs)
                run_one(spec);
        }
    } catch (const OM::util::BaseException& e) {
        std::cerr << "Error: " << e.message() << '\n';
        return e.get_code();
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
