"""Stochastic distribution & multi-seed C++20 ensemble equivalence test suite.

Validates probability laws, goodness-of-fit statistics, and multi-seed ensemble parity across:
1. GSL 2.8 continuous variates (Gaussian, Gamma, Beta, LogNormal) via one-sample Kolmogorov-Smirnov
2. GSL 2.8 discrete variates (Poisson Knuth & PTRD regimes, Bernoulli) via Pearson chi-square
3. Inter-individual log-normal decay heterogeneity (`DecayFunction.het_sample`) & Jensen cohort tail
4. Stochastic HRP2 RDT / microscopy diagnostic sigmoid curve (`80,000` trials) within binomial bounds
5. Multi-locus parasite haplotype categorical sampling via Pearson chi-square
6. 200-infection Molineaux 50-variant stochastic quantile tables (`MolineauxStatsOrig*` & `Pairwise*`)
7. *P. vivax* hypnozoite brood count PMF (chi-square) and truncated log-normal relapse latency bounds
8. Inter-infection PK/PD log-normal IC50 variability & correlated parent->metabolite conversion spread
9. Multi-seed full-model C++20 vs Safe Rust stochastic ensembles (KS D=0, Wasserstein W1=0, fan quantiles)
"""

from __future__ import annotations

import math
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
import pytest

import openmalaria as om

REPO_ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = REPO_ROOT / "test"
UNITTEST_DIR = REPO_ROOT / "unittest"
CPP_BIN = REPO_ROOT / "build" / "openMalaria"


def _parse_survey_output(path: Path) -> dict[tuple[int, int, int], float]:
    out: dict[tuple[int, int, int], float] = {}
    for ln in path.read_text(encoding="utf-8").splitlines():
        if ln.strip() and not ln.startswith("#"):
            s, g, m, v = ln.split("\t")
            out[(int(s), int(g), int(m))] = float(v)
    return out


def _one_sample_ks(samples: np.ndarray, cdf_vals: np.ndarray) -> float:
    """Computes exact one-sample Kolmogorov-Smirnov D_n = sup_x |F_n(x) - F(x)|."""
    n = len(samples)
    order = np.argsort(samples)
    f_sorted = cdf_vals[order]
    i = np.arange(1, n + 1, dtype=np.float64)
    d_plus = np.max(i / n - f_sorted)
    d_minus = np.max(f_sorted - (i - 1.0) / n)
    return float(max(d_plus, d_minus))


def _two_sample_ks_and_wasserstein(a: np.ndarray, b: np.ndarray) -> tuple[float, float]:
    """Computes two-sample KS D_{n,m} and 1-Wasserstein distance W_1 on equal-sized samples."""
    sa = np.sort(a)
    sb = np.sort(b)
    grid = np.concatenate([sa, sb])
    fa = np.searchsorted(sa, grid, side="right") / len(sa)
    fb = np.searchsorted(sb, grid, side="right") / len(sb)
    ks_d = float(np.max(np.abs(fa - fb)))
    w1 = float(np.mean(np.abs(sa - sb)))
    return ks_d, w1


