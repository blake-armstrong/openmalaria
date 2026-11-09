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

#include "components/host/Population.h"
#include "core/monitoring/cts_columns.h"

#include "components/host/Human.h"
#include "components/clinical/NeonatalMortality.h"
#include "components/within_host/WHInterface.h"
#include "components/within_host/Genotypes.h"
#include "components/within_host/Diagnostic.h"
#include "components/clinical/ClinicalModel.h"
#include "components/transmission/TransmissionModel.h"

#include "core/util/errors.h"
#include "core/util/random.h"
#include "core/util/ModelOptions.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace OM {
using namespace std::placeholders;
using namespace OM::util;
using Transmission::TransmissionModel;

/** Variables for continuous reporting */
constexpr std::array<double, 5> CtsDemogAgeGroups = {1.0, 5.0, 10.0, 15.0, 25.0};

// -----  non-static methods: creation/destruction, checkpointing  -----

Population::Population(size_t size, const AgeStructure& age_structure, Host::HumanParams human_params,
                       util::MasterRng& rng)
    : age_structure(&age_structure), human_params(human_params), rng(&rng), size(size) {}

void Population::create_initial_humans() {
    /* We create a whole population here, regardless of whether humans can
    survive until start of vector init (vector model needs a whole population
    structure in any case). However, we don't update humans known not to survive
    until vector init, which saves computation and memory (no infections). */

    int cumulative_pop = 0;
    for (size_t iage_prev = age_structure->max_steps_per_life(), iage = iage_prev - 1; iage_prev > 0;
         iage_prev = iage, iage -= 1) {
        const int target_pop = age_structure->target_cum_pop(iage, static_cast<int>(size));
        while (cumulative_pop < target_pop) {
            const SimTime dob = Sim::zero() - clock().from_ts(static_cast<int>(iage));
            humans.emplace_back(dob, human_params, *rng);
            ++cumulative_pop;
        }
    }

    // Vector setup dependant on human population structure (we *want* to
    // include all humans, whether they'll survive to vector init phase or not).
    assert(clock().now() == Sim::zero()); // assumed below
}

void Population::update() {
    //NOTE: other parts of code are not set up to handle changing population size. Also
    // size is assumed to be the _actual and exact_ population size by other code.
    int cum_pop = 0;

    for (auto it = humans.begin(); it != humans.end();) {
        const bool is_dead = it->is_dead();

        // if (Actual number of people so far > target population size for this age)
        // "outmigrate" some to maintain population shape
        //NOTE: better to use age(sim::ts0())? Possibly, but the difference will not be very significant.
        // Also see target_pop = ... comment above
        const bool outmigrate =
            cum_pop >= age_structure->target_cum_pop(clock().in_steps(it->age(clock().ts1())), static_cast<int>(size));

        if (is_dead || outmigrate) {
            it = humans.erase(it);
            continue;
        }
        ++cum_pop;
        ++it;
    } // end of per-human updates

    // increase population size to target_pop
    recent_births += static_cast<int>(size) - cum_pop;
    while (std::cmp_less(cum_pop, size)) {
        // humans born at end of this time step = beginning of next, hence ts1
        humans.emplace_back(clock().ts1(), human_params, *rng);
        ++cum_pop;
    }
}

void Population::checkpoint(std::istream& stream) {
    size & stream;
    recent_births & stream;

    for (size_t i = 0; i < size && !stream.eof(); ++i) {
        humans.emplace_back(Sim::zero(), human_params, *rng);
        humans.back().checkpoint(stream);
    }
    if (humans.size() != size)
        throw util::CheckpointError("Population: out of data (read " + std::to_string(humans.size()) + " humans)");
}

void Population::checkpoint(std::ostream& stream) {
    size & stream;
    recent_births & stream;
    for (Host::Human& human : humans)
        human.checkpoint(stream);
}

void register_continuous_population_callbacks(mon::CtsColumns& columns, Population& population,
                                              const WithinHost::DiagnosticRegistry& diagnostics) {
    const auto add = [&columns, &population](const std::string& name, std::string titles,
                                             void (*write)(Population&, std::ostream&)) {
        columns.register_callback(name, std::move(titles),
                                  [&population, write](std::ostream& stream) { write(population, stream); });
    };
    std::string cts_demog_title;
    for (const double ubound : CtsDemogAgeGroups)
        cts_demog_title += std::format("\thost % ≤ {:g}", ubound);

    add("hosts", "\thosts", &cts_hosts);
    add("host demography", cts_demog_title, &cts_host_demography);
    add("recent births", "\trecent births", &cts_recent_births);
    columns.register_callback("patent hosts", "\tpatent hosts", [&population, &diagnostics](std::ostream& stream) {
        cts_patent_hosts(population, diagnostics, stream);
    });
    add("immunity h", "\timmunity h", &cts_immunity_h);
    add("immunity Y", "\timmunity Y", &cts_immunity_y);
    add("median immunity Y", "\tmedian immunity Y", &cts_median_immunity_y);
    add("human age availability", "\thuman age availability", &cts_mean_age_avail_effect);
    add("ITN coverage", "\tITN coverage", &cts_itn_coverage);
    add("IRS coverage", "\tIRS coverage", &cts_irs_coverage);
    add("GVI coverage", "\tGVI coverage", &cts_gvi_coverage);
}

