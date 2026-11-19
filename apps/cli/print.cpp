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

#include "print.h"

#include "core/util/CommandLine.h"
#include "core/util/logging.h"
#include "simulation/Model.h"

#include <format>
#include <fstream>
#include <string>
#include <vector>

namespace OM::cli {

namespace {

void log_lines(const std::vector<std::string>& lines) {
    for (const std::string& line : lines)
        logging::info("{}", line);
}

void print_survey_times(const Model& model) {
    const TimeSettings& clock = model.time_settings();
    logging::info("Survey\tsteps\tdate");
    for (const mon::SurveyDate& survey : model.surveys().survey_dates) {
        if (survey.is_reported())
            logging::info("{}\t{}\t{}", survey.num + 1, clock.in_steps(survey.date - clock.start_date()), survey.date);
    }
}

void print_model_options(const Model& model) {
    std::string line = "Non-default model options:";
    for (const auto& [name, value] : model.options().non_default())
        line += std::format("\t{}={:d}", name, value);
    logging::info("{}", line);
}

void print_annual_eir(const Model& model) {
    for (const Transmission::SpeciesEir& species : model.species_annual_eir())
        logging::info("Annual EIR for {}: {:g}", species.name, species.annual_eir);
    logging::info("Total annual EIR: {:g}", model.annual_eir());
}

}

void write_interpolation_samples(const Model& model) {
    for (const InterpolationSamples& interpolation : model.interpolation_samples()) {
        std::ofstream file(interpolation.name + ".csv");
        for (const auto& [age, value] : interpolation.samples)
            file << age << "," << value << std::endl;
    }
}

bool only_queries(const util::CommandLineOptions& command_line) {
    return command_line.option(util::CommandLine::SkipSimulation);
}

void print_queries(const Model& model, const util::CommandLineOptions& command_line) {
    using util::CommandLine;
    const bool genotypes = command_line.option(CommandLine::PrintGenotypes);
    if (genotypes)
        log_lines(model.genotype_table());
    if (command_line.option(CommandLine::PrintSurveyTimes))
        print_survey_times(model);
    if (command_line.option(CommandLine::PrintModelOptions))
        print_model_options(model);
    if (genotypes)
        log_lines(model.phenotype_mappings());
    if (command_line.option(CommandLine::PrintAnnualEir))
        print_annual_eir(model);
    if (command_line.option(CommandLine::PrintInterventions))
        log_lines(model.intervention_description());
}

}
