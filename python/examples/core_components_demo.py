#!/usr/bin/env python3
"""Standalone demonstration and verification of OpenMalaria's core Rust modules via Python.

Run directly from the repository root:
    .venv/bin/python python/examples/core_components_demo.py

Exercises each foundational library component independently — without requiring a full
population simulation — and asserts analytical and reference parity on every output:
  1. om-rng:          MasterRng (ChaCha8) -> LocalRng (Xoshiro256+) & GSL 2.8 variates
  2. om-core:         SimClock, DecayFunction, AgeGroupInterpolator, Parameters & Fourier IDFT
  3. om-pkpd:         DrugRegistry & PatientPkPd (1-comp analytical + multi-genotype XML PK/PD)
  4. om-within-host:  GenotypeRegistry (multi-locus frequencies) & Diagnostic (RDT/microscopy)
  5. om-transmission: TransmissionSummary (Anopheles species, seasonal EIR & biting percentiles)
  6. om-monitoring:   OutMeasure metadata lookup + composing into a 50-host Simulation
"""

from __future__ import annotations

import math
from pathlib import Path
import numpy as np

import openmalaria as om

REPO_ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = REPO_ROOT / "test"


def _log(msg: str, verbose: bool) -> None:
    if verbose:
        print(msg)


def demo_rng(verbose: bool = True) -> dict[str, float]:
    """1. Deterministic PRNG hierarchy (ChaCha8 -> Xoshiro256+) and GSL 2.8 variates."""
    _log("\n=== 1. Core Module: om-rng (MasterRng & LocalRng) ===", verbose)

    master_a = om.MasterRng(seed=42, stream=0)
    master_b = om.MasterRng(seed=42, stream=0)
    local_a = master_a.spawn_local()
    local_b = om.LocalRng.from_master(master_b)

    draws_a = [local_a.uniform_01() for _ in range(5)]
    draws_b = [local_b.uniform_01() for _ in range(5)]
    assert draws_a == draws_b, "Deterministic ChaCha8 -> Xoshiro256+ replay diverged"
    assert all(0.0 <= u < 1.0 for u in draws_a)

    # Verify sample moments of pure-Rust GSL 2.8 distributions over 20,000 draws
    n = 20_000
    rng = om.LocalRng(seed=2026, stream=7)
    gauss_mean = sum(rng.gauss(mean=5.0, std=2.0) for _ in range(n)) / n
    gamma_mean = sum(rng.gamma(3.0, 2.5) for _ in range(n)) / n  # E[Gamma(a, b)] = a * b = 7.5
    beta_mean = sum(rng.beta_with_mean(0.35, 12.0) for _ in range(n)) / n
    pois_mean = sum(rng.poisson(4.2) for _ in range(n)) / n
    weib_mean = sum(rng.weibull(2.0, 1.5) for _ in range(n)) / n  # 2.0 * Gamma(1 + 1/1.5) ~= 1.8055

    assert abs(gauss_mean - 5.0) < 0.05
    assert abs(gamma_mean - 7.5) < 0.10
    assert abs(beta_mean - 0.35) < 0.01
    assert abs(pois_mean - 4.2) < 0.05
    assert abs(weib_mean - 2.0 * math.gamma(1.0 + 1.0 / 1.5)) < 0.05

    _log(f"  First 3 Xoshiro256+ uniform draws : {[round(x, 8) for x in draws_a[:3]]}", verbose)
    _log(
        f"  GSL variate means (N={n:,})      : "
        f"Gauss={gauss_mean:.4f} (5.0), Gamma={gamma_mean:.4f} (7.5), "
        f"Beta={beta_mean:.4f} (0.35), Poisson={pois_mean:.4f} (4.2)",
        verbose,
    )
    return {"gauss_mean": gauss_mean, "gamma_mean": gamma_mean, "beta_mean": beta_mean}