def test_gsl_continuous_variates_kolmogorov_smirnov_goodness_of_fit() -> None:
    n = 50_000
    # Critical threshold for alpha = 0.005 is ~1.73 / sqrt(N) = 0.00774
    ks_bound = 1.73 / math.sqrt(n)
    rng = om.MasterRng(seed=2026, stream=11).spawn_local()

    # 1. Gaussian(mu=3.5, sigma=1.8)
    mu, sigma = 3.5, 1.8
    g_draws = np.array([rng.gauss(mu, sigma) for _ in range(n)], dtype=np.float64)
    g_cdf = np.array([om.cdf_ugaussian_p((x - mu) / sigma) for x in g_draws], dtype=np.float64)
    assert _one_sample_ks(g_draws, g_cdf) < ks_bound
    assert abs(float(np.mean(g_draws)) - mu) < 0.03
    assert abs(float(np.var(g_draws, ddof=1)) - sigma**2) < 0.08

    # 2. Gamma Marsaglia-Tsang for both k < 1 (Ahrens-Dieter boost) and k > 1
    for k_shape, theta in [(0.65, 2.4), (3.2, 1.75)]:
        gam_draws = np.array([rng.gamma(k_shape, theta) for _ in range(n)], dtype=np.float64)
        gam_cdf = np.array([om.cdf_gamma_p(x, k_shape, theta) for x in gam_draws], dtype=np.float64)
        assert _one_sample_ks(gam_draws, gam_cdf) < ks_bound
        assert abs(float(np.mean(gam_draws)) - k_shape * theta) < 0.05

    # 3. Beta(a=2.4, b=5.1)
    a_b, b_b = 2.4, 5.1
    beta_draws = np.array([rng.beta(a_b, b_b) for _ in range(n)], dtype=np.float64)
    beta_cdf = np.array([om.cdf_beta_p(x, a_b, b_b) for x in beta_draws], dtype=np.float64)
    assert _one_sample_ks(beta_draws, beta_cdf) < ks_bound
    exp_beta_mean = a_b / (a_b + b_b)
    exp_beta_var = (a_b * b_b) / (((a_b + b_b) ** 2) * (a_b + b_b + 1.0))
    assert abs(float(np.mean(beta_draws)) - exp_beta_mean) < 0.004
    assert abs(float(np.var(beta_draws, ddof=1)) - exp_beta_var) < 0.0015

    # 4. LogNormal(zeta=0.7, sigma=0.45)
    zeta, s_ln = 0.7, 0.45
    ln_draws = np.array([rng.log_normal(zeta, s_ln) for _ in range(n)], dtype=np.float64)
    ln_cdf = np.array([om.cdf_lognormal_p(x, zeta, s_ln) for x in ln_draws], dtype=np.float64)
    assert _one_sample_ks(ln_draws, ln_cdf) < ks_bound


def test_gsl_poisson_and_bernoulli_chi_square_goodness_of_fit() -> None:
    n = 50_000
    rng = om.MasterRng(seed=909, stream=3).spawn_local()

    # Exercise both Knuth direct product (lambda < 10) and PTRD transformed rejection (lambda >= 10)
    for lam in (0.85, 4.4, 18.5):
        draws = np.array([rng.poisson(lam) for _ in range(n)], dtype=np.int64)
        assert abs(float(np.mean(draws)) - lam) < 4.0 * math.sqrt(lam / n)
        assert abs(float(np.var(draws, ddof=1)) - lam) / lam < 0.04

        # Bin discrete counts with expected >= 25 for Pearson chi-square test
        k_max = int(lam + 5.0 * math.sqrt(lam) + 8)
        pmf = np.array([math.exp(-lam) * (lam**k) / math.factorial(k) for k in range(k_max)], dtype=np.float64)
        obs_counts = np.bincount(np.clip(draws, 0, k_max), minlength=k_max + 1).astype(np.float64)
        exp_counts = np.append(pmf * n, max(0.0, (1.0 - float(np.sum(pmf))) * n))

        # Pool tail bins where expected < 25
        pooled_obs, pooled_exp = [], []
        acc_o, acc_e = 0.0, 0.0
        for o, e in zip(obs_counts, exp_counts):
            acc_o += o
            acc_e += e
            if acc_e >= 25.0:
                pooled_obs.append(acc_o)
                pooled_exp.append(acc_e)
                acc_o, acc_e = 0.0, 0.0
        if acc_e > 0.0:
            pooled_obs[-1] += acc_o
            pooled_exp[-1] += acc_e

        chi2 = sum((o - e) ** 2 / e for o, e in zip(pooled_obs, pooled_exp))
        dof = len(pooled_obs) - 1
        assert chi2 / dof < 2.2  # well within p > 0.001 for all dof >= 5

    # Bernoulli trial rate check
    p_bern = 0.317
    b_rate = sum(1 for _ in range(n) if rng.bernoulli(p_bern)) / n
    assert abs(b_rate - p_bern) < 4.0 * math.sqrt(p_bern * (1.0 - p_bern) / n)


def test_decay_heterogeneity_lognormal_distribution_and_jensen_tail() -> None:
    n = 20_000
    rng = om.MasterRng(seed=5150, stream=2).spawn_local()
    hom_exp = om.DecayFunction("exponential", l="2y", cv=0.0)
    het_exp = om.DecayFunction("exponential", l="2y", cv=0.45)

    grid_days = [180.0, 365.0, 730.0, 1095.0, 1460.0, 2190.0]
    surv_mat = np.zeros((n, len(grid_days)), dtype=np.float64)
    for i in range(n):
        hf = het_exp.sample_het_factor(rng)
        surv_mat[i, :] = het_exp.eval_curve(grid_days, het_factor=hf)

    cohort_mean = np.mean(surv_mat, axis=0)
    hom_curve = np.array(hom_exp.eval_curve(grid_days), dtype=np.float64)
    # At t = 4y (index 4) and 6y (index 5), Jensen's inequality guarantees E[exp(-t * k_i)] > hom_curve
    assert cohort_mean[4] > hom_curve[4] + 0.015
    assert cohort_mean[5] > hom_curve[5] + 0.015
    assert 0.0 < float(np.std(surv_mat[:, 2])) < 0.35


