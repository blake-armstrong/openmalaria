"""Unit tests for standalone core-module Python bindings and the core_components_demo script."""

from __future__ import annotations

import importlib.util
import math
from pathlib import Path
import pytest

import openmalaria as om

REPO_ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = REPO_ROOT / "test"
DEMO_SCRIPT = REPO_ROOT / "python" / "examples" / "core_components_demo.py"


def test_core_components_demo_script_passes_end_to_end() -> None:
    spec = importlib.util.spec_from_file_location("core_components_demo", DEMO_SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    summary = module.run_all_demos(verbose=False)
    assert abs(summary["pkpd"]["mq_day0_factor"] - 0.031745636393248573) < 1e-15
    assert summary["transmission_monitoring"]["steps"] > 0


def test_rng_core_and_validation_errors() -> None:
    rng = om.LocalRng.from_words(1, 2, 3, 4)
    child = rng.spawn_child()
    assert isinstance(child.gen_u64(), int)
    assert 0 <= rng.uniform_int(10) < 10

    with pytest.raises(ValueError):
        rng.uniform_int(0)
    with pytest.raises(ValueError):
        rng.gamma(-1.0, 1.0)
    with pytest.raises(ValueError):
        rng.beta_with_mean(1.2, 5.0)
    with pytest.raises(ValueError):
        rng.poisson(float("nan"))

    with pytest.raises(ValueError):
        om.SimClock(interval_days=3)

    clock = om.SimClock(interval_days=5)
    decay = om.DecayFunction(function="exponential", l="1y", cv=0.2, clock=clock)
    het = decay.sample_het_factor(rng)
    assert het > 0.0
    age_dec = decay.sample_age_of_decay(clock, rng)
    assert age_dec >= 0

    params = om.Parameters.base()
    with pytest.raises(ValueError):
        params.get(29)  # XML parameter 29 is deprecated/unassigned


def test_pkpd_diagnostic_genotype_and_measure_bindings() -> None:
    scn = om.Scenario.from_xml(TEST_DIR / "scenarioMSAT_HRP2.xml", resource_dir=TEST_DIR)
    survey_diag = om.Diagnostic.from_scenario_survey(scn)
    assert survey_diag.dens_lim >= 0.0
    assert survey_diag.uses_hrp2 is False

    genotypes = om.GenotypeRegistry.from_scenario(scn)
    assert genotypes.num_genotypes >= 1
    assert "|Genotype|" in genotypes.format_table()

    with pytest.raises(ValueError):
        om.Diagnostic.deterministic(-5.0)
    with pytest.raises(ValueError):
        om.Diagnostic.stochastic(50.0, 1.5)
    with pytest.raises(ValueError):
        om.measure_info("nonExistentMeasureName")