void cts_hosts(Population& population, std::ostream& stream) {
    // this option is intended for debugging human initialization; normally this should equal size.
    stream << '\t' << population.get_size();
}

void cts_host_demography(Population& population, std::ostream& stream) {
    auto iter = population.humans.crbegin();
    int cum_count = 0;
    for (const double ubound : CtsDemogAgeGroups) {
        while (iter != population.humans.crend() && Sim::in_years(iter->age(population.clock().now())) < ubound) {
            ++cum_count;
            ++iter;
        }
        stream << '\t' << cum_count;
    }
}

void cts_recent_births(Population& population, std::ostream& stream) {
    stream << '\t' << population.get_recent_births();
    population.reset_recent_births();
}

void cts_patent_hosts(Population& population, const WithinHost::DiagnosticRegistry& diagnostics, std::ostream& stream) {
    int patent = 0;
    for (Host::Human& human : population.humans) {
        auto diag = diagnostics.monitoring_diagnostic();
        if (human.within_host_model->diagnostic_result(human.monitoring_rng, diag))
            ++patent;
    }
    stream << '\t' << patent;
}

void cts_immunity_h(Population& population, std::ostream& stream) {
    double x = 0.0;
    for (const Host::Human& human : population.humans) {
        x += human.within_host_model->get_cumulative_h();
    }
    x /= static_cast<double>(population.get_size());
    stream << '\t' << x;
}

void cts_immunity_y(Population& population, std::ostream& stream) {
    double x = 0.0;
    for (const Host::Human& human : population.humans) {
        x += human.within_host_model->get_cumulative_y();
    }
    x /= static_cast<double>(population.get_size());
    stream << '\t' << x;
}

void cts_median_immunity_y(Population& population, std::ostream& stream) {
    std::vector<double> list;
    list.reserve(population.get_size());
    for (const Host::Human& human : population.humans) {
        list.push_back(human.within_host_model->get_cumulative_y());
    }
    std::ranges::sort(list);
    double x = NAN;
    if (population.get_size() % 2 == 0) {
        const size_t i = population.get_size() / 2;
        x = (list[i - 1] + list[i]) / 2.0;
    } else {
        x = list[population.get_size() / 2];
    }
    stream << '\t' << x;
}

void cts_mean_age_avail_effect(Population& population, std::ostream& stream) {
    int n_humans = 0;
    double avail = 0.0;
    for (const Host::Human& human : population.humans) {
        if (!human.per_host_transmission.outside_transmission) {
            ++n_humans;
            avail += human.per_host_transmission.relative_availability_age(
                Sim::in_years(human.age(population.clock().now())));
        }
    }
    stream << '\t' << avail / n_humans;
}

void cts_itn_coverage(Population& population, std::ostream& stream) {
    int n_active = 0;
    for (const Host::Human& human : population.humans) {
        n_active += human.per_host_transmission.has_active_interv(interventions::component_types::ITN,
                                                                  population.interventions());
    }
    const double coverage = static_cast<double>(n_active) / static_cast<double>(population.get_size());
    stream << '\t' << coverage;
}

void cts_irs_coverage(Population& population, std::ostream& stream) {
    int n_active = 0;
    for (const Host::Human& human : population.humans) {
        n_active += human.per_host_transmission.has_active_interv(interventions::component_types::IRS,
                                                                  population.interventions());
    }
    const double coverage = static_cast<double>(n_active) / static_cast<double>(population.get_size());
    stream << '\t' << coverage;
}

void cts_gvi_coverage(Population& population, std::ostream& stream) {
    int n_active = 0;
    for (const Host::Human& human : population.humans) {
        n_active += human.per_host_transmission.has_active_interv(interventions::component_types::GVI,
                                                                  population.interventions());
    }
    const double coverage = static_cast<double>(n_active) / static_cast<double>(population.get_size());
    stream << '\t' << coverage;
}

}