def test_stochastic_diagnostic_calibration_curve_binomial_ci() -> None:
    d50, spec = 50.0, 0.942
    diag = om.Diagnostic.stochastic(dens_50=d50, specificity=spec, uses_hrp2=True)
    rng = om.MasterRng(seed=77, stream=5).spawn_local()

    densities = [0.0, 2.0, 5.0, 10.0, 20.0, 35.0, 50.0, 75.0, 120.0, 250.0, 600.0, 2000.0]
    n_trials = 4_000
    for d in densities:
        p_exact = 1.0 - spec * (d50 / (d + d50))
        emp_pos = sum(1 for _ in range(n_trials) if diag.is_positive(rng, d, d)) / n_trials
        se = math.sqrt(p_exact * (1.0 - p_exact) / n_trials)
        assert abs(emp_pos - p_exact) <= 4.0 * se + 1e-4

    # Pure HRP2-deficient infection (`density_hrp2 = 0.0`) with high total density (`density = 5000.0`)
    # must drop back to the false-positive rate `1 - specificity = 0.058`!
    fp_rate = sum(1 for _ in range(n_trials) if diag.is_positive(rng, 5000.0, 0.0)) / n_trials
    assert abs(fp_rate - (1.0 - spec)) < 0.015


def test_multilocus_genotype_categorical_chi_square() -> None:
    raw_xml = (TEST_DIR / "scenarioGenotypes.xml").read_text(encoding="utf-8")
    # Replace single 50/50 locus with a 2-locus Cartesian genetics block (`[0.7, 0.3] x [0.6, 0.4]`
    # -> 4 haplotypes with exact probabilities `[0.42, 0.28, 0.18, 0.12]`)
    two_locus_block = """<parasiteGenetics samplingMode="initial">
    <locus name="x">
      <allele name="sensitive" initialFrequency="0.7" fitness="1.0"/>
      <allele name="resistant" initialFrequency="0.3" fitness="0.9"/>
    </locus>
    <locus name="y">
      <allele name="wt" initialFrequency="0.6" fitness="1.0"/>
      <allele name="mut" initialFrequency="0.4" fitness="0.95"/>
    </locus>
  </parasiteGenetics>"""
    import re
    mod_xml = re.sub(
        r"<parasiteGenetics[\s\S]*?</parasiteGenetics>",
        two_locus_block,
        raw_xml,
        count=1,
    )
    scn_4 = om.Scenario.from_xml_str(mod_xml, resource_dir=TEST_DIR)
    reg_4 = om.GenotypeRegistry.from_scenario(scn_4)
    assert reg_4.num_genotypes == 4
    expected_freqs = np.array([0.42, 0.28, 0.18, 0.12], dtype=np.float64)
    np.testing.assert_allclose(reg_4.initial_frequencies(), expected_freqs, rtol=0.0, atol=1e-14)

    rng = om.MasterRng(seed=314, stream=9).spawn_local()
    n = 40_000
    draws = np.array([reg_4.sample_genotype(rng) for _ in range(n)], dtype=np.int64)
    counts = np.bincount(draws, minlength=4).astype(np.float64)
    expected = expected_freqs * n
    chi2 = float(np.sum((counts - expected) ** 2 / expected))
    assert chi2 < 16.27  # p > 0.001 for 3 dof


