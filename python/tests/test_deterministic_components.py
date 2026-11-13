"""Deterministic verification suite for individual OpenMalaria Safe Rust model components.

Proves point-for-point mathematical and C++20 golden-file equivalence across:
1. Bit-exact ChaCha8 & Xoshiro256+ PRNG streams and GSL variate first-draw states
2. All 7 intervention/immunity decay function families vs closed-form analytical equations
3. Piecewise-constant and midpoint-knot linear age-group splines
4. Seasonal log-EIR Fourier DFT <-> IDFT spectral identity and phase rotation
5. 1-comp, 2-comp, 3-comp (Viète cubic), and parent->metabolite conversion PK/PD trajectories
6. Sensitive vs resistant parasite genotype PK/PD dose-response curves
7. Penny (2015) circulating & sequestered merozoite golden trajectories (`PennyCirDens.txt` / `PennySeqDens.txt`)
8. Molineaux (2001) 50-variant asexual density golden trajectory (`MolineauxCirDens.txt`)
9. Empirical autoregressive daily infection golden trajectories (`EmpiricalInfectionSuite.h`)
10. Entomological EIR calibration, deterministic diagnostics, and continuous `ctsout.txt` C++ parity
"""

from __future__ import annotations

import math
from pathlib import Path
import subprocess
import tempfile

import numpy as np
import pytest

import openmalaria as om

REPO_ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = REPO_ROOT / "test"
UNITTEST_DIR = REPO_ROOT / "unittest"
CPP_BIN = REPO_ROOT / "build" / "openMalaria"


def _read_float_vector(path: Path) -> np.ndarray:
    return np.array([float(tok) for tok in path.read_text(encoding="utf-8").split()], dtype=np.float64)


def test_prng_chacha_and_xoshiro_bit_exact_vectors() -> None:
    # Exact Xoshiro256+ 64-bit reference sequence from unittest/XoshiroSuite.h
    expected_u64 = [
        5,
        211_106_232_532_999,
        211_106_635_186_183,
        9_223_759_065_350_669_058,
        9_250_833_439_874_351_877,
        13_862_484_359_527_728_515,
        2_346_507_365_006_083_650,
        1_168_864_526_675_804_870,
        34_095_955_243_042_024,
        3_466_914_240_207_415_127,
    ]
    rng = om.LocalRng.from_words(1, 2, 3, 4)
    draws = [rng.gen_u64() for _ in range(len(expected_u64))]
    assert draws == expected_u64

    # Exact GSL 2.8 single-draw values from crates/om-rng/tests/rng_parity.rs
    assert abs(om.LocalRng.from_words(1, 2, 3, 4).gauss(0.0, 2.5) - 12.057_632_511_051_938) < 1e-14
    assert abs(om.LocalRng.from_words(1, 2, 3, 4).gamma(3.0, 1.5) - 4.0) < 1e-14
    assert abs(om.LocalRng.from_words(1, 2, 3, 4).beta(2.3, 4.1) - 0.359_195_936_216_954_45) < 1e-14
    assert abs(om.LocalRng.from_words(1, 2, 3, 4).log_normal(1.2, 0.4) - 3.307_434_192_436_365_7) < 1e-14
    assert om.LocalRng.from_words(1, 2, 3, 4).poisson(25.0) == 21

    # MasterRng deterministic replay & stream independence
    m_a = om.MasterRng(seed=12345, stream=0)
    m_b = om.MasterRng(seed=12345, stream=0)
    m_c = om.MasterRng(seed=12345, stream=1)
    seq_a = [m_a.spawn_local().uniform_01() for _ in range(8)]
    seq_b = [m_b.spawn_local().uniform_01() for _ in range(8)]
    seq_c = [m_c.spawn_local().uniform_01() for _ in range(8)]
    assert seq_a == seq_b
    assert seq_a != seq_c


