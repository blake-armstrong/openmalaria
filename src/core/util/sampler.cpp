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

#include "core/util/sampler.h"
#include "core/util/errors.h"
#include "core/util/random.h"
#include <cmath>

namespace OM::util {

double NormalSample::as_normal(double mu, double sigma) const { return sigma * x + mu; }

double NormalSample::as_lognormal(double mu, double sigma) const { return exp(sigma * x + mu); }

NormalSample NormalSample::generate(LocalRng& rng) { return {rng.gauss(0.0, 1.0)}; }

NormalSample NormalSample::generate_correlated(NormalSample base, double correlation, double factor, LocalRng& rng) {
    if (correlation == 1.0) {
        return base;
    }

    const double e = rng.gauss(0.0, factor);
    return {base.x * correlation + e};
}

void NormalSampler::set_params(double m, double s) {
    mu = m;
    sigma = s;
}

void NormalSampler::set_params(const config::SampledValueN& elt) {
    mu = elt.mean;
    if (elt.distr == "const") {
        if (elt.sd.has_value() && *elt.sd != 0.0) {
            throw util::XmlScenarioError("attribute SD must be zero or omitted when distr=\"const\" or is omitted");
        }
        sigma = 0.0;
        return;
    }

    if (elt.distr != "normal") {
        throw util::XmlScenarioError(
            R"(expected distr to be one of "const", "lognormal" (note: not all distributions are supported here))");
    }
    if (!elt.sd.has_value()) {
        throw util::XmlScenarioError("attribute \"SD\" required for sampled normal value when distr is not const");
    }
    sigma = *elt.sd;
}

double NormalSampler::sample(LocalRng& rng) const {
    if (sigma == 0.0) {
        return mu;
    }
    return rng.gauss(mu, sigma);
}

std::unique_ptr<util::LognormalSampler> LognormalSampler::from_mean_cv(double mean, double cv,
                                                                       std::optional<double> truncate) {
    std::unique_ptr<LognormalSampler> sampler = std::make_unique<LognormalSampler>();
    sampler->truncate = truncate;

    // The distribution is "const"
    if (cv == 0.0) {
        sampler->sigma = 0.0;
        // as a special case, we can support mean == CV == 0
        if (mean == 0.0)
            sampler->mu = -std::numeric_limits<double>::infinity();
        else if (mean > 0)
            sampler->mu = log(mean);
        else
            throw util::XmlScenarioError("const: required mean > 0");
        return sampler;
    }

    // The distribution is not "const"
    if (mean <= 0)
        throw util::XmlScenarioError("log-normal: required mean > 0");
    if (cv < 0)
        throw util::XmlScenarioError("log-normal: required CV >= 0");

    // The following formulae are derived from:
    // X ~ lognormal(μ, σ)
    // E(X) = exp(μ + σ² / 2)
    // Var(X) = exp(σ² + 2μ)(exp(σ²) - 1)
    // Var = (CV * mean)²
    const double a = 1 + (cv * cv);

    sampler->cv = cv;
    sampler->mu = log(mean / sqrt(a));
    sampler->sigma = sqrt(log(a));

    return sampler;
}

std::unique_ptr<util::LognormalSampler> LognormalSampler::fromMeanVariance(double mean, double variance,
                                                                           std::optional<double> truncate) {
    std::unique_ptr<LognormalSampler> sampler = std::make_unique<LognormalSampler>();
    sampler->truncate = truncate;

    // The distribution is "const"
    if (variance == 0.0) {
        sampler->sigma = 0.0;
        if (mean > 0)
            sampler->mu = log(mean);
        else
            throw util::XmlScenarioError("const: required mean > 0");
        return sampler;
    }

    // The distribution is not "const"
    if (mean <= 0)
        throw util::XmlScenarioError("log-normal: required mean > 0");
    if (variance < 0)
        throw util::XmlScenarioError("log-normal: required variance >= 0");

    // The following formulae are derived from:
    // X ~ lognormal(μ, σ)
    // E(X) = exp(μ + σ² / 2)
    // Var(X) = exp(σ² + 2μ)(exp(σ²) - 1)
    // Var = (CV * mean)²
    const double cv = variance / mean;
    const double a = 1 + (cv * cv);
    sampler->mu = log(mean / sqrt(a));
    sampler->sigma = sqrt(log(a));

    return sampler;
}

void LognormalSampler::scale_mean(double scalar) { mu += log(scalar); }

double LognormalSampler::mean() const { return exp(mu + 0.5 * sigma * sigma); }

double LognormalSampler::sample(LocalRng& rng) const {
    double value = NAN;

    if (sigma == 0.0)
        value = exp(mu);
    else
        value = rng.log_normal(mu, sigma);

    if (truncate && value > *truncate)
        return *truncate;

    return value;
}

double LognormalSampler::cdf(double x) const {
    // 1) anything at or below 0 has CDF = 0
    if (x <= 0.0)
        return 0.0;

    // 2) Degenerate case
    if (sigma == 0.0) {
        if (log(x) >= mu)
            return 1.0;
        else
            return 0.0;
    }
    return gsl_cdf_lognormal_P(x, mu, sigma);
}

std::unique_ptr<util::GammaSampler> GammaSampler::from_mean_cv(double mean, double cv, std::optional<double> truncate) {
    if (mean <= 0)
        throw util::XmlScenarioError("gamma: required mean > 0");
    if (cv < 0)
        throw util::XmlScenarioError("gamma: required CV >= 0");

    std::unique_ptr<GammaSampler> sampler = std::make_unique<GammaSampler>();
    sampler->truncate = truncate;
    sampler->mu = mean;
    sampler->cv = cv;

    if (cv == 0.0)
        return sampler;

    // 1 / sqrt(k) = CV
    // sqrt(k) = 1/CV
    // k = 1 / CV^2
    sampler->k = 1.0 / (cv * cv);
    // k * theta = mean
    // theta = mean / k
    sampler->theta = sampler->mu / sampler->k;

    return sampler;
}

std::unique_ptr<util::GammaSampler> GammaSampler::fromMeanVariance(double mean, double variance,
                                                                   std::optional<double> truncate) {
    if (mean <= 0)
        throw util::XmlScenarioError("gamma: required mean > 0");
    if (variance < 0)
        throw util::XmlScenarioError("gamma: required variance >= 0");

    std::unique_ptr<GammaSampler> sampler = std::make_unique<GammaSampler>();
    sampler->truncate = truncate;
    sampler->mu = mean;
    sampler->variance = variance;

    if (variance == 0.0)
        return sampler;

    // sigma / mu = 1 / sqrt(k)
    // sqrt(k) = mu / sigma
    // k = mu^2 / variance
    sampler->k = (sampler->mu * sampler->mu) / sampler->variance;
    // k * theta = mean
    // theta = mean / k
    sampler->theta = sampler->mu / sampler->k;

    return sampler;
}

double GammaSampler::mean() const { return mu; }

double GammaSampler::sample(LocalRng& rng) const {
    double value = NAN;

    if (std::isnan(theta)) // CV=0
        value = mu;
    else
        value = rng.gamma(k, theta);

    if (truncate && value > *truncate)
        return *truncate;

    return value;
}

double GammaSampler::cdf(double x) const {
    // 1) anything at or below 0 has CDF = 0
    if (x <= 0.0)
        return 0.0;

    // 2) Degenerate case
    if (isnan(theta)) // CV=0 or variance=0
    {
        if (x >= mu)
            return 1.0;
        else
            return 0.0;
    }

    return gsl_cdf_gamma_P(x, k, theta);
}

void BetaSampler::set_params_mv(double mean, double variance) {
    if (variance > 0.0) {
        // double c = mean / (1.0 - mean);
        // double cp1 = c + 1.0;
        // double s = cp1*cp1*variance;
        // b = (s - c) / (s*cp1);
        // a = c*b;

        if (variance >= mean * (1.0 - mean))
            throw util::XmlScenarioError("BetaSampler::setParamsMV: require variance < mean(1.0 - mean)");

        const double c = mean * ((1.0 - mean) / variance) - 1.0;
        a = mean * c;
        b = c - a;
    } else if (variance == 0.0) {
        // Not using the Beta distirbution, we simply return the mean when sampling
        if (variance != 0.0) {
            throw util::XmlScenarioError("BetaSampler::setParamsMV: require variance ≥ 0");
        }
        a = mean;
        b = 0.0;
    } else
        throw util::XmlScenarioError("BetaSampler::setParamsMV: require variance ≥ 0");
}

double BetaSampler::sample(LocalRng& rng) const {
    if (b == 0.0) {
        return a;
    } else {
        assert(a > 0.0 && b > 0.0);
        return rng.beta(a, b);
    }
}

}
