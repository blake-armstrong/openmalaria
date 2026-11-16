#!/usr/bin/env python3
"""Generates `architecture_infographic.html` and `docs/infographics/05_architecture_and_timestep_flow.svg`.

Provides an interactive, presentation-ready visual reference of:
  1. Crate layering & C++20 static singletons vs 100% Safe Rust value ownership
  2. Complete `SimulationEngine -> Population -> Human` struct/enum hierarchy & SoA scratch layout
  3. 4-Phase Simulation Lifecycle & Dual-Clock (`now` vs `interv_time`) timeline
  4. Interactive 11-Step `step_once` execution loop & 8-stage `Human::update` inner pipeline
"""

from __future__ import annotations

from html import escape
from pathlib import Path
import xml.etree.ElementTree as ET

REPO_ROOT = Path(__file__).resolve().parents[1]
OUT_HTML = REPO_ROOT / "architecture_infographic.html"
OUT_SVG = REPO_ROOT / "docs" / "infographics" / "05_architecture_and_timestep_flow.svg"


def build_slide_05_svg() -> str:
    """Builds a 1600x900 16:9 widescreen vector architecture & 11-step flow infographic."""
    steps_left = [
        ("01", "Continuous Report", "ContinuousReporter::update → ctsout.txt", "#0284c7"),
        ("02", "Survey Summarize", "If interv_date == next_survey_date: Human & Vector summarize", "#2563eb"),
        ("03", "Deploy Interventions", "If interv_time >= 0: timed, continuous & cohort deployments", "#7c3aed"),
        ("04", "Advance SimClock", "clock.start_update(): ts1 = ts0 + interval (1d or 5d)", "#475569"),
        ("05", "Vector Mosquito Step", "Population::vector_update (SoA scratch) → Anopheles ODE/diff", "#059669"),
        ("06", "Neonatal Mortality", "Maternal patent prevalence in [20y, 25y) → newborn risk", "#0d9488"),
        ("07", "Per-Human Update", "Human::update × N hosts (EIR → infections → WH/PKPD → Clinical)", "#ea580c"),
        ("08", "Population Turnover", "Flush dead/outmigrated episodes; birth replacements at ts1", "#d97706"),
        ("09", "Update Lagged Kappa", "Population::update_kappa (SoA) → human-to-mosquito κ ring", "#059669"),
        ("10", "Survey Adult EIR", "TransmissionModel::survey_eir accumulates adult inoculation", "#2563eb"),
        ("11", "Conclude Clock Step", "clock.end_update(): ts0 = ts1, interv_time += interval", "#475569"),
    ]

    step_rows = []
    for idx, (num, title, desc, col) in enumerate(steps_left):
        sy = 278 + idx * 50
        step_rows.append(f"""
        <rect x="818" y="{sy}" width="722" height="43" rx="8" fill="#f8fafc" stroke="#e2e8f0" stroke-width="1.1"/>
        <rect x="818" y="{sy}" width="44" height="43" rx="8" fill="{col}"/>
        <text x="840" y="{sy + 27}" text-anchor="middle" class="mono" font-size="13" font-weight="800" fill="#ffffff">{num}</text>
        <text x="874" y="{sy + 19}" class="sans" font-size="12.5" font-weight="800" fill="#0f172a">{escape(title)}</text>
        <text x="874" y="{sy + 35}" class="mono" font-size="10.8" fill="#475569">{escape(desc)}</text>
        """)
        if idx < len(steps_left) - 1:
            step_rows.append(f'<line x1="840" y1="{sy + 43}" x2="840" y2="{sy + 50}" stroke="#94a3b8" stroke-width="2"/>')

    human_fields = [
        ("rng: LocalRng", "Per-human Xoshiro256+ seeded from MasterRng", "#ea580c"),
        ("per_host: PerHostState", "ITN/IRS/GVI biting & resting factors, outside_trans", "#059669"),
        ("inf_incidence: IncidenceState", "Availability het & NegBin/Poisson new-infection draw", "#0284c7"),
        ("within_host: WithinHostState", "Descriptive | Common(infections + PatientPkPd) | Vivax", "#7c3aed"),
        ("clinical: ClinicalState", "Episode + Immediate / DT5Day / EventScheduler", "#dc2626"),
        ("vaccine: PerHumanVaccine", "PEV, BSV & TBV dose counters and decay factors", "#d97706"),
    ]
    h_boxes = []
    for idx, (fname, fdesc, col) in enumerate(human_fields):
        hy = 528 + idx * 48
        h_boxes.append(f"""
        <rect x="84" y="{hy}" width="664" height="41" rx="7" fill="#ffffff" stroke="{col}" stroke-width="1.4"/>
        <rect x="84" y="{hy}" width="7" height="41" rx="3" fill="{col}"/>
        <text x="102" y="{hy + 17}" class="mono" font-size="11.5" font-weight="700" fill="#0f172a">{escape(fname)}</text>
        <text x="102" y="{hy + 33}" class="sans" font-size="11" fill="#475569">{escape(fdesc)}</text>
        """)

    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1600 900" width="1600" height="900" role="img" aria-label="OpenMalaria Safe Rust Object Structure and Timestep Flow">
  <defs>
    <style>
      .sans {{ font-family: 'Inter', -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif; }}
      .mono {{ font-family: 'JetBrains Mono', 'SFMono-Regular', Menlo, Consolas, monospace; }}
    </style>
    <linearGradient id="bgGrad" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#f8fafc"/>
      <stop offset="100%" stop-color="#eef2f6"/>
    </linearGradient>
    <linearGradient id="hdrGrad" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0%" stop-color="#0f172a"/>
      <stop offset="65%" stop-color="#1e293b"/>
      <stop offset="100%" stop-color="#0f3d3e"/>
    </linearGradient>
    <linearGradient id="rustAccent" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0%" stop-color="#ea580c"/>
      <stop offset="100%" stop-color="#059669"/>
    </linearGradient>
    <filter id="cardShadow" x="-4%" y="-4%" width="108%" height="110%">
      <feDropShadow dx="0" dy="3" stdDeviation="5" flood-color="#0f172a" flood-opacity="0.06"/>
    </filter>
  </defs>

  <rect width="1600" height="900" fill="url(#bgGrad)"/>

  <!-- Header -->
  <rect x="0" y="0" width="1600" height="98" fill="url(#hdrGrad)"/>
  <rect x="0" y="95" width="1600" height="4" fill="url(#rustAccent)"/>
  <rect x="36" y="22" width="84" height="28" rx="6" fill="#ea580c"/>
  <text x="78" y="41" text-anchor="middle" class="mono" font-size="13" font-weight="700" fill="#ffffff">SLIDE 05</text>
  <text x="136" y="43" class="sans" font-size="25" font-weight="800" fill="#f8fafc">Object Ownership Hierarchy &amp; 11-Step Timestep Execution Flow</text>
  <text x="136" y="72" class="sans" font-size="14.5" font-weight="500" fill="#cbd5e1">Zero-Singleton Instance Ownership (SimulationEngine → Population → Human) &amp; Exact C++ Parity Loop</text>
  <rect x="1206" y="24" width="358" height="48" rx="10" fill="#064e3b" stroke="#10b981" stroke-width="1.4"/>
  <text x="1385" y="53" text-anchor="middle" class="mono" font-size="13.5" font-weight="700" fill="#ecfdf5">ZERO GLOBALS • ENUM DISPATCH • SOA</text>

  <!-- Top Lifecycle Banner -->
  <g filter="url(#cardShadow)">
    <rect x="36" y="114" width="1528" height="84" rx="12" fill="#ffffff" stroke="#e2e8f0" stroke-width="1.2"/>
    <text x="58" y="138" class="sans" font-size="12" font-weight="800" fill="#ea580c">SIMULATION LIFECYCLE PHASES (engine.rs)</text>

    <rect x="58" y="148" width="290" height="38" rx="8" fill="#eff6ff" stroke="#2563eb" stroke-width="1.4"/>
    <text x="203" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#1e40af">1. from_scenario() Init</text>

    <text x="361" y="172" text-anchor="middle" class="sans" font-size="16" font-weight="800" fill="#64748b">→</text>

    <rect x="374" y="148" width="330" height="38" rx="8" fill="#fff7ed" stroke="#ea580c" stroke-width="1.4"/>
    <text x="539" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#9a3412">2. run_warmup() [max(maxAge,55y)]</text>

    <text x="717" y="172" text-anchor="middle" class="sans" font-size="16" font-weight="800" fill="#64748b">→</text>

    <rect x="730" y="148" width="300" height="38" rx="8" fill="#f5f3ff" stroke="#7c3aed" stroke-width="1.4"/>
    <text x="880" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#5b21b6">3. calibrate_eir() [initIterate]</text>

    <text x="1043" y="172" text-anchor="middle" class="sans" font-size="16" font-weight="800" fill="#64748b">→</text>

    <rect x="1056" y="148" width="486" height="38" rx="8" fill="#ecfdf5" stroke="#059669" stroke-width="1.4"/>
    <text x="1299" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#065f46">4. begin_main_phase() → run_main_phase() → finish()</text>
  </g>

  <!-- Left Column: Object Ownership Tree (SimulationEngine -> Population -> Human) -->
  <g filter="url(#cardShadow)">
    <rect x="36" y="214" width="742" height="632" rx="14" fill="#ffffff" stroke="#e2e8f0" stroke-width="1.2"/>
    <text x="58" y="246" class="sans" font-size="17" font-weight="800" fill="#0f172a">Instance-Owned Object Hierarchy (om-sim)</text>
    <text x="58" y="266" class="sans" font-size="12" fill="#64748b">Replaces 15+ C++ static singletons &amp; raw virtual pointers with concrete value-owned structs</text>

    <!-- SimulationEngine outer box -->
    <rect x="58" y="280" width="698" height="548" rx="11" fill="#f8fafc" stroke="#2563eb" stroke-width="1.8"/>
    <rect x="58" y="280" width="698" height="32" rx="9" fill="#2563eb"/>
    <text x="74" y="301" class="mono" font-size="13" font-weight="700" fill="#ffffff">SimulationEngine (crates/om-sim/src/engine.rs)</text>

    <!-- Engine Subsystems 2x3 mini-cards -->
    <rect x="72" y="324" width="218" height="54" rx="7" fill="#ffffff" stroke="#cbd5e1"/>
    <text x="84" y="344" class="mono" font-size="11" font-weight="700" fill="#0f172a">SimClock + MasterRng</text>
    <text x="84" y="364" class="sans" font-size="10.5" fill="#475569">ts0/ts1, interv_time, ChaCha/Xoshiro</text>

    <rect x="298" y="324" width="218" height="54" rx="7" fill="#ffffff" stroke="#cbd5e1"/>
    <text x="310" y="344" class="mono" font-size="11" font-weight="700" fill="#0f172a">Immutable Configs</text>
    <text x="310" y="364" class="sans" font-size="10.5" fill="#475569">Params, Genotypes, Drugs, Diags, WH</text>

    <rect x="524" y="324" width="218" height="54" rx="7" fill="#ffffff" stroke="#cbd5e1"/>
    <text x="536" y="344" class="mono" font-size="11" font-weight="700" fill="#0f172a">TransmissionModel</text>
    <text x="536" y="364" class="sans" font-size="10.5" fill="#475569">NonVector | Vector (Anopheles/MPD)</text>

    <rect x="72" y="388" width="218" height="54" rx="7" fill="#ffffff" stroke="#cbd5e1"/>
    <text x="84" y="408" class="mono" font-size="11" font-weight="700" fill="#0f172a">InterventionManager</text>
    <text x="84" y="428" class="sans" font-size="10.5" fill="#475569">Timed, Cts, Triggered &amp; Copulas</text>

    <rect x="298" y="388" width="218" height="54" rx="7" fill="#ffffff" stroke="#cbd5e1"/>
    <text x="310" y="408" class="mono" font-size="11" font-weight="700" fill="#0f172a">Monitoring + Continuous</text>
    <text x="310" y="428" class="sans" font-size="10.5" fill="#475569">89 OutMeasures, Cohorts, ctsout</text>

    <rect x="524" y="388" width="218" height="54" rx="7" fill="#ecfdf5" stroke="#10b981"/>
    <text x="536" y="408" class="mono" font-size="11" font-weight="700" fill="#065f46">SoA + Host Scratch</text>
    <text x="536" y="428" class="sans" font-size="10.5" fill="#065f46">Zero hot-loop heap allocations</text>

    <!-- Population & Human nested box -->
    <rect x="72" y="454" width="670" height="364" rx="9" fill="#eff6ff" stroke="#3b82f6" stroke-width="1.5"/>
    <text x="88" y="476" class="mono" font-size="12" font-weight="700" fill="#1e40af">population: Population → humans: Vec&lt;Human&gt; (Ordered Oldest [0] → Newborns [N-1])</text>

    <rect x="76" y="488" width="662" height="324" rx="8" fill="#f8fafc" stroke="#ea580c" stroke-width="1.5"/>
    <text x="90" y="512" class="mono" font-size="12" font-weight="800" fill="#9a3412">Human (crates/om-sim/src/human.rs) — Value-Owned Per-Individual State</text>
    {"".join(h_boxes)}
  </g>

  <!-- Right Column: 11-Step Timestep Execution Pipeline -->
  <g filter="url(#cardShadow)">
    <rect x="798" y="214" width="766" height="632" rx="14" fill="#ffffff" stroke="#e2e8f0" stroke-width="1.2"/>
    <text x="818" y="246" class="sans" font-size="17" font-weight="800" fill="#0f172a">11-Step Timestep Loop — SimulationEngine::step_once()</text>
    <text x="818" y="266" class="sans" font-size="12" fill="#64748b">Executed every 1-day or 5-day interval across Warmup, EIR Calibration, and Main Phase</text>
    {"".join(step_rows)}
  </g>

  <!-- Footer -->
  <line x1="36" y1="864" x2="1564" y2="864" stroke="#cbd5e1" stroke-width="1"/>
  <text x="36" y="884" class="sans" font-size="12" font-weight="600" fill="#475569">OpenMalaria Schema v50 • Safe Rust Object Ownership &amp; Timestep Execution Architecture</text>
  <text x="1564" y="884" text-anchor="end" class="mono" font-size="12" fill="#64748b">crates/om-sim/src/engine.rs • engine_step.rs • human.rs</text>
