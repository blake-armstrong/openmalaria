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
#include "core/util/CommandLine.h"
#include "core/util/errors.h"
/* if you get compile errors like "version.h not found", run CMake first */
#include "core/util/version.h"

#include <filesystem>
#include <span>
#include <sstream>
#include <iostream>
#include <cassert>

namespace OM::util {
std::string parse_next_arg(std::span<char* const> args, size_t& i) {
    ++i;
    if (i >= args.size())
        throw CmdException("Expected an argument following the last option");
    return args[i];
}

void resolve_output_name(std::string& name, CommandLine::OutputFormat format, bool compressed) {
    std::string extension = format == CommandLine::OutputFormat::Bin ? ".bin" : ".txt";
    if (compressed)
        extension.append(".gz");
    if (name == "")
        name = "output";
    if (!std::filesystem::path(name).has_extension()) {
        name.append(extension);
    } else if (!name.ends_with(extension)) {
        throw CmdException("Output filename \"" + name + "\" must end in \"" + extension + "\"");
    }
}

std::string CommandLineOptions::lookup_resource(const std::string& path) const {
    const bool unix_absolute = path.starts_with('/');
    const bool windows_absolute = path.size() >= 3 && path[1] == ':' && (path[2] == '\\' || path[2] == '/');
    if (unix_absolute || windows_absolute)
        return path;
    return resource_path + path;
}

CommandLineOptions CommandLine::parse(std::span<char* const> args) {
    CommandLineOptions result;
    bool clo_help = false, clo_version = false, clo_error = false;
    std::string scenario_file = "";

    // Set DEPRECATION_WARNINGS to ON by default
    result.flags.set(DeprecationWarnings);

    /* Simple command line parser. Seems to work fine.
	* If an extension is wanted, http://tclap.sourceforge.net/ looks good. */
    for (size_t i = 1; i < args.size(); ++i) {
        std::string clo = args[i];

        // starts "--"
        if (clo.starts_with("--")) {
            clo.assign(clo, 2, clo.size() - 2);
            if (clo == "verbose") {
                result.flags.set(Verbose);
            } else if (clo == "progress") {
                result.flags.set(Progress);
            } else if (clo == "resource-path") {
                if (result.resource_path.size())
                    throw CmdException("--resource-path (or -p) may only be given once");
                result.resource_path = parse_next_arg(args, i).append("/");
            } else if (clo == "scenario") {
                if (scenario_file != "") {
                    throw CmdException("--scenario argument may only be given once");
                }
                scenario_file = parse_next_arg(args, i);
            } else if (clo == "output") {
                if (result.output != "") {
                    throw CmdException("--output argument may only be given once");
                }
                result.output = parse_next_arg(args, i);
            } else if (clo == "output-format") {
                const std::string format = parse_next_arg(args, i);
                if (format == "txt") {
                    result.format = OutputFormat::Txt;
                } else if (format == "bin") {
                    result.format = OutputFormat::Bin;
                } else {
                    throw CmdException("--output-format must be txt or bin");
                }
            } else if (clo == "compress-output") {
                result.flags.set(CompressOutput);
            } else if (clo == "ctsout") {
                if (result.ctsout != "") {
                    throw CmdException("--ctsout argument may only be given once");
                }
                result.ctsout = parse_next_arg(args, i);
            } else if (clo == "name") {
                if (result.ctsout != "" || result.output != "" || scenario_file != "") {
                    throw CmdException("--name may not be used along with --scenario, --output or --ctsout");
                }
                const std::string name = parse_next_arg(args, i);
                (scenario_file = "scenario").append(name).append(".xml");
                (result.output = "output").append(name);
                (result.ctsout = "ctsout").append(name).append(".txt");
            } else if (clo == "validate-only") {
                result.flags.set(SkipSimulation);
            } else if (clo == "no-deprecation-warnings") {
                result.flags.reset(DeprecationWarnings);
            } else if (clo == "print-model") {
                result.flags.set(PrintModelOptions);
                result.flags.set(SkipSimulation);
            } else if (clo == "print-EIR") {
                result.flags.set(PrintAnnualEir);
                result.flags.set(SkipSimulation);
            } else if (clo == "print-interventions") {
                result.flags.set(PrintInterventions);
                result.flags.set(SkipSimulation);
            } else if (clo == "print-survey-times") {
                result.flags.set(PrintSurveyTimes);
                result.flags.set(SkipSimulation);
            } else if (clo == "print-genotypes") {
                result.flags.set(PrintGenotypes);
                result.flags.set(SkipSimulation);
            } else if (clo == "sample-interpolations") {
                result.flags.set(SampleInterpolations);
                result.flags.set(SkipSimulation);
            } else if (clo == "checkpoint") {
                result.flags.set(Checkpoint);
            } else if (clo == "checkpoint-file") {
                if (result.checkpoint_file != "") {
                    throw CmdException("--checkpoint-file argument may only be given once");
                }
                result.flags.set(Checkpoint);
                result.checkpoint_file = parse_next_arg(args, i);
            } else if (clo == "checkpoint-stop") {
                result.flags.set(Checkpoint);
                result.flags.set(CheckpointStop);
            } else if (clo == "version") {
                clo_version = true;
            } else if (clo == "help") {
                clo_help = true;
            } else {
                std::cerr << "Unrecognised command-line option: --" << clo << std::endl;
                clo_error = true;
            }
        } else if (clo.starts_with('-')) { // single - (not --)
            for (size_t j = 1; j < clo.size(); ++j) {
                if (clo[j] == 'V') {
                    result.flags.set(Verbose);
                } else if (clo[j] == 'p') {
                    if (j + 1 != clo.size())
                        throw CmdException("a path must be given as next argument after -p");
                    if (result.resource_path.size())
                        throw CmdException("--resource-path (or -p) may only be given once");
                    result.resource_path = parse_next_arg(args, i).append("/");
                } else if (clo[j] == 'm') {
                    result.flags.set(PrintModelOptions);
                    result.flags.set(SkipSimulation);
                } else if (clo[j] == 's') {
                    if (scenario_file != "") {
                        throw CmdException("-s argument may only be given once");
                    }
                    scenario_file = parse_next_arg(args, i);
                } else if (clo[j] == 'o') {
                    if (result.output != "") {
                        throw CmdException("-o argument may only be given once");
                    }
                    result.output = parse_next_arg(args, i);
                } else if (clo[j] == 'n') {
                    if (result.ctsout != "" || result.output != "" || scenario_file != "") {
                        throw CmdException("--name may not be used along with --scenario, --output or --ctsout");
                    }
                    const std::string name = parse_next_arg(args, i);
                    (scenario_file = "scenario").append(name).append(".xml");
                    (result.output = "output").append(name);
                    (result.ctsout = "ctsout").append(name).append(".txt");
                } else if (clo[j] == 'c') {
                    result.flags.set(Checkpoint);
                } else if (clo[j] == 'v') {
                    clo_version = true;
                } else if (clo[j] == 'z') {
                    result.flags.set(CompressOutput);
                } else if (clo[j] == 'h') {
                    clo_help = true;
                } else {
                    std::cerr << "Unrecognised command-line option: -" << clo[j] << std::endl;
                    clo_error = true;
                }
            }
        } else {
            std::cerr << "Unexpected parameter: " << clo << std::endl << std::endl;
            clo_error = true;
        }
    }

    if (clo_version || clo_help) {
        std::cerr << "OpenMalaria simulator of malaria epidemiology and control." << std::endl
                  << std::endl
                  << "For more information, see https://github.com/OpenMalaria-Org/openmalaria/wiki" << std::endl
                  << std::endl
                  << "\tschema version: \t" << SCHEMA_VERSION << std::endl
                  << "\tprogram version:\t" << util::semantic_version << std::endl
                  << std::endl
                  << "\tCopyright © 2005-2026 Swiss Tropical and Public Health Institute" << std::endl
                  << "\tCopyright © 2005-2015 Liverpool School Of Tropical Medicine" << std::endl
                  << "\tCopyright © 2020-2026 University of Basel" << std::endl
                  << "\tCopyright © 2025-2026 The Kids Research Institute Australia" << std::endl
                  << std::endl
                  << "OpenMalaria comes with ABSOLUTELY NO WARRANTY. This is free software, and you" << std::endl
                  << std::endl
                  << "are welcome to redistribute it under certain conditions. See the file COPYING" << std::endl
                  << "or http://www.gnu.org/licenses/gpl-2.0.html for details of warranty or terms of" << std::endl
                  << "redistribution." << std::endl
                  << std::endl;
    }

    if (clo_help || clo_error) {
        std::cerr
            << "Usage: " << args[0] << " [options]" << std::endl // NOLINT(performance-avoid-endl)
            << std::endl
            << "Options:" << std::endl
            << " -V --verbose		Verbose output" << std::endl
            << " -p --resource-path	Path to look up input resources with relative URLs (defaults to" << std::endl
            << "			working directory). Not used for output files." << std::endl
            << " -s --scenario file.xml	Uses file.xml as the scenario. If not given, scenario.xml is used." << std::endl
            << "			If path is relative (doesn't start '/'), --resource-path is used." << std::endl
            << " -o --output file	Uses file as output file name. The selected extension is added if omitted."
            << std::endl
            << "			An explicit extension must match the format and compression options."
            << std::endl
            << "    --output-format txt|bin" << std::endl
            << "			Select main survey output format." << std::endl
            << "    --ctsout file.txt	Uses file.txt as ctsout file name. If not given, ctsout.txt is used."
            << std::endl
            << " -n --name NAME		Equivalent to --scenario scenarioNAME.xml --output outputNAME \\" << std::endl
            << "			--ctsout ctsoutNAME.txt" << std::endl
            << " -z --compress-output	Compress output with gzip and use a .gz extension." << std::endl
            << "    --validate-only	Initialise and validate scenario, but don't run simulation." << std::endl
            << "    --no-deprecation-warnings" << std::endl
            << "			OpenMalaria warn about the use of features deemed error-prone and where"
            << std::endl
            << "			more flexible alternatives are available. Use this option to silence it."
            << std::endl
            << std::endl
            << "Debugging options:" << std::endl
            << " -m --print-model	Print all model options with a non-default value and exit." << std::endl
            << "    --print-EIR		Print the annual EIR (of each species in vector mode) and exit." << std::endl
            << "    --print-interventions" << std::endl
            << "			Print intervention deployment details and exit." << std::endl
            << "    --print-survey-times" << std::endl
            << "			Print out the times of all surveys and exit." << std::endl
            << "    --print-genotypes" << std::endl
            << "                        Print out genotype ids and exit." << std::endl
            << "    --sample-interpolations" << std::endl
            << "			Output samples of all used age-group data according to active" << std::endl
            << "			interpolation method and exit." << std::endl
            << " -c --checkpoint	Write a checkpoint just before starting the main phase." << std::endl
            << "			This may be used to skip redundant computation when multiple" << std::endl
            << "			simulations differ only during the intervention phase." << std::endl
            << "    --checkpoint-file file	Checkpoint as above. Uses file as checkpoint file name. If not given, "
               "checkpoint is used."
            << std::endl
            << "    --checkpoint-stop	Checkpoint as above, then stop immediately afterwards. Can be used with "
               "--checkpoint-file."
            << std::endl
            << " -v --version           Display the current schema version of OpenMalaria." << std::endl
            << " -h --help              Print this message." << std::endl
            << std::endl;
        if (clo_error)
            throw CmdException("bad argument");
    }
    if (clo_version || clo_help) {
        throw CmdException("Printed help", error::None);
    }

    if (scenario_file == "") {
        scenario_file = "scenario.xml";
    }
    resolve_output_name(result.output, result.format, result.flags.test(CompressOutput));
    if (result.ctsout == "") {
        result.ctsout = "ctsout.txt";
    }

    result.scenario = result.lookup_resource(scenario_file);
    return result;
}

/* These check parameters are as expected. They only really serve to make
     * sure important command-line parameters didn't change (and only in DEBUG mode)! */
void CommandLineOptions::checkpoint(std::istream& stream) const {
    std::string t_opt;
    std::string t_res_path;
    t_opt & stream;
    t_res_path & stream;
    assert(t_opt == flags.to_string());
    assert(t_res_path == resource_path);
}
void CommandLineOptions::checkpoint(std::ostream& stream) const {
    flags.to_string() & stream;
    resource_path & stream;
}

}
