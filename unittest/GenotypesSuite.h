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

#ifndef HMOD_GENOTYPES_SUITE
#define HMOD_GENOTYPES_SUITE

#include <cxxtest/TestSuite.h>
#include "UnittestUtil.h"
#include "core/config/entomology.h"
#include "core/config/within_host.h"
#include "components/within_host/Genotypes.h"
#include "components/pkpd/drug/LSTMDrugType.h"
#include "core/util/CommandLine.h"
#include "core/util/logging.h"

#include <array>
#include <set>
#include <string>
#include <utility>
#include <vector>

using OM::WithinHost::GenotypeRegistry;

class GenotypesSuite : public CxxTest::TestSuite {
public:
    void test_print_one_allele_locus_first() {
        TS_ASSERT_EQUALS(printed({first_locus(), mdr_locus()}), "\n"
                                                                "|Genotype|first|      mdr|init freq|fitness|\n"
                                                                "|--------|-----|---------|---------|-------|\n"
                                                                "|       0| only|sensitive|    0.500|  1.000|\n"
                                                                "| 1000000| only|resistant|    0.500|  1.000|\n");
    }

    void test_print_one_allele_locus_last() {
        TS_ASSERT_EQUALS(printed({mdr_locus(), first_locus()}), "\n"
                                                                "|Genotype|      mdr|first|init freq|fitness|\n"
                                                                "|--------|---------|-----|---------|-------|\n"
                                                                "|       0|sensitive| only|    0.500|  1.000|\n"
                                                                "| 1000000|resistant| only|    0.500|  1.000|\n");
    }

    void test_print_phenotype_mapping() {
        const GenotypeRegistry genotypes(genetics_with({mdr_locus()}), config::Entomology{}, options(false));
        const std::vector<config::pkpd::Drug> drugs{drug_with_phenotypes("CQ")};
        std::string out;
        {
            const LogCapture capture(out);
            const pk_pd::DrugRegistry registry(drugs, genotypes, options(true));
        }
        TS_ASSERT_EQUALS(out, "\n"
                              "Phenotype mapping for drug CQ:\n"
                              "------------------------------\n"
                              "|genotype|              phenotype|\n"
                              "|--------|-----------------------|\n"
                              "|       0|              sensitive|\n"
                              "| 1000000|resistant to everything|\n");
    }

    void test_one_allele_locus_genotypes() {
        const GenotypeRegistry genotypes(genetics_with({first_locus(), mdr_locus()}), config::Entomology{},
                                         options(false));
        const uint32_t only = genotypes.find_allele_code("first", "only");
        TS_ASSERT_EQUALS(genotypes.count(), 2U);
        TS_ASSERT(genotypes.genotypes()[0].alleles ==
                  std::set<uint32_t>({only, genotypes.find_allele_code("mdr", "sensitive")}));
        TS_ASSERT(genotypes.genotypes()[1].alleles ==
                  std::set<uint32_t>({only, genotypes.find_allele_code("mdr", "resistant")}));
    }

private:
    class LogCapture {
    public:
        explicit LogCapture(std::string& out) {
            OM::logging::set_console(false);
            OM::logging::register_log_callback(
                [&out](OM::logging::Level, const std::string& message) { out += message + "\n"; });
        }
        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;
        LogCapture(LogCapture&&) = delete;
        LogCapture& operator=(LogCapture&&) = delete;
        ~LogCapture() {
            OM::logging::clear_log_callbacks();
            OM::logging::set_console(true);
        }
    };

    static config::ParasiteLocus first_locus() {
        return {.name = "first", .alleles = {{.name = "only", .initial_frequency = 1.0, .fitness = 1.0}}};
    }

    static config::ParasiteLocus mdr_locus() {
        return {.name = "mdr",
                .alleles = {{.name = "sensitive", .initial_frequency = 0.5, .fitness = 1.0},
                            {.name = "resistant", .initial_frequency = 0.5, .fitness = 1.0}}};
    }

    static config::pkpd::Drug drug_with_phenotypes(const char* abbrev) {
        config::pkpd::Drug drug =
            drug_helpers::drug(abbrev, drug_helpers::PK1C(17.4, 1e-17, 3.96, 0.0), drug_helpers::PD(27.6, 0.0023, 4.0));
        std::vector<config::pkpd::Phenotype>& phenotypes = drug.pd;
        phenotypes.push_back(phenotypes[0]);
        phenotypes[0].name = "sensitive";
        phenotypes[0].restrictions.push_back({.on_locus = "mdr", .to_allele = "sensitive"});
        phenotypes[1].name = "resistant to everything";
        phenotypes[1].restrictions.push_back({.on_locus = "mdr", .to_allele = "resistant"});
        return drug;
    }

    static config::ParasiteGenetics genetics_with(const std::vector<config::ParasiteLocus>& loci) {
        return {.sampling_mode = "initial", .loci = loci};
    }

    static util::CommandLineOptions options(bool print_genotypes) {
        std::string program = "openMalaria";
        std::string flag = print_genotypes ? "--print-genotypes" : "--verbose";
        const std::array<char*, 2> args{program.data(), flag.data()};
        return util::CommandLine::parse(args);
    }

    static std::string printed(const std::vector<config::ParasiteLocus>& loci) {
        const config::ParasiteGenetics genetics = genetics_with(loci);
        const util::CommandLineOptions command_line = options(true);
        std::string out;
        const LogCapture capture(out);
        const GenotypeRegistry genotypes(genetics, config::Entomology{}, command_line);
        return out;
    }
};

#endif
