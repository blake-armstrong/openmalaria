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

#ifndef HMOD_COMMON_WITHIN_HOST
#define HMOD_COMMON_WITHIN_HOST

#include "core/Global.h"
#include "components/within_host/WHFalciparum.h"
#include "components/infection/CommonInfection.h"
#include "components/infection/CommonInfectionModel.h"
#include "components/pkpd/LSTMModel.h"
#include "components/pkpd/PkPdParams.h"
#include "core/util/AgeGroupInterpolation.h"

#include <limits>
#include <list>
#include <memory>
#include <optional>

namespace OM::config { // NOLINT(readability-identifier-naming)
struct HumanWeight;
}

namespace OM::WithinHost {

struct CommonWithinHostParams {
    CommonInfectionModel infection;
    util::AgeGroupInterpolator mass_by_age;
    double het_mass_mult_std_dev = std::numeric_limits<double>::signaling_NaN();
    double min_het_mass_mult = std::numeric_limits<double>::signaling_NaN();
    bool report_infected_or_patent_infected = false;
    pk_pd::PkPdParams pk_pd;

    CommonWithinHostParams() = default;
    CommonWithinHostParams(const std::optional<config::HumanWeight>& weight, const CommonInfectionModel& infection,
                           const mon::Surveys& surveys, const TimeSettings& clock,
                           const util::CommandLineOptions& command_line);
};

/** Common within-host model functionality.
 *
 * This is not used by the old Descriptive within-host
 * models, but encapsulates nearly all the within-host (non-infection) code
 * required by the Dummy and Empirical within-host models.
 */
class CommonWithinHost : public WHFalciparum {
public:
    CommonWithinHost(const FalciparumParams& params, const Pathogenesis::PathogenesisParams& pathogenesis,
                     const TreatmentRegistry& treatments, const CommonWithinHostParams& common_params, LocalRng& rng,
                     double comorbidity_factor);

    void import_infection(LocalRng& rng, const Clock& clock) override;

    void treat_pk_pd(size_t schedule, size_t dosage, double age, double delay_d) override;
    void clear_immunity() override;

    void update(Host::Human& human, LocalRng& rng, int& n_new_infs_i, int& n_new_infs_l,
                std::vector<double>& genotype_weights_i, std::vector<double>& genotype_weights_l,
                double age_in_years) override;

    virtual void add_prophylactic_effects(const std::vector<double>& p_clearance_by_time);

    InfectionOrigin infection_origin() const override;

    bool summarize(Host::Human& human) const override;

protected:
    void clear_infections(const Clock& clock, Treatments::Stages stage) override;

    void checkpoint(std::istream& stream) override;
    void checkpoint(std::ostream& stream) override;

private:
    std::unique_ptr<CommonInfection> new_infection(LocalRng& rng, const Clock& clock, uint32_t genotype,
                                                   int origin) const;

    /// Multiplies the mean mass (for this age) as a heterogeneity factor.
    double het_mass_multiplier;

    /// Encapsulates drug code for each human
    pk_pd::LSTMModel pkpd_model;

    /** The list of all infections this human has.
     *
     * Since infection models and within host models are very much intertwined,
     * the idea is that each WithinHostModel has its own list of infections. */
    //TODO: better to template class over infection type than use dynamic type?
    std::list<std::unique_ptr<CommonInfection>> infections;

    bool opt_vaccine_genotype = false;

    const CommonWithinHostParams* common_params;
};

}

#endif