</svg>
"""
    ET.fromstring(svg)
    return svg


HTML_DOC = r"""<!DOCTYPE html>
<html lang="en" data-theme="light">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>OpenMalaria Safe Rust — Object Structure &amp; Timestep Flow Guide</title>
  <link rel="icon" type="image/svg+xml" href="data:image/svg+xml,%3Csvg%20xmlns%3D%22http%3A//www.w3.org/2000/svg%22%20viewBox%3D%220%200%2064%2064%22%3E%3Crect%20width%3D%2264%22%20height%3D%2264%22%20rx%3D%2214%22%20fill%3D%22%230f172a%22/%3E%3Crect%20x%3D%2212%22%20y%3D%2214%22%20width%3D%2240%22%20height%3D%2210%22%20rx%3D%224%22%20fill%3D%22%232563eb%22/%3E%3Crect%20x%3D%2218%22%20y%3D%2228%22%20width%3D%2234%22%20height%3D%2210%22%20rx%3D%224%22%20fill%3D%22%23ea580c%22/%3E%3Crect%20x%3D%2224%22%20y%3D%2242%22%20width%3D%2228%22%20height%3D%2210%22%20rx%3D%224%22%20fill%3D%22%2310b981%22/%3E%3C/svg%3E" />
  <link rel="preconnect" href="https://fonts.googleapis.com" />
  <link rel="preconnect" href="https://fonts.gstatic.com" crossorigin />
  <link href="https://fonts.googleapis.com/css2?family=Inter:wght@400;500;600;700;800&family=JetBrains+Mono:wght@400;500;600;700&display=swap" rel="stylesheet" />
  <style>
    :root,
    html[data-theme="light"] {
      --bg-page: #f8fafc;
      --bg-surface: #ffffff;
      --bg-subtle: #f1f5f9;
      --bg-hover: #e2e8f0;
      --bg-code: #0f172a;
      --text-code: #f8fafc;
      --text-primary: #0f172a;
      --text-secondary: #475569;
      --text-muted: #64748b;
      --border-color: #e2e8f0;
      --border-strong: #cbd5e1;
      --blue: #2563eb;
      --blue-soft: #eff6ff;
      --rust: #ea580c;
      --rust-soft: #fff7ed;
      --emerald: #059669;
      --emerald-soft: #ecfdf5;
      --violet: #7c3aed;
      --violet-soft: #f5f3ff;
      --amber: #d97706;
      --amber-soft: #fffbeb;
      --red: #dc2626;
      --red-soft: #fef2f2;
      --shadow-sm: 0 1px 3px rgba(15, 23, 42, 0.06);
      --shadow-md: 0 8px 22px -4px rgba(15, 23, 42, 0.10);
    }

    html[data-theme="dark"] {
      --bg-page: #0b0f19;
      --bg-surface: #111827;
      --bg-subtle: #1e293b;
      --bg-hover: #334155;
      --bg-code: #090d16;
      --text-code: #e2e8f0;
      --text-primary: #f8fafc;
      --text-secondary: #cbd5e1;
      --text-muted: #94a3b8;
      --border-color: #1e293b;
      --border-strong: #334155;
      --blue: #60a5fa;
      --blue-soft: rgba(59, 130, 246, 0.16);
      --rust: #fb923c;
      --rust-soft: rgba(234, 88, 12, 0.16);
      --emerald: #34d399;
      --emerald-soft: rgba(16, 185, 129, 0.16);
      --violet: #a78bfa;
      --violet-soft: rgba(139, 92, 246, 0.16);
      --amber: #fbbf24;
      --amber-soft: rgba(245, 158, 11, 0.16);
      --red: #f87171;
      --red-soft: rgba(239, 68, 68, 0.16);
      --shadow-sm: 0 1px 3px rgba(0, 0, 0, 0.35);
      --shadow-md: 0 8px 22px -4px rgba(0, 0, 0, 0.55);
    }

    * { box-sizing: border-box; }
    body {
      margin: 0;
      background: var(--bg-page);
      color: var(--text-primary);
      font-family: 'Inter', -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
      line-height: 1.5;
      -webkit-font-smoothing: antialiased;
    }
    .mono { font-family: 'JetBrains Mono', 'SFMono-Regular', Menlo, Consolas, monospace; }

    /* Topbar */
    .topbar {
      position: sticky;
      top: 0;
      z-index: 60;
      background: var(--bg-surface);
      border-bottom: 1px solid var(--border-color);
      box-shadow: var(--shadow-sm);
      padding: 10px 24px;
      display: flex;
      flex-wrap: wrap;
      align-items: center;
      justify-content: space-between;
      gap: 12px;
    }
    .brand {
      display: flex;
      align-items: center;
      gap: 10px;
      font-weight: 800;
      font-size: 15px;
    }
    .brand-pill {
      background: linear-gradient(90deg, #2563eb, #ea580c);
      color: #fff;
      font-size: 11px;
      font-weight: 700;
      padding: 3px 8px;
      border-radius: 6px;
      letter-spacing: 0.04em;
    }
    .nav-pills {
      display: flex;
      flex-wrap: wrap;
      gap: 6px;
    }
    .nav-btn, .ctrl-btn {
      appearance: none;
      border: 1px solid var(--border-color);
      background: var(--bg-subtle);
      color: var(--text-secondary);
      font-family: inherit;
      font-size: 12.5px;
      font-weight: 600;
      padding: 6px 12px;
      border-radius: 8px;
      cursor: pointer;
      text-decoration: none;
      transition: all 0.15s ease;
      display: inline-flex;
      align-items: center;
      gap: 6px;
    }
    .nav-btn:hover, .ctrl-btn:hover {
      background: var(--bg-hover);
      color: var(--text-primary);
    }
    .nav-btn.active, .ctrl-btn.active {
      background: var(--blue);
      border-color: var(--blue);
      color: #ffffff;
    }
    .btn-present {
      background: #0f172a;
      color: #f8fafc;
      border-color: #334155;
    }
    html[data-theme="dark"] .btn-present {
      background: #ea580c;
      border-color: #ea580c;
    }

    .deck-container {
      max-width: 1400px;
      margin: 0 auto;
      padding: 24px 20px 72px;
      display: flex;
      flex-direction: column;
      gap: 30px;
    }

    /* Projector Mode */
    body.present-mode .deck-container {
      max-width: 1540px;
      padding: 18px 28px 84px;
    }
    body.present-mode .slide-section {
      display: none;
      min-height: calc(100vh - 135px);
    }
    body.present-mode .slide-section.active-slide {
      display: flex;
      flex-direction: column;
      gap: 20px;
    }
    .present-dock {
      display: none;
      position: fixed;
      bottom: 16px;
      left: 50%;
      transform: translateX(-50%);
      z-index: 80;
      background: rgba(15, 23, 42, 0.94);
      color: #f8fafc;
      padding: 8px 16px;
      border-radius: 999px;
      box-shadow: 0 10px 25px rgba(0, 0, 0, 0.35);
      align-items: center;
      gap: 14px;
      font-size: 13px;
      font-weight: 600;
    }
    body.present-mode .present-dock { display: flex; }
    .present-dock button {
      background: #334155;
      color: #fff;
      border: none;
      padding: 5px 12px;
      border-radius: 999px;
      font-weight: 700;
      cursor: pointer;
    }

    .slide-section {
      display: flex;
      flex-direction: column;
      gap: 18px;
      scroll-margin-top: 72px;
    }
    .section-hdr {
      display: flex;
      flex-wrap: wrap;
      align-items: flex-end;
      justify-content: space-between;
      gap: 12px;
      border-bottom: 2px solid var(--border-color);
      padding-bottom: 10px;
    }
    .section-eyebrow {
      font-size: 11.5px;
      font-weight: 800;
      text-transform: uppercase;
      letter-spacing: 0.08em;
      color: var(--rust);
    }
    .section-title {
      margin: 2px 0 0;
      font-size: 23px;
      font-weight: 800;
      letter-spacing: -0.02em;
    }
    .section-sub {
      margin: 3px 0 0;
      font-size: 13.5px;
      color: var(--text-secondary);
    }

    .card {
      background: var(--bg-surface);
      border: 1px solid var(--border-color);
      border-radius: 14px;
      padding: 20px;
      box-shadow: var(--shadow-sm);
    }
    .card-hdr {
      display: flex;
      flex-wrap: wrap;
      align-items: flex-start;
      justify-content: space-between;
      gap: 10px;
      margin-bottom: 12px;
    }
    .card-title { margin: 0; font-size: 16px; font-weight: 700; }
    .card-sub { margin: 2px 0 0; font-size: 12.5px; color: var(--text-secondary); }

    .badge {
      display: inline-flex;
      align-items: center;
      gap: 5px;
      font-size: 11.5px;
      font-weight: 700;
      padding: 4px 10px;
      border-radius: 999px;
      white-space: nowrap;
    }
    .badge-blue { background: var(--blue-soft); color: var(--blue); }
    .badge-rust { background: var(--rust-soft); color: var(--rust); }
    .badge-emerald { background: var(--emerald-soft); color: var(--emerald); }
    .badge-violet { background: var(--violet-soft); color: var(--violet); }

    .grid-2 {
      display: grid;
      grid-template-columns: 1fr;
      gap: 18px;
    }
    @media (min-width: 980px) {
      .grid-2 { grid-template-columns: repeat(2, 1fr); }
    }
    .grid-tree {
      display: grid;
      grid-template-columns: 1fr;
      gap: 18px;
    }
    @media (min-width: 1000px) {
      .grid-tree { grid-template-columns: 1.15fr 0.85fr; }
    }

    /* Crate Layer Grid */
    .layer-stack {
      display: flex;
      flex-direction: column;
      gap: 10px;
    }
    .layer-row {
      display: flex;
      flex-direction: column;
      gap: 6px;
      padding: 10px 12px;
      border-radius: 10px;
      background: var(--bg-subtle);
      border: 1px solid var(--border-color);
    }
    .layer-label {
      font-size: 10.5px;
      font-weight: 800;
      text-transform: uppercase;
      letter-spacing: 0.07em;
      color: var(--text-muted);
    }
    .crate-pills {
      display: flex;
      flex-wrap: wrap;
      gap: 8px;
    }
    .crate-btn {
      border: 1.5px solid var(--border-strong);
      background: var(--bg-surface);
      color: var(--text-primary);
      padding: 7px 12px;
      border-radius: 8px;
      font-size: 12.5px;
      font-weight: 700;
      cursor: pointer;
      transition: all 0.14s ease;
    }
    .crate-btn:hover { border-color: var(--blue); transform: translateY(-1px); }
    .crate-btn.active {
      background: var(--blue);
      border-color: var(--blue);
      color: #fff;
      box-shadow: var(--shadow-sm);
    }

    /* Object Ownership Tree */
    .obj-box {
      border: 2px solid var(--border-strong);
      border-radius: 12px;
      padding: 12px;
      background: var(--bg-subtle);
      display: flex;
      flex-direction: column;
      gap: 10px;
    }
    .obj-node-grid {
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(195px, 1fr));
      gap: 8px;
    }
    .obj-node {
      border: 1.5px solid var(--border-color);
      background: var(--bg-surface);
      border-radius: 9px;
      padding: 9px 11px;
      text-align: left;
      cursor: pointer;
      transition: all 0.14s ease;
      color: var(--text-primary);
    }
    .obj-node:hover {
      border-color: var(--blue);
      transform: translateY(-1px);
    }
    .obj-node.active {
      border-color: var(--rust);
      box-shadow: 0 0 0 2px var(--rust-soft);
    }
    .obj-node.mutated-now {
      border-color: var(--emerald);
      background: var(--emerald-soft);
    }
    .obj-node.read-now {
      border-color: var(--blue);
      background: var(--blue-soft);
    }
    .obj-node-title {
      font-size: 12px;
      font-weight: 700;
      display: flex;
      justify-content: space-between;
      align-items: center;
      gap: 4px;
    }
    .obj-node-sub {
      font-size: 11px;
      color: var(--text-secondary);
      margin-top: 3px;
    }

    /* Inspector Panel */
    .inspector {
      background: var(--bg-subtle);
      border: 1px solid var(--border-color);
      border-radius: 12px;
      padding: 16px 18px;
      display: flex;
      flex-direction: column;
      gap: 12px;
    }
    .field-list {
      display: flex;
      flex-direction: column;
      gap: 7px;
      margin: 0;
      padding: 0;
      list-style: none;
    }
    .field-item {
      background: var(--bg-surface);
      border: 1px solid var(--border-color);
      border-radius: 8px;
      padding: 8px 11px;
      font-size: 12.5px;
    }
    .field-name {
      font-weight: 700;
      color: var(--blue);
    }

    /* Lifecycle Phases */
    .phase-strip {
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
      gap: 12px;
    }
    .phase-card {
      border: 1.5px solid var(--border-color);
      background: var(--bg-subtle);
      border-radius: 12px;
      padding: 14px;
      cursor: pointer;
      transition: all 0.14s ease;
    }
    .phase-card:hover { transform: translateY(-1px); }
    .phase-card.active {
      background: var(--bg-surface);
      border-color: var(--blue);
      box-shadow: var(--shadow-md);
    }

    /* 11-Step Stepper */
    .step-list {
      display: flex;
      flex-direction: column;
      gap: 7px;
    }
    .step-item {
      display: flex;
      align-items: center;
      gap: 12px;
      padding: 9px 12px;
      border-radius: 10px;
      border: 1.5px solid var(--border-color);
      background: var(--bg-surface);
      cursor: pointer;
      text-align: left;
      color: var(--text-primary);
      transition: all 0.13s ease;
    }
    .step-item:hover { background: var(--bg-subtle); }
    .step-item.active {
      border-color: var(--rust);
      background: var(--rust-soft);
      box-shadow: var(--shadow-sm);
    }
    .step-num {
      width: 30px;
      height: 30px;
      border-radius: 8px;
      display: inline-flex;
      align-items: center;
      justify-content: center;
      font-size: 12px;
      font-weight: 800;
      color: #fff;
      flex-shrink: 0;
    }

    /* Sub-pipeline cards */
    .subpipe-grid {
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(225px, 1fr));
      gap: 10px;
    }
    .subpipe-card {
      border: 1px solid var(--border-color);
      border-left: 4px solid var(--rust);
      background: var(--bg-subtle);
      border-radius: 9px;
      padding: 10px 12px;
      font-size: 12.5px;
    }

    pre.code-block {
      background: var(--bg-code);
      color: var(--text-code);
      padding: 13px 15px;
      border-radius: 10px;
      font-size: 12px;
      line-height: 1.6;
      overflow-x: auto;
      margin: 0;
    }

    .svg-frame {
      width: 100%;
      border-radius: 12px;
      overflow: hidden;
      border: 1px solid var(--border-color);
      background: #fff;
    }
    .svg-frame img, .svg-frame svg {
      display: block;
      width: 100%;
      height: auto;
    }
  </style>
