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

#include "components/host/Human.h"
#include "components/within_host/CommonWithinHost.h"
#include "components/within_host/Diagnostic.h"
#include "components/within_host/Genotypes.h"
#include "components/clinical/pathogenesis/PathogenesisModel.h"
#include "core/monitoring/surveys.h"
#include "core/util/errors.h"
#include "core/util/ModelOptions.h"
#include "core/util/AgeGroupInterpolation.h"
#include "core/util/random.h"
#include "core/config/within_host.h"

#include <algorithm>

using namespace std;

namespace OM::WithinHost {

// -----  Initialization  -----

CommonWithinHostParams::CommonWithinHostParams(const std::optional<config::HumanWeight>& weight,
                                               const CommonInfectionModel& infection, const mon::Surveys& surveys,
                                               const TimeSettings& clock, const util::CommandLineOptions& command_line)
    : infection(infection) {
    assert(clock.one_ts() == Sim::from_days(1) || clock.one_ts() == Sim::from_days(5));
    if (!weight) {
        // Technically this is needed by the PK/PD and Molineaux models
        throw util::XmlScenarioError("model->human->weight element required by certain models");
    }
    mass_by_age.set(*weight, "weight", clock, command_line);
    het_mass_mult_std_dev = weight->mult_std_dev;
    // hetWeightMult must be large enough that birth weight is at least 0.5 kg:
    min_het_mass_mult = 0.5 / mass_by_age.eval(0.0);

    report_infected_or_patent_infected = mon::measure_reported(surveys, mon::measure("totalInfs")) ||
                                         mon::measure_reported(surveys, mon::measure("totalPatentInf"));
}

CommonWithinHost::CommonWithinHost(const FalciparumParams& params, const Pathogenesis::PathogenesisParams& pathogenesis,
                                   const TreatmentRegistry& treatments, const CommonWithinHostParams& common_params,
                                   LocalRng& rng, double comorbidity_factor)
    : WHFalciparum(params, pathogenesis, treatments, rng, comorbidity_factor), pkpd_model(common_params.pk_pd),
      common_params(&common_params) {
    opt_vaccine_genotype = params.vaccine_genotype;

    // Sample a weight heterogeneity factor
#ifndef NDEBUG
    int counter = 0;
#endif
    do {
        het_mass_multiplier = rng.gauss(1.0, common_params.het_mass_mult_std_dev);
#ifndef NDEBUG
        assert(counter < 100); // too many resamples: resamples should rarely be needed...
        ++counter;
#endif
    } while (het_mass_multiplier < common_params.min_het_mass_mult);
}

// -----  Simple infection adders/removers  -----

void CommonWithinHost::clear_infections(const Clock& clock, Treatments::Stages stage) {
    const SimTime latest_ts0 = clock.latest_ts0();
    for (auto inf = infections.begin(); inf != infections.end();) {
        if (stage == Treatments::BOTH || (stage == Treatments::LIVER && !(*inf)->blood_stage(latest_ts0)) ||
            (stage == Treatments::BLOOD && (*inf)->blood_stage(latest_ts0))) {
            inf = infections.erase(inf);
        } else {
            ++inf;
        }
    }
    num_infs = static_cast<int>(infections.size());
}

// -----  interventions -----

void CommonWithinHost::treat_pk_pd(size_t schedule, size_t dosage, double age, double delay_d) {
    const double mass = common_params->mass_by_age.eval(age) * het_mass_multiplier;
    pkpd_model.prescribe(schedule, dosage, age, mass, delay_d);
}
void CommonWithinHost::clear_immunity() {
    for (auto& infection : infections) {
        infection->clear_immunity();
    }
    cumulative_h = 0.0;
    cumulative_y_lag = 0.0;
}
std::unique_ptr<CommonInfection> CommonWithinHost::new_infection(LocalRng& rng, const Clock& clock, uint32_t genotype,
                                                                 int origin) const {
    return common_params->infection.create(clock.now_or_ts0(), params().latent_p, rng, genotype, origin);
}

void CommonWithinHost::import_infection(LocalRng& rng, const Clock& clock) {
    if (num_infs < MaxInfections) {
        cumulative_h += 1;
        num_infs += 1;
        // This is a hook, used by interventions. The newly imported infections
        // should use initial frequencies to select genotypes.
        vector<double> weights(0); // zero length: signal to use initial frequencies
        const uint32_t genotype = genotypes().sample_genotype(rng, clock, weights);
        infections.emplace_back(new_infection(rng, clock, genotype, WithinHost::InfectionOrigin::Imported));
    }
    assert(num_infs == static_cast<int>(infections.size()));
}

// -----  Density calculations  -----

void CommonWithinHost::update(Host::Human& human, LocalRng& rng, int& n_new_infs_i, int& n_new_infs_l,
                              vector<double>& genotype_weights_i, vector<double>& genotype_weights_l,
                              double age_in_years) {
    const Clock& clock = human.clock();
    // Note: adding infections at the beginning of the update instead of the end
    // shouldn't be significant since before latentp delay nothing is updated.
    n_new_infs_l = min(n_new_infs_l, MaxInfections - num_infs);
    n_new_infs_i = min(n_new_infs_i, MaxInfections - num_infs - n_new_infs_l);

    const int n_new_infs_ignored = n_new_infs_i + n_new_infs_l - (MaxInfections - num_infs);

    assert(num_infs >= 0 && num_infs <= MaxInfections);

    int n_new_infs_discarded = 0;
    for (int i = 0; i < n_new_infs_i; ++i) {
        const uint32_t genotype = genotypes().sample_genotype(rng, clock, genotype_weights_i);

        // If opt_vaccine_genotype is true the infection is discarded with probability 1-vaccineFactor
        if (opt_vaccine_genotype) {
            const double vaccine_factor = human.vaccine.get_factor(interventions::vaccines::PEV, clock.ts1(), genotype);
            if (vaccine_factor == 1.0 || human.host_rng.bernoulli(vaccine_factor))
                infections.emplace_back(new_infection(rng, clock, genotype, InfectionOrigin::Introduced));
            else
                n_new_infs_discarded++;
        } else if (opt_vaccine_genotype == false)
            infections.emplace_back(new_infection(rng, clock, genotype, InfectionOrigin::Introduced));
    }
    // Update nNewInfs, this is the number that will be reported in Human
    n_new_infs_i -= n_new_infs_discarded;
    num_infs += n_new_infs_i;

    n_new_infs_discarded = 0;
    for (int i = 0; i < n_new_infs_l; ++i) {
        const uint32_t genotype = genotypes().sample_genotype(rng, clock, genotype_weights_l);

        // If opt_vaccine_genotype is true the infection is discarded with probability 1-vaccineFactor
        if (opt_vaccine_genotype) {
            const double vaccine_factor = human.vaccine.get_factor(interventions::vaccines::PEV, clock.ts1(), genotype);
            if (vaccine_factor == 1.0 || human.host_rng.bernoulli(vaccine_factor))
                infections.emplace_back(new_infection(rng, clock, genotype, InfectionOrigin::Indigenous));
            else
                n_new_infs_discarded++;
        } else if (opt_vaccine_genotype == false)
            infections.emplace_back(new_infection(rng, clock, genotype, InfectionOrigin::Indigenous));
    }
    // Update nNewInfs, this is the number that will be reported in Human
    n_new_infs_l -= n_new_infs_discarded;
    num_infs += n_new_infs_l;

    assert(num_infs == static_cast<int>(infections.size()));

    update_immune_status();

    total_density = 0.0;
    hrp2_density = 0.0;
    time_step_max_density = 0.0;

    const SimTime ts0 = clock.ts0();
    const SimTime latest_ts0 = clock.latest_ts0();
    const bool treatment_liver = treat_expiry_liver > ts0;
    const bool treatment_blood = treat_expiry_blood > ts0;

    const double body_mass = common_params->mass_by_age.eval(age_in_years) * het_mass_multiplier;

    for (SimTime now = ts0, end = ts0 + clock.one_ts(); now < end; now = now + Sim::one_day()) {
        // every day, medicate drugs, update each infection, then decay drugs
        pkpd_model.medicate(rng);

        double sum_log_dens = 0.0;

        for (auto inf = infections.begin(); inf != infections.end();) {
            // Note: this is only one treatment model; there is also the PK/PD model
            bool expires = ((*inf)->blood_stage(latest_ts0) ? treatment_blood : treatment_liver);

            if (!expires) { /* no expiry due to simple treatment model; do update */
                const double drug_factor = pkpd_model.get_drug_factor(rng, inf->get(), body_mass);
                const double imm_factor = immunity_survival_factor(age_in_years, (*inf)->cumulative_exposure_j());
                const double bsv_factor = human.vaccine.get_factor(interventions::vaccines::BSV, clock.ts1(),
                                                                   opt_vaccine_genotype ? (*inf)->genotype() : 0);
                const double survival_factor = bsv_factor * innate_imm_surv_fact * imm_factor * drug_factor;
                // update, may result in termination of infection:
                expires = (*inf)->update(rng, survival_factor, now, body_mass);
            }

            if (expires) {
                inf = infections.erase(inf); // inf points to next infection now so don't increment with ++inf
                --num_infs;
            } else {
                const double density = (*inf)->get_density();
                total_density += density;
                if (!(*inf)->is_hrp2_deficient(genotypes())) {
                    hrp2_density += density;
                }
                time_step_max_density = max(time_step_max_density, density);
                if (density > 0) {
                    // Base 10 logarithms are usually used; +1 because it avoids negatives in output while having very little affect on high densities
                    sum_log_dens += log10(1.0 + density);
                }
                ++inf;
            }
        }
        pkpd_model.decay_drugs(body_mass);
    }

    // As in AJTMH p22, cumulative_h (X_h + 1) doesn't include infections added
    // this time-step and cumulative_Y only includes past densities, thus we
    // increment these after the update.
    cumulative_h += n_new_infs_i + n_new_infs_l;
    cumulative_y += total_density;

    assert((std::isfinite)(total_density)); // inf probably wouldn't be a problem but NaN would be

    // Cache total density for infectiousness calculations
    const int y_lag_i = clock.modulo_steps(clock.ts1(), params().y_lag_len);
    for (size_t g = 0; g < genotypes().count(); ++g) {
        y_lag_imported[y_lag_i * genotypes().count() + g] = 0.0;
        y_lag_local[y_lag_i * genotypes().count() + g] = 0.0;
    }

    for (auto& infection : infections) {
        if (infection->origin() == InfectionOrigin::Imported)
            y_lag_imported[y_lag_i * genotypes().count() + infection->genotype()] += infection->get_density();
        else
            y_lag_local[y_lag_i * genotypes().count() + infection->genotype()] += infection->get_density();
    }

    // This is a bug, we keep it this way to be consistent with old simulations
    if (n_new_infs_ignored > 0)
        n_new_infs_l += n_new_infs_ignored;
}

void CommonWithinHost::add_prophylactic_effects(const vector<double>& p_clearance_by_time) {
    // this should actually be easy; it just isn't needed yet
    throw util::UnimplementedException("prophylactic effects on 1-day time step");
}

InfectionOrigin CommonWithinHost::infection_origin() const { return get_infection_origin(infections); }

// -----  Summarize  -----

bool CommonWithinHost::summarize(Host::Human& human) const {
    pathogenesis_model->summarize(human.recorder(), human.monitoring_key());
    pkpd_model.summarize(human.recorder(), human.monitoring_key());

    const InfectionOrigin infection_type = get_infection_origin(infections);

    // If the number of infections is 0 and parasite density is positive we default to Indigenous
    if (infections.size() > 0) {
        mon::record_stat(human.recorder(), mon::measure("nInfect"), human.monitoring_key());
        if (infection_type == InfectionOrigin::Indigenous)
            mon::record_stat(human.recorder(), mon::measure("nInfect_Indigenous"), human.monitoring_key());
        else if (infection_type == InfectionOrigin::Introduced)
            mon::record_stat(human.recorder(), mon::measure("nInfect_Introduced"), human.monitoring_key());
        else
            mon::record_stat(human.recorder(), mon::measure("nInfect_Imported"), human.monitoring_key());

        if (common_params->report_infected_or_patent_infected) {
            for (const auto& infection : infections) {
                const uint32_t genotype = infection->genotype();
                mon::record_stat(human.recorder(), mon::measure("totalInfs"), human.monitoring_key(), 1, 0, genotype,
                                 0);
                if (infection->origin() == InfectionOrigin::Indigenous)
                    mon::record_stat(human.recorder(), mon::measure("totalInfs_Indigenous"), human.monitoring_key(), 1,
                                     0, genotype, 0);
                else if (infection->origin() == InfectionOrigin::Introduced)
                    mon::record_stat(human.recorder(), mon::measure("totalInfs_Introduced"), human.monitoring_key(), 1,
                                     0, genotype, 0);
                else
                    mon::record_stat(human.recorder(), mon::measure("totalInfs_Imported"), human.monitoring_key(), 1, 0,
                                     genotype, 0);

                if (diagnostics().monitoring_diagnostic().is_positive(human.monitoring_rng, infection->get_density(),
                                                                      std::numeric_limits<double>::quiet_NaN())) {
                    mon::record_stat(human.recorder(), mon::measure("totalPatentInf"), human.monitoring_key(), 1, 0,
                                     genotype, 0);
                    if (infection->origin() == InfectionOrigin::Indigenous)
                        mon::record_stat(human.recorder(), mon::measure("totalPatentInf_Indigenous"),
                                         human.monitoring_key(), 1, 0, genotype, 0);
                    else if (infection->origin() == InfectionOrigin::Introduced)
                        mon::record_stat(human.recorder(), mon::measure("totalPatentInf_Introduced"),
                                         human.monitoring_key(), 1, 0, genotype, 0);
                    else
                        mon::record_stat(human.recorder(), mon::measure("totalPatentInf_Imported"),
                                         human.monitoring_key(), 1, 0, genotype, 0);
                }
            }
        }

        if (params().report_infections_by_genotype) {
            // Instead of storing nInfs and total density by genotype we sort
            // infections by genotype and report each in sequence.
            // We don't sort in place since that would affect random number sampling
            // order when updating, and the monitoring system should not in my
            // opinion affect outputs (since it would make testing harder).
            vector<CommonInfection*> sorted_infs;
            sorted_infs.reserve(infections.size());
            for (const auto& infection : infections)
                sorted_infs.push_back(infection.get());
            std::ranges::sort(sorted_infs, std::ranges::less{}, &CommonInfection::genotype);
            auto inf = sorted_infs.begin();
            while (inf != sorted_infs.end()) {
                const uint32_t genotype = (*inf)->genotype();
                double dens = 0.0;
                do { // at start: genotype is that of the current infection, dens is 0
                    dens += (*inf)->get_density();
                    ++inf;
                } while (inf != sorted_infs.end() && (*inf)->genotype() == genotype);
                // we had at least one infection of this genotype
                mon::record_stat(human.recorder(), mon::measure("nInfectByGenotype"), human.monitoring_key(), 1, 0,
                                 genotype, 0);
                if (diagnostics().monitoring_diagnostic().is_positive(human.monitoring_rng, dens,
                                                                      std::numeric_limits<double>::quiet_NaN())) {
                    mon::record_stat(human.recorder(), mon::measure("nPatentByGenotype"), human.monitoring_key(), 1, 0,
                                     genotype, 0);
                    mon::record_stat(human.recorder(), mon::measure("logDensByGenotype"), human.monitoring_key(),
                                     log(dens), 0, genotype, 0);
                }
            }
        }
    }

    // Some treatments (simpleTreat with steps=-1) clear infections immediately
    // (and are applied after update()), thus infections.size() may be 0 while
    // totalDensity > 0. Here we report the last calculated density.
    if (diagnostics().monitoring_diagnostic().is_positive(human.monitoring_rng, total_density,
                                                          std::numeric_limits<double>::quiet_NaN())) {
        mon::record_stat(human.recorder(), mon::measure("nPatent"), human.monitoring_key());
        if (infection_type == InfectionOrigin::Imported)
            mon::record_stat(human.recorder(), mon::measure("nPatent_Imported"), human.monitoring_key());
        else if (infection_type == InfectionOrigin::Introduced)
            mon::record_stat(human.recorder(), mon::measure("nPatent_Introduced"), human.monitoring_key());
        else if (infection_type == InfectionOrigin::Indigenous)
            mon::record_stat(human.recorder(), mon::measure("nPatent_Indigenous"), human.monitoring_key());

        if (total_density == 0.0)
            mon::record_stat(human.recorder(), mon::measure("sumlogDens"), human.monitoring_key(), 0.0);
        else
            mon::record_stat(human.recorder(), mon::measure("sumlogDens"), human.monitoring_key(), log(total_density));
        return true; // patent
    }
    return false; // not patent
}

void CommonWithinHost::checkpoint(istream& stream) {
    WHFalciparum::checkpoint(stream);
    het_mass_multiplier & stream;
    pkpd_model & stream;
    for (int i = 0; i < num_infs; ++i) {
        infections.emplace_back(common_params->infection.load(params().latent_p, stream));
    }
    assert(num_infs == static_cast<int>(infections.size()));
}

void CommonWithinHost::checkpoint(ostream& stream) {
    WHFalciparum::checkpoint(stream);
    het_mass_multiplier & stream;
    pkpd_model & stream;
    for (auto& infection : infections) {
        (*infection) & stream;
    }
}
}