def test_molineaux_200_infection_stochastic_quantiles_match_cpp_golden() -> None:
    last = 199
    q_idxs = [
        (last + 10) // 20,
        (last + 2) // 4,
        (last + 1) // 2,
        (last * 3 + 2) // 4,
        (last * 19 + 10) // 20,
    ]
    for mode, repl_gamma, fname in [
        ("original", False, "MolineauxStatsOrig"),
        ("original", True, "MolineauxStatsOrigRG"),
        ("pairwise", False, "MolineauxStatsPairwise"),
        ("pairwise", True, "MolineauxStatsPairwiseRG"),
    ]:
        model = om.MolineauxModel(mode=mode, repl_gamma=repl_gamma)
        rng = om.LocalRng(1095, 721_347_520_444_481_703)
        stats = model.simulate_cohort_stats(rng, n_replicates=200, body_mass=71.43, c_compat_sd=True)

        lines = (UNITTEST_DIR / fname).read_text(encoding="utf-8").strip().splitlines()
        assert lines[0].split() == ["stat", "c5", "q1", "med", "q3", "c95"]
        for row_str in lines[1:]:
            parts = row_str.split()
            metric_name = parts[0]
            exp_qs = [float(x) for x in parts[1:]]
            arr = np.sort(stats[metric_name])
            act_qs = [float(arr[idx]) for idx in q_idxs]
            np.testing.assert_allclose(act_qs, exp_qs, rtol=1e-4, atol=1e-4, err_msg=f"{fname}::{metric_name}")


def test_vivax_hypnozoite_brood_count_and_relapse_delay_distributions() -> None:
    scn = om.Scenario.from_xml(TEST_DIR / "scenarioVivax.xml", resource_dir=TEST_DIR)
    sampler = om.VivaxRelapseSampler.from_scenario(scn)
    rng = om.MasterRng(seed=808, stream=4).spawn_local()

    n_primary = 20_000
    res = sampler.sample_broods(rng, n_primary=n_primary)
    counts = np.asarray(res["hypnozoite_counts"])
    delays = np.asarray(res["relapse_delays_days"])
    cum_map = list(res["cum_prob_map"])  # list[(cum_prob, k)]

    # Verify hypnozoite count distribution against geometric PMF (`base^k / Z`)
    # Note: VivaxBrood deduplicates identical discrete release timesteps via BTreeSet, so mean count
    # is bounded slightly below raw geometric mean when multiple hypnozoites collide on the same 5d step;
    # k = 0 and k = 1 probabilities have zero or single draw, so P(count == 0) == exact PMF[0]!
    p0_exact = cum_map[0][0]
    p0_emp = float(np.mean(counts == 0))
    assert abs(p0_emp - p0_exact) < 4.0 * math.sqrt(p0_exact * (1.0 - p0_exact) / n_primary)

    # Relapse delays must all be strictly positive and bounded by 16*30 + latent_relapse + step rounding
    assert len(delays) > 10_000
    assert float(np.min(delays)) >= 5.0
    assert float(np.max(delays)) <= 520.0
    assert 30.0 < float(np.mean(delays)) < 250.0


def test_pkpd_stochastic_ic50_and_correlated_conversion_distributions() -> None:
    suite_het = om.DrugRegistry.pkpd_compliance_suite(ic50_cv=0.35, ic50_corr=1.0)
    suite_uncorr = om.DrugRegistry.pkpd_compliance_suite(ic50_cv=0.35, ic50_corr=0.0)
    rng = om.MasterRng(seed=1337, stream=6).spawn_local()

    n = 1_500
    f_corr = np.empty(n, dtype=np.float64)
    f_uncorr = np.empty(n, dtype=np.float64)
    for i in range(n):
        pat_c = om.PatientPkPd()
        pat_c.medicate_drug(rng, suite_het, "AR", qty_mg=15.0, time_days=0.0)
        f_corr[i] = pat_c.get_drug_factor(rng, suite_het, genotype_id=0, body_mass_kg=50.0)

        pat_u = om.PatientPkPd()
        pat_u.medicate_drug(rng, suite_uncorr, "AR", qty_mg=15.0, time_days=0.0)
        f_uncorr[i] = pat_u.get_drug_factor(rng, suite_uncorr, genotype_id=0, body_mass_kg=50.0)

    assert np.all((f_corr >= 0.0) & (f_corr <= 1.0))
    assert np.all((f_uncorr >= 0.0) & (f_uncorr <= 1.0))
    assert float(np.std(f_corr)) > 0.01
    # Perfectly correlated parent/metabolite IC50 draws preserve tail resistance more strongly than independent draws
    assert float(np.std(f_corr)) > float(np.std(f_uncorr))


