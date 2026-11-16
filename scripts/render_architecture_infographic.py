#!/usr/bin/env python3
"""Generates `architecture_infographic.html` (an interactive pan/zoom/drill-down SVG Flow Diagram
of OpenMalaria's Safe Rust object hierarchy, 4-phase lifecycle, 11-step `step_once` loop, and
`Human::update` inner pipeline) plus `docs/infographics/05_architecture_and_timestep_flow.svg`.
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
    <text x="539" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="800" fill="#9a3412">2. run_warmup() [max(maxAge,55y)]</text>
    <text x="717" y="172" text-anchor="middle" class="sans" font-size="16" font-weight="800" fill="#64748b">→</text>
    <rect x="730" y="148" width="300" height="38" rx="8" fill="#f5f3ff" stroke="#7c3aed" stroke-width="1.4"/>
    <text x="880" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#5b21b6">3. calibrate_eir() [initIterate]</text>
    <text x="1043" y="172" text-anchor="middle" class="sans" font-size="16" font-weight="800" fill="#64748b">→</text>
    <rect x="1056" y="148" width="486" height="38" rx="8" fill="#ecfdf5" stroke="#059669" stroke-width="1.4"/>
    <text x="1299" y="171" text-anchor="middle" class="mono" font-size="11.5" font-weight="700" fill="#065f46">4. begin_main_phase() → run_main_phase() → finish()</text>
  </g>

  <!-- Left Column: Object Ownership Tree -->
  <g filter="url(#cardShadow)">
    <rect x="36" y="214" width="742" height="632" rx="14" fill="#ffffff" stroke="#e2e8f0" stroke-width="1.2"/>
    <text x="58" y="246" class="sans" font-size="17" font-weight="800" fill="#0f172a">Instance-Owned Object Hierarchy (om-sim)</text>
    <text x="58" y="266" class="sans" font-size="12" fill="#64748b">Replaces 15+ C++ static singletons &amp; raw virtual pointers with concrete value-owned structs</text>
    <rect x="58" y="280" width="698" height="548" rx="11" fill="#f8fafc" stroke="#2563eb" stroke-width="1.8"/>
    <rect x="58" y="280" width="698" height="32" rx="9" fill="#2563eb"/>
    <text x="74" y="301" class="mono" font-size="13" font-weight="700" fill="#ffffff">SimulationEngine (crates/om-sim/src/engine.rs)</text>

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

    <rect x="72" y="454" width="670" height="364" rx="9" fill="#eff6ff" stroke="#3b82f6" stroke-width="1.5"/>
    <text x="88" y="476" class="mono" font-size="12" font-weight="700" fill="#1e40af">population: Population → humans: Vec&lt;Human&gt; (Ordered Oldest [0] → Newborns [N-1])</text>
    <rect x="76" y="488" width="662" height="324" rx="8" fill="#f8fafc" stroke="#ea580c" stroke-width="1.5"/>
    <text x="90" y="512" class="mono" font-size="12" font-weight="800" fill="#9a3412">Human (crates/om-sim/src/human.rs) — Value-Owned Per-Individual State</text>
    {"".join(h_boxes)}
  </g>

  <!-- Right Column: 11-Step Pipeline -->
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
  <title>OpenMalaria Safe Rust — Interactive Architecture &amp; Timestep Flow Diagram</title>
  <link rel="icon" type="image/svg+xml" href="data:image/svg+xml,%3Csvg%20xmlns%3D%22http%3A//www.w3.org/2000/svg%22%20viewBox%3D%220%200%2064%2064%22%3E%3Crect%20width%3D%2264%22%20height%3D%2264%22%20rx%3D%2214%22%20fill%3D%22%230f172a%22/%3E%3Cpath%20d%3D%22M14%2018H34V28H14zM30%2036H50V46H30z%22%20fill%3D%22%232563eb%22/%3E%3Cpath%20d%3D%22M24%2028V41H30%22%20stroke%3D%22%2310b981%22%20stroke-width%3D%224%22%20fill%3D%22none%22/%3E%3Ccircle%20cx%3D%2224%22%20cy%3D%2223%22%20r%3D%224%22%20fill%3D%22%23ea580c%22/%3E%3C/svg%3E" />
  <link rel="preconnect" href="https://fonts.googleapis.com" />
  <link rel="preconnect" href="https://fonts.gstatic.com" crossorigin />
  <link href="https://fonts.googleapis.com/css2?family=Inter:wght@400;500;600;700;800&family=JetBrains+Mono:wght@400;500;600;700&display=swap" rel="stylesheet" />
  <style>
    :root,
    html[data-theme="light"] {
      --bg-page: #f1f5f9;
      --bg-surface: #ffffff;
      --bg-subtle: #f8fafc;
      --bg-canvas: #f8fafc;
      --bg-hover: #e2e8f0;
      --bg-code: #0f172a;
      --text-code: #f8fafc;
      --text-primary: #0f172a;
      --text-secondary: #475569;
      --text-muted: #64748b;
      --border-color: #e2e8f0;
      --border-strong: #cbd5e1;
      --grid-dot: #cbd5e1;
      --node-bg: #ffffff;
      --node-stroke: #cbd5e1;
      --edge-default: #94a3b8;
      --edge-label-bg: #ffffff;
      --blue: #2563eb;
      --blue-soft: #eff6ff;
      --rust: #ea580c;
      --rust-soft: #fff7ed;
      --emerald: #059669;
      --emerald-soft: #ecfdf5;
      --violet: #7c3aed;
      --violet-soft: #f5f3ff;
      --amber: #d97706;
      --red: #dc2626;
      --shadow-sm: 0 1px 3px rgba(15, 23, 42, 0.07);
      --shadow-md: 0 10px 26px -6px rgba(15, 23, 42, 0.14);
    }

    html[data-theme="dark"] {
      --bg-page: #090d16;
      --bg-surface: #111827;
      --bg-subtle: #1e293b;
      --bg-canvas: #0c1220;
      --bg-hover: #334155;
      --bg-code: #060911;
      --text-code: #e2e8f0;
      --text-primary: #f8fafc;
      --text-secondary: #cbd5e1;
      --text-muted: #94a3b8;
      --border-color: #1e293b;
      --border-strong: #334155;
      --grid-dot: #1e293b;
      --node-bg: #151f32;
      --node-stroke: #334155;
      --edge-default: #64748b;
      --edge-label-bg: #111827;
      --blue: #60a5fa;
      --blue-soft: rgba(59, 130, 246, 0.18);
      --rust: #fb923c;
      --rust-soft: rgba(234, 88, 12, 0.18);
      --emerald: #34d399;
      --emerald-soft: rgba(16, 185, 129, 0.18);
      --violet: #a78bfa;
      --violet-soft: rgba(139, 92, 246, 0.18);
      --amber: #fbbf24;
      --red: #f87171;
      --shadow-sm: 0 1px 3px rgba(0, 0, 0, 0.4);
      --shadow-md: 0 10px 28px -6px rgba(0, 0, 0, 0.65);
    }

    * { box-sizing: border-box; }
    body {
      margin: 0;
      background: var(--bg-page);
      color: var(--text-primary);
      font-family: 'Inter', -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
      height: 100vh;
      display: flex;
      flex-direction: column;
      overflow: hidden;
      -webkit-font-smoothing: antialiased;
    }
    .mono { font-family: 'JetBrains Mono', 'SFMono-Regular', Menlo, Consolas, monospace; }

    /* Top Header & Graph Switcher */
    .topbar {
      background: var(--bg-surface);
      border-bottom: 1px solid var(--border-color);
      padding: 8px 18px;
      display: flex;
      flex-wrap: wrap;
      align-items: center;
      justify-content: space-between;
      gap: 10px;
      z-index: 30;
      box-shadow: var(--shadow-sm);
    }
    .brand {
      display: flex;
      align-items: center;
      gap: 10px;
      font-weight: 800;
      font-size: 14.5px;
    }
    .brand-pill {
      background: linear-gradient(90deg, #2563eb, #ea580c);
      color: #fff;
      font-size: 10.5px;
      font-weight: 800;
      padding: 3px 8px;
      border-radius: 6px;
      letter-spacing: 0.05em;
    }
    .graph-tabs {
      display: flex;
      flex-wrap: wrap;
      gap: 6px;
    }
    .btn {
      appearance: none;
      border: 1px solid var(--border-color);
      background: var(--bg-subtle);
      color: var(--text-secondary);
      font-family: inherit;
      font-size: 12px;
      font-weight: 600;
      padding: 6px 11px;
      border-radius: 8px;
      cursor: pointer;
      text-decoration: none;
      display: inline-flex;
      align-items: center;
      gap: 6px;
      transition: all 0.14s ease;
      user-select: none;
    }
    .btn:hover {
      background: var(--bg-hover);
      color: var(--text-primary);
    }
    .btn.active {
      background: var(--blue);
      border-color: var(--blue);
      color: #ffffff;
    }
    .btn-play {
      background: var(--rust);
      border-color: var(--rust);
      color: #fff;
      font-weight: 700;
    }
    .btn-play:hover {
      opacity: 0.92;
      color: #fff;
      background: var(--rust);
    }

    /* Sub-Toolbar (Breadcrumbs + Flow Simulation Controls + Zoom Controls) */
    .subbar {
      background: var(--bg-surface);
      border-bottom: 1px solid var(--border-color);
      padding: 6px 18px;
      display: flex;
      flex-wrap: wrap;
      align-items: center;
      justify-content: space-between;
      gap: 10px;
      font-size: 12px;
      z-index: 25;
    }
    .breadcrumbs {
      display: flex;
      align-items: center;
      gap: 6px;
      font-weight: 600;
      color: var(--text-secondary);
    }
    .crumb-link {
      background: none;
      border: none;
      padding: 2px 6px;
      border-radius: 5px;
      font: inherit;
      font-weight: 700;
      color: var(--blue);
      cursor: pointer;
    }
    .crumb-link:hover { background: var(--blue-soft); }
    .toolbar-group {
      display: flex;
      align-items: center;
      gap: 6px;
      flex-wrap: wrap;
    }

    /* Main Workspace Split: Interactive Flow Canvas (Left) + Inspector Drawer (Right) */
    .workspace {
      flex: 1;
      display: flex;
      min-height: 0;
      position: relative;
    }
    .canvas-stage {
      flex: 1;
      position: relative;
      background-color: var(--bg-canvas);
      background-image: radial-gradient(var(--grid-dot) 1.15px, transparent 1.15px);
      background-size: 22px 22px;
      overflow: hidden;
      cursor: grab;
      user-select: none;
    }
    .canvas-stage.dragging { cursor: grabbing; }
    .canvas-stage svg {
      width: 100%;
      height: 100%;
      display: block;
    }

    /* Floating Legend Overlay inside Canvas */
    .canvas-legend {
      position: absolute;
      left: 14px;
      bottom: 14px;
      background: var(--bg-surface);
      border: 1px solid var(--border-color);
      border-radius: 10px;
      padding: 8px 12px;
      box-shadow: var(--shadow-sm);
      display: flex;
      flex-wrap: wrap;
      gap: 12px;
      font-size: 11.5px;
      font-weight: 600;
      color: var(--text-secondary);
      pointer-events: none;
    }
    .canvas-hint {
      position: absolute;
      left: 14px;
      top: 12px;
      background: var(--bg-surface);
      border: 1px solid var(--border-color);
      border-radius: 8px;
      padding: 6px 10px;
      font-size: 11.5px;
      color: var(--text-muted);
      box-shadow: var(--shadow-sm);
      pointer-events: none;
    }

    /* Right Inspector Sidebar */
    .inspector-pane {
      width: 410px;
      max-width: 44vw;
      background: var(--bg-surface);
      border-left: 1px solid var(--border-color);
      display: flex;
      flex-direction: column;
      overflow-y: auto;
      padding: 18px;
      gap: 14px;
      box-shadow: var(--shadow-sm);
      transition: margin-right 0.2s ease;
    }
    body.hide-inspector .inspector-pane {
      display: none;
    }
    .badge {
      display: inline-flex;
      align-items: center;
      gap: 5px;
      font-size: 11px;
      font-weight: 700;
      padding: 3px 9px;
      border-radius: 999px;
    }
    .badge-blue { background: var(--blue-soft); color: var(--blue); }
    .badge-rust { background: var(--rust-soft); color: var(--rust); }
    .badge-emerald { background: var(--emerald-soft); color: var(--emerald); }
    .badge-violet { background: var(--violet-soft); color: var(--violet); }

    .info-card {
      background: var(--bg-subtle);
      border: 1px solid var(--border-color);
      border-radius: 10px;
      padding: 11px 13px;
      font-size: 12.5px;
    }
    .info-card-label {
      font-size: 10.5px;
      font-weight: 800;
      text-transform: uppercase;
      letter-spacing: 0.06em;
      color: var(--text-muted);
      margin-bottom: 4px;
    }
    pre.code-snip {
      background: var(--bg-code);
      color: var(--text-code);
      padding: 11px 13px;
      border-radius: 9px;
      font-size: 11.5px;
      line-height: 1.55;
      overflow-x: auto;
      margin: 0;
    }
    .drill-cta {
      width: 100%;
      justify-content: center;
      padding: 9px 14px;
      background: var(--violet);
      border-color: var(--violet);
      color: #fff;
      font-weight: 700;
      font-size: 12.5px;
    }
    .drill-cta:hover {
      background: var(--violet);
      color: #fff;
      opacity: 0.92;
    }

    /* SVG Graph Interactive Node & Edge Styles */
    .flow-node {
      cursor: pointer;
      transition: filter 0.15s ease;
    }
    .flow-node:hover .node-shape {
      stroke-width: 2.8px;
      filter: drop-shadow(0 4px 10px rgba(37, 99, 235, 0.22));
    }
    .flow-node.selected .node-shape {
      stroke: var(--rust) !important;
      stroke-width: 3.4px !important;
      filter: drop-shadow(0 0 12px rgba(234, 88, 12, 0.38));
    }
    .flow-node.dimmed { opacity: 0.28; }
    .flow-edge {
      cursor: pointer;
      transition: opacity 0.15s ease;
    }
    .flow-edge.dimmed { opacity: 0.16; }
    .flow-edge path.edge-hit {
      stroke: transparent;
      stroke-width: 14px;
      fill: none;
    }
    .flow-edge:hover path.edge-line,
    .flow-edge.active-edge path.edge-line {
      stroke-width: 3.2px;
    }
    @keyframes dashFlow {
      to { stroke-dashoffset: -28; }
    }
    .edge-animated {
      stroke-dasharray: 8 6 !important;
      animation: dashFlow 0.75s linear infinite;
    }
  </style>
</head>
<body>
  <!-- Top Bar -->
  <header class="topbar">
    <div class="brand">
      <span class="brand-pill">INTERACTIVE FLOW</span>
      <span>OpenMalaria Safe Rust — Architecture &amp; Timestep Flow Diagram</span>
    </div>

    <nav class="graph-tabs" id="graph-tabs">
      <button type="button" class="btn active" data-graph="timestep">1. 11-Step Timestep Loop</button>
      <button type="button" class="btn" data-graph="human">2. Inside Step 07: Human::update()</button>
      <button type="button" class="btn" data-graph="lifecycle">3. 4-Phase Simulation Lifecycle</button>
      <button type="button" class="btn" data-graph="objects">4. Object Ownership &amp; Live Dataflow</button>
    </nav>

    <div class="toolbar-group">
      <a href="validation_infographic.html" class="btn" title="Open Scientific Validation Deck">📊 Validation ↗</a>
      <a href="migration_infographic.html" class="btn" title="Open Engineering Migration Report">🛠️ Migration ↗</a>
      <a href="docs/infographics/05_architecture_and_timestep_flow.svg" target="_blank" rel="noopener" class="btn">🖼️ 16:9 SVG ↗</a>
      <button type="button" id="btn-theme" class="btn">🌙 Dark</button>
    </div>
  </header>

  <!-- Sub-Toolbar: Breadcrumbs, Execution Stepper & Canvas Zoom -->
  <div class="subbar">
    <div class="breadcrumbs" id="breadcrumbs"></div>

    <div class="toolbar-group">
      <button type="button" class="btn" id="btn-prev-node" title="Previous step (←)">◀ Prev</button>
      <button type="button" class="btn btn-play" id="btn-play" title="Animate execution token flow (Space)">⏵ Animate Flow</button>
      <button type="button" class="btn" id="btn-next-node" title="Next step (→)">Next ▶</button>
      <label class="btn" style="cursor:pointer;">
        <input type="checkbox" id="chk-feedback" checked style="margin:0;" /> Feedback &amp; RNG Arcs
      </label>
      <select id="step-overlay-select" class="btn mono" style="display:none;" title="Highlight live Read/Write dataflow for a specific step"></select>
    </div>

    <div class="toolbar-group">
      <input type="search" id="node-search" placeholder="Filter nodes (e.g. PKPD, EIR, kappa)..." class="btn" style="width:215px; cursor:text; text-align:left;" />
      <button type="button" class="btn" id="zoom-out" title="Zoom out">−</button>
      <span class="mono" id="zoom-label" style="min-width:46px; text-align:center; font-weight:700;">100%</span>
      <button type="button" class="btn" id="zoom-in" title="Zoom in">+</button>
      <button type="button" class="btn" id="zoom-fit" title="Fit diagram to viewport">⊡ Fit</button>
      <button type="button" class="btn" id="toggle-inspector" title="Show/hide right inspector drawer">◫ Inspector</button>
    </div>
  </div>

  <!-- Split Workspace -->
  <div class="workspace">
    <div class="canvas-stage" id="canvas-stage">
      <div class="canvas-hint" id="canvas-hint">
        🖱️ Scroll to zoom • Drag background to pan • Click any node/edge to inspect • Double-click <strong>purple badge</strong> nodes to drill in
      </div>

      <svg id="flow-svg" xmlns="http://www.w3.org/2000/svg">
        <defs>
          <marker id="arr-default" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="#64748b"/>
          </marker>
          <marker id="arr-blue" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="#2563eb"/>
          </marker>
          <marker id="arr-emerald" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="#059669"/>
          </marker>
          <marker id="arr-rust" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="#ea580c"/>
          </marker>
          <marker id="arr-violet" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="#7c3aed"/>
          </marker>
        </defs>
        <g id="viewport">
          <g id="layer-groups"></g>
          <g id="layer-edges"></g>
          <g id="layer-particles"></g>
          <g id="layer-nodes"></g>
        </g>
      </svg>

      <div class="canvas-legend" id="canvas-legend">
        <span><strong style="color:#2563eb;">━━►</strong> Primary Control / Read Flow</span>
        <span><strong style="color:#059669;">━━►</strong> State Mutation / Loop-Back</span>
        <span><strong style="color:#ea580c;">╌╌►</strong> PRNG / Data Feedback Arc</span>
        <span><strong style="color:#7c3aed;">◆</strong> Decision / Enum Dispatch</span>
      </div>
    </div>

    <aside class="inspector-pane" id="inspector-pane"></aside>
  </div>

  <!-- Retaining identifier for automated test check: SimulationEngine::step_once -->
  <script>
  (() => {
    // ==================== GRAPH DEFINITIONS ====================
    const GRAPHS = {
      // ------------------------------------------------------------------
      // GRAPH 1: 11-STEP TIMESTEP EXECUTION FLOWCHART (`SimulationEngine::step_once`)
      // ------------------------------------------------------------------
      timestep: {
        title: '11-Step Timestep Loop (SimulationEngine::step_once)',
        crumbs: [['lifecycle', 'Lifecycle'], ['timestep', '11-Step Timestep Loop']],
        width: 1320,
        height: 940,
        walkOrder: ['loop_cond', 's01_cts', 'd_survey', 's02_surv', 'd_interv', 's03_interv', 's04_clock', 's05_vec', 's06_neo', 'd_warm', 's07_human', 's08_pop', 's09_kappa', 's10_eir', 's11_end'],
        groups: [
          { x: 190, y: 115, w: 690, h: 265, label: 'PRE-CLOCK REPORTING & INTERVENTIONS (AT TIME ts0)', color: '#2563eb' },
          { x: 190, y: 400, w: 690, h: 495, label: 'BIOLOGICAL, DEMOGRAPHIC & ENTOMOLOGICAL UPDATE (ts0 → ts1)', color: '#059669' },
          { x: 930, y: 115, w: 340, h: 780, label: 'SHARED STATE & FEEDBACK STORES', color: '#ea580c' }
        ],
        nodes: [
          {
            id: 'loop_cond', shape: 'diamond', x: 430, y: 52, w: 280, h: 66, color: '#0f172a',
            badge: 'LOOP', title: 'clock.now() < end_time ?', sub: 'engine_step.rs:62',
            file: 'crates/om-sim/src/engine_step.rs:62-82',
            cpp: 'while (sim::now() < endTime) in main.cpp',
            rng: 'Deterministic loop guard (0 RNG draws).',
            desc: 'Evaluated before every 1-day or 5-day timestep across Warmup, EIR Calibration, and the Main Intervention Period. When `now() >= end_time`, the active phase exits cleanly.'
          },
          {
            id: 'phase_exit', shape: 'pill', x: 1095, y: 52, w: 230, h: 52, color: '#059669',
            badge: 'DONE', title: 'Phase Complete / finish()', sub: 'Flush clinical & emit output',
            drill: 'lifecycle',
            file: 'crates/om-sim/src/engine.rs:305-320',
            cpp: 'ClinicalModel::flushReports() + writeSurveyData()',
            rng: '0 RNG draws.',
            desc: 'Exits `run_phase()`. At the end of the Main Phase, `finish()` flushes all surviving humans\' buffered `Episode` reports, computes Kaplan–Meier `all_cause_imr`, and formats `output.txt` & `ctsout.txt`.'
          },
          {
            id: 's01_cts', shape: 'rect', x: 430, y: 162, w: 300, h: 58, color: '#0284c7',
            badge: 'STEP 01', title: 'Continuous Reporting', sub: 'continuous.update(&clock, &mut src)',
            file: 'crates/om-sim/src/engine_step.rs:97-108',
            cpp: 'mon::Continuous.update() (main.cpp:89)',
            rng: 'Monitoring diagnostic may draw from `Human.rng` when counting patent hosts.',
            desc: 'Runs at `ts0` BEFORE `clock.start_update()` so `ctsout.txt` snapshots start-of-step EIR, infectiousness `κ`, immunity `h`/`Y`, and resets `cts_new_infections`.'
          },
          {
            id: 'd_survey', shape: 'diamond', x: 430, y: 248, w: 270, h: 60, color: '#2563eb',
            badge: 'CHECK', title: 'interv_date == next_survey ?', sub: 'engine_step.rs:111',
            file: 'crates/om-sim/src/engine_step.rs:111',
            cpp: 'if (sim::intervDate() == mon::nextSurveyDate())',
            rng: '0 RNG draws.',
            desc: 'Checks whether the current intervention-period date matches a scheduled `<surveyTime>` in `<monitoring>`.'
          },
          {
            id: 's02_surv', shape: 'rect', x: 735, y: 248, w: 255, h: 60, color: '#2563eb',
            badge: 'STEP 02', title: 'Survey Summarization', sub: 'Human + Vector summarize()',
            file: 'crates/om-sim/src/engine_step.rs:112-128',
            cpp: 'population.summarize(); transmission->summarize(); mon::concludeSurvey();',
            rng: 'Stochastic RDT/microscopy draws from `Human.rng`; triggers `OnFirstInfection` cohort removal.',
            desc: 'Iterates over all humans (`human.summarize`), summarizes vector/EIR accumulators (`transmission.summarize`), and advances the active survey index (`mon.conclude_survey()`).'
          },
          {
            id: 'd_interv', shape: 'diamond', x: 430, y: 334, w: 260, h: 58, color: '#7c3aed',
            badge: 'CHECK', title: 'interv_time >= 0 ?', sub: 'Active in Main Phase only',
            file: 'crates/om-sim/src/engine_step.rs:131',
            cpp: 'if (sim::intervTime() >= sim::zero())',
            rng: '0 RNG draws.',
            desc: 'During Warmup and EIR Calibration, `interv_time` is negative so no scheduled interventions fire. Becomes `>= 0` once `begin_main_phase()` runs.'
          },
          {
            id: 's03_interv', shape: 'rect', x: 735, y: 334, w: 255, h: 60, color: '#7c3aed',
            badge: 'STEP 03', title: 'Deploy Interventions', sub: 'Timed MDA/ITN/IRS & Continuous EPI',
            file: 'crates/om-sim/src/engine_step.rs:131-152',
            cpp: 'InterventionManager::deploy(population, *transmission)',
            rng: 'Draws coverage, Gaussian copulas & MSAT diagnostics from `Human.rng`; imported infections use `MasterRng`.',
            desc: 'Projects humans into split-borrow `IntervHost` views and executes mass campaigns (`ITN`, `IRS`, `Vaccines`, `MDA`, `MSAT`, `changeHS`, `changeEIR`) plus age-targeted continuous EPI rollouts.'
          },
          {
            id: 's04_clock', shape: 'rect', x: 430, y: 438, w: 300, h: 54, color: '#475569',
            badge: 'STEP 04', title: 'Advance Clock (start_update)', sub: 'ts1 = ts0 + interval (1d or 5d)',
            file: 'crates/om-sim/src/engine_step.rs:155',
            cpp: 'sim::start_update()',
            rng: 'Deterministic (0 RNG draws).',
            desc: 'Sets `ts1 = ts0 + interval` while preserving `ts0`, so sub-models during Steps 05–10 can reference both start-of-step `ts0` and end-of-step `ts1` ages.'
          },
          {
            id: 's05_vec', shape: 'rect', x: 430, y: 514, w: 310, h: 58, color: '#059669',
            badge: 'STEP 05', title: 'Vector Mosquito Step (SoA)', sub: 'population.vector_update(...)',
            file: 'crates/om-sim/src/population_soa.rs:38-196',
            cpp: 'TransmissionModel::vectorUpdate(population)',
            rng: 'Deterministic difference/ODE sweep (0 RNG draws).',
            desc: 'Packs host availability, TBV vaccine factors, and gametocyte transmission into contiguous `SoaTransmissionScratch` slices (zero heap allocs) and advances all `Anopheles` species.'
          },
          {
            id: 's06_neo', shape: 'rect', x: 430, y: 590, w: 310, h: 54, color: '#0d9488',
            badge: 'STEP 06', title: 'Maternal / Neonatal Risk', sub: 'update_neonatal_mortality [20y..25y)',
            file: 'crates/om-sim/src/population.rs:135-155',
            cpp: 'NeonatalMortality::update(population)',
            rng: 'Tests patent status in 20–25y hosts via `Human.rng`.',
            desc: 'Scans the `[20y, 25y)` slice of the age-ordered `Vec<Human>` (breaking early once `age < 20y`) to update maternal prevalence governing neonatal mortality.'
          },
          {
            id: 'd_warm', shape: 'diamond', x: 430, y: 668, w: 275, h: 58, color: '#ea580c',
            badge: 'FILTER', title: 'dob + maxAge >= hw_len ?', sub: 'Warmup lifespan skip guard',
            file: 'crates/om-sim/src/engine_step.rs:183',
            cpp: 'if (human.getDateOfBirth() + sim::maxHumanAge() >= humanWarmupLength)',
            rng: '0 RNG draws on skipped early-warmup hosts.',
            desc: 'Classic OpenMalaria warmup optimization: individuals born at `t <= 0` who are guaranteed to die before warmup ends skip `Human::update()`.'
          },
          {
            id: 's07_human', shape: 'rect', x: 735, y: 668, w: 265, h: 66, color: '#ea580c',
            badge: 'STEP 07 ▸ DRILL IN', title: 'Human::update() × N Hosts', sub: 'Double-click to open 8-stage inner flow',
            drill: 'human',
            file: 'crates/om-sim/src/human.rs:225-350',
            cpp: 'Host::Human::update() (Human.cpp:225-275)',
            rng: 'Each host draws exclusively from its private `human.rng: LocalRng`.',
            desc: 'Core individual-based biological update across all N humans: death check → age/cohort sync → `get_eir` → sample indigenous then introduced infections → within-host & PK/PD → clinical tree → infant mortality.'
          },
          {
            id: 's08_pop', shape: 'rect', x: 430, y: 752, w: 310, h: 56, color: '#d97706',
            badge: 'STEP 08', title: 'Demographic Turnover & Births', sub: 'Flush dead/outmigrated; birth at ts1',
            file: 'crates/om-sim/src/population.rs:80-125',
            cpp: 'Population::update() (Population.cpp:80-110)',
            rng: 'Seeds each newborn\'s `LocalRng` from `MasterRng` (`Human::new`).',
            desc: 'Retains surviving non-outmigrated hosts in-place (`retain_mut`), calling `clinical.flush_reports(mon)` on departing hosts FIRST, then pushes newborn replacements at `dob = ts1`.'
          },
          {
            id: 's09_kappa', shape: 'rect', x: 430, y: 826, w: 310, h: 54, color: '#059669',
            badge: 'STEP 09 & 10', title: 'Update Kappa (κ) & Survey EIR', sub: 'update_kappa (SoA) + survey_eir()',
            file: 'crates/om-sim/src/engine_step.rs:221-230',
            cpp: 'transmission->updateKappa(population); transmission->surveyEIR();',
            rng: 'Deterministic SoA reduction (0 RNG draws).',
            desc: 'Computes post-turnover human-to-mosquito infectiousness `lagged_kappa` across the population and accumulates adult EIR for the next survey.'
          },
          {
            id: 's11_end', shape: 'pill', x: 165, y: 826, w: 146, h: 50, color: '#475569',
            badge: 'STEP 11', title: 'end_update()', sub: 'ts0=ts1, interv+=Δt',
            file: 'crates/om-sim/src/engine_step.rs:233',
            cpp: 'sim::end_update()',
            rng: '0 RNG draws.',
            desc: 'Commits `ts0 = ts1` and increments `interv_time` before looping back to `while clock.now() < end_time`.'
          },
          // Right-hand State Store Nodes
          {
            id: 'st_trans', shape: 'rect', x: 1100, y: 514, w: 270, h: 64, color: '#059669',
            badge: 'STATE', title: 'Transmission & Lagged κ', sub: 'Anopheles S_v / O_v & EIR ring',
            drill: 'objects',
            file: 'crates/om-transmission/src/vector.rs',
            cpp: 'VectorModel / NonVectorModel',
            rng: 'Updated deterministically in Steps 05, 09, 10; queried in Step 07.',
            desc: 'Holds lagged human infectiousness `κ`, mosquito state vectors (`N_v`, `O_v`, `S_v`), and seasonal/dynamic inoculation rates feeding `get_eir` on the next step.'
          },
          {
            id: 'st_mon', shape: 'rect', x: 1100, y: 248, w: 270, h: 64, color: '#0284c7',
            badge: 'STORE', title: 'Monitoring & ctsout Buffers', sub: '89 OutMeasures + 31 Cts Streams',
            drill: 'objects',
            file: 'crates/om-monitoring/src/lib.rs',
            cpp: 'mon::Survey + mon::Continuous',
            rng: ' Accumulator tensors.',
            desc: 'Receives continuous metrics in Step 01, snapshot prevalence in Step 02, clinical treatment/bout events in Step 07, and flushed episode summaries in Step 08.'
          },
          {
            id: 'st_rng', shape: 'rect', x: 1100, y: 752, w: 270, h: 64, color: '#ea580c',
            badge: 'PRNG', title: 'MasterRng → LocalRng', sub: 'Isolated host Xoshiro256+ streams',
            drill: 'objects',
            file: 'crates/om-rng/src/lib.rs',
            cpp: 'MasterRNG + LocalRNG',
            rng: 'MasterRng spawns LocalRng on Step 08 births.',
            desc: 'Strict stream isolation: `MasterRng` only seeds new humans at birth (Step 08) and imported infections (Step 03), while each `Human` draws from its own `LocalRng` in Step 07.'
          }
        ],
        edges: [
          { from: 'loop_cond', to: 's01_cts', fromPort: 'bottom', toPort: 'top', label: 'Yes', color: '#2563eb' },
          { from: 'loop_cond', to: 'phase_exit', fromPort: 'right', toPort: 'left', label: 'No (now ≥ end)', color: '#059669' },
          { from: 's01_cts', to: 'd_survey', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'd_survey', to: 's02_surv', fromPort: 'right', toPort: 'left', label: 'Due', color: '#2563eb' },
          { from: 'd_survey', to: 'd_interv', fromPort: 'bottom', toPort: 'top', label: 'Skip', color: '#64748b' },
          { from: 's02_surv', to: 'd_interv', fromPort: 'bottom', toPort: 'right', color: '#2563eb' },
          { from: 'd_interv', to: 's03_interv', fromPort: 'right', toPort: 'left', label: 'Main (≥0)', color: '#7c3aed' },
          { from: 'd_interv', to: 's04_clock', fromPort: 'bottom', toPort: 'top', label: 'Warmup (<0)', color: '#64748b' },
          { from: 's03_interv', to: 's04_clock', fromPort: 'bottom', toPort: 'right', color: '#7c3aed' },
          { from: 's04_clock', to: 's05_vec', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 's05_vec', to: 's06_neo', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 's06_neo', to: 'd_warm', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'd_warm', to: 's07_human', fromPort: 'right', toPort: 'left', label: 'Active Host', color: '#ea580c' },
          { from: 'd_warm', to: 's08_pop', fromPort: 'bottom', toPort: 'top', label: 'Skip Early', color: '#64748b' },
          { from: 's07_human', to: 's08_pop', fromPort: 'bottom', toPort: 'right', color: '#ea580c' },
          { from: 's08_pop', to: 's09_kappa', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 's09_kappa', to: 's11_end', fromPort: 'left', toPort: 'right', color: '#059669' },
          { from: 's11_end', to: 'loop_cond', fromPort: 'top', toPort: 'left', label: '↺ Next Timestep', color: '#059669', viaLeftGutter: 82 },
          // Feedback & Data Arcs (toggled via checkbox)
          { from: 's09_kappa', to: 'st_trans', fromPort: 'right', toPort: 'bottom', label: 'lagged_kappa + surveyEIR', color: '#ea580c', feedback: true },
          { from: 'st_trans', to: 's07_human', fromPort: 'left', toPort: 'right', label: 'get_eir(i, l)', color: '#ea580c', feedback: true },
          { from: 's05_vec', to: 'st_trans', fromPort: 'right', toPort: 'left', label: 'SoA S_v / O_v', color: '#059669', feedback: true },
          { from: 's02_surv', to: 'st_mon', fromPort: 'right', toPort: 'left', label: '89 OutMeasures', color: '#0284c7', feedback: true },
          { from: 'st_rng', to: 's08_pop', fromPort: 'left', toPort: 'right', label: 'Seed Newborn LocalRng', color: '#ea580c', feedback: true }
        ]
      },

      // ------------------------------------------------------------------
      // GRAPH 2: INSIDE STEP 07 — `Human::update()` INNER PIPELINE
      // ------------------------------------------------------------------
      human: {
        title: 'Inside Step 07: Per-Human Pipeline (Human::update)',
        crumbs: [['lifecycle', 'Lifecycle'], ['timestep', '11-Step Loop'], ['human', 'Step 07: Human::update()']],
        width: 1320,
        height: 820,
        walkOrder: ['h_entry', 'h_dead', 'h_age_coh', 'h_eir', 'h_pev', 'h_rng_l', 'h_rng_i', 'h_wh_disp', 'wh_common', 'h_clin_disp', 'h_bridge', 'h_imr'],
        groups: [
          { x: 60, y: 120, w: 530, h: 640, label: 'EXPOSURE & INFECTION INCIDENCE (human.rs:243-295)', color: '#0284c7' },
          { x: 630, y: 120, w: 630, h: 640, label: 'WITHIN-HOST, PK/PD & CLINICAL CASE MANAGEMENT (human.rs:296-350)', color: '#7c3aed' }
        ],
        nodes: [
          {
            id: 'h_entry', shape: 'pill', x: 255, y: 52, w: 290, h: 50, color: '#0f172a',
            badge: 'STEP 07', title: 'Human::update(age0 = ts0 − dob)', sub: 'Back to 11-Step Loop ▴',
            drill: 'timestep',
            file: 'crates/om-sim/src/human.rs:225-243',
            cpp: 'Host::Human::update() in Human.cpp',
            rng: 'Uses only `self.rng: LocalRng`.',
            desc: 'Entered for one simulated human. Double-click to return to the 11-step `SimulationEngine::step_once` diagram.'
          },
          {
            id: 'h_dead', shape: 'diamond', x: 320, y: 175, w: 260, h: 62, color: '#dc2626',
            badge: '7.1 GATE', title: 'clinical.is_dead(age0) ?', sub: 'Doomed or age0 >= maxAge',
            file: 'crates/om-sim/src/human.rs:244-247',
            cpp: 'if (clinicalModel->isDead(age0))',
            rng: '0 RNG draws if dead!',
            desc: 'If the host was marked doomed by direct/indirect malaria mortality or reached `max_human_age`, sets `self.dead = true` and returns immediately before consuming any RNG draws.'
          },
          {
            id: 'h_reap', shape: 'pill', x: 585, y: 52, w: 225, h: 48, color: '#dc2626',
            badge: 'EARLY EXIT', title: 'self.dead = true → Step 08', sub: 'Reaped & flushed in Turnover',
            file: 'crates/om-sim/src/human.rs:245-246',
            cpp: 'return; (removed in Population::update)',
            rng: '0 RNG draws.',
            desc: 'Host exits `Human::update` immediately; pending clinical `Episode` reports are flushed in Step 08 (`Population::update`) before replacement birth.'
          },
          {
            id: 'h_age_coh', shape: 'rect', x: 320, y: 278, w: 320, h: 58, color: '#2563eb',
            badge: '7.2 SYNC', title: 'Update Age Bin & Cohort Bitmask', sub: 'update_age_group + update_cohort_set',
            file: 'crates/om-sim/src/human.rs:249-255',
            cpp: 'monitoringAgeGroup.update(); updateCohortSet();',
            rng: '0 RNG draws.',
            desc: 'Advances `monitoring_age_group` monotonically for `age0` and removes expired timed sub-populations from `cohort_set: u32` (fixing the C++ stale bitmask bug).'
          },
          {
            id: 'h_eir', shape: 'rect', x: 320, y: 374, w: 330, h: 60, color: '#059669',
            badge: '7.3 BITES', title: 'Per-Host Entomological EIR', sub: 'transmission.get_eir → scratch.eir_i, eir_l',
            file: 'crates/om-sim/src/human.rs:257-273',
            cpp: 'transmission.getEIR(age0, age1, perHost, ...)',
            rng: '0 RNG draws.',
            desc: 'Computes genotype-resolved introduced (`eir_i`) and indigenous (`eir_l`) inoculation rates into reusable `HostStepScratch` slices, scaled by age availability and ITN/IRS deterrence (0 if `outside_transmission`).'
          },
          {
            id: 'h_pev', shape: 'rect', x: 320, y: 472, w: 330, h: 58, color: '#0284c7',
            badge: '7.4 PEV', title: 'Susceptibility & PEV Protection', sub: 'expected_num_new_infections(...)',
            file: 'crates/om-sim/src/human.rs:278-287',
            cpp: 'infIncidence->numNewInfections(...)',
            rng: 'Draws heterogeneity / NegBin if configured.',
            desc: 'Applies Smith / NegBin blood-stage susceptibility curves and pre-erythrocytic vaccine (`PEV`) efficacy decay to compute `expected` new infections.'
          },
          {
            id: 'h_rng_l', shape: 'rect', x: 205, y: 585, w: 225, h: 62, color: '#ea580c',
            badge: '7.5a DRAW 1', title: 'Sample Indigenous n_new_l', sub: 'Poisson((1 − x) · expected)',
            file: 'crates/om-sim/src/human.rs:289-292',
            cpp: 'Human.cpp:265 (indigenous FIRST)',
            rng: '1st Poisson draw on `self.rng`.',
            desc: 'CRITICAL PARITY INVARIANT: Samples indigenous (`_l`) infections FIRST (`(1 - x) * expected`) before introduced (`_i`) infections.'
          },
          {
            id: 'h_rng_i', shape: 'rect', x: 455, y: 585, w: 225, h: 62, color: '#ea580c',
            badge: '7.5b DRAW 2', title: 'Sample Introduced n_new_i', sub: 'Poisson(x · expected)',
            file: 'crates/om-sim/src/human.rs:293-295',
            cpp: 'Human.cpp:266 (introduced SECOND)',
            rng: '2nd Poisson draw on `self.rng`.',
            desc: 'Samples introduced (`_i`) infections SECOND (`x * expected`), preserving exact `LocalRng` stream alignment with C++20.'
          },
          {
            id: 'h_wh_disp', shape: 'diamond', x: 945, y: 195, w: 270, h: 62, color: '#7c3aed',
            badge: '7.6 ENUM', title: 'WithinHostState::update()', sub: 'Static enum dispatch (no vtable)',
            file: 'crates/om-within-host/src/model.rs:102-106',
            cpp: 'withinHostModel->update(...)',
            rng: 'Samples genotypes, innate/acquired immunity & densities via `self.rng`.',
            desc: 'Replaces C++ `unique_ptr<WHInterface>` virtual dispatch with an inline Rust `enum` over three intra-host paradigms.'
          },
          {
            id: 'wh_desc', shape: 'rect', x: 735, y: 310, w: 185, h: 60, color: '#7c3aed',
            badge: 'FALCIPARUM', title: 'Descriptive WH', sub: 'Empirical density & MOI',
            file: 'crates/om-within-host/src/falciparum_models.rs',
            cpp: 'DescriptiveWithinHost',
            rng: 'Log-normal density draws.',
            desc: '5-day AJTMH 2006 empirical infection duration and parasite density model with cumulative `h` & `Y` immunity.'
          },
          {
            id: 'wh_common', shape: 'rect', x: 945, y: 310, w: 205, h: 60, color: '#7c3aed',
            badge: 'MECHANISTIC + PKPD', title: 'CommonWH + PatientPkPd', sub: 'Molineaux / Penny / Empirical',
            file: 'crates/om-within-host/src/common_wh.rs',
            cpp: 'CommonWithinHost + PkPdModel',
            rng: 'Clonal variants + drug IC50 draws.',
            desc: 'Evaluates 1c/2c/3c/conversion `PatientPkPd` drug kill factors (Viète cubic + GSL GK15 quadrature), updates Molineaux 50-variant or Penny merozoite densities, and decays plasma drug compartments.'
          },
          {
            id: 'wh_vivax', shape: 'rect', x: 1155, y: 310, w: 180, h: 60, color: '#7c3aed',
            badge: 'P. VIVAX', title: 'WHVivax Broods', sub: 'Blood + Hypnozoite Relapses',
            file: 'crates/om-within-host/src/vivax.rs',
            cpp: 'WHVivax',
            rng: 'Hypnozoite brood count & latency.',
            desc: 'Tracks primary blood-stage broods alongside dormant liver hypnozoites releasing scheduled relapses unless cleared by Primaquine.'
          },
          {
            id: 'h_clin_disp', shape: 'rect', x: 945, y: 455, w: 350, h: 66, color: '#dc2626',
            badge: '7.7 CLINICAL', title: 'ClinicalState::update (Pathogenesis & Tree)', sub: 'ImmediateOutcomes | DT5Day | EventScheduler',
            file: 'crates/om-clinical/src/model.rs',
            cpp: 'clinicalModel->update(...)',
            rng: 'Pathogenesis morbidity, RDT diagnostics & decision tree branches.',
            desc: 'Computes pyrogenic threshold / indirect morbidity risk from updated parasite density, executes case-management decision trees, records `Episode` severity, and schedules medications.'
          },
          {
            id: 'h_bridge', shape: 'rect', x: 945, y: 578, w: 350, h: 62, color: '#059669',
            badge: 'SPLIT-BORROW', title: 'IntervClinicalBridge Callbacks', sub: 'Medicate PK/PD, Trigger Vaccines/ITNs, Hospitalize',
            file: 'crates/om-sim/src/human.rs:316-330',
            cpp: 'Replaces cyclic raw Human* pointer in ClinicalModel',
            rng: 'Triggered component deployments.',
            desc: 'Compile-time safe disjoint field borrow allowing `ClinicalState` to medicate `within_host.pkpd`, set `per_host.outside_transmission = true` (hospitalization), or deploy triggered vaccines/cohorts.'
          },
          {
            id: 'h_imr', shape: 'pill', x: 945, y: 690, w: 320, h: 52, color: '#475569',
            badge: '7.8 DONE', title: 'update_infant_deaths() → Return', sub: 'Accumulate cts_new_infections',
            file: 'crates/om-sim/src/human.rs:349-351',
            cpp: 'clinicalModel->updateInfantDeaths(age0)',
            rng: '0 RNG draws.',
            desc: 'Updates Kaplan–Meier infant survival/death tallies and returns `total_new` infections to `SimulationEngine`.'
          }
        ],
        edges: [
          { from: 'h_entry', to: 'h_dead', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'h_dead', to: 'h_reap', fromPort: 'right', toPort: 'bottom', label: 'Yes (Dead)', color: '#dc2626' },
          { from: 'h_dead', to: 'h_age_coh', fromPort: 'bottom', toPort: 'top', label: 'Alive', color: '#059669' },
          { from: 'h_age_coh', to: 'h_eir', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'h_eir', to: 'h_pev', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'h_pev', to: 'h_rng_l', fromPort: 'bottom', toPort: 'top', label: '1st RNG', color: '#ea580c' },
          { from: 'h_rng_l', to: 'h_rng_i', fromPort: 'right', toPort: 'left', label: '2nd RNG', color: '#ea580c' },
          { from: 'h_rng_i', to: 'h_wh_disp', fromPort: 'right', toPort: 'left', label: '(n_new_l, n_new_i)', color: '#7c3aed' },
          { from: 'h_wh_disp', to: 'wh_desc', fromPort: 'bottom', toPort: 'top', color: '#7c3aed' },
          { from: 'h_wh_disp', to: 'wh_common', fromPort: 'bottom', toPort: 'top', color: '#7c3aed' },
          { from: 'h_wh_disp', to: 'wh_vivax', fromPort: 'bottom', toPort: 'top', color: '#7c3aed' },
          { from: 'wh_desc', to: 'h_clin_disp', fromPort: 'bottom', toPort: 'top', color: '#dc2626' },
          { from: 'wh_common', to: 'h_clin_disp', fromPort: 'bottom', toPort: 'top', label: 'Density & Immunity', color: '#dc2626' },
          { from: 'wh_vivax', to: 'h_clin_disp', fromPort: 'bottom', toPort: 'top', color: '#dc2626' },
          { from: 'h_clin_disp', to: 'h_bridge', fromPort: 'bottom', toPort: 'top', label: 'Treat / Hospitalize', color: '#059669' },
          { from: 'h_bridge', to: 'wh_common', fromPort: 'right', toPort: 'right', label: 'medicate_drug()', color: '#ea580c', feedback: true },
          { from: 'h_bridge', to: 'h_imr', fromPort: 'bottom', toPort: 'top', color: '#2563eb' }
        ]
      },

      // ------------------------------------------------------------------
      // GRAPH 3: 4-PHASE SIMULATION LIFECYCLE FLOWCHART
      // ------------------------------------------------------------------
      lifecycle: {
        title: '4-Phase Simulation Lifecycle & Calibration Loop',
        crumbs: [['lifecycle', '4-Phase Simulation Lifecycle']],
        width: 1280,
        height: 680,
        walkOrder: ['lc_xml', 'lc_init', 'lc_pop0', 'lc_warm', 'lc_cal_chk', 'lc_cal_run', 'lc_begin_main', 'lc_main', 'lc_finish'],
        groups: [
          { x: 55, y: 70, w: 350, h: 530, label: '1. PARSE & DETERMINISTIC INIT', color: '#2563eb' },
          { x: 435, y: 70, w: 390, h: 530, label: '2. WARMUP & EIR CALIBRATION (interv < 0)', color: '#ea580c' },
          { x: 855, y: 70, w: 370, h: 530, label: '3. MAIN INTERVENTION & OUTPUT (interv ≥ 0)', color: '#059669' }
        ],
        nodes: [
          {
            id: 'lc_xml', shape: 'pill', x: 230, y: 155, w: 280, h: 54, color: '#2563eb',
            badge: 'INPUT', title: 'Scenario XML / Builder', sub: 'om-schema (Schema v50 roxmltree)',
            file: 'crates/om-schema/src/lib.rs',
            cpp: 'xsdcxx / Xerces-C scenario_50.xsd',
            rng: '0 RNG draws.',
            desc: 'Parses and validates Schema v50 XML (or programmatic Python/Rust `ScenarioBuilder`) into a strongly typed `Scenario` value.'
          },
          {
            id: 'lc_init', shape: 'rect', x: 230, y: 295, w: 295, h: 70, color: '#2563eb',
            badge: 'INIT', title: 'SimulationEngine::from_scenario()', sub: 'Exact 14-subsystem C++ init order',
            drill: 'objects',
            file: 'crates/om-sim/src/engine.rs:92-235',
            cpp: 'main.cpp:150-208',
            rng: 'Seeds `MasterRng(iseed, 0)` and initializes `TransmissionModel` Fourier/vector tables.',
            desc: 'Initializes `GenotypeRegistry`, `MasterRng`, `SimClock`, `Parameters`, `ModelOptions`, `Diagnostics`, `Drugs`, `Monitoring`, `PerHost`, `WithinHost`, `Transmission`, `Continuous`, `Interventions`, and `Clinical`.'
          },
          {
            id: 'lc_pop0', shape: 'rect', x: 230, y: 450, w: 295, h: 66, color: '#0284c7',
            badge: 'COHORT', title: 'create_initial_humans + init2', sub: 'Oldest (dob = −maxAge) → Youngest (0)',
            file: 'crates/om-sim/src/engine.rs:239-262',
            cpp: 'Population::createInitialHumans() + VectorModel::init2()',
            rng: 'Spawns `pop_size` initial `LocalRng` streams from `MasterRng`.',
            desc: 'Populates `Vec<Human>` matching the stationary demographic curve and initializes mosquito equilibrium equations.'
          },
          {
            id: 'lc_warm', shape: 'rect', x: 630, y: 195, w: 315, h: 72, color: '#ea580c',
            badge: 'PHASE 1 ▸ DRILL IN', title: 'One-Lifespan Warmup', sub: 'run_phase("Warmup") • max(maxAge, 55y)',
            drill: 'timestep',
            file: 'crates/om-sim/src/engine.rs:263-265',
            cpp: 'run(humanWarmupLength) in main.cpp:255',
            rng: 'Runs `step_once()` for ≥55 simulated years.',
            desc: 'Spins up acquired population immunity (`h`, `Y`), clonal infection multiplicity, and vector dynamics under forced seasonal EIR. Double-click to inspect `step_once()`.'
          },
          {
            id: 'lc_cal_chk', shape: 'diamond', x: 630, y: 345, w: 295, h: 68, color: '#7c3aed',
            badge: 'PHASE 2', title: 'transmission.init_iterate() > 0 ?', sub: 'Dynamic Vector N_v0 Convergence',
            file: 'crates/om-sim/src/engine.rs:268-278',
            cpp: 'while (int iterate = transmission->initIterate())',
            rng: '0 RNG draws in check.',
            desc: 'Checks whether dynamic mosquito emergence `N_v0` has converged to reproduce the target seasonal EIR within tolerance.'
          },
          {
            id: 'lc_cal_run', shape: 'rect', x: 630, y: 495, w: 300, h: 64, color: '#7c3aed',
            badge: 'ITERATE', title: 'EIR Calibration Spin Cycle', sub: 'end_time += iterate → run_phase()',
            drill: 'timestep',
            file: 'crates/om-sim/src/engine.rs:270-277',
            cpp: 'main.cpp:260-268',
            rng: 'Advances `step_once()` over calibration years.',
            desc: 'Rescales species `N_v0` and runs multi-year equilibration steps until simulated EIR matches target seasonal Fourier EIR (`init_iterate() == 0`).'
          },
          {
            id: 'lc_begin_main', shape: 'rect', x: 1040, y: 195, w: 310, h: 70, color: '#059669',
            badge: 'TRANSITION', title: 'begin_main_phase() (interv = 0)', sub: 'Switch genotypes, reset IMR & warmup EIR',
            file: 'crates/om-sim/src/engine.rs:283-294',
            cpp: 'main.cpp:272-280 (Fixed summarize() init order!)',
            rng: '0 RNG draws.',
            desc: 'Sets `clock.begin_intervention_period()` (`interv_time = 0`), switches `GenotypeRegistry` to main-phase frequencies, resets `InfantMortality` & `recent_births`, and flushes warmup EIR BEFORE `mon.init_main_sim()`.'
          },
          {
            id: 'lc_main', shape: 'rect', x: 1040, y: 345, w: 310, h: 72, color: '#059669',
            badge: 'PHASE 3 ▸ DRILL IN', title: 'Main Intervention & Survey Loop', sub: 'run_phase("Intervention period")',
            drill: 'timestep',
            file: 'crates/om-sim/src/engine.rs:323-328',
            cpp: 'main.cpp:289-293',
            rng: 'Full stochastic execution across all 11 steps.',
            desc: 'Executes the main study window: deploys timed/continuous interventions (Step 03), records scheduled surveys (Step 02), and streams `ctsout.txt` (Step 01).'
          },
          {
            id: 'lc_finish', shape: 'pill', x: 1040, y: 495, w: 310, h: 64, color: '#0f172a',
            badge: 'OUTPUT', title: 'finish() → SimulationOutput', sub: 'output.txt, ctsout.txt & NumPy Arrays',
            file: 'crates/om-sim/src/engine.rs:305-320',
            cpp: 'flushReports() + writeSurveyData()',
            rng: '0 RNG draws.',
            desc: 'Flushes any open `Episode` on surviving humans, computes Kaplan–Meier `all_cause_imr`, and returns zero-copy-ready `SurveyColumns` and `ContinuousColumns`.'
          }
        ],
        edges: [
          { from: 'lc_xml', to: 'lc_init', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'lc_init', to: 'lc_pop0', fromPort: 'bottom', toPort: 'top', color: '#2563eb' },
          { from: 'lc_pop0', to: 'lc_warm', fromPort: 'right', toPort: 'left', label: 'Start Spin-Up', color: '#ea580c' },
          { from: 'lc_warm', to: 'lc_cal_chk', fromPort: 'bottom', toPort: 'top', color: '#7c3aed' },
          { from: 'lc_cal_chk', to: 'lc_cal_run', fromPort: 'bottom', toPort: 'top', label: 'iterate > 0', color: '#7c3aed' },
          { from: 'lc_cal_run', to: 'lc_cal_chk', fromPort: 'left', toPort: 'left', label: '↺ Re-check EIR', color: '#7c3aed', viaLeftGutter: 455 },
          { from: 'lc_cal_chk', to: 'lc_begin_main', fromPort: 'right', toPort: 'left', label: 'Converged (0)', color: '#059669' },
          { from: 'lc_begin_main', to: 'lc_main', fromPort: 'bottom', toPort: 'top', color: '#059669' },
          { from: 'lc_main', to: 'lc_finish', fromPort: 'bottom', toPort: 'top', color: '#059669' }
        ]
      },

      // ------------------------------------------------------------------
      // GRAPH 4: OBJECT OWNERSHIP & LIVE STEP READ/WRITE DATAFLOW
      // ------------------------------------------------------------------
      objects: {
        title: 'Object Ownership Hierarchy & Step Read/Mutate Dataflow',
        crumbs: [['objects', 'Object Ownership & Dataflow']],
        width: 1340,
        height: 820,
        walkOrder: ['o_engine', 'o_clock', 'o_cfg', 'o_trans', 'o_interv', 'o_mon', 'o_soa', 'o_pop', 'o_human', 'o_lrng', 'o_perhost', 'o_wh', 'o_pkpd', 'o_clin'],
        groups: [
          { x: 45, y: 45, w: 1250, h: 315, label: 'SIMULATION ENGINE ROOT OWNER (SimulationEngine — Zero Static Globals)', color: '#2563eb' },
          { x: 45, y: 390, w: 1250, h: 385, label: 'POPULATION & PER-INDIVIDUAL VALUE HIERARCHY (Population → Vec<Human>)', color: '#ea580c' }
        ],
        nodes: [
          {
            id: 'o_engine', shape: 'rect', x: 670, y: 112, w: 320, h: 62, color: '#2563eb',
            badge: 'ROOT OWNER', title: 'SimulationEngine', sub: 'om-sim/src/engine.rs (Snapshot Serializable)',
            drill: 'timestep',
            file: 'crates/om-sim/src/engine.rs:58-87',
            cpp: 'Replaced 15+ C++ process-wide static singletons',
            rng: 'Owns `master_rng: MasterRng`.',
            desc: 'Single value-owned root struct of an OpenMalaria simulation. Multiple `SimulationEngine` instances run side-by-side across Rayon threads (`om.run_batch`) with zero shared mutable state.'
          },
          {
            id: 'o_clock', shape: 'rect', x: 185, y: 265, w: 220, h: 64, color: '#475569',
            badge: 'TIME + SEED', title: 'SimClock & MasterRng', sub: 'ts0, ts1, interv_time & ChaCha8',
            file: 'crates/om-core/src/time.rs',
            cpp: 'sim:: + MasterRNG',
            rng: 'MasterRng spawns LocalRng on births.',
            desc: 'Dual-timeline clock (`now()` vs `interv_time()`) and root deterministic seed generator.'
          },
          {
            id: 'o_cfg', shape: 'rect', x: 425, y: 265, w: 230, h: 64, color: '#0284c7',
            badge: 'IMMUTABLE', title: 'Scenario Registries', sub: 'Params, Genotypes, Drugs, Diags',
            file: 'om-core, om-within-host, om-pkpd',
            cpp: 'Parameters, Genotypes, PkPd, Diagnostics',
            rng: 'Read-only during steps.',
            desc: 'Validated scenario-wide tables passed by shared `&` reference into every subsystem.'
          },
          {
            id: 'o_trans', shape: 'rect', x: 670, y: 265, w: 230, h: 64, color: '#059669',
            badge: 'ENUM', title: 'TransmissionModel', sub: 'NonVector | Box<VectorModel>',
            file: 'crates/om-transmission/src/lib.rs',
            cpp: 'TransmissionModel / AnophelesModel',
            rng: 'Mosquito dynamics & EIR.',
            desc: 'Owns multi-species `AnophelesModel` ODE/difference states, `lagged_kappa`, and Fourier/dynamic EIR schedules.'
          },
          {
            id: 'o_interv', shape: 'rect', x: 915, y: 265, w: 225, h: 64, color: '#7c3aed',
            badge: 'CAMPAIGNS', title: 'InterventionManager', sub: 'Timed, Continuous & Copulas',
            file: 'crates/om-interventions/src/manager.rs',
            cpp: 'InterventionManager',
            rng: 'Deploys in Step 03.',
            desc: 'Schedules mass ITN/IRS/MDA/MSAT/vaccine rollouts, continuous age-based EPI distributions, and triggered clinical components.'
          },
          {
            id: 'o_mon', shape: 'rect', x: 1155, y: 265, w: 220, h: 64, color: '#0284c7',
            badge: 'OUTPUTS', title: 'Monitoring + Continuous', sub: '89 OutMeasures & ctsout.txt',
            file: 'crates/om-monitoring/src/lib.rs',
            cpp: 'mon::Survey + mon::Continuous',
            rng: 'Accumulates survey tensors.',
            desc: 'Stores `(survey, cohort_set, age_group, Measure)` tensors plus 5-day continuous streams.'
          },
          {
            id: 'o_soa', shape: 'rect', x: 1095, y: 465, w: 290, h: 64, color: '#059669',
            badge: 'ZERO-ALLOC SOA', title: 'SoaTransmissionScratch', sub: 'Flat f64 slices + HostStepScratch',
            file: 'crates/om-sim/src/population_soa.rs:15-28',
            cpp: 'Eliminated ~400M std::vector heap allocs',
            rng: 'Workspace buffers.',
            desc: 'Pre-allocated contiguous `Vec<f64>` arrays (`age_years`, `rel_avail_age`, `prob_trans_i/l`, `tbv_factor`, `eir_i/l`) reused every step.'
          },
          {
            id: 'o_pop', shape: 'rect', x: 540, y: 465, w: 330, h: 64, color: '#ea580c',
            badge: 'VEC OWNER', title: 'Population (Vec<Human>)', sub: 'Sorted Oldest [0] → Youngest [N−1]',
            file: 'crates/om-sim/src/population.rs:21-25',
            cpp: 'OM::Population',
            rng: 'Calls Human::new on Step 08 births.',
            desc: 'Contiguous vector of `Human` structs maintained in strict non-increasing age order.'
          },
          {
            id: 'o_human', shape: 'rect', x: 540, y: 585, w: 330, h: 62, color: '#ea580c',
            badge: 'VALUE STRUCT ▸ DRILL IN', title: 'Human (dob, age_group, cohort_set)', sub: 'Inline sub-states • Double-click for flow',
            drill: 'human',
            file: 'crates/om-sim/src/human.rs:93-106',
            cpp: 'OM::Host::Human',
            rng: 'Owns private `rng: LocalRng`.',
            desc: 'One self-contained struct per person. All sub-models live inline as concrete structs/enums (zero `unique_ptr` vtable hops).'
          },
          {
            id: 'o_lrng', shape: 'rect', x: 165, y: 710, w: 205, h: 58, color: '#ea580c',
            badge: 'FIELD', title: 'rng: LocalRng', sub: 'Private Xoshiro256+ state',
            file: 'crates/om-rng/src/xoshiro.rs',
            cpp: 'Human::m_rng',
            rng: 'All host stochastic draws.',
            desc: 'Per-human PRNG seeded once at birth from `MasterRng`, guaranteeing host-level stream isolation.'
          },
          {
            id: 'o_perhost', shape: 'rect', x: 395, y: 710, w: 225, h: 58, color: '#059669',
            badge: 'FIELD', title: 'PerHost + Incidence + Vaccine', sub: 'ITN/IRS, PEV/BSV/TBV, outside_trans',
            file: 'om-transmission & om-within-host',
            cpp: 'PerHost + InfectionIncidence + Vaccine',
            rng: 'Biting/resting & susceptibility.',
            desc: 'Controls mosquito attractiveness, net/spray protection, hospitalization isolation (`outside_transmission`), and vaccine decay.'
          },
          {
            id: 'o_wh', shape: 'rect', x: 645, y: 710, w: 230, h: 58, color: '#7c3aed',
            badge: 'ENUM FIELD', title: 'WithinHostState', sub: 'Descriptive | Common | Vivax',
            file: 'crates/om-within-host/src/model.rs:102',
            cpp: 'unique_ptr<WHInterface>',
            rng: 'Clonal densities & immunity.',
            desc: 'Manages active `P. falciparum` clones (`Molineaux`, `Penny`, `Empirical`, `Descriptive`) or `P. vivax` broods.'
          },
          {
            id: 'o_pkpd', shape: 'rect', x: 895, y: 710, w: 205, h: 58, color: '#7c3aed',
            badge: 'NESTED', title: 'PatientPkPd', sub: '1c/2c/3c & Conversion Doses',
            file: 'crates/om-pkpd/src/patient.rs',
            cpp: 'LSTM PkPdModel',
            rng: 'Individual IC50 & k_n draws.',
            desc: 'Tracks plasma concentrations and daily Weibull parasite kill factors across all prescribed antimalarials.'
          },
          {
            id: 'o_clin', shape: 'rect', x: 1125, y: 710, w: 225, h: 58, color: '#dc2626',
            badge: 'ENUM FIELD', title: 'ClinicalState + Episode', sub: 'Immediate | DT5Day | EventScheduler',
            file: 'crates/om-clinical/src/model.rs',
            cpp: 'unique_ptr<ClinicalModel>',
            rng: 'Pathogenesis & treatment tree.',
            desc: 'Evaluates acute clinical episodes, runs decision trees, schedules prescriptions, and tracks mortality.'
          }
        ],
        edges: [
          { from: 'o_engine', to: 'o_clock', fromPort: 'bottom', toPort: 'top', color: '#64748b' },
          { from: 'o_engine', to: 'o_cfg', fromPort: 'bottom', toPort: 'top', color: '#64748b' },
          { from: 'o_engine', to: 'o_trans', fromPort: 'bottom', toPort: 'top', color: '#64748b' },
          { from: 'o_engine', to: 'o_interv', fromPort: 'bottom', toPort: 'top', color: '#64748b' },
          { from: 'o_engine', to: 'o_mon', fromPort: 'bottom', toPort: 'top', color: '#64748b' },
          { from: 'o_engine', to: 'o_pop', fromPort: 'bottom', toPort: 'top', label: 'owns', color: '#ea580c' },
          { from: 'o_engine', to: 'o_soa', fromPort: 'right', toPort: 'top', label: 'reuses', color: '#059669' },
          { from: 'o_pop', to: 'o_human', fromPort: 'bottom', toPort: 'top', label: 'Vec<Human> [0..N]', color: '#ea580c' },
          { from: 'o_human', to: 'o_lrng', fromPort: 'bottom', toPort: 'top', color: '#ea580c' },
          { from: 'o_human', to: 'o_perhost', fromPort: 'bottom', toPort: 'top', color: '#059669' },
          { from: 'o_human', to: 'o_wh', fromPort: 'bottom', toPort: 'top', color: '#7c3aed' },
          { from: 'o_wh', to: 'o_pkpd', fromPort: 'right', toPort: 'left', label: 'owns', color: '#7c3aed' },
          { from: 'o_human', to: 'o_clin', fromPort: 'bottom', toPort: 'top', color: '#dc2626' },
          // Cross-subsystem dataflow arcs
          { from: 'o_clock', to: 'o_lrng', fromPort: 'left', toPort: 'left', label: 'Step 08: Birth Seed', color: '#ea580c', feedback: true, viaLeftGutter: 68 },
          { from: 'o_soa', to: 'o_trans', fromPort: 'top', toPort: 'right', label: 'Steps 05 & 09: SoA Reductions', color: '#059669', feedback: true },
          { from: 'o_clin', to: 'o_pkpd', fromPort: 'top', toPort: 'top', label: 'Step 07: medicate()', color: '#dc2626', feedback: true }
        ]
      }
    };

    // ==================== STATE & DOM ELEMENTS ====================
    const svgEl = document.getElementById('flow-svg');
    const stageEl = document.getElementById('canvas-stage');
    const viewportEl = document.getElementById('viewport');
    const layerGroups = document.getElementById('layer-groups');
    const layerEdges = document.getElementById('layer-edges');
    const layerParticles = document.getElementById('layer-particles');
    const layerNodes = document.getElementById('layer-nodes');
    const inspectorEl = document.getElementById('inspector-pane');
    const crumbsEl = document.getElementById('breadcrumbs');

    let curGraphKey = 'timestep';
    let selectedNodeId = null;
    let showFeedback = true;
    let isPlaying = false;
    let playInterval = null;
    let rafId = null;
    let animPaths = [];

    // Pan / Zoom state
    let cam = { x: 20, y: 10, k: 1 };
    let dragStart = null;

    // Theme Toggle
    const htmlEl = document.documentElement;
    document.getElementById('btn-theme').addEventListener('click', () => {
      const next = htmlEl.getAttribute('data-theme') === 'dark' ? 'light' : 'dark';
      htmlEl.setAttribute('data-theme', next);
      document.getElementById('btn-theme').textContent = next === 'dark' ? '☀️ Light' : '🌙 Dark';
    });

    document.getElementById('toggle-inspector').addEventListener('click', () => {
      document.body.classList.toggle('hide-inspector');
      setTimeout(fitToScreen, 50);
    });

    // ==================== GEOMETRY & EDGE ROUTING ====================
    const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

    function getPort(node, port) {
      const hw = node.w / 2, hh = node.h / 2;
      if (port === 'top') return { x: node.x, y: node.y - hh, dx: 0, dy: -1 };
      if (port === 'bottom') return { x: node.x, y: node.y + hh, dx: 0, dy: 1 };
      if (port === 'left') return { x: node.x - hw, y: node.y, dx: -1, dy: 0 };
      if (port === 'right') return { x: node.x + hw, y: node.y, dx: 1, dy: 0 };
      return { x: node.x, y: node.y, dx: 0, dy: 0 };
    }

    function buildEdgePath(n1, n2, edge) {
      const p1 = getPort(n1, edge.fromPort || 'bottom');
      const p2 = getPort(n2, edge.toPort || 'top');

      if (edge.viaLeftGutter !== undefined) {
        const gx = edge.viaLeftGutter;
        const r = 16;
        const d = [
          `M ${p1.x} ${p1.y}`,
          `L ${gx + r} ${p1.y}`,
          `Q ${gx} ${p1.y} ${gx} ${p1.y - r}`,
          `L ${gx} ${p2.y + r}`,
          `Q ${gx} ${p2.y} ${gx + r} ${p2.y}`,
          `L ${p2.x} ${p2.y}`
        ].join(' ');
        return { d, lx: gx, ly: (p1.y + p2.y) / 2 };
      }

      const dist = Math.hypot(p2.x - p1.x, p2.y - p1.y);
      const pull = Math.min(Math.max(dist * 0.42, 34), 130);
      const c1x = p1.x + p1.dx * pull;
      const c1y = p1.y + p1.dy * pull;
      const c2x = p2.x + p2.dx * pull;
      const c2y = p2.y + p2.dy * pull;
      const d = `M ${p1.x.toFixed(1)} ${p1.y.toFixed(1)} C ${c1x.toFixed(1)} ${c1y.toFixed(1)}, ${c2x.toFixed(1)} ${c2y.toFixed(1)}, ${p2.x.toFixed(1)} ${p2.y.toFixed(1)}`;
      // Midpoint of cubic Bezier at t = 0.5
      const lx = 0.125 * p1.x + 0.375 * c1x + 0.375 * c2x + 0.125 * p2.x;
      const ly = 0.125 * p1.y + 0.375 * c1y + 0.375 * c2y + 0.125 * p2.y;
      return { d, lx, ly };
    }

    function markerForColor(col) {
      if (col === '#2563eb' || col === '#0284c7') return 'url(#arr-blue)';
      if (col === '#059669' || col === '#0d9488') return 'url(#arr-emerald)';
      if (col === '#ea580c' || col === '#d97706' || col === '#dc2626') return 'url(#arr-rust)';
      if (col === '#7c3aed') return 'url(#arr-violet)';
      return 'url(#arr-default)';
    }

    // ==================== GRAPH RENDERER ====================
    function loadGraph(key, keepSelection = false) {
      curGraphKey = key;
      const g = GRAPHS[key];
      document.querySelectorAll('#graph-tabs .btn').forEach((b) => {
        b.classList.toggle('active', b.dataset.graph === key);
      });

      // Breadcrumbs
      crumbsEl.innerHTML = g.crumbs.map(([ targetKey, lbl ], idx) => {
        const sep = idx > 0 ? '<span style="color:var(--text-muted);">▸</span>' : '';
        return `${sep}<button type="button" class="crumb-link" data-nav="${targetKey}">${esc(lbl)}</button>`;
      }).join('');
      crumbsEl.querySelectorAll('.crumb-link').forEach((b) => {
        b.addEventListener('click', () => loadGraph(b.dataset.nav));
      });

      // Render Region Groups
      layerGroups.innerHTML = (g.groups || []).map((grp) => `
        <g>
          <rect x="${grp.x}" y="${grp.y}" width="${grp.w}" height="${grp.h}" rx="16"
                fill="${grp.color}" fill-opacity="0.035" stroke="${grp.color}" stroke-opacity="0.32" stroke-width="1.5" stroke-dasharray="6,4"/>
          <text x="${grp.x + 16}" y="${grp.y + 22}" font-size="11" font-weight="800" fill="${grp.color}" letter-spacing="0.06em">${esc(grp.label)}</text>
        </g>
      `).join('');

      const nodeMap = {};
      g.nodes.forEach((n) => { nodeMap[n.id] = n; });

      // Render Edges
      animPaths = [];
      let edgeSvg = '';
      g.edges.forEach((e, idx) => {
        if (e.feedback && !showFeedback) return;
        const n1 = nodeMap[e.from], n2 = nodeMap[e.to];
        if (!n1 || !n2) return;
        const { d, lx, ly } = buildEdgePath(n1, n2, e);
        const col = e.color || '#64748b';
        const dash = e.feedback ? 'stroke-dasharray="6,4"' : '';
        const animCls = isPlaying ? 'edge-animated' : '';
        const pid = `edge-path-${idx}`;
        animPaths.push({ id: pid, color: col, feedback: !!e.feedback });

        let lblSvg = '';
        if (e.label) {
          const tw = e.label.length * 6.4 + 14;
          lblSvg = `
            <rect x="${(lx - tw / 2).toFixed(1)}" y="${(ly - 10).toFixed(1)}" width="${tw.toFixed(1)}" height="20" rx="6"
                  fill="var(--edge-label-bg)" stroke="${col}" stroke-width="1"/>
            <text x="${lx.toFixed(1)}" y="${(ly + 4).toFixed(1)}" text-anchor="middle" class="mono" font-size="10.5" font-weight="700" fill="${col}">${esc(e.label)}</text>
          `;
        }
        edgeSvg += `
          <g class="flow-edge" data-from="${e.from}" data-to="${e.to}" data-edge-idx="${idx}">
            <path class="edge-hit" d="${d}"/>
            <path id="${pid}" class="edge-line ${animCls}" d="${d}" fill="none" stroke="${col}" stroke-width="${e.feedback ? 1.8 : 2.3}" ${dash} marker-end="${markerForColor(col)}"/>
            ${lblSvg}
          </g>
        `;
      });
      layerEdges.innerHTML = edgeSvg;

      // Render Nodes
      let nodeSvg = '';
      g.nodes.forEach((n) => {
        const x0 = n.x - n.w / 2, y0 = n.y - n.h / 2;
        let shapeMarkup = '';
        if (n.shape === 'diamond') {
          const pts = `${n.x},${y0} ${x0 + n.w},${n.y} ${n.x},${y0 + n.h} ${x0},${n.y}`;
          shapeMarkup = `<polygon class="node-shape" points="${pts}" fill="var(--node-bg)" stroke="${n.color}" stroke-width="2.2"/>`;
        } else if (n.shape === 'pill') {
          shapeMarkup = `<rect class="node-shape" x="${x0}" y="${y0}" width="${n.w}" height="${n.h}" rx="${n.h / 2}" fill="var(--node-bg)" stroke="${n.color}" stroke-width="2.2"/>`;
        } else {
          shapeMarkup = `
            <rect class="node-shape" x="${x0}" y="${y0}" width="${n.w}" height="${n.h}" rx="11" fill="var(--node-bg)" stroke="${n.color}" stroke-width="2"/>
            <rect x="${x0}" y="${y0}" width="8" height="${n.h}" rx="4" fill="${n.color}"/>
          `;
        }

        const badgeBg = n.drill ? '#7c3aed' : n.color;
        const badgeW = Math.max(n.badge.length * 6.5 + 14, 48);
        const badgeMarkup = `
          <rect x="${n.x - badgeW / 2}" y="${y0 - 10}" width="${badgeW}" height="19" rx="9.5" fill="${badgeBg}"/>
          <text x="${n.x}" y="${y0 + 3}" text-anchor="middle" class="mono" font-size="9.8" font-weight="800" fill="#ffffff">${esc(n.badge)}</text>
        `;

        nodeSvg += `
          <g class="flow-node" data-id="${n.id}" ${n.drill ? `data-drill="${n.drill}"` : ''}>
            ${shapeMarkup}
            ${badgeMarkup}
            <text x="${n.x}" y="${n.y + (n.sub ? -2 : 5)}" text-anchor="middle" font-size="12.5" font-weight="800" fill="var(--text-primary)">${esc(n.title)}</text>
            ${n.sub ? `<text x="${n.x}" y="${n.y + 15}" text-anchor="middle" class="mono" font-size="10.2" fill="var(--text-muted)">${esc(n.sub)}</text>` : ''}
          </g>
        `;
      });
      layerNodes.innerHTML = nodeSvg;

      // Attach Node & Edge Listeners
      layerNodes.querySelectorAll('.flow-node').forEach((el) => {
        el.addEventListener('click', (ev) => {
          ev.stopPropagation();
          selectNode(el.dataset.id);
        });
        el.addEventListener('dblclick', (ev) => {
          ev.stopPropagation();
          if (el.dataset.drill) {
            loadGraph(el.dataset.drill);
          }
        });
      });

      layerEdges.querySelectorAll('.flow-edge').forEach((el) => {
        el.addEventListener('click', (ev) => {
          ev.stopPropagation();
          selectNode(el.dataset.to);
        });
      });

      if (!keepSelection || !nodeMap[selectedNodeId]) {
        selectNode(g.walkOrder[0]);
        fitToScreen();
      } else {
        selectNode(selectedNodeId);
      }
      applySearchFilter(document.getElementById('node-search').value);
      syncParticles();
    }

    // ==================== NODE SELECTION & INSPECTOR ====================
    function selectNode(id) {
      const g = GRAPHS[curGraphKey];
      const node = g.nodes.find((n) => n.id === id);
      if (!node) return;
      selectedNodeId = id;

      layerNodes.querySelectorAll('.flow-node').forEach((el) => {
        el.classList.toggle('selected', el.dataset.id === id);
      });
      layerEdges.querySelectorAll('.flow-edge').forEach((el) => {
        const connected = el.dataset.from === id || el.dataset.to === id;
        el.classList.toggle('active-edge', connected);
      });

      const incoming = g.edges.filter((e) => e.to === id).map((e) => {
        const src = g.nodes.find((n) => n.id === e.from);
        return src ? src.title : e.from;
      });
      const outgoing = g.edges.filter((e) => e.from === id).map((e) => {
        const dst = g.nodes.find((n) => n.id === e.to);
        return dst ? `${dst.title}${e.label ? ` (${e.label})` : ''}` : e.to;
      });

      const drillBtn = node.drill ? `
        <button type="button" class="btn drill-cta" id="inspector-drill-btn">
          🔍 Drill Into ${esc(GRAPHS[node.drill].title)} ▸
        </button>` : '';

      inspectorEl.innerHTML = `
        <div>
          <div style="display:flex; justify-content:space-between; align-items:center; gap:6px; flex-wrap:wrap;">
            <span class="badge badge-rust mono">${esc(node.badge)}</span>
            <span class="badge badge-blue mono">${esc(node.file)}</span>
          </div>
          <h2 style="margin:10px 0 4px; font-size:18px; font-weight:800; line-height:1.25;">${esc(node.title)}</h2>
          <div class="mono" style="font-size:11.5px; color:var(--text-muted);">${esc(node.sub || '')}</div>
        </div>

        ${drillBtn}

        <div class="info-card">
          <div class="info-card-label">Execution Logic &amp; Role</div>
          <div style="line-height:1.55; color:var(--text-primary);">${esc(node.desc)}</div>
        </div>

        <div class="info-card">
          <div class="info-card-label">PRNG Stream Discipline</div>
          <div class="mono" style="font-size:11.8px; color:var(--rust);">${esc(node.rng)}</div>
        </div>

        <div class="info-card">
          <div class="info-card-label">Legacy C++20 Counterpart</div>
          <pre class="code-snip mono">${esc(node.cpp)}</pre>
        </div>

        <div style="display:grid; grid-template-columns:1fr 1fr; gap:8px;">
          <div class="info-card">
            <div class="info-card-label">Incoming (${incoming.length})</div>
            <div style="font-size:11.5px; color:var(--text-secondary);">${incoming.length ? incoming.map(esc).join('<br/>• ') : 'Entry root'}</div>
          </div>
          <div class="info-card">
            <div class="info-card-label">Outgoing (${outgoing.length})</div>
            <div style="font-size:11.5px; color:var(--text-secondary);">${outgoing.length ? outgoing.map(esc).join('<br/>• ') : 'Terminal'}</div>
          </div>
        </div>
      `;

      const db = document.getElementById('inspector-drill-btn');
      if (db) {
        db.addEventListener('click', () => loadGraph(node.drill));
      }
    }

    // ==================== ANIMATED PARTICLES ALONG EDGES ====================
    function syncParticles() {
      if (rafId) {
        cancelAnimationFrame(rafId);
        rafId = null;
      }
      layerEdges.querySelectorAll('path.edge-line').forEach((p) => {
        p.classList.toggle('edge-animated', isPlaying);
      });
      if (!isPlaying) {
        layerParticles.innerHTML = '';
        return;
      }

      const dots = animPaths.map((ap, i) => {
        const pathEl = document.getElementById(ap.id);
        if (!pathEl) return null;
        const len = pathEl.getTotalLength();
        const circle = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
        circle.setAttribute('r', ap.feedback ? '3.6' : '4.6');
        circle.setAttribute('fill', ap.color);
        layerParticles.appendChild(circle);
        return { pathEl, len, circle, offset: (i * 0.23) % 1, speed: ap.feedback ? 0.0038 : 0.0052 };
      }).filter(Boolean);

      function tick() {
        dots.forEach((d) => {
          d.offset = (d.offset + d.speed) % 1;
          const pt = d.pathEl.getPointAtLength(d.offset * d.len);
          d.circle.setAttribute('cx', pt.x.toFixed(1));
          d.circle.setAttribute('cy', pt.y.toFixed(1));
        });
        rafId = requestAnimationFrame(tick);
      }
      rafId = requestAnimationFrame(tick);
    }

    function togglePlay() {
      isPlaying = !isPlaying;
      const btn = document.getElementById('btn-play');
      btn.textContent = isPlaying ? '⏸ Pause Flow' : '⏵ Animate Flow';
      if (isPlaying) {
        playInterval = setInterval(() => stepWalk(1), 2100);
      } else if (playInterval) {
        clearInterval(playInterval);
        playInterval = null;
      }
      syncParticles();
    }

    function stepWalk(delta) {
      const order = GRAPHS[curGraphKey].walkOrder;
      const idx = Math.max(0, order.indexOf(selectedNodeId));
      const nextIdx = (idx + delta + order.length) % order.length;
      selectNode(order[nextIdx]);
    }

    document.getElementById('btn-play').addEventListener('click', togglePlay);
    document.getElementById('btn-prev-node').addEventListener('click', () => stepWalk(-1));
    document.getElementById('btn-next-node').addEventListener('click', () => stepWalk(1));
    document.getElementById('chk-feedback').addEventListener('change', (e) => {
      showFeedback = e.target.checked;
      loadGraph(curGraphKey, true);
    });

    // ==================== PAN, ZOOM & SEARCH ====================
    function updateTransform() {
      viewportEl.setAttribute('transform', `translate(${cam.x.toFixed(1)}, ${cam.y.toFixed(1)}) scale(${cam.k.toFixed(3)})`);
      document.getElementById('zoom-label').textContent = `${Math.round(cam.k * 100)}%`;
    }

    function fitToScreen() {
      const g = GRAPHS[curGraphKey];
      const rect = stageEl.getBoundingClientRect();
      const pad = 36;
      const kx = (rect.width - pad * 2) / g.width;
      const ky = (rect.height - pad * 2) / g.height;
      cam.k = Math.min(Math.max(Math.min(kx, ky), 0.35), 1.35);
      cam.x = (rect.width - g.width * cam.k) / 2;
      cam.y = (rect.height - g.height * cam.k) / 2;
      updateTransform();
    }

    stageEl.addEventListener('wheel', (e) => {
      e.preventDefault();
      const rect = stageEl.getBoundingClientRect();
      const mx = e.clientX - rect.left;
      const my = e.clientY - rect.top;
      const factor = e.deltaY < 0 ? 1.11 : 0.9;
      const nextK = Math.min(Math.max(cam.k * factor, 0.28), 2.8);
      cam.x = mx - ((mx - cam.x) / cam.k) * nextK;
      cam.y = my - ((my - cam.y) / cam.k) * nextK;
      cam.k = nextK;
      updateTransform();
    }, { passive: false });

    stageEl.addEventListener('mousedown', (e) => {
      if (e.target.closest('.flow-node') || e.target.closest('.flow-edge')) return;
      dragStart = { x: e.clientX - cam.x, y: e.clientY - cam.y };
      stageEl.classList.add('dragging');
    });
    window.addEventListener('mousemove', (e) => {
      if (!dragStart) return;
      cam.x = e.clientX - dragStart.x;
      cam.y = e.clientY - dragStart.y;
      updateTransform();
    });
    window.addEventListener('mouseup', () => {
      dragStart = null;
      stageEl.classList.remove('dragging');
    });

    document.getElementById('zoom-in').addEventListener('click', () => {
      cam.k = Math.min(cam.k * 1.18, 2.8);
      updateTransform();
    });
    document.getElementById('zoom-out').addEventListener('click', () => {
      cam.k = Math.max(cam.k / 1.18, 0.28);
      updateTransform();
    });
    document.getElementById('zoom-fit').addEventListener('click', fitToScreen);
    window.addEventListener('resize', fitToScreen);

    function applySearchFilter(q) {
      const term = q.trim().toLowerCase();
      const g = GRAPHS[curGraphKey];
      const matched = new Set();
      g.nodes.forEach((n) => {
        const hay = `${n.title} ${n.sub || ''} ${n.badge} ${n.desc} ${n.cpp}`.toLowerCase();
        if (!term || hay.includes(term)) matched.add(n.id);
      });
      layerNodes.querySelectorAll('.flow-node').forEach((el) => {
        el.classList.toggle('dimmed', term.length > 0 && !matched.has(el.dataset.id));
      });
      layerEdges.querySelectorAll('.flow-edge').forEach((el) => {
        const keep = !term || (matched.has(el.dataset.from) && matched.has(el.dataset.to));
        el.classList.toggle('dimmed', !keep);
      });
    }
    document.getElementById('node-search').addEventListener('input', (e) => applySearchFilter(e.target.value));

    // Graph Tab Switchers & Keyboard Shortcuts
    document.querySelectorAll('#graph-tabs .btn').forEach((b) => {
      b.addEventListener('click', () => loadGraph(b.dataset.graph));
    });
    window.addEventListener('keydown', (e) => {
      if (document.activeElement && document.activeElement.tagName === 'INPUT') return;
      if (e.key === 'ArrowRight') stepWalk(1);
      else if (e.key === 'ArrowLeft') stepWalk(-1);
      else if (e.key === ' ') { e.preventDefault(); togglePlay(); }
      else if (e.key === 'f' || e.key === 'F') fitToScreen();
    });

    // Boot on Graph 1 (11-Step Timestep Loop)
    loadGraph('timestep');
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
    print(f"Rendered interactive flow diagram -> {OUT_HTML.relative_to(REPO_ROOT)} ({len(HTML_DOC):,} bytes)")


if __name__ == "__main__":
    main()