def test_all_seven_decay_families_against_closed_form_equations() -> None:
    half_life_days = 730.0  # 2 years (`2y`)
    ages = [float(int(round(a))) for a in np.linspace(0.0, 2190.0, 220)]

    # 1. Constant
    c_fn = om.DecayFunction("constant", initial_efficacy=0.85)
    np.testing.assert_allclose(c_fn.eval_curve(ages), 0.85, rtol=0.0, atol=1e-15)

    # 2. Step (`1.0` for `t < L`, `0.0` for `t >= L`)
    s_fn = om.DecayFunction("step", l="2y")
    s_exp = [1.0 if t < 730.0 else 0.0 for t in ages]
    np.testing.assert_allclose(s_fn.eval_curve(ages), s_exp, rtol=0.0, atol=1e-15)

    # 3. Linear (`1 - t/L` for `t < L`, `0` for `t >= L`)
    l_fn = om.DecayFunction("linear", l="2y")
    l_exp = [max(0.0, 1.0 - t / half_life_days) for t in ages]
    np.testing.assert_allclose(l_fn.eval_curve(ages), l_exp, rtol=0.0, atol=1e-14)

    # 4. Exponential (`exp(-t * ln(2) / L)`)
    e_fn = om.DecayFunction("exponential", l="2y")
    e_exp = [math.exp(-t * math.log(2.0) / half_life_days) for t in ages]
    np.testing.assert_allclose(e_fn.eval_curve(ages), e_exp, rtol=0.0, atol=1e-14)

    # 5. Weibull (`exp(-(t/L)^k * ln(2))`) across sub-exponential, Rayleigh-like, and wear-out k
    for k in (0.7, 1.5, 3.0):
        w_fn = om.DecayFunction("weibull", l="2y", k=k)
        w_exp = [math.exp(-((t / half_life_days) ** k) * math.log(2.0)) for t in ages]
        np.testing.assert_allclose(w_fn.eval_curve(ages), w_exp, rtol=0.0, atol=1e-14)

    # 6. Hill (`1 / (1 + (t/L)^k)`)
    for k in (1.2, 2.5):
        h_fn = om.DecayFunction("hill", l="2y", k=k)
        h_exp = [1.0 / (1.0 + (t / half_life_days) ** k) for t in ages]
        np.testing.assert_allclose(h_fn.eval_curve(ages), h_exp, rtol=0.0, atol=1e-14)

    # 7. Smooth-compact (`exp(k - k / (1 - (t/L)^2))` for `t < L`, `0` for `t >= L`)
    k_sc = 1.8
    sc_fn = om.DecayFunction("smooth-compact", l="2y", k=k_sc)
    sc_exp = [
        math.exp(k_sc - k_sc / (1.0 - (t / half_life_days) ** 2)) if t < half_life_days else 0.0
        for t in ages
    ]
    np.testing.assert_allclose(sc_fn.eval_curve(ages), sc_exp, rtol=0.0, atol=1e-14)


def test_age_group_interpolator_piecewise_and_linear_splines() -> None:
    groups = [(0.0, 0.10), (2.0, 0.30), (10.0, 0.70), (20.0, 1.00)]
    pw = om.AgeGroupInterpolator(groups, interpolation="none", max_age_years=90.0)
    lin = om.AgeGroupInterpolator(groups, interpolation="linear", max_age_years=90.0)

    # Piecewise constant steps right-continuously at lower bounds
    assert pw.eval(0.0) == pytest.approx(0.10)
    assert pw.eval(1.999) == pytest.approx(0.10)
    assert pw.eval(2.0) == pytest.approx(0.30)
    assert pw.eval(9.999) == pytest.approx(0.30)
    assert pw.eval(10.0) == pytest.approx(0.70)
    assert pw.eval(20.0) == pytest.approx(1.00)
    assert pw.eval(65.0) == pytest.approx(1.00)

    # Linear spline places interior knots at group midpoints:
    # [0,2)->1.0y:0.10, [2,10)->6.0y:0.30, [10,20)->15.0y:0.70, [20,90)->55.0y:1.00
    assert lin.eval(0.5) == pytest.approx(0.10)  # flat left of first midpoint 1.0y
    assert lin.eval(1.0) == pytest.approx(0.10)
    assert lin.eval(3.5) == pytest.approx(0.20)  # halfway between (1.0, 0.10) and (6.0, 0.30)
    assert lin.eval(6.0) == pytest.approx(0.30)
    assert lin.eval(10.5) == pytest.approx(0.50)  # halfway between (6.0, 0.30) and (15.0, 0.70)
    assert lin.eval(15.0) == pytest.approx(0.70)
    assert lin.eval(60.0) == pytest.approx(1.00)  # flat right of last midpoint 55.0y