def demo_core_primitives(verbose: bool = True) -> dict[str, float]:
    """2. SimClock, DecayFunction, AgeGroupInterpolator, Parameters, and Fourier IDFT."""
    _log("\n=== 2. Core Module: om-core (Clock, Decay, AgeInterp, Parameters & Fourier) ===", verbose)

    clock = om.SimClock(interval_days=5, max_age_years=90.0)
    assert clock.one_ts == 5
    assert clock.steps_per_year == 73
    assert clock.parse_duration_days("1y") == 365.0
    assert clock.parse_duration_days("3t") == 15.0
    assert clock.parse_duration_days("") == 0.0
    assert clock.parse_date_days("2025-01-01") == 2025 * 365

    clock.reset_for_warmup()
    clock.start_update()
    assert (clock.ts0_days, clock.ts1_days) == (0, 5)
    clock.end_update()
    assert clock.now_days == 5

    # Compare DecayFunction shapes at t = 0, 0.5y (182.5d), 1y (365d), 2y (730d)
    ages = [0.0, 182.5, 365.0, 730.0]
    exp_decay = om.DecayFunction(function="exponential", l="1y", clock=clock)
    weib_decay = om.DecayFunction(function="weibull", l="1y", k=2.0, clock=clock)
    hill_decay = om.DecayFunction(function="hill", l="1y", k=2.0, clock=clock)

    exp_vals = exp_decay.eval_curve(ages)
    weib_vals = weib_decay.eval_curve(ages)
    hill_vals = hill_decay.eval_curve(ages)

    # Analytical checks: in OpenMalaria, L is the half-life across exponential, weibull, and hill
    # decay curves (inv_l = ln(2)/L for exponential), so all three equal 0.5 at t = L (365d).
    assert abs(exp_vals[2] - 0.5) < 1e-12
    assert abs(exp_vals[3] - 0.25) < 1e-12
    assert abs(weib_vals[2] - 0.5) < 1e-12
    assert abs(hill_vals[2] - 0.5) < 1e-12

    # AgeGroupInterpolator: piecewise-constant ("none") vs midpoint-linear ("linear")
    # Linear knots sit at group midpoints: [0,1)->0.5 (0.12), [1,5)->3.0 (0.28), [5,15)->10.0 (0.55).
    groups = [(0.0, 0.12), (1.0, 0.28), (5.0, 0.55), (15.0, 1.0)]
    step_interp = om.AgeGroupInterpolator(groups, interpolation="none", max_age_years=90.0)
    lin_interp = om.AgeGroupInterpolator(groups, interpolation="linear", max_age_years=90.0)
    assert step_interp.eval(3.0) == 0.28
    assert step_interp.eval(15.0) == 1.0
    assert abs(lin_interp.eval(3.0) - 0.28) < 1e-15
    assert abs(lin_interp.eval(6.5) - 0.415) < 1e-15

    # Built-in base epidemiological parameters
    base_params = om.Parameters.base()
    e_star = base_params.get(2)  # Parameter 2 = EStar (0.03247)
    assert abs(e_star - 0.03247) < 1e-12

    # Seasonal Fourier round-trip: expIDFT -> log_fourier_coefficients -> expIDFT
    coeffs_in = [math.log(0.15), 0.85, -0.35, 0.20, 0.10]
    daily_eir = om.fourier_exp_idft(coeffs_in, length=365, r_angle=0.0)
    coeffs_recovered = om.fourier_log_coefficients(daily_eir, n_harmonics=2)
    max_coeff_err = max(abs(a - b) for a, b in zip(coeffs_in, coeffs_recovered))
    assert max_coeff_err < 1e-13

    _log(
        f"  Decay at half-life t=1y (365d)    : "
        f"exp={exp_vals[2]:.6f} (t=2y -> {exp_vals[3]:.6f}), weibull={weib_vals[2]:.6f}, hill={hill_vals[2]:.6f}",
        verbose,
    )
    _log(
        f"  Fourier 365-day seasonal EIR      : "
        f"min={min(daily_eir):.4f}, max={max(daily_eir):.4f}, roundtrip_err={max_coeff_err:.2e}",
        verbose,
    )
    return {"exp_1y": exp_vals[2], "fourier_max_err": max_coeff_err, "e_star": e_star}


