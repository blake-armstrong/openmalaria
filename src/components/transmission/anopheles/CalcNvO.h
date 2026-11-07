/* This file is part of mcdnsa.
 * 
 * Copyright (C) 2005,2006,2007,2008 Swiss Tropical Institute
 * 
 * mcdnsa is free software; you can redistribute it and/or modify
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

#ifndef HMOD_CALC_NVO
#define HMOD_CALC_NVO

#include <vector>

double calc_init_mosq_emerge_rate(
    std::vector<double>& mosq_emerge_rate_vector, // output vector
    int thetap,                                   // $\theta_p$: daysInYear
    int tau,                                      // $\tau$: mosqRestDuration
    int thetas,                                   // $\theta_s$: EIPDuration
    int n,                                        // $n$: nHostTypes
    int m,                                        // $m$: nMalHostTypes
    const std::vector<double>& ni,                // $N_i$: popSize (length n)
    const std::vector<double>& alphai,            // $\alpha_i$: hostAvailabilityRate	(length n)
    double muv_a,                                 // $\mu_{vA}: mosqSeekingDeathRate
    double thetad,                                // $\theta_d$: mosqSeekingDuration
    const std::vector<double>& p_bi,              // $P_{B_i}$: mosqProbBiting (length n)
    const std::vector<double>& p_ci,              // $P_{C_i}$: mosqProbFindRestSite (length n)
    const std::vector<double>& p_di,              // $P_{D_i}$: mosqProbResting (length n)
    const std::vector<double>& p_ei,              // $P_{E_i}$: mosqProbOvipositing -- assumed not affected by nhh
    const std::vector<double>& kvi_init,          // Kvi (size n * thetap)
    const std::vector<double>& sv_init            // Sv (length n)
);

#endif
