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

/*
 * This file contains code internal to the LSTM PK/PD model to do with
 * dosing/scheduling.
 */
#ifndef HMOD_LSTM_MEDICATE
#define HMOD_LSTM_MEDICATE

#include "core/Global.h"
#include "components/pkpd/LSTMModel.h"
#include "core/config/pharmacology.h"
#include "core/util/errors.h"

#include <vector>
#include <map>

using std::map;
using std::size_t;
using std::vector;

class UnittestUtil;

namespace OM::pk_pd {

class DrugRegistry;

struct Schedule {
    void load(const std::vector<config::pkpd::Medication>& seq, DrugRegistry& drugs);

    vector<MedicateData> medications;
};

struct DosageTable {
    void load(const std::vector<config::pkpd::DosageRange>& seq, bool is_body_mass);

    /** Get dosage multilier from age or body mass.
     * 
     * Dosings may be given as a table using age or body mass as the key (first
     * column), or dose may be specified as mg drug / kg body mass. */
    double get_multiplier(double key) const {
        if (mult_mass_kg)
            return key;
        else {
            auto iter = table.upper_bound(key);
            if (iter == table.end())
                throw TRACED_EXCEPTION("bad age/dosage table", util::error::PkPd);
            return iter->second;
        }
    }

    bool use_mass{};     // false: dosing by age; true: dosing by body mass
    bool mult_mass_kg{}; // multiply by mass instead of using table
    map<double, double> table;
};

/** Treatment courses: schedules and dosage tables.
 * 
 * A schedule is a list of times to administrer a drug, along with base drug
 * doses. A dosage table is used to select a multiplier for this base dose
 * according to age or body mass. */
class CourseRegistry {
public:
    CourseRegistry() = default;
    /** Load treatment data, finding drugs in an already loaded registry. */
    CourseRegistry(const config::Pharmacology& data, DrugRegistry& drugs);

    /** Get the index of a named schedule. */
    size_t find_schedule(const std::string& name) const;

    /** Get the index of a named dosage table. */
    size_t find_dosages(const std::string& name) const;

    const Schedule& schedule(size_t index) const { return schedules[index]; }
    const DosageTable& dosage_table(size_t index) const { return dosages[index]; }

private:
    vector<Schedule> schedules;
    map<std::string, size_t> schedule_names;
    vector<DosageTable> dosages;
    map<std::string, size_t> dosages_names;
};

}

#endif