def demo_pkpd_models(verbose: bool = True) -> dict[str, float]:
    """3. Standalone PK/PD compartment concentration decay and genotype-specific killing."""
    _log("\n=== 3. Core Module: om-pkpd (DrugRegistry & PatientPkPd) ===", verbose)

    # A) Programmatic 1-compartment mefloquine (MQ) exact Hastings & Winter (2011) parity check
    mq_reg = om.DrugRegistry.single_one_comp(
        abbrev="MQ",
        half_life_days=13.078,
        vol_dist_l_per_kg=20.8,
        max_killing_rate=3.45,
        ic50_mg_per_l=0.027,
        slope=5.0,
        negligible_conc=0.005,
        dose_mg=3000.0,
    )
    rng = om.LocalRng(seed=0, stream=721_347_520_444_481_703)
    patient = om.PatientPkPd()
    body_mass = 55.4993
    patient.prescribe(mq_reg, "single", "unit", age_years=21.0, body_mass_kg=body_mass)
    patient.medicate(rng, mq_reg)

    # On day 0, medicate() schedules the 0h dose; get_drug_factor() integrates [0, 1]d;
    # decay_drugs() advances serum concentration to end-of-day-0 (c_day1) and end-of-day-1 (c_day2).
    f_day0 = patient.get_drug_factor(rng, mq_reg, genotype_id=0, body_mass_kg=body_mass)
    assert abs(f_day0 - 0.031745636393248573) < 1e-15, f"Unexpected MQ day-0 factor: {f_day0}"
    patient.decay_drugs(mq_reg, body_mass_kg=body_mass)
    c_day1 = patient.drug_concentration(mq_reg, "MQ")
    patient.decay_drugs(mq_reg, body_mass_kg=body_mass)
    c_day2 = patient.drug_concentration(mq_reg, "MQ")
    assert 0.0 < c_day2 < c_day1
    assert abs(c_day2 - c_day1 * (0.5 ** (1.0 / 13.078))) < 1e-14

    # B) Multi-genotype PK/PD loaded from Schema v50 XML (sensitive vs resistant alleles)
    scn_geno = om.Scenario.from_xml(TEST_DIR / "scenarioGenotypes.xml", resource_dir=TEST_DIR)
    geno_drug_reg = om.DrugRegistry.from_scenario(scn_geno)
    rng_g = om.LocalRng(seed=42, stream=1)
    pat_g = om.PatientPkPd()
    pat_g.prescribe(geno_drug_reg, 0, 0, age_years=25.0, body_mass_kg=60.0)
    pat_g.medicate(rng_g, geno_drug_reg)

    f_sensitive = pat_g.get_drug_factor(rng_g, geno_drug_reg, genotype_id=0, body_mass_kg=60.0)
    f_resistant = pat_g.get_drug_factor(rng_g, geno_drug_reg, genotype_id=1, body_mass_kg=60.0)
    assert f_sensitive < f_resistant, "Sensitive genotype must experience stronger killing (smaller survival factor)"

    _log(
        f"  MQ 1-comp (3000 mg, 55.5 kg)      : "
        f"C(d1)={c_day1:.4f} mg/L -> C(d2)={c_day2:.4f} mg/L, survival_factor={f_day0:.15f}",
        verbose,
    )
    _log(
        f"  Genotype-specific survival factor : "
        f"sensitive(g=0)={f_sensitive:.6f} < resistant(g=1)={f_resistant:.6f}",
        verbose,
    )
    return {"mq_day0_factor": f_day0, "f_sensitive": f_sensitive, "f_resistant": f_resistant}


def demo_within_host_components(verbose: bool = True) -> dict[str, float]:
    """4. Multi-locus parasite GenotypeRegistry and deterministic/stochastic Diagnostics."""
    _log("\n=== 4. Core Module: om-within-host (GenotypeRegistry & Diagnostic) ===", verbose)

    scn_geno = om.Scenario.from_xml(TEST_DIR / "scenarioGenotypes.xml", resource_dir=TEST_DIR)
    genotypes = om.GenotypeRegistry.from_scenario(scn_geno)
    init_freqs = genotypes.initial_frequencies()
    assert genotypes.num_genotypes >= 2
    assert abs(sum(init_freqs) - 1.0) < 1e-12

    rng = om.LocalRng(seed=99, stream=1)
    counts = [0] * genotypes.num_genotypes
    n_draws = 10_000
    for _ in range(n_draws):
        g = genotypes.sample_genotype(rng)
        counts[g] += 1
    emp_freqs = [c / n_draws for c in counts]
    for emp, target in zip(emp_freqs, init_freqs):
        assert abs(emp - target) < 0.02

    # Deterministic microscopy vs Stochastic RDT diagnostic detection curves
    microscopy = om.Diagnostic.deterministic(min_density=40.0)
    rdt_stoch = om.Diagnostic.stochastic(dens_50=50.0, specificity=0.95, uses_hrp2=True)
    assert not microscopy.allows_false_positives()
    assert rdt_stoch.allows_false_positives()
    assert microscopy.is_positive(rng, 40.0) is True
    assert microscopy.is_positive(rng, 39.9) is False

    # Monte Carlo RDT positivity across densities [0, 50, 500] parasites/uL
    pos_rates = {}
    for dens in (0.0, 50.0, 500.0):
        pos = sum(rdt_stoch.is_positive(rng, density=dens, density_hrp2=dens) for _ in range(4000)) / 4000.0
        pos_rates[dens] = pos
    # At density=0, false-positive rate = 1 - specificity = 0.05; at dens=dens_50, p = 1 - 0.5*spec = 0.525
    assert abs(pos_rates[0.0] - 0.05) < 0.02
    assert abs(pos_rates[50.0] - 0.525) < 0.025
    assert pos_rates[500.0] > 0.90

    _log(
        f"  Genotypes ({genotypes.num_genotypes} haplotypes)          : "
        f"init_freqs={[round(f, 3) for f in init_freqs]}, sampled={[round(f, 3) for f in emp_freqs]}",
        verbose,
    )
    _log(
        f"  Stochastic HRP2 RDT pos rates     : "
        f"d=0 -> {pos_rates[0.0]:.3f} (~0.050), d=50 -> {pos_rates[50.0]:.3f} (~0.525), d=500 -> {pos_rates[500.0]:.3f}",
        verbose,
    )
    return {"rdt_fp_rate": pos_rates[0.0], "rdt_d50_rate": pos_rates[50.0]}


