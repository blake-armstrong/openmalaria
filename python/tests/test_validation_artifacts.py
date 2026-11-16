"""Automated integrity & statistical verification of generated validation data and infographics."""

from __future__ import annotations

import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

REPO_ROOT = Path(__file__).resolve().parents[2]


def test_validation_suite_telemetry_integrity() -> None:
    data_path = REPO_ROOT / "validation_suite_data.json"
    assert data_path.is_file(), "validation_suite_data.json must exist"
    payload = json.loads(data_path.read_text(encoding="utf-8"))

    hm = payload["headline_metrics"]
    assert hm["unsafe_blocks"] == 0
    assert hm["total_cpp_vs_rust_runs"] == 201
    assert hm["multiseed_ensemble_runs"] == 150
    assert hm["max_ab_rel_error"] == 0.0
    assert hm["total_survey_cells_compared"] > 1_000_000

    # Deterministic component bounds
    det = payload["deterministic"]
    assert det["max_decay_abs_err"] < 1e-14
    assert det["fourier"]["roundtrip_abs_err"] < 1e-13
    assert det["molineaux_golden"]["max_rel_err"] < 1e-4
    assert det["penny_golden"]["max_cir_rel_err"] < 1e-4
    assert det["penny_golden"]["max_seq_rel_err"] < 1e-4
    assert det["continuous_ctsout"]["max_rel_err"] < 1e-5

    # Stochastic component goodness-of-fit
    sc = payload["stochastic_components"]
    for v in sc["variates"]:
        assert v["n"] == 50_000
        assert v["ks_d"] < 0.0085
        assert v["ks_p"] > 0.05

    rdt = sc["rdt_calibration"]
    outside_ci = sum(
        1
        for theo, lo, hi in zip(rdt["theo_pos"], rdt["ci95_lo"], rdt["ci95_hi"])
        if not (lo - 1e-4 <= theo <= hi + 1e-4)
    )
    assert outside_ci <= 2

    # Multi-seed ensembles
    ens = payload["multiseed_ensembles"]
    assert len(ens["archetypes"]) == 5
    for arch in ens["archetypes"]:
        assert arch["n_seeds"] == 30
        assert arch["max_rel_err"] == 0.0
        assert arch["ks_d"] == 0.0
        assert arch["wasserstein_w1"] == 0.0


def test_widescreen_svg_slides_well_formed() -> None:
    svg_dir = REPO_ROOT / "docs" / "infographics"
    expected = [
        "01_migration_validation_overview.svg",
        "02_deterministic_component_parity.svg",
        "03_stochastic_component_distributions.svg",
        "04_multiseed_ensemble_equivalence.svg",
        "05_architecture_and_timestep_flow.svg",
    ]
    for name in expected:
        p = svg_dir / name
        assert p.is_file(), f"Missing slide infographic {name}"
        raw = p.read_text(encoding="utf-8")
        assert "NaN" not in raw and "Infinity" not in raw
        root = ET.fromstring(raw)
        assert root.attrib.get("viewBox") == "0 0 1600 900"


def test_interactive_html_infographics_valid() -> None:
    arch_html = (REPO_ROOT / "architecture_infographic.html").read_text(encoding="utf-8")
    val_html = (REPO_ROOT / "validation_infographic.html").read_text(encoding="utf-8")
    mig_html = (REPO_ROOT / "migration_infographic.html").read_text(encoding="utf-8")
    assert "SimulationEngine::step_once" in arch_html
    assert "validation_infographic.html" in arch_html
    assert "architecture_infographic.html" in val_html
    assert "migration_infographic.html" in val_html
    m = re.search(
        r'<script id="validation-payload" type="application/json">(.*?)</script>',
        val_html,
        flags=re.DOTALL,
    )
    assert m is not None
    embedded = json.loads(m.group(1))
    assert embedded["validation"]["headline_metrics"]["total_cpp_vs_rust_runs"] == 201
    assert len(embedded["benchmarks"]) == 4
    assert "OpenMalaria" in mig_html