</head>
<body>
  <header class="topbar">
    <div class="brand">
      <span class="brand-pill">ARCHITECTURE &amp; FLOW</span>
      <span>OpenMalaria Safe Rust — Object Structure &amp; Timestep Logic</span>
    </div>
    <nav class="nav-pills" id="top-nav">
      <a href="#sec-crates" class="nav-btn active" data-slide="0">1. Crates &amp; Globals→Values</a>
      <a href="#sec-objects" class="nav-btn" data-slide="1">2. Object Ownership Tree</a>
      <a href="#sec-lifecycle" class="nav-btn" data-slide="2">3. Lifecycle &amp; Dual Clock</a>
      <a href="#sec-timestep" class="nav-btn" data-slide="3">4. 11-Step Loop Explorer</a>
      <a href="#sec-human-soa" class="nav-btn" data-slide="4">5. Human::update &amp; SoA</a>
    </nav>
    <div style="display:flex; gap:8px; align-items:center;">
      <a href="validation_infographic.html" class="ctrl-btn">📊 Validation Deck ↗</a>
      <a href="migration_infographic.html" class="ctrl-btn">🛠️ Migration Report ↗</a>
      <button type="button" id="btn-theme" class="ctrl-btn">🌙 Dark</button>
      <button type="button" id="btn-present" class="ctrl-btn btn-present">⛶ Present Mode</button>
    </div>
  </header>

  <main class="deck-container">
    <!-- ==================== SECTION 1: CRATE ARCHITECTURE & SINGLETON ELIMINATION ==================== -->
    <section id="sec-crates" class="slide-section active-slide">
      <div class="section-hdr">
        <div>
          <div class="section-eyebrow">Slide 01 • System Decomposition &amp; Memory Model</div>
          <h1 class="section-title">From 15+ C++ Static Globals to a 13-Crate Value-Owned Rust Architecture</h1>
          <p class="section-sub">Every biological sub-model compiles with <span class="mono">#![forbid(unsafe_code)]</span> and owns its state explicitly — enabling thread-safe Rayon &amp; Python batch runs.</p>
        </div>
        <span class="badge badge-emerald mono">0 Global Singletons • 0 Unsafe Blocks</span>
      </div>

      <div class="grid-2">
        <div class="card">
          <div class="card-hdr">
            <div>
              <h2 class="card-title">Interactive 5-Layer Crate Stack (Click Any Crate)</h2>
              <p class="card-sub">Strict acyclic dependency DAG from low-level PRNG/math kernels up to CLI &amp; Python bindings</p>
            </div>
          </div>
          <div class="layer-stack" id="crate-layers"></div>
        </div>

        <div class="card" style="display:flex; flex-direction:column; justify-content:space-between; gap:14px;">
          <div class="inspector" id="crate-detail"></div>

          <div style="display:grid; grid-template-columns:1fr 1fr; gap:12px; font-size:12.5px;">
            <div style="padding:12px; border-radius:10px; background:var(--red-soft); border:1px solid rgba(220,38,38,0.3);">
              <strong style="color:var(--red);">Legacy C++20 Pain Points</strong>
              <ul style="margin:6px 0 0; padding-left:18px; color:var(--text-secondary);">
                <li>15+ mutable static singletons (<span class="mono">sim::</span>, <span class="mono">mon::</span>, <span class="mono">Genotypes</span>) blocked multi-instance runs</li>
                <li>Heap vtable dispatch (<span class="mono">unique_ptr&lt;WHInterface&gt;</span>, <span class="mono">std::list&lt;CommonInfection*&gt;</span>)</li>
                <li>Per-step <span class="mono">std::vector</span> allocations inside mosquito sweeps</li>
              </ul>
            </div>
            <div style="padding:12px; border-radius:10px; background:var(--emerald-soft); border:1px solid rgba(16,185,129,0.3);">
              <strong style="color:var(--emerald);">Safe Rust Replacements</strong>
              <ul style="margin:6px 0 0; padding-left:18px; color:var(--text-secondary);">
                <li>Self-contained <span class="mono">SimulationEngine</span> struct — run 30+ seeds in parallel in one process</li>
                <li>Flat <span class="mono">enum</span> dispatch (<span class="mono">WithinHostState</span>, <span class="mono">ClinicalState</span>, <span class="mono">CommonInfection</span>)</li>
                <li>Reusable <span class="mono">SoaTransmissionScratch</span> &amp; <span class="mono">HostStepScratch</span></li>
              </ul>
            </div>
          </div>
        </div>
      </div>
    </section>

    <!-- ==================== SECTION 2: INTERACTIVE OBJECT OWNERSHIP TREE ==================== -->
    <section id="sec-objects" class="slide-section">
      <div class="section-hdr">
        <div>
          <div class="section-eyebrow">Slide 02 • Struct &amp; Enum Ownership Hierarchy</div>
          <h2 class="section-title">Interactive Object Structure Explorer (<span class="mono">SimulationEngine → Population → Human</span>)</h2>
          <p class="section-sub">Click any struct or enum in the ownership tree to inspect its exact Rust fields, PRNG stream rules, and legacy C++ counterpart.</p>
        </div>
        <span class="badge badge-blue mono">100% Serializable via CheckpointSnapshot</span>
      </div>

      <div class="grid-tree">
        <!-- Left: Visual Nested Ownership Tree -->
        <div class="card">
          <div class="obj-box" style="border-color: var(--blue);">
            <div style="display:flex; justify-content:space-between; align-items:center;">
              <button type="button" class="ctrl-btn active mono" data-obj="SimulationEngine" id="root-obj-btn">
                struct SimulationEngine (om-sim/src/engine.rs)
              </button>
              <span class="badge badge-blue mono">Top-Level Owner</span>
            </div>

            <div class="layer-label">1. Scenario-Wide Immutable Configurations (Constructed Once in from_scenario)</div>
            <div class="obj-node-grid">
              <button type="button" class="obj-node" data-obj="ScenarioConfigs">
                <div class="obj-node-title"><span class="mono">Parameters &amp; Options</span></div>
                <div class="obj-node-sub">ModelName, 100+ params, feature flags</div>
              </button>
              <button type="button" class="obj-node" data-obj="Registries">
                <div class="obj-node-title"><span class="mono">Genotype / Drug / Diag</span></div>
                <div class="obj-node-sub">Locus haplotypes, 1c/2c/3c PK/PD, RDTs</div>
              </button>
              <button type="button" class="obj-node" data-obj="WithinHostConfig">
                <div class="obj-node-title"><span class="mono">WithinHostConfig</span><span class="badge badge-violet">enum</span></div>
                <div class="obj-node-sub">Descriptive | Common | Vivax</div>
              </button>
              <button type="button" class="obj-node" data-obj="ClinicalConfig">
                <div class="obj-node-title"><span class="mono">ClinicalConfig</span><span class="badge badge-violet">enum</span></div>
                <div class="obj-node-sub">Immediate | DT5Day | EventScheduler</div>
              </button>
            </div>

            <div class="layer-label">2. Engine-Wide Mutable Simulation State &amp; Pre-Allocated Scratch</div>
            <div class="obj-node-grid">
              <button type="button" class="obj-node" data-obj="SimClockRng">
                <div class="obj-node-title"><span class="mono">SimClock + MasterRng</span></div>
                <div class="obj-node-sub">Dual timeline (ts0/ts1, interv) &amp; seed root</div>
              </button>
              <button type="button" class="obj-node" data-obj="TransmissionModel">
                <div class="obj-node-title"><span class="mono">TransmissionModel</span><span class="badge badge-emerald">enum</span></div>
                <div class="obj-node-sub">NonVector | Box&lt;VectorModel&gt;</div>
              </button>
              <button type="button" class="obj-node" data-obj="InterventionManager">
                <div class="obj-node-title"><span class="mono">InterventionManager</span></div>
                <div class="obj-node-sub">Timed, continuous, triggered &amp; copulas</div>
              </button>
              <button type="button" class="obj-node" data-obj="MonitoringState">
                <div class="obj-node-title"><span class="mono">Monitoring &amp; Cts</span></div>
                <div class="obj-node-sub">89 OutMeasures, cohorts, ctsout, IMR</div>
              </button>
              <button type="button" class="obj-node" data-obj="ScratchBuffers">
                <div class="obj-node-title"><span class="mono">SoA &amp; Host Scratch</span></div>
                <div class="obj-node-sub">Flat f64 transmission &amp; EIR buffers</div>
              </button>
            </div>

            <!-- Nested Population -> Human -->
            <div class="obj-box" style="border-color: var(--rust); background: var(--bg-surface);">
              <div style="display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:6px;">
                <button type="button" class="ctrl-btn mono" data-obj="Population" style="border-color:var(--rust);">
                  population: Population → humans: Vec&lt;Human&gt;
                </button>
                <span class="badge badge-rust mono">Sorted Oldest [0] → Newborns [N−1]</span>
              </div>

              <div class="obj-box" style="border-color: var(--border-strong);">
                <div style="display:flex; justify-content:space-between; align-items:center;">
                  <button type="button" class="ctrl-btn mono" data-obj="Human">
                    struct Human (om-sim/src/human.rs)
                  </button>
                  <span style="font-size:11.5px; color:var(--text-muted);">1 Self-Contained Struct per Host</span>
                </div>
                <div class="obj-node-grid">
                  <button type="button" class="obj-node" data-obj="LocalRng">
                    <div class="obj-node-title"><span class="mono">rng: LocalRng</span></div>
                    <div class="obj-node-sub">Private host PRNG stream</div>
                  </button>
                  <button type="button" class="obj-node" data-obj="PerHostState">
                    <div class="obj-node-title"><span class="mono">per_host: PerHostState</span></div>
                    <div class="obj-node-sub">ITN/IRS/GVI &amp; availability</div>
                  </button>
                  <button type="button" class="obj-node" data-obj="InfectionIncidence">
                    <div class="obj-node-title"><span class="mono">inf_incidence</span></div>
                    <div class="obj-node-sub">EIR → new-infection sampler</div>
                  </button>
                  <button type="button" class="obj-node" data-obj="WithinHostState">
                    <div class="obj-node-title"><span class="mono">within_host</span><span class="badge badge-violet">enum</span></div>
                    <div class="obj-node-sub">Infections + PatientPkPd + Immunity</div>
                  </button>
                  <button type="button" class="obj-node" data-obj="ClinicalState">
                    <div class="obj-node-title"><span class="mono">clinical: ClinicalState</span></div>
                    <div class="obj-node-sub">Pathogenesis, Episode, Treatments</div>
                  </button>
                  <button type="button" class="obj-node" data-obj="VaccineCohort">
                    <div class="obj-node-title"><span class="mono">vaccine + cohort_set</span></div>
                    <div class="obj-node-sub">PEV/BSV/TBV &amp; u32 cohort bitmask</div>
                  </button>
                </div>
              </div>
            </div>
          </div>
        </div>

        <!-- Right: Detailed Struct Field & Rust/C++ Inspector -->
        <div class="card">
          <div class="inspector" id="obj-inspector"></div>
        </div>
      </div>
    </section>

    <!-- ==================== SECTION 3: SIMULATION LIFECYCLE & DUAL CLOCK ==================== -->
    <section id="sec-lifecycle" class="slide-section">
      <div class="section-hdr">
        <div>
          <div class="section-eyebrow">Slide 03 • End-to-End Execution Timeline</div>
          <h2 class="section-title">4-Phase Simulation Lifecycle &amp; Dual-Clock Coordinate System</h2>
          <p class="section-sub">Understanding why OpenMalaria tracks both monotone internal time <span class="mono">clock.now()</span> and intervention-relative time <span class="mono">clock.interv_time()</span>.</p>
        </div>
        <span class="badge badge-violet mono">1t = 5 Days (Base) or 1 Day (PK/PD &amp; Mechanistic)</span>
      </div>

      <div class="card">
        <div class="svg-frame" style="background: var(--bg-subtle); padding: 12px;">
          <svg viewBox="0 0 1200 185" aria-label="Dual Clock Timeline">
            <defs>
              <linearGradient id="tlWarm" x1="0" y1="0" x2="1" y2="0">
                <stop offset="0%" stop-color="#fed7aa"/><stop offset="100%" stop-color="#fdba74"/>
              </linearGradient>
              <linearGradient id="tlCal" x1="0" y1="0" x2="1" y2="0">
                <stop offset="0%" stop-color="#ddd6fe"/><stop offset="100%" stop-color="#c4b5fd"/>
              </linearGradient>
              <linearGradient id="tlMain" x1="0" y1="0" x2="1" y2="0">
                <stop offset="0%" stop-color="#a7f3d0"/><stop offset="100%" stop-color="#6ee7b7"/>
              </linearGradient>
            </defs>
            <!-- Births prior to t=0 -->
            <rect x="24" y="42" width="185" height="58" rx="8" fill="#e2e8f0" stroke="#94a3b8"/>
            <text x="116" y="67" text-anchor="middle" font-size="12" font-weight="700" fill="#1e293b">Initial Cohort Births</text>
            <text x="116" y="86" text-anchor="middle" class="mono" font-size="11" fill="#475569">dob ∈ [−maxAge, 0]</text>

            <!-- Phase 1 Warmup -->
            <rect x="218" y="42" width="335" height="58" rx="8" fill="url(#tlWarm)" stroke="#ea580c" stroke-width="1.6"/>
            <text x="385" y="67" text-anchor="middle" font-size="13" font-weight="800" fill="#7c2d12">Phase 1: One-Lifespan Warmup</text>
            <text x="385" y="86" text-anchor="middle" class="mono" font-size="11" fill="#9a3412">max(max_age, 55y) • Forced Seasonal EIR</text>

            <!-- Phase 2 Calibration -->
            <rect x="562" y="42" width="225" height="58" rx="8" fill="url(#tlCal)" stroke="#7c3aed" stroke-width="1.6"/>
            <text x="674" y="67" text-anchor="middle" font-size="13" font-weight="800" fill="#4c1d95">Phase 2: EIR Calibration</text>
            <text x="674" y="86" text-anchor="middle" class="mono" font-size="11" fill="#5b21b6">initIterate() Scales Vector N_v0</text>

            <!-- Transition marker -->
            <line x1="796" y1="22" x2="796" y2="158" stroke="#dc2626" stroke-width="2.5" stroke-dasharray="5,3"/>
            <text x="796" y="16" text-anchor="middle" class="mono" font-size="11" font-weight="800" fill="#dc2626">begin_main_phase() (interv_time = 0)</text>

            <!-- Phase 3 Main -->
            <rect x="805" y="42" width="370" height="58" rx="8" fill="url(#tlMain)" stroke="#059669" stroke-width="1.8"/>
            <text x="990" y="67" text-anchor="middle" font-size="13" font-weight="800" fill="#064e3b">Phase 3: Main Intervention &amp; Survey Period</text>
            <text x="990" y="86" text-anchor="middle" class="mono" font-size="11" fill="#065f46">Deployments Active • Surveys Recorded → finish()</text>

            <!-- Dual Clock Axis Bars -->
            <text x="24" y="130" class="mono" font-size="11.5" font-weight="700" fill="#334155">clock.now() (Internal Days):</text>
            <text x="222" y="130" class="mono" font-size="11.5" fill="#475569">0d ───────────────────────────► warmup_end ──────────► main_start ──────────────────► end_time</text>
            <text x="24" y="154" class="mono" font-size="11.5" font-weight="700" fill="#dc2626">clock.interv_time() (Main):</text>
            <text x="222" y="154" class="mono" font-size="11.5" fill="#64748b">Negative (SIM_NEVER / inactive) ─────────────────────► 0d (Start Date) ─────────────► Monitoring End</text>
          </svg>
        </div>

        <div class="phase-strip" style="margin-top:16px;" id="phase-cards"></div>
        <div class="inspector" style="margin-top:14px;" id="phase-detail"></div>
      </div>
    </section>

    <!-- ==================== SECTION 4: INTERACTIVE 11-STEP TIMESTEP EXPLORER ==================== -->
    <section id="sec-timestep" class="slide-section">
      <div class="section-hdr">
        <div>
          <div class="section-eyebrow">Slide 04 • Core Simulation Heartbeat</div>
          <h2 class="section-title">Interactive 11-Step Timestep Loop (<span class="mono">SimulationEngine::step_once</span>)</h2>
          <p class="section-sub">Step through the exact execution sequence inside <span class="mono">crates/om-sim/src/engine_step.rs</span> to see why ordering is critical for C++ bit-parity.</p>
        </div>
        <div style="display:flex; gap:8px;">
          <button type="button" class="ctrl-btn" id="step-prev">◀ Prev Step</button>
          <button type="button" class="ctrl-btn active" id="step-next">Next Step ▶</button>
          <button type="button" class="ctrl-btn" id="step-play">⏵ Auto-Walk</button>
        </div>
      </div>

      <div class="grid-tree">
        <!-- Left: 11-Step Interactive Pipeline -->
        <div class="card">
          <div class="step-list" id="step-list"></div>
        </div>

        <!-- Right: Live Step State & Read/Write Matrix -->
        <div class="card" style="display:flex; flex-direction:column; gap:14px;">
          <div class="inspector" id="step-detail"></div>

          <div>
            <div class="layer-label" style="margin-bottom:8px;">Subsystems Touched on Selected Step (<span style="color:var(--blue);">■ Read</span> / <span style="color:var(--emerald);">■ Mutated</span>)</div>
            <div class="obj-node-grid" id="step-touch-grid">
              <div class="obj-node" data-sub="clock"><div class="obj-node-title"><span class="mono">SimClock</span></div><div class="obj-node-sub">ts0, ts1, interv_time</div></div>
              <div class="obj-node" data-sub="mon"><div class="obj-node-title"><span class="mono">Monitoring / Cts</span></div><div class="obj-node-sub">Surveys &amp; ctsout</div></div>
              <div class="obj-node" data-sub="interv"><div class="obj-node-title"><span class="mono">Interventions</span></div><div class="obj-node-sub">Timed &amp; continuous</div></div>
              <div class="obj-node" data-sub="trans"><div class="obj-node-title"><span class="mono">TransmissionModel</span></div><div class="obj-node-sub">Mosquitoes, EIR &amp; κ</div></div>
              <div class="obj-node" data-sub="pop"><div class="obj-node-title"><span class="mono">Population Vec</span></div><div class="obj-node-sub">Turnover &amp; births</div></div>
              <div class="obj-node" data-sub="human"><div class="obj-node-title"><span class="mono">Human Sub-Models</span></div><div class="obj-node-sub">WH, PK/PD, Clinical</div></div>
              <div class="obj-node" data-sub="soa"><div class="obj-node-title"><span class="mono">Scratch Buffers</span></div><div class="obj-node-sub">SoA &amp; HostStepScratch</div></div>
              <div class="obj-node" data-sub="mrng"><div class="obj-node-title"><span class="mono">MasterRng / LocalRng</span></div><div class="obj-node-sub">PRNG stream draws</div></div>
            </div>
          </div>
        </div>
      </div>
    </section>

    <!-- ==================== SECTION 5: HUMAN::UPDATE PIPELINE, SPLIT-BORROW & SOA ==================== -->
    <section id="sec-human-soa" class="slide-section">
      <div class="section-hdr">
        <div>
          <div class="section-eyebrow">Slide 05 • Inside Step 7 &amp; Vector Sweeps</div>
          <h2 class="section-title">Per-Human Inner Pipeline (<span class="mono">Human::update</span>), Split-Borrows &amp; Slide Export</h2>
          <p class="section-sub">How each individual updates infections, PK/PD drug kill, and clinical decisions in one pass without raw pointers or <span class="mono">RefCell</span>.</p>
        </div>
        <a href="docs/infographics/05_architecture_and_timestep_flow.svg" target="_blank" rel="noopener" class="ctrl-btn">Download 16:9 Architecture SVG ↗</a>
      </div>

      <div class="card">
        <div class="card-hdr">
          <div>
            <h3 class="card-title">Inside Step 07: The 8-Stage <span class="mono">Human::update()</span> Pipeline (<span class="mono">crates/om-sim/src/human.rs:225-350</span>)</h3>
            <p class="card-sub">Executed sequentially for each living host in age order using the host's private <span class="mono">self.rng: LocalRng</span></p>
          </div>
          <span class="badge badge-rust mono">Exact C++ Human.cpp:225-275 Order</span>
        </div>
        <div class="subpipe-grid">
          <div class="subpipe-card">
            <strong class="mono">7.1 Death Gate (`age0`)</strong><br/>
            Checks <span class="mono">clinical.is_dead(age0, max_age)</span>. If doomed in a prior step or past maximum age, sets <span class="mono">self.dead = true</span> and exits before drawing any RNG numbers (reaped in Step 08).
          </div>
          <div class="subpipe-card">
            <strong class="mono">7.2 Age Bin &amp; Cohort Sync</strong><br/>
            Advances <span class="mono">monitoring_age_group</span> at <span class="mono">age0</span> and expires timed sub-populations in <span class="mono">cohort_set</span> bitmask (<span class="mono">update_cohort_set</span>).
          </div>
          <div class="subpipe-card">
            <strong class="mono">7.3 Per-Host Entomological EIR</strong><br/>
            Calls <span class="mono">transmission.get_eir(...)</span> into reusable <span class="mono">scratch.eir_i</span> (introduced) and <span class="mono">scratch.eir_l</span> (indigenous), gated by ITN/IRS deterrent factors.
          </div>
          <div class="subpipe-card">
            <strong class="mono">7.4 Expected Blood-Stage Bites</strong><br/>
            Applies PEV pre-erythrocytic vaccine factor &amp; heterogeneity via <span class="mono">inf_incidence.expected_num_new_infections</span>.
          </div>
          <div class="subpipe-card" style="border-left-color: var(--blue);">
            <strong class="mono">7.5 RNG Order: Indigenous First!</strong><br/>
            Samples <span class="mono">n_new_l</span> (indigenous) <em>first</em>, then <span class="mono">n_new_i</span> (introduced) <em>second</em> — matching <span class="mono">Human.cpp:265-266</span> for exact seed parity.
          </div>
          <div class="subpipe-card" style="border-left-color: var(--violet);">
            <strong class="mono">7.6 Within-Host + PK/PD Update</strong><br/>
            Instantiates new infections/broods, evaluates <span class="mono">PatientPkPd</span> drug kill factors (GK15 / Viète cubic) &amp; BSV vaccine, advances parasite densities &amp; immunity, decays drugs.
          </div>
          <div class="subpipe-card" style="border-left-color: var(--emerald);">
            <strong class="mono">7.7 Clinical &amp; Bridge Triggers</strong><br/>
            Evaluates pathogenesis morbidity; runs <span class="mono">ImmediateOutcomes</span>, <span class="mono">DecisionTree5Day</span>, or daily <span class="mono">EventScheduler</span> via <span class="mono">IntervClinicalBridge</span> (medicating PK/PD or deploying triggered components).
          </div>
          <div class="subpipe-card">
            <strong class="mono">7.8 Infant Mortality Tracking</strong><br/>
            Updates Kaplan–Meier <span class="mono">InfantMortality</span> survival/death counts for hosts in infant age intervals.
          </div>
        </div>
      </div>

      <div class="grid-2">
        <div class="card">
          <div class="card-hdr">
            <div>
              <h3 class="card-title">How Safe Rust Solves Cyclic Host Callbacks: Split-Borrow Views</h3>
              <p class="card-sub">In C++, <span class="mono">ClinicalModel</span> held a raw <span class="mono">Human*</span> back-pointer to deploy vaccines/ITNs mid-treatment</p>
            </div>
            <span class="badge badge-blue mono">Zero Raw Pointers • Zero RefCell</span>
          </div>
          <pre class="code-block mono">// crates/om-sim/src/human.rs — Disjoint field projection!
