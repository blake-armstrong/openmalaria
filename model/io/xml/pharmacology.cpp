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

#include "io/xml/pharmacology.h"

#include "io/xml/optional_attribute.h"
#include "io/xml/sampled_value.h"
#include "schema/pharmacology.h"

namespace OM::io::xml { // NOLINT(readability-identifier-naming)

namespace {

std::optional<config::SampledValueLN> optional_sample(const auto& element) {
    if (!element.present())
        return std::nullopt;
    return to_config(element.get());
}

config::pkpd::Pk pk_config(const scnXml::PK& pk) {
    config::pkpd::Pk out{
        .negligible_concentration = pk.getNegligible_concentration(),
        .half_life = optional_attribute(pk.getHalf_life()),
        .k = optional_sample(pk.getK()),
        .m_exponent = optional_attribute(pk.getM_exponent()),
        .k_a = optional_sample(pk.getK_a()),
        .vol_dist = to_config(pk.getVol_dist()),
    };
    if (pk.getConversion().present()) {
        const scnXml::Conversion& conversion = pk.getConversion().get();
        out.conversion = config::pkpd::Conversion{
            .metabolite = conversion.getMetabolite(),
            .rate = to_config(conversion.getRate()),
            .mol_ratio = conversion.getMolRatio(),
            .ic50_log_correlation = conversion.getIC50_log_correlation(),
        };
    }
    if (pk.getCompartment2().present())
        out.compartment2 = config::pkpd::Compartment2{.k12 = to_config(pk.getCompartment2().get().getK12()),
                                                      .k21 = to_config(pk.getCompartment2().get().getK21())};
    if (pk.getCompartment3().present())
        out.compartment3 = config::pkpd::Compartment3{.k13 = to_config(pk.getCompartment3().get().getK13()),
                                                      .k31 = to_config(pk.getCompartment3().get().getK31())};
    return out;
}

config::pkpd::Phenotype phenotype_config(const scnXml::Phenotype& phenotype) {
    config::pkpd::Phenotype out{
        .name = optional_attribute(phenotype.getName()),
        .max_killing_rate = phenotype.getMax_killing_rate(),
        .ic50 = to_config(phenotype.getIC50()),
        .slope = phenotype.getSlope(),
    };
    out.restrictions.reserve(phenotype.getRestriction().size());
    for (const scnXml::Restriction& restriction : phenotype.getRestriction())
        out.restrictions.push_back({.on_locus = restriction.getOnLocus(), .to_allele = restriction.getToAllele()});
    return out;
}

std::vector<config::pkpd::DosageRange> dosage_ranges(const auto& ranges) {
    std::vector<config::pkpd::DosageRange> out;
    out.reserve(ranges.size());
    for (const scnXml::PKPDDosageRange& range : ranges)
        out.push_back({.lowerbound = range.getLowerbound(), .dose_mult = range.getDose_mult()});
    return out;
}

}

config::pkpd::Drug to_config(const scnXml::PKPDDrug& drug) {
    config::pkpd::Drug out{.abbrev = drug.getAbbrev(), .pk = pk_config(drug.getPK())};
    out.pd.reserve(drug.getPD().getPhenotype().size());
    for (const scnXml::Phenotype& phenotype : drug.getPD().getPhenotype())
        out.pd.push_back(phenotype_config(phenotype));
    return out;
}

config::pkpd::Schedule to_config(const scnXml::PKPDSchedule& schedule) {
    config::pkpd::Schedule out{.name = schedule.getName()};
    out.medicate.reserve(schedule.getMedicate().size());
    for (const scnXml::PKPDMedication& medication : schedule.getMedicate())
        out.medicate.push_back({.drug = medication.getDrug(), .mg = medication.getMg(), .hour = medication.getHour()});
    return out;
}

config::pkpd::Dosages to_config(const scnXml::PKPDDosages& dosages) {
    config::pkpd::Dosages out{
        .name = dosages.getName(),
        .age = dosage_ranges(dosages.getAge()),
        .bodymass = dosage_ranges(dosages.getBodymass()),
    };
    if (dosages.getMultiply().present())
        out.multiply_by = dosages.getMultiply().get().getBy();
    return out;
}

config::Pharmacology to_config(const scnXml::Pharmacology& pharmacology) {
    config::Pharmacology out;
    out.drugs.reserve(pharmacology.getDrugs().getDrug().size());
    for (const scnXml::PKPDDrug& drug : pharmacology.getDrugs().getDrug())
        out.drugs.push_back(to_config(drug));
    out.schedules.reserve(pharmacology.getTreatments().getSchedule().size());
    for (const scnXml::PKPDSchedule& schedule : pharmacology.getTreatments().getSchedule())
        out.schedules.push_back(to_config(schedule));
    out.dosages.reserve(pharmacology.getTreatments().getDosages().size());
    for (const scnXml::PKPDDosages& dosages : pharmacology.getTreatments().getDosages())
        out.dosages.push_back(to_config(dosages));
    return out;
}

}
