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

#ifndef HMOD_SIMPLE_DECAYING_VALUE
#define HMOD_SIMPLE_DECAYING_VALUE

#include "core/Global.h"
#include "core/util/DecayFunction.h"

#include <memory>
#include <utility>

namespace OM::util {

struct DecayingEffect {
    double initial = 0.0;
    std::shared_ptr<const DecayFunction> decay;
};

class SimpleDecayingValue {
public:
    void set(DecayingEffect value) { effect = std::move(value); }

    void deploy(LocalRng& rng, SimTime time) {
        if (!effect.decay)
            return;
        deploy_t = time;
        het = effect.decay->het_sample(rng);
    }

    double current_value(SimTime time) const {
        if (!effect.decay || het == nullptr)
            return 0.0;
        return effect.initial * het->eval(time - deploy_t);
    }

    template <class S> void operator&(S& stream) {
        if (effect.decay)
            effect.decay->checkpoint_sample(het, stream);
        deploy_t & stream;
    }

private:
    DecayingEffect effect;
    std::unique_ptr<DecayFunction> het;
    SimTime deploy_t = Sim::never();
};

}

#endif