// ClinicalState::update mutates `within_host` AND `rng` directly, while
// simultaneously passing `IntervClinicalBridge` mutable access to
// `vaccine`, `per_host`, and `cohort_set` — verified safe at compile time:
let mut core = IntervHostCore {
    dob: self.dob,
    next_cts_dist: &amp;mut self.next_cts_dist,
    age_group: self.monitoring_age_group,
    cohort_set: &amp;mut self.cohort_set,
    sub_pop_exp: &amp;mut self.sub_pop_exp,
    vaccine: &amp;mut self.vaccine,
    per_host: &amp;mut self.per_host,
    clinical: &amp;mut self.clinical,
};
let mut bridge = IntervClinicalBridge { core: &amp;mut core, ctx: interv_ctx, clock };
clin.update(clinical_cfg, neonatal, &amp;mut bridge, &amp;mut self.rng, &amp;mut self.within_host, ...)?;</pre>
        </div>

        <div class="card">
          <div class="card-hdr">
            <div>
              <h3 class="card-title">Standalone 16:9 Architecture &amp; Timestep Slide (<span class="mono">1600×900 SVG</span>)</h3>
              <p class="card-sub">Ready for PowerPoint, Keynote, or Google Slides (<span class="mono">docs/infographics/05_architecture_and_timestep_flow.svg</span>)</p>
            </div>
          </div>
          <a href="docs/infographics/05_architecture_and_timestep_flow.svg" target="_blank" rel="noopener" class="svg-frame" style="display:block;">
            <img src="docs/infographics/05_architecture_and_timestep_flow.svg" alt="Slide 05 Architecture and Timestep Flow" />
          </a>
        </div>
      </div>
    </section>
  </main>

  <div class="present-dock">
    <button type="button" id="prev-slide">← Prev</button>
    <span id="slide-counter" class="mono">Slide 1 / 5</span>
    <button type="button" id="next-slide">Next →</button>
    <button type="button" id="exit-present" style="background:#dc2626;">Exit Esc</button>
  </div>

  <script>
  (() => {
    // Theme & Presentation Mode
    const htmlEl = document.documentElement;
    const btnTheme = document.getElementById('btn-theme');
    btnTheme.addEventListener('click', () => {
      const next = htmlEl.getAttribute('data-theme') === 'dark' ? 'light' : 'dark';
      htmlEl.setAttribute('data-theme', next);
      btnTheme.textContent = next === 'dark' ? '☀️ Light' : '🌙 Dark';
    });

    const slides = Array.from(document.querySelectorAll('.slide-section'));
    const navBtns = Array.from(document.querySelectorAll('#top-nav .nav-btn'));
    let curSlide = 0;
    function setSlide(idx) {
      curSlide = (idx + slides.length) % slides.length;
      slides.forEach((s, i) => s.classList.toggle('active-slide', i === curSlide));
      navBtns.forEach((b, i) => b.classList.toggle('active', i === curSlide));
      document.getElementById('slide-counter').textContent = `Slide ${curSlide + 1} / ${slides.length}`;
      if (!document.body.classList.contains('present-mode')) {
        slides[curSlide].scrollIntoView({ behavior: 'smooth', block: 'start' });
      }
    }
    document.getElementById('btn-present').addEventListener('click', () => {
      document.body.classList.toggle('present-mode');
      setSlide(curSlide);
    });
    document.getElementById('prev-slide').addEventListener('click', () => setSlide(curSlide - 1));
    document.getElementById('next-slide').addEventListener('click', () => setSlide(curSlide + 1));
    document.getElementById('exit-present').addEventListener('click', () => document.body.classList.remove('present-mode'));
    navBtns.forEach((b, i) => b.addEventListener('click', (e) => {
      if (document.body.classList.contains('present-mode')) {
        e.preventDefault();
        setSlide(i);
      } else {
        navBtns.forEach((nb, j) => nb.classList.toggle('active', j === i));
        curSlide = i;
      }
    }));
    window.addEventListener('keydown', (e) => {
      if (!document.body.classList.contains('present-mode')) return;
      if (e.key === 'ArrowRight' || e.key === 'PageDown') setSlide(curSlide + 1);
      if (e.key === 'ArrowLeft' || e.key === 'PageUp') setSlide(curSlide - 1);
      if (e.key === 'Escape') document.body.classList.remove('present-mode');
    });

    // ==================== 1. CRATE STACK EXPLORER ====================
    const CRATE_LAYERS = [
      {
        layer: 'Layer 5 • User-Facing Interfaces (Python & CLI)',
        crates: [
          {
            name: 'openmalaria-py',
            path: 'bindings/openmalaria-py/',
            cpp: 'New capability (Python PyO3 + NumPy)',
            types: 'Scenario, Simulation, SimulationResult, LocalRng, DecayFunction, DrugRegistry, MolineauxModel, PennyModel, run_batch',
            desc: 'Isolated PyO3 FFI adapter exposing both full simulations (releasing the Python GIL during Rayon batch runs) and individual core sub-models directly to Python/NumPy.'
          },
          {
            name: 'openmalaria-cli',
            path: 'crates/openmalaria-cli/',
            cpp: 'model/CommandLine.cpp + main()',
            types: 'main() -> openmalaria::execute_cli',
            desc: '60-LOC drop-in `openMalaria` CLI binary accepting identical flags (`--scenario`, `--output`, `--ctsout`, `--resource-path`, `--checkpoint`) on top of the safe library.'
          },
          {
            name: 'openmalaria',
            path: 'crates/openmalaria/',
            cpp: 'High-level public Rust facade',
            types: 'Simulation, SimulationBuilder, Scenario, run_seed_sweep, run_batch',
            desc: 'Ergonomic Rust library entry point re-exporting all sub-crates with builder APIs and multi-seed Rayon sweep helpers.'
          }
        ]
      },
      {
        layer: 'Layer 4 • Engine Orchestrator & Population Loop',
        crates: [
          {
            name: 'om-sim',
            path: 'crates/om-sim/',
            cpp: 'model/main.cpp, sim.cpp, Population.cpp, Host/Human.cpp',
            types: 'SimulationEngine, Population, Human, AgeStructure, SoaTransmissionScratch, CheckpointSnapshot',
            desc: 'Owns the complete simulation state, 4-phase lifecycle (init, warmup, EIR calibration, main phase), 11-step timestep loop, stationary demography, and SoA scratch buffers.'
          }
        ]
      },
      {
        layer: 'Layer 3 • Epidemiological Domain Sub-Models',
        crates: [
          {
            name: 'om-interventions',
            path: 'crates/om-interventions/',
            cpp: 'model/interventions/* (ITN, IRS, GVI, Vaccines, MDA/MSAT)',
            types: 'InterventionManager, HumanInterventionComponent, IntervHost, GaussianCopula',
            desc: 'Manages timed mass campaigns, age-based continuous deployments, clinical/patent triggers, cohort recruitment, and correlated multi-intervention Gaussian copulas.'
          },
          {
            name: 'om-transmission',
            path: 'crates/om-transmission/',
            cpp: 'model/Transmission/* (NonVector, VectorModel, Anopheles/*)',
            types: 'TransmissionModel, VectorModel, AnophelesModel, SimpleMPD, PerHostState',
            desc: 'Implements forced/dynamic seasonal EIR, Chitnis multi-species mosquito difference equations, CalcNvO periodic emergence solver, and per-host ITN/IRS biting/resting effects.'
          },
          {
            name: 'om-clinical',
            path: 'crates/om-clinical/',
            cpp: 'model/Clinical/* + Host/NeonatalMortality.cpp',
            types: 'ClinicalConfig, ClinicalState, Episode, CmDecisionTree, EventSchedulerState, InfantMortality',
            desc: 'Evaluates acute morbidity, 5-day ImmediateOutcomes & DecisionTree5Day case management, 1-day EventScheduler hospital/sequelae state machines, and infant/neonatal mortality.'
          },
          {
            name: 'om-within-host',
            path: 'crates/om-within-host/',
            cpp: 'model/Host/WithinHost/* + InfectionIncidenceModel.cpp',
            types: 'WithinHostState, DescriptiveWithinHost, CommonWithinHost, MolineauxInfection, PennyInfection, WHVivax, GenotypeRegistry, Diagnostic',
            desc: 'Models P. falciparum (Descriptive, Empirical AR, Molineaux 50-variant clonal waves, Penny merozoite oscillations) and P. vivax hypnozoite broods, immunity, and diagnostics.'
          }
        ]
      },
      {
        layer: 'Layer 2 • Pharmacology, Schema & Monitoring Stores',
        crates: [
          {
            name: 'om-pkpd',
            path: 'crates/om-pkpd/',
            cpp: 'model/PkPd/* (LSTM DrugModel, Monolix 1c/2c/3c & Conversion)',
            types: 'DrugRegistry, PatientPkPd, LstmDrugType, DoseMap',
            desc: '1-compartment closed-form, 2/3-compartment Monolix ODEs (Viète depressed-cubic analytical roots + GSL GK15 quadrature), and parent→metabolite conversion kinetics.'
          },
          {
            name: 'om-monitoring',
            path: 'crates/om-monitoring/',
            cpp: 'model/mon/* (Survey, Continuous, OutMeasure)',
            types: 'MonitoringState, ContinuousReporter, Measure (89 variants), HostCohorts',
            desc: 'Accumulates all 89 survey measures across age groups & 2^k cohort sets, 31 continuous 5-day streams (`ctsout.txt`), `cpp_g6` formatting, and binary OMOUTBIN v2.'
          },
          {
            name: 'om-schema',
            path: 'crates/om-schema/',
            cpp: 'schema/scenario_50.xsd + xsdcxx/Xerces-C codegen',
            types: 'Scenario, ScenarioBuilder, HealthSystemVariant',
            desc: 'Zero-codegen pure-Rust `roxmltree` + `serde` Schema v50 XML parser, validator, and fluent builder.'
          }
        ]
      },
      {
        layer: 'Layer 1 • Deterministic Math & Bit-Exact PRNG Foundation',
        crates: [
          {
            name: 'om-core',
            path: 'crates/om-core/',
            cpp: 'model/util/* (DecayFunction, AgeGroupInterpolation, Vectors/GSL)',
            types: 'SimClock, SimTime, Parameters, ModelOptions, DecayFunction, AgeGroupInterpolator, gk15_integrate',
            desc: 'Shared time units, 7 intervention decay families, piecewise/linear age splines, Fourier EIR DFT/IDFT, LU linear solver, and 21-digit GSL QAG GK15 adaptive quadrature.'
          },
          {
            name: 'om-rng',
            path: 'crates/om-rng/',
            cpp: 'model/util/random.cpp + GSL 2.8 randist/*',
            types: 'MasterRng, LocalRng, OmChaCha8, OmXoshiro256Plus',
            desc: 'Bit-for-bit identical ChaCha8 & Xoshiro256+ engines and pure-Rust GSL 2.8 variates (Ziggurat/Box–Muller Gaussian, Marsaglia–Tsang Gamma, Beta, LogNormal, Knuth Poisson).'
          }
        ]
      }
    ];

    const crateLayersEl = document.getElementById('crate-layers');
    const crateDetailEl = document.getElementById('crate-detail');
    function renderCrateDetail(c) {
      crateDetailEl.innerHTML = `
        <div style="display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:8px;">
          <span class="mono" style="font-size:17px; font-weight:800; color:var(--blue);">${c.name}</span>
          <span class="badge badge-rust mono">${c.path}</span>
        </div>
        <div style="font-size:13.5px; color:var(--text-primary);">${c.desc}</div>
        <div class="field-item"><span class="field-name mono">Key Rust Types:</span> <span class="mono">${c.types}</span></div>
        <div class="field-item"><span class="field-name mono">Replaces C++:</span> <span class="mono">${c.cpp}</span></div>
      `;
    }
    CRATE_LAYERS.forEach((l, li) => {
      const row = document.createElement('div');
      row.className = 'layer-row';
      row.innerHTML = `<div class="layer-label">${l.layer}</div>`;
      const pills = document.createElement('div');
      pills.className = 'crate-pills';
      l.crates.forEach((c, ci) => {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'crate-btn mono' + (li === 1 && ci === 0 ? ' active' : '');
        b.textContent = c.name;
        b.addEventListener('click', () => {
          crateLayersEl.querySelectorAll('.crate-btn').forEach((x) => x.classList.remove('active'));
          b.classList.add('active');
          renderCrateDetail(c);
        });
        pills.appendChild(b);
        if (li === 1 && ci === 0) renderCrateDetail(c);
      });
      row.appendChild(pills);
      crateLayersEl.appendChild(row);
    });

    // ==================== 2. OBJECT OWNERSHIP INSPECTOR ====================
    const OBJ_DATA = {
      SimulationEngine: {
        title: 'struct SimulationEngine',
        file: 'crates/om-sim/src/engine.rs:58-87',
        cpp: 'model/main.cpp + 15 static singletons',
        summary: 'Single root owner of an OpenMalaria simulation run. Holds immutable scenario registries alongside live mutable state (`SimClock`, `MasterRng`, `Population`, `TransmissionModel`, `MonitoringState`) and reusable scratch buffers.',
        fields: [
          ['clock: SimClock', 'Tracks internal days (ts0, ts1) and intervention-relative days (interv_time).'],
          ['master_rng: MasterRng', 'Root PRNG used only at scenario init and when birthing a new Human::rng.'],
          ['population: Population', 'Owns Vec<Human> in non-increasing age order (oldest at [0]).'],
          ['transmission: TransmissionModel', 'Enum: NonVector(Box<NonVectorModel>) | Vector(Box<VectorModel>).'],
          ['interventions: InterventionManager', 'Schedules timed, continuous, and triggered interventions.'],
          ['mon / continuous', 'Survey accumulator matrix (89 OutMeasures) and 5-day ctsout.txt streams.'],
          ['soa_scratch / host_scratch', 'Pre-allocated Vec<f64> workspaces reused every step with 0 heap allocs.']
        ]
      },
      ScenarioConfigs: {
        title: 'Parameters, ModelOptions & AgeStructure',
        file: 'crates/om-core/ + crates/om-sim/src/demography.rs',
        cpp: 'Parameters.cpp, ModelOptions.cpp, PopulationAgeStructure.cpp',
        summary: 'Parsed and validated once in `SimulationEngine::from_scenario`. Passed by shared `&` reference into step kernels so zero global lookups occur.',
        fields: [
          ['parameters: Parameters', 'Indexed table of calibrated entomological, immunity, and pathogenesis constants.'],
          ['options: ModelOptions', 'Bitset of active Schema v50 model flags (e.g., MOLINEAUX_WITHIN_HOST_MODEL, INDIRECT_MORTALITY_FIX).'],
          ['age_structure: AgeStructure', 'Stationary demographic survival curve M(a) driving initial ages and Step 08 outmigration.']
        ]
      },
      Registries: {
        title: 'GenotypeRegistry, DrugRegistry & DiagnosticRegistry',
        file: 'om-within-host & om-pkpd',
        cpp: 'Genotypes.cpp, PkPdModel.cpp, Diagnostic.cpp',
        summary: 'Shared read-only biological lookup tables referenced by WithinHost, PK/PD, Clinical, and Monitoring.',
        fields: [
          ['genotypes: GenotypeRegistry', 'Cartesian multi-locus parasite haplotypes, initial vs main frequencies, and drug IC50 multipliers.'],
          ['drugs: DrugRegistry', '1-comp, 2-comp, 3-comp, and conversion drug definitions + weight-based dosing tables.'],
          ['diags: DiagnosticRegistry', 'Named deterministic threshold & stochastic sigmoid microscopy/RDT diagnostics (HRP2 aware).']
        ]
      },
      WithinHostConfig: {
        title: 'enum WithinHostConfig',
        file: 'crates/om-within-host/src/model.rs:27-31',
        cpp: 'WHInterface static config fields',
        summary: 'Selects the scenario-wide intra-host parasite dynamics backend without C++ virtual inheritance.',
        fields: [
          ['Descriptive(Box<DescriptiveWhConfig>)', 'Empirical patent duration & log-density tables (AJTMH 2006 base model).'],
          ['Common(Box<CommonWhConfig>)', 'Shared PK/PD + immunity shell over Dummy, Empirical AR, Molineaux (50-variant), or Penny (gametocyte) infections.'],
          ['Vivax(Box<VivaxConfig>)', 'P. vivax blood-stage broods + dormant liver hypnozoite relapse sampler & Primaquine radical cure.']
        ]
      },
      ClinicalConfig: {
        title: 'struct ClinicalConfig & ClinicalVariantConfig',
        file: 'crates/om-clinical/src/model.rs:27-43',
        cpp: 'ClinicalModel + ImmediateOutcomes / DecisionTree5Day / EventScheduler',
        summary: 'Encapsulates health-system memory window, age-specific case fatality rates (CFR), sequelae splines, and the active treatment decision engine (mutated cleanly on `changeHS` interventions).',
        fields: [
          ['ImmediateOutcomes', '5-day parametric treatment-seeking & drug regimen probabilities.'],
          ['DecisionTree5Day', '5-day recursive diagnostic & drug decision tree (`CmDecisionTree`).'],
          ['EventScheduler', '1-day acute clinical state machine with hospital admission (`outside_transmission`), severe outcomes & delayed prescriptions.']
        ]
      },
      SimClockRng: {
        title: 'SimClock & MasterRng',
        file: 'crates/om-core/src/time.rs & crates/om-rng/',
        cpp: 'sim.h / MasterRNG',
        summary: 'Coordinates simulation time (`1t = 1d` or `5d`) and deterministic ChaCha8/Xoshiro256+ seed derivation.',
        fields: [
          ['ts0 / ts1: SimTime', 'Start and end of the active step (`ts1 = ts0 + interval` after Step 04).'],
          ['interv_time: SimTime', 'Negative during warmup/calibration; set to `0` at `begin_main_phase()`.'],
          ['master_rng: MasterRng', 'Spawns independent `LocalRng` streams via `LocalRng::from_master(&mut master_rng)` on each birth.']
        ]
      },
      TransmissionModel: {
        title: 'enum TransmissionModel',
        file: 'crates/om-transmission/src/lib.rs',
        cpp: 'TransmissionModel / NonVectorModel / VectorModel',
        summary: 'Computes per-human entomological inoculation rates (EIR) and updates mosquito vector populations.',
        fields: [
          ['NonVector(Box<NonVectorModel>)', 'Direct seasonal/Fourier EIR schedule with lagged human κ feedback.'],
          ['Vector(Box<VectorModel>)', 'Multi-species Anopheles dynamics (`AnophelesModel` Chitnis equations or `SimpleMPD`), emergence N_v0, resting/host-seeking states O_v & S_v.'],
          ['lagged_kappa: Vec<f64>', 'Ring buffer of human-to-mosquito infectiousness κ over extrinsic incubation delay.']
        ]
      },
      InterventionManager: {
        title: 'struct InterventionManager',
        file: 'crates/om-interventions/src/manager.rs',
        cpp: 'InterventionManager.cpp',
        summary: 'Coordinates all human and vector control rollouts during the main intervention period (`interv_time >= 0`).',
        fields: [
          ['timed: Vec<TimedDeployment>', 'Scheduled mass campaigns (MDA, MSAT, mass ITN/IRS/vaccines, `changeHS`, `changeEIR`, imported infections).'],
          ['continuous: Vec<ContinuousDeployment>', 'Age-targeted EPI/ANC distributions tracked per human via `next_cts_dist`.'],
          ['remove_at: RemoveAtIds', 'Sub-population expiry hooks (`OnFirstInfection`, `OnFirstBout`, `OnFirstTreatment`).']
        ]
      },
      MonitoringState: {
        title: 'MonitoringState & ContinuousReporter',
        file: 'crates/om-monitoring/',
        cpp: 'mon/Survey.cpp, mon/Continuous.cpp',
        summary: 'Stores multi-dimensional `(survey, cohort_subpop, age_group, Measure)` accumulators and 5-day continuous telemetry.',
        fields: [
          ['surveys: Vec<Survey>', 'Accumulates all 89 OutMeasures (nHost, nPatent, nUncomp, nSevere, simulatedEIR, Vector_Nv, etc.).'],
          ['cohorts: CohortRegistry', 'Maps active sub-population ComponentIds onto power-set bitmasks (`cohort_set: u32`).'],
          ['continuous: ContinuousReporter', 'Writes 5-day `ctsout.txt` streams and exposes `continuous_numpy()` in Python.']
        ]
      },
      ScratchBuffers: {
        title: 'SoaTransmissionScratch & HostStepScratch',
        file: 'crates/om-sim/src/population_soa.rs & human.rs',
        cpp: 'Replaced ~400M per-step C++ std::vector heap allocations',
        summary: 'Reusable flat buffers owned by `SimulationEngine` so Steps 05, 07, and 09 run with zero heap allocations.',
        fields: [
          ['SoaTransmissionScratch', 'Contiguous f64 arrays: age_years, rel_avail_age, prob_trans_i, prob_trans_l, tbv_factor, sum_avail, sigma_df, sigma_dif_i/l.'],
          ['HostStepScratch', 'Per-step scratch slices `eir_i`, `eir_l`, and `expired_cohorts` reused across all N humans in Step 07.']
        ]
      },
      Population: {
        title: 'struct Population',
        file: 'crates/om-sim/src/population.rs',
        cpp: 'OM::Population (std::list / std::vector<Host::Human>)',
        summary: 'Maintains a stationary-size `Vec<Human>` sorted strictly from oldest (`index 0`) to youngest newborns (`tail`).',
        fields: [
          ['size: usize', 'Target demographic population size (`popSize` in XML).'],
          ['humans: Vec<Human>', 'Contiguous vector retained in-place on Step 08 (`retain_mut` flushes dead/outmigrated episodes, then pushes newborns at `ts1`).'],
          ['recent_births: i64', 'Tracks replacement births for demographic monitoring measures.']
        ]
      },
      Human: {
        title: 'struct Human',
        file: 'crates/om-sim/src/human.rs:93-106',
        cpp: 'OM::Host::Human',
        summary: 'Self-contained value struct representing one simulated person. Owns all biological sub-states inline (no heap vtable pointers) plus its own `LocalRng`.',
        fields: [
          ['dob: SimTime & dead: bool', 'Date of birth (`age = time - dob`) and deferred death flag for Step 08 reaping.'],
          ['monitoring_age_group: usize', 'Cached survey age-group index updated monotonically in Step 7.2.'],
          ['cohort_set: u32 & sub_pop_exp', 'Bitmask of active cohort memberships and per-component expiration timestamps.'],
          ['rng, per_host, inf_incidence, within_host, clinical, vaccine', 'Six inline sub-model state structs updated in Step 07.']
        ]
      },
      LocalRng: {
        title: 'Human.rng: LocalRng',
        file: 'crates/om-rng/src/lib.rs',
        cpp: 'Human::m_rng (LocalRNG)',
        summary: 'Private Xoshiro256+ state seeded once from `MasterRng` inside `Human::new`. Guarantees that stochastic choices in one person never perturb another person unless coupled through mosquito transmission.',
        fields: [
          ['Birth Draw Sequence (Human::new)', '1) het_sample (Bernoulli draws) -> 2) WithinHostState::new -> 3) Incidence availability -> 4) PerHostState::new.']
        ]
      },
      PerHostState: {
        title: 'Human.per_host: PerHostState',
        file: 'crates/om-transmission/src/per_host.rs',
        cpp: 'OM::Transmission::PerHost',
        summary: 'Stores baseline mosquito attractiveness plus active per-human vector interventions (ITN nets, IRS spraying, GVI deterrents) and hospitalization isolation.',
        fields: [
          ['relative_availability_het: f64', 'Individual baseline biting heterogeneity multiplier sampled at birth.'],
          ['outside_transmission: bool', 'Set `true` while hospitalized in EventScheduler so hospitalized patients neither receive nor transmit bites.'],
          ['active_itv', 'Per-species ITN hole/insecticide state, IRS decay, and GVI biting/resting modifiers.']
        ]
      },
      InfectionIncidence: {
        title: 'Human.inf_incidence: InfectionIncidenceState',
        file: 'crates/om-within-host/src/incidence.rs',
        cpp: 'InfectionIncidenceModel',
        summary: 'Converts entomological inoculation rate (EIR) into newly established blood-stage infections.',
        fields: [
          ['expected_num_new_infections()', 'Applies Smith / NegBin / Baseline susceptibility curve and PEV vaccine protection.'],
          ['sample_num_new_infections()', 'Samples indigenous (`n_new_l`) FIRST, then introduced (`n_new_i`) SECOND (`Human.cpp:265-266`).']
        ]
      },
      WithinHostState: {
        title: 'Human.within_host: WithinHostState',
        file: 'crates/om-within-host/src/model.rs:102-106',
        cpp: 'unique_ptr<WHInterface> (Descriptive / CommonWithinHost / WHVivax)',
        summary: 'Inline enum managing active parasite clones/broods, blood-stage immunity, and `PatientPkPd` drug concentrations.',
        fields: [
          ['Descriptive(DescriptiveWithinHost)', 'Tracks multiplicity of infection, cumulative immunity (h, Y), and patent density draws.'],
          ['Common(CommonWithinHost)', 'Owns `Vec<CommonInfection>` (Dummy/Empirical/Molineaux/Penny) + `PatientPkPd` plasma compartments.'],
          ['Vivax(WHVivax)', 'Owns active blood-stage & dormant liver hypnozoite `VivaxBrood`s with scheduled relapse dates.']
        ]
      },
      ClinicalState: {
        title: 'Human.clinical: ClinicalState',
        file: 'crates/om-clinical/src/model.rs',
        cpp: 'unique_ptr<ClinicalModel>',
        summary: 'Evaluates pathogenesis presentation (uncomplicated vs severe malaria vs coinfections), executes case management trees, buffers multi-step `Episode` reports, and tracks indirect/direct mortality (`doomed`).',
        fields: [
          ['latest_event: Episode', 'Buffers ongoing clinical episode within health-system memory (`hs_memory`); flushed on expiry or death.'],
          ['variant: ClinicalVariantState', 'Holds 5-day treatment-seeking state or 1-day `EventSchedulerState` hospital/medication queue.']
        ]
      },
      VaccineCohort: {
        title: 'Human.vaccine & Sub-Population Cohorts',
        file: 'crates/om-within-host/src/vaccine_state.rs',
        cpp: 'PerHumanVaccine + Human::subPopExp',
        summary: 'Tracks per-individual vaccine efficacy decay (`PEV`, `BSV`, `TBV`) and sub-population membership (`BTreeMap<ComponentId, SimTime>`).',
        fields: [
          ['PerHumanVaccine', 'Stores dose count, last vaccination time,initial efficacy, and sampled heterogeneity factor per vaccine type.'],
          ['sub_pop_exp & cohort_set', 'Maintains exact synchronization between expiring intervention memberships and monitoring cohort bitmasks.']
        ]
      }
    };

    function selectObj(key) {
      const info = OBJ_DATA[key];
      if (!info) return;
      document.querySelectorAll('[data-obj]').forEach((el) => {
        el.classList.toggle('active', el.dataset.obj === key);
      });
      document.getElementById('obj-inspector').innerHTML = `
        <div>
          <span class="badge badge-rust mono">${info.file}</span>
          <h3 style="margin:8px 0 4px; font-size:18px; font-weight:800;" class="mono">${info.title}</h3>
          <div style="font-size:12px; color:var(--text-muted);" class="mono">C++ Counterpart: ${info.cpp}</div>
        </div>
        <p style="margin:0; font-size:13.5px; color:var(--text-secondary);">${info.summary}</p>
        <ul class="field-list">
          ${info.fields.map(([fn, fd]) => `<li class="field-item"><div class="field-name mono">${fn}</div><div style="color:var(--text-secondary); margin-top:2px;">${fd}</div></li>`).join('')}
        </ul>
      `;
    }
    document.querySelectorAll('[data-obj]').forEach((btn) => {
      btn.addEventListener('click', () => selectObj(btn.dataset.obj));
    });
    selectObj('SimulationEngine');

    // ==================== 3. LIFECYCLE PHASES ====================
    const PHASES = [
      {
        title: '1. from_scenario() Init',
        tag: 't = 0, interv < 0',
        file: 'engine.rs:92-235',
        detail: 'Validates Schema v50 XML and constructs all registries and sub-models in exact C++ `main.cpp:150-208` order so `MasterRng` draws match bit-for-bit: `GenotypeRegistry` → `MasterRng` → `SimClock` → `Parameters` → `ModelOptions` → `DiagnosticRegistry` → `DrugRegistry` → `MonitoringState` → `PerHostConfig` → `WithinHostConfig` → `TransmissionModel` → `ContinuousReporter` → `InterventionManager` → `ClinicalConfig`.'
      },
      {
        title: '2. run_warmup() Spin-Up',
        tag: 'max(maxAge, 55y)',
        file: 'engine.rs:238-265',
        detail: 'Calls `Population::create_initial_humans` (birthing hosts from oldest `max_tsteps - 1` down to `0`) and `VectorModel::init2`, then executes `step_once` for one full human lifespan (at least 55 years unless `ForcedEIR`). Uses the C++ lifespan skip optimization (`if human.dob + max_human_age >= human_warmup_length`) so individuals who will die before warmup ends skip expensive inner updates.'
      },
      {
        title: '3. calibrate_eir() Loop',
        tag: 'initIterate() > 0',
        file: 'engine.rs:268-279',
        detail: 'In dynamic vector mode, repeatedly calls `TransmissionModel::init_iterate(&clock)` to adjust mosquito emergence rates `N_v0` and runs multi-year equilibration phases until simulated entomological EIR converges to the target seasonal Fourier curve.'
      },
      {
        title: '4. begin_main_phase() → finish()',
        tag: 'interv_time = 0..end',
        file: 'engine.rs:283-329',
        detail: 'Transitions `clock.begin_intervention_period()` (`interv_time = 0`), switches `GenotypeRegistry` to main-phase allele frequencies, resets `InfantMortality` & `recent_births`, summarizes warmup transmission BEFORE `mon.init_main_sim()`, runs the intervention period, and finally flushes all pending `ClinicalState` episodes in `finish()`.'
      }
    ];
    const phaseCardsEl = document.getElementById('phase-cards');
    const phaseDetailEl = document.getElementById('phase-detail');
    function renderPhase(idx) {
      const p = PHASES[idx];
      phaseCardsEl.querySelectorAll('.phase-card').forEach((c, i) => c.classList.toggle('active', i === idx));
      phaseDetailEl.innerHTML = `
        <div style="display:flex; justify-content:space-between; align-items:center;">
          <strong style="font-size:15px;">${p.title}</strong>
          <span class="badge badge-violet mono">${p.file} • ${p.tag}</span>
        </div>
        <div style="font-size:13.5px; color:var(--text-secondary);">${p.detail}</div>
      `;
    }
    PHASES.forEach((p, i) => {
      const div = document.createElement('div');
      div.className = 'phase-card' + (i === 0 ? ' active' : '');
      div.innerHTML = `<div class="mono" style="font-size:11px; color:var(--rust); font-weight:700;">${p.tag}</div><div style="font-weight:800; margin-top:4px;">${p.title}</div>`;
      div.addEventListener('click', () => renderPhase(i));
      phaseCardsEl.appendChild(div);
    });
    renderPhase(0);

    // ==================== 4. 11-STEP TIMESTEP EXPLORER ====================
    const STEPS = [
      {
        num: '01', color: '#0284c7',
        title: 'Continuous Reporting (`continuous.update`)',
        code: 'self.continuous.update(&self.clock, &mut src); // engine_step.rs:97-108',
        read: ['clock', 'pop', 'trans'], mut: ['mon', 'human'],
        rng: 'Monitoring diagnostic may draw from `Human.rng` when evaluating patent hosts.',
        why: 'Runs at `ts0` BEFORE `clock.start_update()` so `ctsout.txt` records the state at the start of the step (and resets `cts_new_infections` per reporting period).'
      },
      {
        num: '02', color: '#2563eb',
        title: 'Survey Summarization (`if interv_date == next_survey_date`)',
        code: 'for human in &mut self.population.humans { human.summarize(...); }\nself.transmission.summarize(...); self.mon.conclude_survey();',
        read: ['clock'], mut: ['mon', 'human', 'trans'],
        rng: 'Uses `Human.rng` if the monitoring diagnostic is stochastic; may trigger `OnFirstInfection` cohort removal.',
        why: 'Surveys snapshot host prevalence, parasite densities, and vector EIR on exact `<surveyTime>` dates before interventions or step updates advance the clock.'
      },
      {
        num: '03', color: '#7c3aed',
        title: 'Deploy Interventions (`if interv_time >= 0`)',
        code: 'self.interventions.deploy(&mut host_views, &self.clock, ...)?; // engine_step.rs:131-152',
        read: ['clock'], mut: ['interv', 'human', 'trans', 'mon'],
        rng: 'Draws from `Human.rng` (coverage, Gaussian copulas, RDTs in MSAT) or `MasterRng` (imported infections).',
        why: 'Inactive during warmup (`interv_time < 0`). Projects humans into split-borrow `IntervHost` views to deploy timed campaigns (ITN, IRS, MDA, vaccines, `changeHS`, `changeEIR`) and continuous age-based EPI doses.'
      },
      {
        num: '04', color: '#475569',
        title: 'Start Clock Update (`clock.start_update()`)',
        code: 'self.clock.start_update(); // sets ts1 = ts0 + interval',
        read: [], mut: ['clock'],
        rng: 'Deterministic (0 RNG draws).',
        why: 'Advances `ts1` by `interval` (1 day or 5 days) while keeping `ts0` at the step start — allowing downstream sub-models to query either `age(ts0)` or `age(ts1)` exactly like C++ `sim::ts0()` and `sim::ts1()`.'
      },
      {
        num: '05', color: '#059669',
        title: 'Vector Mosquito Population Step (`population.vector_update`)',
        code: 'self.population.vector_update(&self.clock, &mut self.transmission, ..., &mut self.soa_scratch)?;',
        read: ['clock', 'pop', 'human'], mut: ['trans', 'soa'],
        rng: 'Deterministic ODE/difference sweep (0 RNG draws).',
        why: 'Sweeps all hosts using `SoaTransmissionScratch` (gating out hospitalized `outside_transmission` hosts), aggregates biting/resting/infectiousness (`sum_avail`, `sigma_df`, `sigma_dif_i/l`, `sigma_dff`), and advances each Anopheles species by 1 step.'
      },
      {
        num: '06', color: '#0d9488',
        title: 'Maternal Prevalence & Neonatal Mortality (`update_neonatal_mortality`)',
        code: 'self.population.update_neonatal_mortality(&self.clock, &mut self.neonatal);',
        read: ['clock', 'pop'], mut: ['human'],
        rng: 'Tests patent parasitemia in `[20y, 25y)` hosts via `human.rng`.',
        why: 'Exploits the age-sorted `Vec<Human>` (breaking early once `age < 20y`) to compute maternal malaria prevalence determining neonatal death risk for newborns.'
      },
      {
        num: '07', color: '#ea580c',
        title: 'Per-Human Biological & Clinical Step (`Human::update` × N)',
        code: 'for human in &mut self.population.humans {\n    if human.dob + max_human_age >= hw_len { human.update(...)?; }\n}',
        read: ['clock', 'interv'], mut: ['human', 'trans', 'mon', 'soa', 'mrng'],
        rng: 'Each host draws exclusively from its private `human.rng: LocalRng` (indigenous infections before introduced!).',
        why: 'Core individual-based update: death check → age/cohort update → `get_eir` → new infections → within-host parasite & PK/PD drug update → pathogenesis & clinical treatment tree → infant mortality.'
      },
      {
        num: '08', color: '#d97706',
        title: 'Demographic Turnover & Replacement Births (`population.update`)',
        code: 'self.population.update(&self.age_structure, &self.clock, &mut self.master_rng, ...)?;',
        read: ['clock'], mut: ['pop', 'human', 'mon', 'mrng'],
        rng: 'Draws from `MasterRng` ONLY to seed `LocalRng::from_master` for each newborn replacement.',
        why: 'Uses `retain_mut` to remove dead or outmigrated hosts (`cum_pop >= target_cum_pop`), flushing their pending `ClinicalState` episodes FIRST (matching C++ `~ClinicalModel()`), then appends newborns with `dob = ts1` to maintain constant `pop_size`.'
      },
      {
        num: '09', color: '#059669',
        title: 'Human-to-Mosquito Infectiousness (`population.update_kappa`)',
        code: 'self.population.update_kappa(&self.clock, &mut self.transmission, ..., &mut self.soa_scratch)?;',
        read: ['clock', 'pop', 'human'], mut: ['trans', 'soa'],
        rng: 'Deterministic SoA reduction (0 RNG draws).',
        why: 'Computes availability-weighted gametocyte transmission probability across the updated post-turnover population (including TBV transmission-blocking vaccine effects) and writes `lagged_kappa`.'
      },
      {
        num: '10', color: '#2563eb',
        title: 'Accumulate Adult EIR (`transmission.survey_eir`)',
        code: 'self.transmission.survey_eir(&self.clock);',
        read: ['clock'], mut: ['trans'],
        rng: 'Deterministic accumulator update (0 RNG draws).',
        why: 'Accumulates step input and simulated adult EIR totals so the next survey (Step 02) can report mean `inputEIR` and `simulatedEIR`.'
      },
      {
        num: '11', color: '#475569',
        title: 'Conclude Clock Step (`clock.end_update()`)',
        code: 'self.clock.end_update(); // sets ts0 = ts1, advances interv_time',
        read: [], mut: ['clock'],
        rng: 'Deterministic (0 RNG draws).',
        why: 'Commits `ts0 = ts1` and increments `interv_time` (once in the main phase), completing the timestep invariant before the `while clock.now() < end_time` loop repeats.'
      }
    ];

    const stepListEl = document.getElementById('step-list');
    const stepDetailEl = document.getElementById('step-detail');
    let curStep = 6; // Default highlight Step 07 (Per-Human Update) or Step 01; let's start at Step 01 (index 0)
    curStep = 0;
    let playTimer = null;

    function selectStep(idx) {
      curStep = (idx + STEPS.length) % STEPS.length;
      const st = STEPS[curStep];
      stepListEl.querySelectorAll('.step-item').forEach((el, i) => el.classList.toggle('active', i === curStep));
      stepDetailEl.innerHTML = `
        <div style="display:flex; justify-content:space-between; align-items:center; gap:8px;">
          <span class="badge badge-rust mono">STEP ${st.num} / 11</span>
          <span class="mono" style="font-size:11.5px; color:var(--text-muted);">crates/om-sim/src/engine_step.rs</span>
        </div>
        <h3 style="margin:2px 0; font-size:17px; font-weight:800;">${st.title}</h3>
        <pre class="code-block mono">${st.code}</pre>
        <div class="field-item"><span class="field-name mono">Why Order Matters:</span> ${st.why}</div>
        <div class="field-item"><span class="field-name mono">PRNG Discipline:</span> ${st.rng}</div>
      `;
      document.querySelectorAll('#step-touch-grid .obj-node').forEach((node) => {
        const sub = node.dataset.sub;
        node.classList.remove('read-now', 'mutated-now');
        if (st.mut.includes(sub)) node.classList.add('mutated-now');
        else if (st.read.includes(sub)) node.classList.add('read-now');
      });
    }

    STEPS.forEach((st, i) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'step-item';
      btn.innerHTML = `
        <span class="step-num mono" style="background:${st.color};">${st.num}</span>
        <div>
          <div style="font-size:13px; font-weight:700;">${st.title}</div>
        </div>
      `;
      btn.addEventListener('click', () => {
        stopAuto();
        selectStep(i);
      });
      stepListEl.appendChild(btn);
    });

    function stopAuto() {
      if (playTimer) {
        clearInterval(playTimer);
        playTimer = null;
        document.getElementById('step-play').textContent = '⏵ Auto-Walk';
      }
    }
    document.getElementById('step-prev').addEventListener('click', () => { stopAuto(); selectStep(curStep - 1); });
    document.getElementById('step-next').addEventListener('click', () => { stopAuto(); selectStep(curStep + 1); });
    document.getElementById('step-play').addEventListener('click', () => {
      if (playTimer) {
        stopAuto();
      } else {
        document.getElementById('step-play').textContent = '⏸ Pause';
        playTimer = setInterval(() => selectStep(curStep + 1), 2400);
      }
    });
    selectStep(0);
  })();
  </script>
