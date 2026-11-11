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

#ifndef Hmod_WithinHost_Mock
#define Hmod_WithinHost_Mock

#include "core/Global.h"
#include "components/within_host/WHInterface.h"
#include "components/pkpd/LSTMModel.h"

namespace OM {
namespace WithinHost {
namespace Pathogenesis {
class PathogenesisModel;
}
}

namespace UnitTest {
using namespace WithinHost;

/**
 * A mock implementation of WHInterface for unit testing.
 */
class WHMock : public WHInterface {
public:
    explicit WHMock(const pk_pd::PkPdParams& pk_pd);
    ~WHMock() override;

    double prob_transmission_to_mosquito(const Clock& clock, std::vector<double>& prob_trans_genotype_i,
                                         std::vector<double>& prob_trans_genotype_l) const override;
    bool summarize(Host::Human& human) const override;
    void import_infection(LocalRng& rng, const Clock& clock) override;
    void treatment(Host::Human& human, TreatmentId treat_id) override;
    void optional_pq_treatment(Host::Human& human) override;
    bool treat_simple(Host::Human& human, SimTime time_liver, SimTime time_blood) override;
    void treat_pk_pd(size_t schedule, size_t dosages, double age, double delay_d) override;
    void update(Host::Human& human, LocalRng& rng, int& n_new_infs_i, int& n_new_infs_l,
                std::vector<double>& genotype_weights_i, std::vector<double>& genotype_weights_l,
                double age_in_years) override;
    double get_total_density() const override;
    bool diagnostic_result(LocalRng& rng, const Clock& clock, const Diagnostic& diagnostic) const override;
    Pathogenesis::StatePair determine_morbidity(Host::Human& human, double age_years, bool is_doomed) override;
    void clear_immunity() override;
    double get_cumulative_h() const override;
    double get_cumulative_y() const override;
    InfectionOrigin infection_origin() const override;

    // This mock class does not have actual infections. Just set this as you please.
    double totalDensity;

    // This mock class counts the number of times treatment() was called. Read/write this as you like.
    int nTreatments;

    // The last treatment time-spans used by the simple treatment model. sim::never() if not used.
    SimTime lastTimeLiver, lastTimeBlood;

    // Lists medications and drugs in the body
    pk_pd::LSTMModel pkpd;

protected:
    void checkpoint(std::istream& stream) override;
    void checkpoint(std::ostream& stream) override;
};

}
}
#endif