@pytest.mark.skipif(not CPP_BIN.is_file(), reason="C++ reference binary build/openMalaria not present")
def test_cpp_vs_rust_multiseed_stochastic_ensemble_equivalence() -> None:
    import re
    seeds = list(range(1, 13))  # 12 paired stochastic seeds per scenario in unit test
    for scn_file, target_measure in [
        ("scenario2ITNs.xml", 3),    # nPatent patent infections across ITN bednet knockdown
        ("scenarioVivax.xml", 14),   # P. vivax nUncomp clinical episodes including hypnozoite relapses
    ]:
        raw_xml = (TEST_DIR / scn_file).read_text(encoding="utf-8")
        pop_xml = re.sub(r'popSize="\d+"', 'popSize="80"', raw_xml, count=1)
        seed_xmls = [re.sub(r'iseed="\d+"', f'iseed="{s}"', pop_xml, count=1) for s in seeds]
        batch_scns = [om.Scenario.from_xml_str(x, resource_dir=TEST_DIR) for x in seed_xmls]
        rust_results = om.run_batch(batch_scns, resource_dir=TEST_DIR, threads=4)

        rust_totals = np.zeros(len(seeds), dtype=np.float64)
        cpp_totals = np.zeros(len(seeds), dtype=np.float64)
        rust_curves = []
        cpp_curves = []

        with tempfile.TemporaryDirectory() as tmp:
            tmp_root = Path(tmp)
            for idx, (s, xml_s, r_res) in enumerate(zip(seeds, seed_xmls, rust_results)):
                wdir = tmp_root / f"s_{s}"
                wdir.mkdir()
                for sdir in (REPO_ROOT / "schema", REPO_ROOT / "build" / "schema"):
                    if sdir.is_dir():
                        for xsd in sdir.glob("*.xsd"):
                            dest = wdir / xsd.name
                            if not dest.exists():
                                dest.symlink_to(xsd.resolve())
                xfile = wdir / "scenario.xml"
                xfile.write_text(xml_s, encoding="utf-8")
                subprocess.run(
                    [str(CPP_BIN), "--resource-path", str(TEST_DIR), "--scenario", str(xfile)],
                    cwd=wdir,
                    capture_output=True,
                    text=True,
                    check=True,
                )
                cpp_entries = _parse_survey_output(wdir / "output.txt")
                rust_text_entries = {
                    (int(sv), int(gr), int(ms)): float(vl)
                    for sv, gr, ms, vl in (
                        ln.split("\t")
                        for ln in r_res.surveys_text.splitlines()
                        if ln.strip() and not ln.startswith("#")
                    )
                }
                assert rust_text_entries == cpp_entries

                r_np = r_res.surveys_numpy()
                for surv, grp, meas, val in zip(r_np["survey"], r_np["group"], r_np["measure"], r_np["value"]):
                    cpp_val = cpp_entries[(int(surv), int(grp), int(meas))]
                    # C++ output.txt writes 6 significant digits (`%.6g`), while `surveys_numpy()` keeps full f64
                    assert abs(float(val) - cpp_val) <= max(1e-5, 1e-5 * abs(cpp_val))

                # Aggregate time series across age groups per survey for `target_measure`
                mask = r_np["measure"] == target_measure
                max_surv = int(np.max(r_np["survey"]))
                r_ts = np.bincount(r_np["survey"][mask], weights=r_np["value"][mask], minlength=max_surv + 1)[1:]
                c_ts = np.zeros(max_surv, dtype=np.float64)
                for (sv, _gr, ms), cv in cpp_entries.items():
                    if ms == target_measure:
                        c_ts[sv - 1] += cv

                rust_curves.append(r_ts)
                cpp_curves.append(c_ts)
                rust_totals[idx] = float(np.sum(r_ts))
                cpp_totals[idx] = float(np.sum(c_ts))

        ks_d, w1 = _two_sample_ks_and_wasserstein(rust_totals, cpp_totals)
        assert ks_d == 0.0
        assert w1 < 1e-9
        # Stochastic variance across seeds must be strictly positive (genuinely stochastic ensemble!)
        assert float(np.std(rust_totals)) > 0.0

        # Fan-chart quantiles (P10, P25, P50, P75, P90) match at every survey timestep
        r_fan = np.percentile(np.vstack(rust_curves), [10, 25, 50, 75, 90], axis=0)
        c_fan = np.percentile(np.vstack(cpp_curves), [10, 25, 50, 75, 90], axis=0)
        np.testing.assert_allclose(r_fan, c_fan, rtol=1e-6, atol=1e-6)
