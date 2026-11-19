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

#include "core/Global.h"

#include "core/util/errors.h"
#include "core/util/CommandLine.h"
#include "core/util/logging.h"

#include "print.h"
#include "simulation/Simulation.h"
#include "io/xml/scenario.h"
#include "monitoring/file_reporters.h"

#include <xsd/cxx/tree/exceptions.hxx>

#include <iostream>
#include <sstream>
#include <string>

using namespace OM;

namespace {

template <typename Exception> std::string streamed(const Exception& e) {
    std::ostringstream stream;
    stream << e;
    return stream.str();
}

std::string without_final_newline(std::string text) {
    if (text.ends_with('\n'))
        text.pop_back();
    return text;
}

mon::SurveyFileReporter survey_reporter(const util::CommandLineOptions& command_line) {
    const bool binary = command_line.output_format() == util::CommandLine::OutputFormat::Bin;
    return {command_line.output_name(), binary ? mon::SurveyFormat::Binary : mon::SurveyFormat::Text,
            command_line.option(util::CommandLine::CompressOutput)};
}

void show_progress(Simulation& simulation) {
    simulation.set_step_hook([last_percent = -1](SimTime now, SimTime estimated_end) mutable {
        const int percent = (now * 100) / estimated_end;
        if (percent != last_percent) {
            last_percent = percent;
            std::cerr << "\r" << percent << "%\t" << std::flush;
        }
    });
}

CheckpointOptions checkpoint_options(const util::CommandLineOptions& command_line) {
    CheckpointOptions options;
    const std::string& name = command_line.checkpoint_name();
    if (!name.empty())
        options.file_name = name;
    options.enabled = command_line.option(util::CommandLine::Checkpoint);
    options.stop_after_write = command_line.option(util::CommandLine::CheckpointStop);
    return options;
}

}

/// main() — loads scenario XML and runs simulation
int main(int argc, char* argv[]) { // NOLINT(bugprone-exception-escape)
    int exit_status = EXIT_SUCCESS;
    std::string scenario_file;

    try {
        util::set_gsl_handler();

        const util::CommandLineOptions command_line = util::CommandLine::parse({argv, static_cast<size_t>(argc)});
        scenario_file = command_line.scenario_path();
        if (command_line.option(util::CommandLine::Verbose))
            logging::set_level(logging::Level::Debug);
        const io::xml::LoadOptions load_options{.deprecation_warnings =
                                                    command_line.option(util::CommandLine::DeprecationWarnings),
                                                .resource_path = command_line.resource_directory()};
        auto model = std::make_shared<const Model>(io::xml::load_scenario(scenario_file, load_options), command_line);
        if (cli::only_queries(command_line)) {
            if (command_line.option(util::CommandLine::SampleInterpolations))
                cli::write_interpolation_samples(*model);
            cli::print_queries(*model, command_line);
            return exit_status;
        }
        const bool progress = command_line.option(util::CommandLine::Progress);
        const CheckpointOptions checkpointing = checkpoint_options(command_line);
        mon::SurveyFileReporter surveys = survey_reporter(command_line);
        mon::CtsoutFileReporter ctsout(command_line.ctsout_name());
        Simulation simulation(model);
        simulation.add_reporter(surveys);
        simulation.add_reporter(ctsout);
        if (progress)
            show_progress(simulation);
        simulation.run(checkpointing);
        if (progress)
            std::cerr << '\r' << std::flush;
    } catch (const OM::util::CmdException& e) {
        if (e.get_code() == 0) {
            // this is not an error, but exiting due to command line
            logging::warn("{}; exiting...", e.what());
        } else {
            logging::error("Command-line error: {}", e.what());
            exit_status = e.get_code();
        }
    } catch (const OM::util::SchemaFileMissing&) {
        logging::error("Parsing scenario file failed.\n\tLikely the XSD schema file is not present at an expected "
                       "location/with expected filename.");
        exit_status = OM::util::error::XSD;
    } catch (const ::xsd::cxx::tree::exception<char>& e) {
        // e.what() returns a concise error message e.g. "instance document parsing failed".
        // Whereas inserting e into a stream inserts the (possibly long and repetitive) list of error messages arising from the parsing attempt.
        logging::error("XSD error: {}\n{}", e.what(), streamed(e));

        // We print this *after* the above since users are more likely to take note of the tail of stderr/stdout output than the head.
        logging::error("Parsing scenario file failed.\n\tLikely the XSD schema is named/located correctly but the "
                       "scenario does not conform to the schema.");
        exit_status = OM::util::error::XSD;
    } catch (const OM::util::CheckpointError& e) {
        logging::error("Checkpoint error: {}", e.what());
        logging::error("{}", without_final_newline(streamed(e)));
        exit_status = e.get_code();
    } catch (const OM::util::TracedException& e) {
        logging::error("Code error: {}", e.what());
        logging::error("{}", without_final_newline(streamed(e)));
        logging::error("This is likely an error in the C++ code. Please report!");
        exit_status = e.get_code();
    } catch (const OM::util::XmlScenarioError& e) {
        logging::error("Error: {}", e.what());
        logging::error("In: {}", scenario_file);
        exit_status = e.get_code();
    } catch (const OM::util::BaseException& e) {
        logging::error("Error: {}", e.message());
        exit_status = e.get_code();
    } catch (const std::exception& e) {
        logging::error("Error: {}", e.what());
        exit_status = EXIT_FAILURE;
    } catch (...) {
        logging::error("Unknown error");
        exit_status = EXIT_FAILURE;
    }

    return exit_status;
}