</body>
</html>
"""


def main() -> None:
    OUT_SVG.parent.mkdir(parents=True, exist_ok=True)
    svg_txt = build_slide_05_svg()
    OUT_SVG.write_text(svg_txt, encoding="utf-8")
    print(f"Rendered verified 16:9 architecture SVG -> {OUT_SVG.relative_to(REPO_ROOT)}")

    OUT_HTML.write_text(HTML_DOC, encoding="utf-8")
    print(f"Rendered interactive architecture & timestep flow deck -> {OUT_HTML.relative_to(REPO_ROOT)} ({len(HTML_DOC):,} bytes)")

    # Cross-link validation_infographic.html & migration_infographic.html
    val_path = REPO_ROOT / "validation_infographic.html"
    if val_path.is_file():
        val_txt = val_path.read_text(encoding="utf-8")
        target = '<a href="migration_infographic.html"'
        arch_link = '<a href="architecture_infographic.html" class="ctrl-btn" title="Open Object Structure &amp; Timestep Flow Guide">🏗️ Object &amp; Step Flow ↗</a>\n      '
        if "architecture_infographic.html" not in val_txt and target in val_txt:
            val_txt = val_txt.replace(target, arch_link + target, 1)
            val_path.write_text(val_txt, encoding="utf-8")
            print("Cross-linked architecture_infographic.html in validation_infographic.html.")

    mig_path = REPO_ROOT / "migration_infographic.html"
    if mig_path.is_file():
        mig_txt = mig_path.read_text(encoding="utf-8")
        target = '<a href="validation_infographic.html"'
        arch_link = (
            '<a href="architecture_infographic.html" class="theme-toggle" '
            'style="text-decoration:none; font-weight:700; color:var(--accent-primary);" '
            'title="Open Object Structure &amp; Timestep Execution Flow Guide">'
            '🏗️ Architecture &amp; Flow ↗</a>\n        '
        )
        if "architecture_infographic.html" not in mig_txt and target in mig_txt:
            mig_txt = mig_txt.replace(target, arch_link + target, 1)
            mig_path.write_text(mig_txt, encoding="utf-8")
            print("Cross-linked architecture_infographic.html in migration_infographic.html.")


if __name__ == "__main__":
    main()
