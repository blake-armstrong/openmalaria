#!/usr/bin/env python3
"""A/B differential parity harness comparing C++ OpenMalaria vs Safe Rust OpenMalaria.

Runs all 49 active OM_BOXTEST_NAMES scenarios (including two-pass --checkpoint-stop)
plus N deterministic seeds (1..=N) on scenarioVecFullTest.xml, verifying output.txt
and ctsout.txt within 1e-6 relative/absolute tolerance via util/compareOutput.py and
util/compareCtsout.py.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ProcessPoolExecutor, as_completed
import contextlib
import io
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "util"))

import compareCtsout  # type: ignore  # noqa: E402
import compareOutput  # type: ignore  # noqa: E402
from readOutput import readEntries  # type: ignore  # noqa: E402

OM_BOXTEST_NAMES = [
    "1", "4", "5", "6", "9", "10", "11", "12",
    "2ITNs", "Cohort", "EffectiveDrug", "Empirical", "ESTS", "Genotypes",
    "IRS30", "KK_20150612", "LifeNet1", "LifeNet2", "Molineaux", "MolPairwise",
    "MSAT", "MSAT_HRP2", "NamawalaArabiensis", "NoInterv", "NoMPDLarviciding",
    "Penny", "Rach5IC", "SimpleMPDLarviciding", "SimpleMPDTest", "SubPopRemoval",
    "TrapTest", "TriggeredMSAT", "VecFullTest", "VecMonthly", "VecTest",
    "Vivax", "NonHumanHosts", "PEV", "BSV", "TBV", "DecisionTree5DayDielmo",
    "HetVecDailyEIR", "AvailabilityFilter", "GaussianCopulaGamma",
    "GaussianCopulaLognormal", "InfectionOrigin", "ModelNameNoOverrides",
    "ModelNameParamOverrides", "ModelNameModelOptionOverrides",
    "ModelNameManyOverrides", "ExactNv0",
]


def symlink_schemas(work_dir: Path) -> None:
    for schema_dir in (REPO_ROOT / "schema", REPO_ROOT / "build" / "schema"):
        if not schema_dir.is_dir():
            continue
        for xsd in schema_dir.glob("*.xsd"):
            dest = work_dir / xsd.name
            if not dest.exists():
                os.symlink(xsd.resolve(), dest)


def run_binary(
    binary: Path,
    scenario_xml: Path,
    resource_dir: Path,
    work_dir: Path,
    use_checkpoint_stop: bool,
) -> tuple[int, str]:
    cmd = [
        str(binary.resolve()),
        "--resource-path",
        str(resource_dir.resolve()),
        "--scenario",
        str(scenario_xml.resolve()),
    ]
    if use_checkpoint_stop:
        cmd.append("--checkpoint-stop")

    out_file = work_dir / "output.txt"
    ckpt_file = work_dir / "checkpoint"
    last_ckpt: str | None = None

    for _ in range(4):
        proc = subprocess.run(
            cmd,
            cwd=work_dir,
            capture_output=True,
            text=True,
        )
        if proc.returncode != 0:
            return proc.returncode, (proc.stdout + "\n" + proc.stderr).strip()
        if out_file.is_file():
            return 0, ""
        if not use_checkpoint_stop or not ckpt_file.is_file():
            break
        cur = ckpt_file.read_text(encoding="utf-8").strip()
        if cur == last_ckpt:
            break
        last_ckpt = cur

    return (0 if out_file.is_file() else 2), "output.txt was not produced"


def compute_max_errors(out1: Path, out2: Path) -> tuple[float, float]:
    e1 = readEntries(str(out1))
    e2 = readEntries(str(out2))
    max_abs = 0.0
    max_rel = 0.0
    for k, v1 in e1.items():
        if k not in e2:
            return math.inf, math.inf
        v2 = e2[k]
        if math.isnan(v1) and math.isnan(v2):
            continue
        diff = abs(v2 - v1)
        max_abs = max(max_abs, diff)
        denom = max(abs(v1), abs(v2), 1e-6)
        max_rel = max(max_rel, diff / denom)
    return max_abs, max_rel


def run_case(
    label: str,
    scenario_xml: Path,
    seed_override: int | None,
    cpp_bin: Path,
    rust_bin: Path,
    use_checkpoint_stop: bool,
) -> tuple[str, bool, float, float, str]:
    resource_dir = REPO_ROOT / "test"
    with tempfile.TemporaryDirectory(prefix=f"om_par_{label}_") as tmp:
        tmp_path = Path(tmp)
        cpp_dir = tmp_path / "cpp"
        rust_dir = tmp_path / "rust"
        cpp_dir.mkdir()
        rust_dir.mkdir()
        symlink_schemas(cpp_dir)

        active_xml = scenario_xml
        if seed_override is not None:
            raw = scenario_xml.read_text(encoding="utf-8")
            patched, n_sub = re.subn(
                r'iseed="[^"]+"', f'iseed="{seed_override}"', raw, count=1
            )
            if n_sub != 1:
                return label, False, math.inf, math.inf, "failed patching iseed"
            active_xml = tmp_path / f"seed_{seed_override}.xml"
            active_xml.write_text(patched, encoding="utf-8")

        rc_cpp, err_cpp = run_binary(cpp_bin, active_xml, resource_dir, cpp_dir, False)
        if rc_cpp != 0:
            return label, False, math.inf, math.inf, f"C++ failed ({rc_cpp}): {err_cpp}"

        rc_rs, err_rs = run_binary(
            rust_bin, active_xml, resource_dir, rust_dir, use_checkpoint_stop
        )
        if rc_rs != 0:
            return label, False, math.inf, math.inf, f"Rust failed ({rc_rs}): {err_rs}"

        cpp_out = cpp_dir / "output.txt"
        rs_out = rust_dir / "output.txt"
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            out_ret, _ = compareOutput.main(str(cpp_out), str(rs_out), 6)

        cts_ret = 0
        cpp_cts = cpp_dir / "ctsout.txt"
        rs_cts = rust_dir / "ctsout.txt"
        if cpp_cts.is_file() or rs_cts.is_file():
            if not (cpp_cts.is_file() and rs_cts.is_file()):
                return label, False, math.inf, math.inf, "ctsout.txt presence mismatch"
            with contextlib.redirect_stdout(buf):
                cts_ret, _ = compareCtsout.main(str(cpp_cts), str(rs_cts))

        max_abs, max_rel = compute_max_errors(cpp_out, rs_out)
        ok = out_ret == 0 and cts_ret == 0
        detail = "" if ok else buf.getvalue().strip()
        return label, ok, max_abs, max_rel, detail


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cpp-bin", default="./build/openMalaria")
    ap.add_argument("--rust-bin", default="./target/release/openMalaria")
    ap.add_argument("--seeds", type=int, default=20)
    ap.add_argument("--seed-scenario", default="VecFullTest")
    ap.add_argument("--only", nargs="*", default=None)
    ap.add_argument("--no-boxtests", action="store_true")
    ap.add_argument("--jobs", type=int, default=8)
    args = ap.parse_args()

    cpp_bin = Path(args.cpp_bin)
    rust_bin = Path(args.rust_bin)
    test_dir = REPO_ROOT / "test"

    cases: list[tuple[str, Path, int | None, bool]] = []
    if args.only:
        for name in args.only:
            cases.append((f"box:{name}", test_dir / f"scenario{name}.xml", None, True))
    else:
        if not args.no_boxtests:
            for name in OM_BOXTEST_NAMES:
                cases.append((f"box:{name}", test_dir / f"scenario{name}.xml", None, True))
        seed_xml = test_dir / f"scenario{args.seed_scenario}.xml"
        for seed in range(1, args.seeds + 1):
            cases.append((f"seed:{seed}", seed_xml, seed, False))

    passed = 0
    global_max_abs = 0.0
    global_max_rel = 0.0
    failures: list[tuple[str, str]] = []

    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        futs = [
            pool.submit(run_case, lbl, xml, sd, cpp_bin, rust_bin, ckpt)
            for (lbl, xml, sd, ckpt) in cases
        ]
        for fut in as_completed(futs):
            lbl, ok, m_abs, m_rel, detail = fut.result()
            if ok:
                passed += 1
                global_max_abs = max(global_max_abs, m_abs)
                global_max_rel = max(global_max_rel, m_rel)
                print(f"[PASS] {lbl:32s} max_abs={m_abs:.3e} max_rel={m_rel:.3e}")
            else:
                failures.append((lbl, detail))
                print(f"[FAIL] {lbl}")
                for line in detail.splitlines()[:12]:
                    print(f"    {line}")

    print(
        f"\nSUMMARY: {passed}/{len(cases)} passed | "
        f"max_abs_err={global_max_abs:.3e} | max_rel_err={global_max_rel:.3e}"
    )
    return 0 if not failures else 1


if __name__ == "__main__":
    raise SystemExit(main())