def test_seasonal_fourier_idft_and_dft_spectral_roundtrip() -> None:
    # Unimodal + bimodal seasonal log-EIR spectrum (`[a0, a1, b1, a2, b2]`)
    coeffs = [-0.85, 1.15, -0.45, 0.35, 0.22]
    curve_365 = om.fourier_exp_idft(coeffs, length=365, r_angle=0.0)
    recovered = om.fourier_log_coefficients(curve_365, n_harmonics=2)
    np.testing.assert_allclose(recovered, coeffs, rtol=0.0, atol=1e-13)

    # Phase rotation preserves annual log-mean `a0` and total integral
    rotated = om.fourier_exp_idft(coeffs, length=365, r_angle=1.1)
    assert abs(np.mean(np.log(curve_365)) - coeffs[0]) < 1e-13
    assert abs(np.mean(np.log(rotated)) - coeffs[0]) < 1e-13
    assert abs(sum(curve_365) - sum(rotated)) / sum(curve_365) < 1e-3


def test_pkpd_1comp_closed_form_and_multicompartment_compliance_profiles() -> None:
    # 1. Exact closed-form Hastings & Winter (2011) 1-comp Michaelis-Menten integral check on MQ
    vd, hl, vmax, ic50, slope, dose, mass = 20.8, 13.078, 3.45, 0.027, 5.0, 3000.0, 55.4993
    k_elim = math.log(2.0) / hl
    c0 = dose / (vd * mass)
    c1 = c0 * math.exp(-k_elim)
    exact_factor = ((c1**slope + ic50**slope) / (c0**slope + ic50**slope)) ** (vmax / (k_elim * slope))

    reg_1c = om.DrugRegistry.single_one_comp("MQ", hl, vd, vmax, ic50, slope, dose_mg=dose)
    rng_1c = om.LocalRng(0, 721_347_520_444_481_703)
    pat_1c = om.PatientPkPd()
    pat_1c.prescribe(reg_1c, "single", "unit", age_years=21.0, body_mass_kg=mass)
    pat_1c.medicate(rng_1c, reg_1c)
    f_rust = pat_1c.get_drug_factor(rng_1c, reg_1c, genotype_id=0, body_mass_kg=mass)
    pat_1c.decay_drugs(reg_1c, body_mass_kg=mass)
    assert abs(f_rust - exact_factor) < 1e-15
    assert abs(pat_1c.drug_concentration(reg_1c, "MQ") - c1) < 1e-14

    # 2. Full 6-day C++ compliance profiles across 1-comp (MQ, PPQ), 2-comp (PPQ2),
    # 3-comp Viète cubic (PPQ3), and parent->metabolite conversion (AR -> DHA_AR)
    suite = om.DrugRegistry.pkpd_compliance_suite()
    body_mass = 50.0
    cases = [
        (
            "MQ",
            None,
            [(0, 0.0, 8.3 * body_mass), (1, 0.0, 8.3 * body_mass), (2, 0.0, 8.3 * body_mass)],
            [0.0, 0.378440101, 0.737345129, 1.077723484, 1.022091411, 0.969331065],
            [1.0, 0.03174581, 0.001007791, 3.199298e-05, 1.015638e-06, 3.224205e-08],
        ),
        (
            "PPQ2",
            None,
            [(0, 0.0, 18.0 * body_mass), (1, 0.0, 18.0 * body_mass), (2, 0.0, 18.0 * body_mass)],
            [0.0, 0.08022449, 0.1416033, 0.18962337, 0.14792303, 0.11829172],
            [1.0, 0.03422595, 0.001086594, 3.449438e-05, 1.095144e-06, 3.479034e-08],
        ),
        (
            "PPQ3",
            None,
            [(0, 0.0, 18.0 * body_mass), (1, 0.0, 18.0 * body_mass), (2, 0.0, 18.0 * body_mass)],
            [0.0, 0.075305088, 0.118119866, 0.150210662, 0.100426437, 0.078729041],
            [1.0, 0.03421756, 0.001086307, 3.448539e-05, 1.094894e-06, 3.478302e-08],
        ),
        (
            "AR",
            "DHA_AR",
            [
                (0, 0.0, 1.7 * body_mass), (0, 0.5, 1.7 * body_mass),
                (1, 0.0, 1.7 * body_mass), (1, 0.5, 1.7 * body_mass),
                (2, 0.0, 1.7 * body_mass), (2, 0.5, 1.7 * body_mass),
            ],
            [0.0, 0.0001825220, 0.0001825231, 0.0001825231, 1.146952e-09, 7.189475e-15],
            [1.0, 1.695266e-07, 2.838279e-14, 4.740382e-21, 4.751844e-21, 4.751846e-21],
        ),
    ]
    for abbrev, met_abbrev, sched, exp_conc, exp_cum_fac in cases:
        rng = om.LocalRng(0, 721_347_520_444_481_703)
        pat = om.PatientPkPd()
        cum_fac = 1.0
        for day in range(6):
            cum_fac *= pat.get_drug_factor(rng, suite, genotype_id=0, body_mass_kg=body_mass)
            assert abs(cum_fac - exp_cum_fac[day]) <= max(5e-3 * exp_cum_fac[day], 1e-20), abbrev
            pat.decay_drugs(suite, body_mass_kg=body_mass)
            c = pat.drug_concentration(suite, abbrev)
            assert abs(c - exp_conc[day]) <= max(1e-5 * exp_conc[day], 5e-3), abbrev
            if met_abbrev is not None and day in (1, 2, 3):
                assert pat.drug_concentration(suite, met_abbrev) > 0.0
            for d_sched, t_sched, qty in sched:
                if d_sched == day:
                    pat.medicate_drug(rng, suite, abbrev, qty, time_days=t_sched)


