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

#ifndef HMOD_UTIL_VECTORS
#define HMOD_UTIL_VECTORS

#include "core/Global.h"
#include "core/util/errors.h"
#include "core/util/logging.h"
#include "core/util/checkpoint_containers.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace OM::util {

/** Various utilities acting on vectors. */
namespace vectors {

///@brief Basic operations on std::vector
//@{
/// Scale all elements of a vector by a in-situ
inline void scale(std::vector<double>& vec, double a) {
    for (double& i : vec)
        i *= a;
}

/// Return sum of all elements
inline double sum(const std::vector<double>& vec) {
    double r = 0.0;
    for (const double i : vec)
        r += i;
    return r;
}

/// Return arithmetric mean
inline double mean(const std::vector<double>& vec) { return sum(vec) / static_cast<double>(vec.size()); }

/// Add one vector into another (x += y)
inline void add_to(std::vector<double>& x, std::vector<double>& y) {
    assert(x.size() == y.size());
    for (size_t i = 0; i < x.size(); ++i) {
        x[i] += y[i];
    }
}
//@}

///@brief Comparissons on std::vector
//@{
/** Return true if, approximately, a == b
   *
   * In detail: true when (fabs(a-b) <= max(fabs(a),fabs(b)) * lim_fact). */
inline bool approx_equal(const double a, const double b, const double lim_fact = 1e-6) {
    const bool equal = (fabs(a - b) <= std::max(fabs(a), fabs(b)) * lim_fact);
#ifndef NDEBUG
    if (!equal) {
        logging::warn("not approx equal: {:g}, {:g}", a, b);
    }
#endif
    return equal;
}

/// Returns true if vec1 and vec2 have equal length and all elements are
/// approximately equal (see approxEqual for double parameters).
inline bool approx_equal(const std::vector<double>& vec1, const std::vector<double>& vec2, const double lim_fact) {
    if (vec1.size() != vec2.size())
        return false;
    for (size_t i = 0; i < vec1.size(); ++i) {
        if (!approx_equal(vec1[i], vec2[i], lim_fact))
            return false;
    }
    return true;
}
//@}

/** Calculate what is essentially a discrete Fourier transform of log values.
   * 
   * Encoding is slightly different:
   *  FC[0] is the real component of the first component of the frequency
   *  domain over T, while FC[2*n-1], FC[2*n] are the real and complex
   * components of component n over T. (I.e. the first imaginary component,
   * which is always zero, is not stored, and all components are divided by T).
   * 
   * @param i_array Input values; a vector of size T.
   * @param fc Output values. Should already be allocated, with length
   *    2*N-1 for 1 ≤ N ≤ T. */
inline void log_dft(const std::vector<double>& i_array, std::vector<double>& fc) {
    if (fc.size() > 2 * i_array.size() || mod_nn(static_cast<int>(fc.size()), 2) == 0)
        throw TRACED_EXCEPTION_DEFAULT("Require DFT FC.size() to be 2*n-1 for n<=iArray.size()");

    const size_t n_samples = i_array.size();
    const size_t n_freqs = (fc.size() + 1) / 2;

    const double w = 2.0 * M_PI / static_cast<double>(n_samples);
    fc.assign(fc.size(), 0.0);

    for (size_t t = 0; t < n_samples; ++t) {
        const double val = log(i_array[t]);
        fc[0] += val;
        for (size_t n = 1; n < n_freqs; ++n) {
            fc[2 * n - 1] += val * cos(w * static_cast<double>(n) * static_cast<double>(t));
            fc[2 * n] += val * sin(w * static_cast<double>(n) * static_cast<double>(t));
        }
    }
    scale(fc, 1.0 / static_cast<double>(n_samples));
}

/** Calculate Fourier Series coefficients for log values; slightly different
   * method to (log) DFT.
   * 
   * @param i_array Integrals of inputs on curve.
   * @param fc Fourier Series coefficients.
   */
inline void log_fourier_coefficients(const std::vector<double>& i_array, std::vector<double>& fc) {
    log_dft(i_array, fc);
    for (size_t i = 1; i < fc.size(); ++i)
        fc[i] *= 2;
}

/** The inverse of logDFT (or an approximation, when N&lt;T or
   * tArray.size() ≠ T). Result may also be rotated.
   * 
   * (This was called calcExpFourierSeries, and does essentially the same
   * thing.)
   *
   * @param t_array Array to fill with exponated values from Fourier series.
   * Length should already be set. Need not have the same length as the
   * array used to calculate FC.
   * @param fc Fourier coefficients (a0, a1,b1, a2,b2, ...); can be any length
   * so long as it is odd.
   * @param r_angle Angle to rotate generated series by in radians: [0,2π] */
inline void exp_idft(std::vector<double>& t_array, const std::vector<double>& fc, double r_angle) {
    if (mod_nn(static_cast<int>(fc.size()), 2) == 0)
        throw TRACED_EXCEPTION_DEFAULT("The number of Fourier coefficents should be odd.");

    const size_t n_samples = t_array.size();
    const size_t n_freqs = (fc.size() + 1) / 2;

    const double w = 2.0 * M_PI / static_cast<double>(n_samples);

    // Calculate inverse discrete Fourier transform
    // TODO: This may not interpolate sensibly. See for example
    // https://en.wikipedia.org/wiki/Discrete_Fourier_transform#Trigonometric_interpolation_polynomial
    for (size_t t = 0; t < n_samples; t++) {
        double temp = fc[0];
        const double wt = w * static_cast<double>(t) - r_angle;
        for (size_t n = 1; n < n_freqs; ++n) {
            temp += fc[2 * n - 1] * cos(static_cast<double>(n) * wt) + fc[2 * n] * sin(static_cast<double>(n) * wt);
        }
        t_array[t] = exp(temp);
    }
}
}

/// Utility to print a vector (operator must be in namespace)
template <class T> std::ostream& operator<<(std::ostream& out, std::vector<T> vec) {
    out << '[';
    if (vec.size())
        out << vec[0];
    for (size_t i = 1; i < vec.size(); ++i)
        out << ", " << vec[i];
    out << ']';
    return out;
}

}

#endif