def demo_transmission_and_monitoring(verbose: bool = True) -> dict[str, object]:
    """5. Entomology TransmissionSummary, OutMeasure metadata, and 50-host Simulation composition."""
    _log("\n=== 5. Core Modules: om-transmission, om-monitoring & Simulation Composition ===", verbose)

    scn_vec = om.Scenario.from_xml(TEST_DIR / "scenarioVecFullTest.xml", resource_dir=TEST_DIR)
    trans = om.TransmissionSummary.from_scenario(scn_vec, seed=1)
    species = trans.species_names()
    eir_ts = trans.initialisation_eir()
    avail_infant = trans.relative_availability_age(0.5)
    avail_adult = trans.relative_availability_age(25.0)
    p50_const = trans.ento_availability_percentile(50)
    p90_const = trans.ento_availability_percentile(90)

    # Heterogeneous per-host mosquito availability (scenarioAvailabilityFilter.xml)
    scn_het = om.Scenario.from_xml(TEST_DIR / "scenarioAvailabilityFilter.xml", resource_dir=TEST_DIR)
    trans_het = om.TransmissionSummary.from_scenario(scn_het, seed=1)
    p50_avail = trans_het.ento_availability_percentile(50)
    p90_avail = trans_het.ento_availability_percentile(90)

    assert len(species) == 3
    assert trans.annual_eir > 0.0
    assert abs(sum(eir_ts) - trans.annual_eir) < 1e-9
    assert avail_infant < avail_adult
    assert p50_const > 0.0 and p50_const == p90_const  # distr="const" in VecFullTest
    assert 0.0 < p50_avail < p90_avail  # heterogeneous biting availability in AvailabilityFilter

    # Monitoring OutMeasure metadata lookup
    all_measures = om.list_measures()
    nhost_id, nhost_name, nhost_is_double = om.measure_info("nHost")
    ninfect_id, ninfect_name, _ = om.measure_info("nInfect")
    npatent_id, npatent_name, _ = om.measure_info("nPatent")
    assert (nhost_id, nhost_name, nhost_is_double) == (0, "nHost", False)
    assert om.measure_info(1)[:2] == (ninfect_id, ninfect_name)
    assert om.measure_info(3)[:2] == (npatent_id, npatent_name)
    assert len(all_measures) >= 70

    # Compose everything into a fast 50-host stateful simulation and extract NumPy columns by measure name
    fast_scn = scn_vec.with_pop_size(50).with_seed(7)
    sim = om.Simulation(fast_scn)
    sim.warmup_and_calibrate()
    step_count = 0
    while sim.step():
        step_count += 1
    result = sim.finish()
    cols = result.surveys_numpy()
    nhost_vals = cols["value"][cols["measure"] == nhost_id]
    npatent_vals = cols["value"][cols["measure"] == npatent_id]
    assert len(nhost_vals) > 0 and len(npatent_vals) == len(nhost_vals)
    assert np.all(npatent_vals <= nhost_vals)

    _log(f"  Anopheles species (sorted by EIR) : {species}", verbose)
    _log(
        f"  Annual EIR & biting availability  : "
        f"annual_eir={trans.annual_eir:.3f}, rel_avail(0.5y)={avail_infant:.3f}, rel_avail(25y)={avail_adult:.3f}",
        verbose,
    )
    _log(
        f"  50-host stepped simulation        : "
        f"{step_count} steps, {len(all_measures)} registered OutMeasures, patent_prevalence="
        f"{float(np.sum(npatent_vals) / np.sum(nhost_vals)):.3f}",
        verbose,
    )
    return {
        "species": species,
        "annual_eir": trans.annual_eir,
        "steps": step_count,
        "num_measures": len(all_measures),
    }


def run_all_demos(verbose: bool = True) -> dict[str, object]:
    """Executes all 5 core-module demonstrations and assertions."""
    _log("OpenMalaria Safe Rust Core Component Demonstration & Verification", verbose)
    _log(f"Schema Version: v{om.SCHEMA_VERSION} | Package Version: {om.__version__}", verbose)
    summary = {
        "rng": demo_rng(verbose=verbose),
        "core": demo_core_primitives(verbose=verbose),
        "pkpd": demo_pkpd_models(verbose=verbose),
        "within_host": demo_within_host_components(verbose=verbose),
        "transmission_monitoring": demo_transmission_and_monitoring(verbose=verbose),
    }
    _log("\nALL CORE COMPONENT CHECKS PASSED.", verbose)
    return summary


if __name__ == "__main__":
    run_all_demos(verbose=True)
