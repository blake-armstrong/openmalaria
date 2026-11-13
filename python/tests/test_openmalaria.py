"""End-to-end Python API, NumPy export, checkpoint branching, and Rayon batch tests."""

from __future__ import annotations

from pathlib import Path
import subprocess
import numpy as np
import pytest

import openmalaria as om

REPO_ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = REPO_ROOT / "test"


def test_schema_version_and_scenario_builder() -> None:
    assert om.SCHEMA_VERSION == 50
    warn = om.validate_scenario(TEST_DIR / "scenario1.xml", resource_dir=TEST_DIR)
    assert warn is None

    scn = (
        om.Scenario.from_xml(TEST_DIR / "scenario2ITNs.xml", resource_dir=TEST_DIR)
        .with_seed(42)
        .with_pop_size(60)
        .with_parameter(1, 0.005)
        .with_option("INDIRECT_MORTALITY_FIX", False)
    )
    assert scn.schema_version == 50
    assert scn.seed == 42
    assert scn.pop_size == 60
    assert scn.validate() is None

    with pytest.raises(ValueError):
        scn.with_option("UNKNOWN_MODEL_OPTION", True).validate()

    with pytest.raises(ValueError):
        om.Scenario.from_xml_str("<notValidScenario/>")


def test_stateful_stepping_checkpoint_branching_and_numpy_arrays() -> None:
    scn = (
        om.Scenario.from_xml(TEST_DIR / "scenarioVecFullTest.xml", resource_dir=TEST_DIR)
        .with_seed(7)
        .with_pop_size(50)
    )
    direct = om.Simulation(scn).run()

    sim = om.Simulation(scn)
    sim.run_warmup()
    sim.calibrate_eir()
    sim.begin_main_phase()
    assert sim.population_size == 50
    ckpt_bytes = sim.to_checkpoint_bytes()
    assert len(ckpt_bytes) > 64

    steps = 0
    while sim.step():
        steps += 1
        _ = sim.current_kappa
    assert steps > 0
    stepped = sim.finish()
    assert stepped.surveys_text == direct.surveys_text
    assert stepped.continuous_text == direct.continuous_text

    resumed_sim = om.Simulation(scn)
    resumed_sim.restore_checkpoint_bytes(ckpt_bytes)
    resumed = resumed_sim.run_main_phase()
    assert resumed.surveys_text == direct.surveys_text
    assert resumed.continuous_text == direct.continuous_text

    surveys_np = resumed.surveys_numpy()
    assert isinstance(surveys_np["value"], np.ndarray)
    assert len(surveys_np["value"]) == resumed.num_survey_rows
    assert len(surveys_np["survey"]) == resumed.num_survey_rows

    cts_np = resumed.continuous_numpy()
    assert cts_np is not None
    assert len(cts_np) > 0
    first_col = next(iter(cts_np.values()))
    assert isinstance(first_col, np.ndarray)
    assert len(first_col) > 0


def test_parallel_run_batch_is_thread_count_deterministic() -> None:
    base = om.Scenario.from_xml(TEST_DIR / "scenario1.xml", resource_dir=TEST_DIR).with_pop_size(40)
    scenarios = [base.with_seed(seed) for seed in range(1, 9)]

    res_1 = om.run_batch(scenarios, threads=1)
    res_4 = om.run_batch(scenarios, threads=4)
    assert len(res_1) == 8
    assert [r.surveys_text for r in res_1] == [r.surveys_text for r in res_4]
    assert len({r.surveys_text for r in res_1}) > 1


def test_python_matches_rust_cli_byte_for_byte(tmp_path: Path) -> None:
    rust_cli = REPO_ROOT / "target" / "release" / "openMalaria"
    if not rust_cli.is_file():
        pytest.skip("Release CLI binary not yet compiled")

    scenario_path = TEST_DIR / "scenario1.xml"
    py_res = om.run_scenario(scenario_path, resource_dir=TEST_DIR)

    out_txt = tmp_path / "output.txt"
    cts_txt = tmp_path / "ctsout.txt"
    subprocess.run(
        [
            str(rust_cli),
            "--resource-path",
            str(TEST_DIR),
            "--scenario",
            str(scenario_path),
            "--output",
            str(out_txt),
            "--ctsout",
            str(cts_txt),
        ],
        check=True,
    )
    assert out_txt.read_text(encoding="utf-8") == py_res.surveys_text