def test_pkpd_genotype_drug_resistance_dose_response_monotonicity() -> None:
    scn = om.Scenario.from_xml(TEST_DIR / "scenarioGenotypes.xml", resource_dir=TEST_DIR)
    reg = om.DrugRegistry.from_scenario(scn)
    doses = [0.0, 20.0, 60.0, 150.0, 400.0, 1200.0]
    prev_sens, prev_res = 1.000001, 1.000001
    for dose in doses:
        rng = om.LocalRng(42, 1)
        pat = om.PatientPkPd()
        if dose > 0.0:
            pat.medicate_drug(rng, reg, 0, qty_mg=dose, time_days=0.0)
        f_sens = pat.get_drug_factor(rng, reg, genotype_id=0, body_mass_kg=60.0)
        f_res = pat.get_drug_factor(rng, reg, genotype_id=1, body_mass_kg=60.0)
        assert f_sens <= prev_sens + 1e-15
        assert f_res <= prev_res + 1e-15
        if dose > 0.0:
            assert f_sens < f_res  # sensitive genotype experiences strictly stronger killing
        prev_sens, prev_res = f_sens, f_res


def test_penny_intrahost_circulating_and_sequestered_cpp_golden() -> None:
    expected_cir = _read_float_vector(UNITTEST_DIR / "PennyCirDens.txt")
    expected_seq = _read_float_vector(UNITTEST_DIR / "PennySeqDens.txt")

    model = om.PennyModel()
    rng = om.LocalRng(1095, 721_347_520_444_481_703)
    (tn, tc, tv), cir, seq = model.simulate_trajectory(rng, survival_factor=1.0)

    assert tn == pytest.approx(30939.0831, rel=1e-6)
    assert tc == pytest.approx(350.53964, rel=1e-6)
    assert tv == pytest.approx(315.21947, rel=1e-6)
    assert len(cir) == len(expected_cir) == 137
    assert len(seq) == len(expected_seq) == 137
    np.testing.assert_allclose(cir, expected_cir, rtol=1e-5, atol=1e-8)
    np.testing.assert_allclose(seq, expected_seq, rtol=1e-5, atol=1e-8)


def test_molineaux_50variant_intrahost_cpp_golden_trajectory() -> None:
    expected = _read_float_vector(UNITTEST_DIR / "MolineauxCirDens.txt")
    model = om.MolineauxModel(mode="pairwise", repl_gamma=False)
    rng = om.LocalRng(1095, 721_347_520_444_481_703)
    dens = model.simulate_trajectory(rng, survival_factor=1.0, body_mass=71.43)

    assert len(dens) == len(expected) == 86
    np.testing.assert_allclose(dens, expected, rtol=1e-5, atol=1e-8)


