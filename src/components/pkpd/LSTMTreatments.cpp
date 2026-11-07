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

#include "components/pkpd/LSTMMedicate.h"
#include "components/pkpd/drug/LSTMDrugType.h"
#include "components/pkpd/LSTMModel.h"

namespace OM::pk_pd {

void MedicateData::load(const config::pkpd::Medication& med, DrugRegistry& drugs) {
    drug = drugs.find_drug(med.drug);
    qty = med.mg;
    time = med.hour / 24.0; // convert from hours to days
}

void Schedule::load(const std::vector<config::pkpd::Medication>& seq, DrugRegistry& drugs) {
    medications.resize(seq.size());
    size_t i = 0;
    for (const config::pkpd::Medication& med : seq) {
        medications[i].load(med, drugs);
        i += 1;
    }
}

void DosageTable::load(const std::vector<config::pkpd::DosageRange>& seq, bool is_body_mass) {
    use_mass = is_body_mass;
    mult_mass_kg = false;
    double last_mult = 0.0, last_age = std::numeric_limits<double>::quiet_NaN();
    for (const config::pkpd::DosageRange& age : seq) {
        if (last_age != last_age) {
            if (age.lowerbound != 0.0)
                throw util::XmlScenarioError("dosage table must have first lower bound equal 0");
        } else {
            if (age.lowerbound <= last_age) {
                throw util::XmlScenarioError("dosage table must list age groups in increasing order");
            }
            table[age.lowerbound] = last_mult;
        }
        last_mult = age.dose_mult;
        last_age = age.lowerbound;
    }
    table[std::numeric_limits<double>::infinity()] = last_mult;
}

CourseRegistry::CourseRegistry(const config::Pharmacology& data, DrugRegistry& drugs) {
    schedules.resize(data.schedules.size());
    size_t i = 0;
    for (const config::pkpd::Schedule& schedule : data.schedules) {
        schedules[i].load(schedule.medicate, drugs);
        schedule_names[schedule.name] = i;
        i += 1;
    }

    dosages.resize(data.dosages.size());
    i = 0;
    for (const config::pkpd::Dosages& elt : data.dosages) {
        if (elt.age.size())
            dosages[i].load(elt.age, false);
        else if (elt.bodymass.size())
            dosages[i].load(elt.bodymass, true);
        else {
            if (!elt.multiply_by) {
                throw util::XmlScenarioError("dosages table does not "
                                             "include age, bodymass or multiply element");
            }
            if (*elt.multiply_by != "kg") {
                throw util::XmlScenarioError("dosages table \"multipy by\" "
                                             "option is not \"kg\"");
            }
            dosages[i].use_mass = true;
            dosages[i].mult_mass_kg = true;
        }
        dosages_names[elt.name] = i;
        i += 1;
    }
}

inline void invalid_model() {
    throw util::XmlScenarioError("use of PK/PD treatment requires use of a compatible infection model and "
                                 "specification of pharmacology/treatments");
}
size_t CourseRegistry::find_schedule(const std::string& name) const {
    if (schedule_names.size() == 0)
        invalid_model();
    auto iter = schedule_names.find(name);
    if (iter == schedule_names.end()) {
        throw util::XmlScenarioError(std::string("no treatment schedule with this name: ").append(name));
    }
    return iter->second;
}

size_t CourseRegistry::find_dosages(const std::string& name) const {
    if (dosages_names.size() == 0)
        invalid_model();
    auto iter = dosages_names.find(name);
    if (iter == dosages_names.end()) {
        throw util::XmlScenarioError(std::string("no dosage table with this name: ").append(name));
    }
    return iter->second;
}

}