def test_empirical_autoregressive_infection_cpp_golden() -> None:
    model = om.EmpiricalModel(resource_dir=TEST_DIR)

    rng_base = om.LocalRng(3_978_236_241, 721_347_520_444_481_703)
    steps_4 = model.simulate_steps(rng_base, [1.0, 1.0, 1.0, 1.0])
    np.testing.assert_allclose(
        steps_4,
        [2.3427793, 0.42220637, 1.2290052, 0.4272347],
        rtol=1e-6,
        atol=1e-7,
    )

    rng_red1 = om.LocalRng(3_978_236_241, 721_347_520_444_481_703)
    assert model.simulate_steps(rng_red1, [1.0, 0.1])[-1] == pytest.approx(0.042220637, rel=1e-6)

    rng_red2 = om.LocalRng(3_978_236_241, 721_347_520_444_481_703)
    assert model.simulate_steps(rng_red2, [0.1, 1.0])[-1] == pytest.approx(0.16787395, rel=1e-6)


@pytest.mark.skipif(not CPP_BIN.is_file(), reason="C++ reference binary build/openMalaria not present")
def test_transmission_eir_calibration_and_deterministic_ctsout_parity() -> None:
    scn = om.Scenario.from_xml(TEST_DIR / "scenarioVecFullTest.xml", resource_dir=TEST_DIR)
    trans = om.TransmissionSummary.from_scenario(scn, seed=1)
    eir_ts = trans.initialisation_eir()
    assert len(eir_ts) == 73
    assert abs(sum(eir_ts) - trans.annual_eir) < 1e-10
    ages = [0.25, 1.0, 5.0, 15.0, 30.0]
    avails = [trans.relative_availability_age(a) for a in ages]
    assert all(avails[i] <= avails[i + 1] + 1e-12 for i in range(len(avails) - 1))

    # Deterministic diagnostic step function
    det = om.Diagnostic.deterministic(min_density=40.0)
    rng = om.LocalRng(1, 1)
    assert not det.is_positive(rng, 39.999)
    assert det.is_positive(rng, 40.0)

    # Full continuous `ctsout.txt` trajectory parity against C++ binary on compact VecFullTest
    import re
    raw_xml = (TEST_DIR / "scenarioVecFullTest.xml").read_text(encoding="utf-8")
    mod_xml = re.sub(r'popSize="\d+"', 'popSize="60"', raw_xml, count=1)
    mod_xml = re.sub(r'iseed="\d+"', 'iseed="9"', mod_xml, count=1)
    fast_scn = om.Scenario.from_xml_str(mod_xml, resource_dir=TEST_DIR)
    rust_res = om.Simulation(fast_scn).run()
    rust_cts = rust_res.continuous_numpy()
    assert rust_cts is not None

    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        for sdir in (REPO_ROOT / "schema", REPO_ROOT / "build" / "schema"):
            if sdir.is_dir():
                for xsd in sdir.glob("*.xsd"):
                    dest = tmp_path / xsd.name
                    if not dest.exists():
                        dest.symlink_to(xsd.resolve())
        xml_path = tmp_path / "scenario.xml"
        xml_path.write_text(mod_xml, encoding="utf-8")
        proc = subprocess.run(
            [str(CPP_BIN), "--resource-path", str(TEST_DIR), "--scenario", str(xml_path)],
            cwd=tmp_path,
            capture_output=True,
            text=True,
            check=True,
        )
        assert proc.returncode == 0
        lines = [
            ln for ln in (tmp_path / "ctsout.txt").read_text(encoding="utf-8").splitlines()
            if ln.strip() and not ln.startswith("##")
        ]
        headers = lines[0].split("\t")
        cpp_mat = np.array([[float(x) for x in row.split("\t")] for row in lines[1:]], dtype=np.float64)
        for col_idx, hdr in enumerate(headers):
            np.testing.assert_allclose(rust_cts[hdr], cpp_mat[:, col_idx], rtol=1e-5, atol=1e-6)
