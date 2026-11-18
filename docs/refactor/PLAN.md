# OpenMalaria → OpenMM-style library + CLI: chunked refactor plan

## Context

Today OpenMalaria is a single executable, not a library:
- `model/main.cpp` is the driver. It runs a hand-ordered chain of about 35 static `init()` calls, then the warmup, EIR-calibration and main phases, then the time-step loop (`run()`).
- Simulation state is global:
  - `sim::` time statics (`model/sim.h`)
  - `util::master_RNG` (`util/random.h`)
  - `ModelOptions` and `CommandLine` bitsets
  - file-static `opt_*` flags and parameter copies, e.g. `WHFalciparum.cpp:55-79`
  - a fully static `InterventionManager`
  - `mon::internal::runtime`
  - PK/PD `schedules` and `dosages`
  - `PerHost::params`
- The CodeSynthesis-generated `scnXml::` types reach 85 of about 150 model files. Some are still held and used at runtime, e.g. `TimedChangeHSDeployment` and `changeEIRIntervention`.
- Model variants are picked by hard-coded if/else chains. There is no registry.

Consequences:
- Only one simulation can run per process.
- There is no stable API to embed in Python/R or calibration frameworks.
- Adding a model variant means editing factories and the schema together.

The goal is a layered design like OpenMM's:
- a small, stable C++ core API
- pluggable model components
- explicit simulation objects that own their state
- a thin CLI and nanobind Python bindings on top
- the scenario XML kept as one input format, not the internal data model
- one enforced code style
- statistical tests, so that changes which alter RNG draw order can still be verified
- a smaller codebase that is easier to change (§ Change policy, added 2026-11-07)
- legacy C++ practices migrated to modern C++20, and hand-rolled or dated infrastructure replaced with maintained libraries where that pays off (Stage M, § Modernisation policy)

The work is split into **small, self-contained chunks**. Each chunk fits in one Claude Code session and ends in a committed, tested state, so the context can be cleared between chunks.

---

# Part 1: How to work through the chunks

## Session protocol (every chunk)

1. **Start fresh** in `/Users/blaarm/git/openmalaria-fork` on branch `throwaway_ai_rework`. Never work in `/Users/blaarm/git/openmalaria`.
   - If the user names a chunk, do that chunk.
   - If the user just says to continue (e.g. "do the next chunk"), do the first chunk in **§ Recommended order** below whose status in `PROGRESS.md` is not `done`.
2. **Read only:**
   - `docs/refactor/PLAN.md` (a copy of this file, made by chunk A1): Part 1, the one chunk being done, and the Part 3 reference sections that chunk names
   - `docs/refactor/PROGRESS.md`
   - the open entries in `docs/refactor/FINDINGS.md` that concern the files or modules the chunk touches

   `util/chunk.py next` (the `/next-chunk` skill) prints exactly these parts, about 3–4k tokens; read the files themselves only for something it does not show (`util/chunk.py section NAME` prints one Part 3 section).
3. **Check the chunk's prerequisites** against `PROGRESS.md`. If any is missing, stop and say so.
4. **Do only that chunk.** If it is clearly growing beyond one session (more than ~20 files of non-mechanical change), stop at a green point. Split the rest into a new chunk ID (e.g. `D4b`) and record the split in both `PLAN.md` and `PROGRESS.md`.
5. **Pass the gates the chunk lists** (below), in the tier § Gate tiers and batches gives it (from G2 on).
6. **Commit** on `throwaway_ai_rework`:
   - Keep mechanical commits (formatting, renames, file moves) separate from logic commits.
   - Stage files by name, never with `git add -A`, because `.cache/` and `python/` are untracked user files.
   - Never push unless the user asks.
7. **Append to `PROGRESS.md`:**
   - the chunk ID and status
   - the commit hashes
   - the gate results
   - surprises and deviations from the plan
   - follow-ups for later chunks
8. **Record findings** in `docs/refactor/FINDINGS.md` as you go, not only at the end: every bug, surprise or strange design decision found in the code, tests or build, even if it is outside the chunk's scope. Give each a new ID (`F<n>`) and refer to that ID from the `PROGRESS.md` entry. Don't fix a finding that would change the CLI's `output.txt` or `ctsout.txt` for a valid scenario: record it and ask the user. Any other fix is allowed under § Change policy (e.g. the error-reporting findings F3, F76, F98, F117, F119, and the safety fix F121). Put it in its own commit, and give it a `util/ab_expected.py` transform where it changes console output. When a later chunk fixes or settles one, move it to § Closed with the commit.
9. **Clear the context.** The next chunk starts again at step 1.

**Stop and ask the user** before:
- discarding or stashing tracked changes
- editing `test/expected/*` (except M6's one regeneration at its end, approved in advance on 2026-11-07)
- answering any of the open decisions in Part 3

## Gates

| Gate | Command / check | Available from |
|---|---|---|
| **G-exact** | `ctest` in a build dir configured with `-DOM_BOXTEST_STRICT=ON`: every scenario, including checkpoint-stop/resume, gives `output.txt` and `ctsout.txt` byte-identical to `test/expected/`. Without that option `run.py` accepts values within 1e-6 and ctsout column sums within 1e-6 (F49), which is not this gate | A2 (strict since b7b057e1, after D4c) |
| **G-unit** | the CxxTest suites in `unittest/` pass | A2 |
| **G-style** | `OM_BUILD_DIR=build-rework util/style.sh check <chunk's base commit>`: `git-clang-format --diff` and `clang-tidy-diff` report nothing on changed lines (see `docs/refactor/STYLE.md`) | B1 |
| **G-perf** | `OM_BUILD_DIR=build-rework util/bench.sh --compare <base build>`, where the base build is the chunk's base commit configured the same way (recipe in `util/bench.sh -h`): the median per-pair candidate/base wall-time ratio is ≤ 1.03. The stored baseline in `PROGRESS.md` is a sanity check only | P1 |
| **G-stat** | `ctest -L statistical` passes. For a chunk that changes draws or floating-point results on purpose (D2b, M4, M6, M8), `ctest -C full -L statistical-full -j1` (S7's group test, 20 runs per scenario, ~6 min) must pass too | S4 (full coverage after S5; `statistical-full` after S7) |
| **G-two-sims** | two `Simulation`s in one process match two separate runs exactly: ctest `two_sims` (`test/two_sims.py`, driver `openMalaria-two-sims`) runs several scenarios one after another in one process and byte-compares each with `test/expected/`; `two_sims_interleaved` (`--interleave`) runs them alive together, taking turns per time step; `two_sims_parallel` (`--parallel N`) runs them on N threads at once, and the same test in a ThreadSanitizer build (`build-tsan/`, `util/gates.sh --tsan`) reports no data race | D9a (one after another); D9f (interleaved); M7a (parallel, ThreadSanitizer) |
| **G-diff** | for a chunk that replaces a numerical routine (GSL, R_nmath, a distribution): a Catch2 differential test compares the new routine with the old one over a grid of inputs, within a tolerance stated in the test. The old routine stays callable from the test until the chunk ends | M1 |
| **G-cli** | `util/ab_cli.sh <base build>`: a few scenarios run with default, `--verbose --progress`, `--checkpoint` and `--checkpoint-stop` flags (twice, so the second run resumes) give byte-identical stdout, stderr, outputs, checkpoint files and exit codes. Required for any chunk that touches console output or command-line handling. Since § Change policy (2026-11-07), only the outputs and the exit-code class are fixed: changes to console text or checkpoint bytes are shown with a `util/ab_expected.py` transform | M3 |
| **G-threads** | the parallel human update gives identical output for 1, 2 and all cores | M8 |

Every chunk must pass every gate that is available at that point. One exception applies: a chunk whose *purpose* is to change RNG draw order or floating-point results (the numerical library swaps in stage M) may fail G-exact, but must then pass G-stat, plus G-diff where it applies. It must say so in its commit message and in `PROGRESS.md`. Those chunks are D2b, M4, M6 and M8 (Decision 1, amended 2026-11-07 for M6). Batch such chunks where the order allows, so `test/expected/` is regenerated as few times as possible. From G2 on, § Gate tiers and batches says which gates run for every chunk and which once per batch.

## Gate tiers and batches

Added 2026-11-09, after G1, at the user's request. G1's full run took about 25 minutes: A/B 14.5 (before `util/ab_scenarios.py` ran variants in parallel and cached the base's results: 4.7 cold, 2.0 warm), G-perf 4.3, ThreadSanitizer 3, everything else under 4. From G2 on, the remaining chunks are grouped into batches, and the slow gates run once per batch.

- **Every chunk (fast tier, a few minutes):** `util/gates.sh --style <chunk base> --ab <groups> [--cli]`: both builds and their ctest (G-exact, G-unit, G-two-sims), G-style since the chunk's base, the A/B groups whose code the chunk changed (all groups when unsure), and G-cli when the chunk touches console output, command-line handling or checkpoint bytes. Planted bugs and G-diff as before.
- **Last chunk of a batch (full tier):** `util/gates.sh --all <batch base>` (with `--error-class` where needed): every gate, including all A/B groups, G-stat, ThreadSanitizer and G-perf, against the commit the batch started from. G-perf's 1.03 limit applies to the batch as a whole.
- **Base worktree:** moved to HEAD only at the start of a batch's first chunk. Every chunk of the batch compares A/B with the batch base, whose results stay in the cache. A difference an earlier chunk of the batch made on purpose shows again in later chunks' runs; it already has its transform or PROGRESS note.
- A failing full-tier gate is fixed before the batch's last PROGRESS entry is committed; the fast tier bisects over the batch's commits.
- A chunk the table does not list (K1, M8) is a batch of its own; a chunk split during a batch stays in it.
- `PROGRESS.md`: each chunk's entry lists its fast-tier results; the batch's last entry lists the full tier.

| # | Chunks | Notes |
|---|---|---|
| 1 | G2, G3 | Reporters, and the rest of monitoring. |
| 2 | H1a, H1b, H1c1a, H1c1b, H1c1c, H1c2 | Config validation, then `Model` and `Simulation`; ThreadSanitizer matters most here (a `Model` shared by simulations). |
| 3 | H1d, H1e, H2 | H1e still starts with its question to the user. |
| 4 | J1, J2, J3 | The Python smoke tests run in every chunk. |
| 5 | H3 | Alone: the checkpoint format, with acceptance set in its row. |
| 6 | I1, I2, I3 | G-cli in every chunk. |
| 7 | M6 | Alone: may fail G-exact; G-stat and `statistical-full` are its gates. |
| 8 | M7b, M9 | |
| 9 | J4 | Alone. |

## Change policy

Set by the user on 2026-11-07, after M5. It applies from R1 on and replaces the rule the chunks up to M5 followed ("every read, draw and error in the old order"). Where a chunk row written earlier says otherwise, this section wins.

**The goal is a smaller codebase that is easier to change.** There is no additive-only rule on this branch. Edit, merge and delete freely: remove old overloads, facades, setup structs, dead paths and duplicated code instead of keeping siblings next to new code. Any signature inside `src/` may change until H1 fixes the public API. Each chunk records the size of `src/` and `apps/` before and after in its `PROGRESS.md` entry (`git ls-files src apps | grep -E '\.(h|cpp)$' | xargs cat | wc -l`), so the trend can be seen.

**Fixed (the contract):**
- XML stays the only input format of the CLI (Decision 3).
- For every valid scenario, the CLI's `output.txt` and `ctsout.txt` stay byte-identical to `test/expected/`, including after a checkpoint stop and resume (G-exact). This also fixes the random draw order, except in the chunks allowed to change draws (D2b, M4, M6, M8).
- A scenario the base build accepts is still accepted. A scenario it rejects is still rejected, with an exit code of the same class and a message about the same problem.
- G-perf, G-two-sims and ThreadSanitizer apply as before.

**Free:**
- The order of setup and of reads, as long as draws stay in order. When an input has more than one error, which one is reported first may change, and so may the wording of messages and other console text. Each change to a variant of `util/ab_scenarios.py` or the G-cli group is shown with a `util/ab_expected.py` transform or listed in `PROGRESS.md` with its reason, so the A/B suite stays a record.
- Checkpoint file bytes (H3).
- **The library has full flexibility in its input and output.** Its API (H, J) is not tied to the XML schema or to the output files. Config types may be typed (durations and dates parsed, not strings) and checked in one validation pass. A `Model` built once and checked may be separate from the running `Simulation`, as § Mapping intends. Reporters may return any shape. The CLI is one user of the library: it translates XML into the library's input and writes `output.txt` and `ctsout.txt` from its results.

## Dependency overview

```
A1 → A2 ─┬─ B1 → B2 → B3 → B4 → B5
         ├─ P1
         ├─ S1 → S2 → S3 → S4 → S5 → S6 → S7
         └─ C1 → C2 → D1 … D9 → E1 … E6 → F0 … F6 → R1 → R2 → R3 → G1 … G3 → H1a … H1e → H2 → H3 → I1 … I3
B5 → M0 → M1;  B4 → M2 (before D1);  S5 → V1 → D2b;  S7 → D2b;  D9 → M3, M7a;  D2b + S7 → M4;  F6 → M5 → M6;  H1c1c + M7a → M7b;  G3 + M4 + M7b → M8;  M1 → M9;  H2 → J1 … J3;  J3 + M6 → J4;  H1c2 → K1
```
- The B, P and S tracks can run in any order relative to each other and to C/D.
- D2b (splitting the RNG streams) is the first chunk allowed to change draw order, so it requires S6 and S7 (a test with enough power to verify it), and V1, so that no regenerated scenario seed aborts in vector warmup.
- Every chunk from D onward requires B4, so that each module's rename can run right after it is refactored.
- Every chunk from D onward also requires M2, so that each module's modernisation pass runs right after its rename.

## Recommended order

The dependency graph allows many orders. Follow this one unless the user says otherwise. Work down the list. The next chunk is the first one not marked `done` in `PROGRESS.md`.

| # | Chunk(s) | Notes |
|---|---|---|
| 1 | A1, A2, B1 | Done. |
| 2 | **B2** | Before any other chunk touches C++, so that every later diff is format-clean. **First ask the user** whether they want to merge new upstream commits into this branch. If so, they should do it before B2, because the reformat makes later upstream merges painful. |
| 3 | **P1** | Needed before C1, which gates on G-perf. Measure on an idle machine under `caffeinate -i`, with no S5 job running. |
| 4 | **B3**, then **B4** | B4's pilot (`model/PkPd/`) shows the real cost of the `m_`/`_` member prefixes and header guards before the bigger modules are renamed. |
| 5 | **B5** | So that pre-commit catches format slips throughout C and D. |
| 6 | **C1**, then **C2** | The first structural refactor. Gates: G-exact, G-unit, G-style, G-perf. |
| 7 | **M0 → M2** | **First ask the user Decision 5.** Dependency mechanism, Catch2 and the `modernize-module` skill must exist before D1, so every D chunk can use them. |
| 7b | **S1 → S4** | Have the statistical tooling working before the D track gets going. |
| 8 | **S5** | A long compute job (≈1 h at `-j10` for N = 500 if every scenario is run; more with stragglers). Run it overnight or while no G-perf measurement is being taken, because it saturates the CPU. Every chunk up to D2 keeps outputs byte-identical, so it doesn't matter which commit generates the references. |
| 9 | **D1**, **D2** | These can overlap with S5/S6 in calendar time, but don't take G-perf measurements while S5 is running. |
| 10 | **S6** | Must be done before D2b. |
| 10a | **S7** | Added after S6 (F31). Must be done before D2b: G-stat is the only gate for draw-order changes, and S6 showed the current check misses shifts of about 2 SD. Confirm its three choices with the user first. Independent of V1. |
| 10b | **V1** | Added after S5 (F16, F24, F26, F27). Must be done before D2b: with new draws, a scenario's own seed could start aborting in vector warmup. Each fix changes outputs, so ask the user first. |
| 11 | **D2b**, then **M4** | **First ask the user Decision 1.** The first chunk allowed to change draw order; it is gated by G-stat, not G-exact. M4 also changes draws, so do it straight after and regenerate `test/expected/` once for both. |
| 11b | **B6** | Added after D6b (2026-10-22) at the user's request: do it next, before D6c. Each push for a CI run needs the user's approval. |
| 12 | **D3 → D9** | D7b (added at the start of D7) comes between D7 and D8. D9 is split into D9a–D9f (at its start), D9b into D9b1 and D9b2, and D9e into D9e1–D9e5; "D9" elsewhere means all of them. |
| 12b | **M3**, **M7a** | Logging, and a thread-safety gate (simulations on several threads at once, under ThreadSanitizer), once `Simulation` owns all its state. |
| 13 | **E1 → E7** | Decision 3 answered (XML only). E1 is split into E1a and E1b, E2 into E2a and E2b, E3 into E3a, E3b and E3c (each at its start; E3c added at the start of E3b), E5 into E5a, E5b and E5c (at its start), and E6 into E6a and E6b (at its start); "E1", "E2", "E3", "E5" and "E6" elsewhere mean all their parts. E7 (F107) added after E4. |
| 14 | **F0 → F6** | |
| 14b | **M5** | Decision 7 answered (all the way). M6 moved to row 17 by the 2026-11-07 amendment. |
| 14c | **R1**, **R2**, **R3** | Added 2026-11-07: R1 re-scopes stages G–J against `src/` as it is; R2 (dead code, old tests) and R3 (the error-reporting findings) were added by R1. |
| 15 | **G1 → G3** | M7b and M8 moved later by the 2026-11-07 amendment. |
| 15b | **H1**, **H2** | Decision 2 answered (2026-11-07): Python is a primary goal, so J1–J3 come straight after H2, before H3 and I. H1 is split into H1a–H1e (R1). **Ask the user at the start of H1e** whether the config types are public. |
| 15c | **J1 → J3** | There is no `python/` directory any more (R1); the bindings go in `bindings/python/`. |
| 16 | **H3** | Acceptance is set in its row. |
| 16b | **I1 → I3** | Decision 4 answered (2026-11-07): the legacy flags stay as aliases. |
| 17 | **M6** | May fail G-exact (Decision 1, amended 2026-11-07); see its row. |
| 17b | **M7b** | A `std::thread` pool, no library (R1), so Decision 6 waits for M8. |
| 17c | **M9** | Any time after M1; at the latest here. |
| 18 | **J4** | After M6, so the wheels carry no GSL. |
| 18a | **K1** | Optional (R1). |
| 18b | **M8** | Optional (2026-11-07): do it only if there is time and M7b's replicate-level parallelism is not enough. **Ask the user Decision 6 first.** |

Practical notes for every chunk:
- Use `build-rework/` as the build dir (see the A2 entry in `PROGRESS.md`). Set `OM_BUILD_DIR=build-rework` for `util/style.sh`.
- `build-rework/` and `build-debug/` are configured with `-DOM_BOXTEST_STRICT=ON` (G-exact). A new build dir needs it too; check with `grep -c -- --strict <build>/test/CTestTestfile.cmake` (one per scenario).
- A chunk that changes behaviour ctest cannot see (error paths, stderr, checkpoint bytes, model paths no scenario reaches) adds variants to `util/ab_scenarios.py` and runs it against the base build, or adds a scenario test whose expected output comes from the base build.
- Wrap long `ctest` or benchmark runs in `caffeinate -i`. During B1, idle sleep stalled a test run for 990 s.
- Commit each logical step as it lands, in its own small commit, not one commit per chunk.
- Docs may be condensed (2026-11-07). A chunk may rewrite a README row or a PLAN *As built* note into a shorter form, e.g. a table, or a pointer to the `PROGRESS.md` entry instead of repeating it, as long as no fact is lost from all three files together. README.md's A/B row should become a table of `util/ab_scenarios.py`'s groups (group, variant count, what it pins).
- Tools (added after D9b2): `util/gates.sh` runs the gates and prints one line each (`--all <base>` for every gate; results logged in `build-rework/gates.log`); `util/plant.py` plants a bug, runs the gates that should catch it, and restores the code; `util/bridges.py` lists the remaining bridges and their call sites; `util/chunk.py` prints the chunk briefing (`next`), the commit list and logged gates for PROGRESS (`commits`, `gates`), and checks the docs for drift (`check-docs`). The `/next-chunk` and `/close-chunk` skills use them. Hooks in `.claude/settings.json` deny staging everything and `rm -r` on variable paths, ask before push or discarding changes, and clang-format C++ edited by any tool.

---

# Part 2: Chunks

Each chunk has the same fields:
- **Needs:** chunks that must be done first
- **Read:** the Part 3 reference sections to read
- **Do:** the work
- **Done when:** the exit criteria
- **Gates:** the gates it must pass

## Stage A: Workspace

### A1: Create the branch and put the plan in the repo
- **Needs:** nothing. **Read:** Part 3 § Workspace facts.
- **Do:**
  ```sh
  cd /Users/blaarm/git/openmalaria-fork
  git status                                   # must show no tracked changes on core-only
  git fetch upstream
  git switch --no-track -c throwaway_ai_rework upstream/main
  git rev-parse HEAD upstream/main             # the two hashes must be identical
  git diff --quiet upstream/main && echo clean
  git status --short                           # only ?? .cache/ and ?? python/
  ```
  - If `git status` shows tracked changes, stop and ask.
  - Then copy this plan file to `docs/refactor/PLAN.md` and create `docs/refactor/PROGRESS.md` with a table of all chunk IDs (status `todo`). Commit both.
- **Done when:** the branch HEAD equals `upstream/main` plus the one docs commit.
- **Gates:** none.

### A2: Baseline build and tests
- **Needs:** A1.
- **Do:**
  - Build with `./build.sh` (or CMake with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) and run `ctest`.
  - Record in `PROGRESS.md`: compiler and version, the pass/fail list, the total test time, and the **wall time of each scenario**, which S5 needs for planning.
  - If any test fails on clean upstream, record it as a known failure. Do not fix it.
- **Done when:** the baseline is recorded.
- **Gates:** G-exact and G-unit establish the baseline.

## Stage B: Style tooling and Claude Code skills

### B1: Style configs
- **Needs:** A2. **Read:** § Code style.
- **Do:**
  - Add `.clang-format` (matching the current 4-space style) and `.clang-tidy` (Core Guidelines checks plus `readability-identifier-naming` per § Code style).
  - Exclude `schema/` (generated code) and `contrib/`.
  - Turn on `CMAKE_EXPORT_COMPILE_COMMANDS` by default.
  - Record the pinned LLVM version.
  - Do not reformat anything yet.
- **Done when:** both tools run on `model/Population.cpp` with the project config. The tidy exclusions are listed in `docs/refactor/STYLE.md`, each with its reason.
- **Gates:** G-exact.

### B2: Whole-tree format
- **Needs:** B1.
- **Do:** run clang-format over `model/`, `unittest/` and `util/` C++ in one commit. Add that commit's hash to `.git-blame-ignore-revs` in a second commit.
- **Done when:** `clang-format --dry-run -Werror` is clean on the whole tree.
- **Gates:** G-exact, G-unit.

### B3: `cpp-style` and `cpp-lint` skills
- **Needs:** B1. **Read:** § Code style.
- **Do:**
  - Write `.claude/skills/cpp-style/SKILL.md`: the naming and Core Guidelines rules, plus running clang-format on changed files.
  - Write `.claude/skills/cpp-lint/SKILL.md`: clang-tidy on changed files, apply the safe fix-its, rebuild, and report anything left that needs judgement.
  - Optionally add a `PostToolUse` hook in `.claude/settings.json` that runs clang-format on any edited `*.cpp`/`*.h`.
- **Done when:** both skills have been tried on a throwaway edit, and the edit has been reverted.
- **Gates:** G-style.

### B4: `rename-module` skill plus a pilot
- **Needs:** B3.
- **Do:**
  - Write `.claude/skills/rename-module/SKILL.md`. It runs clang-tidy `readability-identifier-naming` fix-its over one directory and the call sites that use it, builds, runs G-exact, makes one commit, and appends that commit to `.git-blame-ignore-revs`.
  - Pilot it on one small leaf module, e.g. `model/PkPd/`.
- **Done when:** the pilot commit contains only renames and passes the gates.
- **Gates:** G-exact, G-unit, G-style.

### B5: Pre-commit and CI
- **Needs:** B2.
- **Do:**
  - Add `.pre-commit-config.yaml` for clang-format.
  - Add a GitHub Actions job in `.github/workflows/` that runs clang-format and `clang-tidy-diff` against the merge base.
- **Done when:** the job definition passes locally (e.g. with `act`, or by running its script by hand).
- **Gates:** G-style.

### B6: Make CI pass
Added after D6b at the user's request (2026-10-22). Every push of `throwaway_ai_rework` fails CI; the last run (C/C++ CI 39557798562 and Style 39557798559, at D4c's 4db10096) failed in every build job and in Style. The GitHub Pages workflow passes on this branch (its deploy step runs on `main` only); if Pages failures are seen, look at the failing run first, since they would come from `main` or the repository's Pages settings, not from this branch. Until B6 is done, a push can skip CI with `[skip ci]` in the head commit's message.
- **Needs:** B5. **Read:** FINDINGS F61–F64, F49, F12.
- **Do:**
  1. Get the current state: a CI run of the branch HEAD. Pushing needs the user's approval; ask, then read each failing job's log (`gh run view <id> --log-failed`). Update F61–F64 with what is still failing.
  2. macOS jobs (F61): the statistical tests and `stats_tool_*` fail with `TypeError: zip() takes no keyword arguments`: `test/stats` uses `zip(..., strict=True)` (Python 3.10+), and the runners' `python3` is older. Pin a Python ≥ 3.10 in the workflow (`actions/setup-python`) and make CMake require that version for the statistical tests (note the project's own `FindPython.cmake`), so an old Python disables them with a message instead of failing 52 tests.
  3. ubuntu-22.04 job (F63): configure fails because `cmake_minimum_required` is 3.24 (M0) and 22.04 has 3.22. Either install a newer CMake in that job or drop 22.04 from the matrix; **ask the user which**.
  4. Linux x86-64 and arm64 jobs (F62): LifeNet1/2 (and EffectiveDrug on arm64) differ from `test/expected/` by more than `run.py`'s 1e-6 (LifeNet1: measure 36, simulated EIR, 2.3e-6 relative). The expected outputs come from macOS arm64 (Apple clang). Find the cause: math-library results (`exp`, `log`, `pow`), floating-point contraction (FMA; GCC and clang default differently, and arm64 fuses), or summation order. Bring the options to the user before changing anything: make the arithmetic the same on every platform (e.g. `-ffp-contract=off` everywhere, own implementations where libm results differ), a per-platform tolerance in CI, or per-platform expected outputs. A change that moves macOS outputs needs regenerated `test/expected/` (ask first; plan it with G-stat as for M4).
  5. Style job (F64): `util/ci-style.sh` checks every line changed since the merge base with `origin/main`, on Ubuntu's `xsdcxx` (4.0) headers, and reports `cppcoreguidelines-slicing` on a generated string type (`LSTMDrugType.cpp`, at 4db10096) that the local `xsd` 4.2 headers do not produce. Reproduce it with Ubuntu's `xsdcxx` (a container, or `act`), then fix the code or make CI use the same `xsd` as the development machine; also run `util/ci-style.sh origin/main` locally.
  6. Record each cause and fix in FINDINGS (close F61–F64 or leave them open with the user's decision).
- **Done when:** every job of C/C++ CI and Style passes on a pushed commit of `throwaway_ai_rework`, or the jobs that still fail are failing only by a decision the user took (e.g. a dropped job) and are recorded so.
- **Gates:** G-exact, G-unit, G-style locally; G-stat if test tooling changes; the CI jobs themselves.
- *As built (2026-10-23):* the user dropped ubuntu-22.04 (F63) and chose `-ffp-contract=off` for GCC and Clang (F62: FMA contraction, not libm, was the cause; LifeNet1/2 regenerated), keeping CI's tolerant binary-mode check. The workflow also needed `CMAKE_PROGRAM_PATH`, because `build.sh` puts `/usr/bin` first on PATH (F67).

## Stage P: Performance baseline

### P1: Benchmark
- **Needs:** A2.
- **Do:**
  - Choose or add a benchmark scenario with a large population and many steps.
  - Add `util/bench.sh`, which runs it 5 times and reports the median wall time.
  - Record the baseline in `PROGRESS.md`.
- **Done when:** the baseline is recorded and the run-to-run spread is under 3%.
- **Gates:** G-exact.

## Stage S: Statistical regression tests

### S1: Seeded replicate runner
- **Needs:** A2. **Read:** § Statistical tests.
- **Do:** add `test/stats/run_replicates.py`. It:
  - copies a scenario into a temporary directory
  - rewrites `<computationParameters iseed>`
  - runs `openMalaria`, reusing what `test/run.py` already does (paths, schema link, binary-to-text conversion)
  - collects `output.txt` and `ctsout.txt` per seed
  - takes a `--jobs` option to run in parallel
- **Done when:** running the same seed twice gives byte-identical output, and two different seeds give different output (shown on `scenario1`).
- **Gates:** G-exact.

### S2: Reference builder
- **Needs:** S1. **Read:** § Statistical tests (1).
- **Do:** add `test/stats/generate_reference.py`. It computes, per cell, the mean, the SD, q2.5 and q97.5. It also computes the leave-one-out miss-count threshold and the aggregate intervals, and writes `test/reference/<scenario>.csv` with a metadata header. Add unit tests that use synthetic data.
- **Done when:** a reference for `scenario1` at N = 50 is produced and the unit tests pass.
- **Gates:** G-exact.

### S3: Checker with reruns
- **Needs:** S2. **Read:** § Statistical tests (1)–(2).
- **Do:** add `test/stats/check_scenario.py`, implementing § Statistical tests (2):
  - the per-run judgement: miss-count p-value against the leave-one-out counts, the aggregates, and fixed cells
  - the fixed rerun rule
  - a report sorted by |z|
  - a `--replicates K` mode
  - Move the reference format to version 2 (full leave-one-out counts, 99% aggregate family) and regenerate `scenario1` at N = 500.
- **Done when:**
  - The checker passes on unchanged code.
  - It fails on a deliberately perturbed copy of `scenario1`, e.g. EIR × 1.5.
- **Gates:** G-exact.

### S4: CTest integration
- **Needs:** S3.
- **Do:**
  - In `test/CMakeLists.txt`, register `stat_<scenario>` with label `statistical` for every scenario that has a reference file.
  - Scenarios without one are skipped with a message.
- **Done when:** `ctest -L statistical` runs `stat_scenario1`. A plain `ctest -LE statistical` still runs only the old tests.
- **Gates:** G-exact, G-stat.

### S5: Generate the full references
- **Needs:** S4.
- **Do:**
  - Use the per-scenario timings from A2 to batch the scenarios. Default N = 500; for slow scenarios use a lower N and record it.
  - This is a long compute job. Run it in the background or on a cluster. One chunk session may cover only some batches; record which are done in `PROGRESS.md`.
  - Commit the CSVs.
- **Done when:** every scenario has a reference.
- **Gates:** G-stat.

### S6: Validate the method
- **Needs:** S5. **Read:** § Statistical tests (4).
- **Do:**
  - Measure the per-run failure rate with 200 fresh-seed runs, then the false-failure rate of the whole procedure, reruns included; it must be ≤ 0.5%.
  - Run the power study with parameter perturbations of 5%, 10% and 20%, and with an intervention switched off, for both the default rerun rule and `--replicates K`.
  - Retune the per-run α, K and the rerun rule if the targets are not met.
  - Rule (c) (fixed cells) gives ~10% per-run false failures in 2ITNs, IRS30 and Rach5IC, from the nearly constant ctsout `recent births` column (F28). Candidate: a cell counts as fixed only if every cell of its measure or column is constant in every replicate. Changing the rule changes each reference's `loo_run_failures`, so regenerate the references from the S5 replicates, which are kept for this (see S5 in PROGRESS.md).
  - Write `test/stats/README.md` with the minimum detectable effect for each scenario.
  - Optionally add a nightly random-seed job.
- **Done when:** the README exists and the false-failure target is met. If it isn't, retune the thresholds and record why.
- **Gates:** G-stat.

### S7: Group-mean test for `--replicates`
Added after S6, with the user's agreement (F31). S6 found that the check has little power against small real changes: a 20% higher force of infection moves mean prevalence by about 2 single-run SDs in ten scenarios, yet the default rerun rule detects it in only 2 of 44 scenarios and `--replicates 20` in 10. Each run is judged against intervals that hold 99% of single runs, and `--replicates` counts failing runs instead of testing where the K runs lie as a group. Since D2b, M4 and M8 change draws on purpose, G-stat is their only gate.
- **Needs:** S6. **Read:** § Statistical tests; `test/stats/README.md`; FINDINGS F17, F31.
- **First confirm with the user** the three choices below (recommended values given). They change § Statistical tests (2), which the user settled in S3.
  - K = 20.
  - Tested quantities: the aggregates plus each survey measure's total over surveys and age groups (not aggregates only), so changes that don't reach the five aggregates (e.g. treatment counts) are seen too.
  - A family false-failure rate of 0.01% per scenario, so the 44-test suite raises a false alarm about 0.4% of the time instead of S6's ~9%.
- **Do:**
  - Reference format 4: store every replicate's value of every tested quantity. Regenerate all references from the kept replicates: `/Users/blaarm/git/om-s5/build-rework/stats-replicates/` (43 scenarios) and `build-rework/stats-s6/ref1` (scenario1). No new replicates are needed.
  - `--replicates K` judges the group: for each tested quantity, z = (mean of the K runs − reference mean) / (reference SD · √(1/K + 1/N)). The check fails if the largest |z| exceeds a threshold, or if any single run fails rule (c) (fixed cells). Keep the per-run rules for reporting.
  - Calibrate the threshold per scenario by leave-K-out on the reference replicates, not from the normal distribution: repeatedly take K of the N replicates as the "new build", score them against the other N − K, and use the (1 − α) quantile of the largest |z|. This allows for skewed counts and for correlation between quantities, as rule (a)'s leave-one-out does for misses.
  - Add a ctest label (e.g. `statistical-full`) that runs `check_scenario.py --replicates K` for every referenced scenario. Plain `ctest` keeps the cheap single-run check.
  - Extend `validate_method.py` and re-validate on the kept S6 runs in `build-rework/stats-s6/`, with no new runs: false failures from the 200 fresh seeds per scenario as disjoint groups of K (440 groups), and power and MDE from groups of K resampled from the 50 runs of each perturbation. Update the README tables.
  - Update § Statistical tests (2) and the G-stat gate text.
  - Afterwards, ask the user whether to remove `/Users/blaarm/git/om-s5` and `build-rework/stats-s6/`, kept for this chunk.
- **Not in scope:** tests of spread or distribution shape. A change that keeps every mean but changes a variance (e.g. a sampler with the wrong spread) still passes; record it as a known limitation.
- **Done when:** the group test's false-failure rate per scenario meets the chosen α (calibration plus the fresh-group check), the README has the new power table, and `ctest -L statistical-full` runs.
- **As built:** the label's tests need `-C full` (see § Statistical tests (3)); results in `test/stats/README.md` and the S7 entry in `PROGRESS.md`.
- **Gates:** G-stat (both labels), G-exact.

## Stage V: Vector warmup robustness

Added after S5, with the user's agreement. In S5, some scenarios aborted in vector warmup for a share of seeds, so they got no statistical reference: ModelName* (F16; 10 people), AvailabilityFilter (F26; 13% of seeds, 300 people) and ExactNv0 (F27; 18%, 150 people). SimpleMPDTest got none either, because its warmup ctsout length varies with the number of calibration rounds (F29). LifeNet1/2 lost one seed (F24). Every abort is a model safety check tripped by sampling noise in a small population; the scenario's own seed happens to pass.

### V1: Make vector warmup converge reliably
- **Needs:** S5. **Read:** § Statistical tests (5); FINDINGS F16, F24, F26, F27.
- **Do:**
  - Instrument `EmergenceRateAdaptiveFitter` (per-round measured S_v ratio and scale factor) on AvailabilityFilter and a ModelName* scenario. Find why passing seeds need ~25 rounds of 6 simulated years each instead of a few, and fix the cause. Candidates: a damped correction step; a convergence test on an averaged measurement instead of one noisy round. Raising the 30-round cap alone only hides the problem.
  - ExactNv0 (`CalcNvO.cpp`): stop noise in the measured human infectiousness (`laggedKappa`) from producing negative emergence. Candidates: smooth `laggedKappa` before the solver; clamp small negatives to zero. Keep the error for inputs that are genuinely infeasible.
  - Look at the SimpleMPD negative-emergence check (F24) in the same way.
  - **Every fix changes outputs: ask the user before each one.** Regenerate `test/expected/` for the affected scenarios only with approval, and batch it with D2b/M4's regeneration where the order allows. Regenerate the statistical references of the affected scenarios in their own commit (§ Statistical tests (5)).
  - SimpleMPDTest writes ctsout during warmup (`duringInit`), so its length follows the number of calibration rounds (F29). Either V1 makes the round count fixed, or the stats tooling keys such rows by time from the end of the run and ignores the warmup rows.
  - Then build references for ModelName*, AvailabilityFilter, ExactNv0 and SimpleMPDTest and enable their `stat_*` tests.
- **Done when:** seeds 1001–1500 and 2001–2005 run without an abort for every registered scenario, and every registered scenario has a reference.
- **As built:** six fitter changes (every species fitted each round; 5-year mean S_v; 5-year mean kappa for the exact solver; SimpleMPD negative-resources guard; a rotation check in the stop test; `find_angle` keeps no rotation unless another fits better), a duringInit ctsout reader and NaN-only-sometimes measures in the stats tooling. Details in the V1 entry of `PROGRESS.md` and FINDINGS F16, F24, F26, F27, F29, F35–F37.
- **Gates:** G-unit, G-style, G-perf. G-exact and G-stat on the scenarios the fix does not touch. For the ones it touches, the change is intended: show which measures moved, as for a reference regeneration.

## Stage C: Extract the Simulation (Phase 1)

### C1: Move the initialisation into `Simulation`
- **Needs:** A2. **Read:** § Mapping.
- **Do:**
  - Create `model/Simulation.{h,cpp}`.
  - Move the ordered `init()` chain from `main.cpp` into its constructor, keeping the exact call order.
  - The globals stay as they are.
- **Done when:** `main.cpp` constructs a `Simulation` and calls into it.
- **Gates:** G-exact, G-unit, G-perf (once available).

### C2: Move the phases and the step loop
- **Needs:** C1.
- **Do:**
  - Move the warmup, EIR calibration, main phase and `run()` into `Simulation::step()`, `run_until()` and `run_phase()`.
  - Keep the checkpoint read/write behaviour identical.
  - `main.cpp` becomes argument parsing plus a call to `Simulation`.
- **Done when:** `main.cpp` is under ~100 lines.
- **Gates:** G-exact (including the checkpoint tests), G-unit, G-perf.

## Stage D: De-globalise (Phase 2)

**Bridge pattern used by every D chunk**, so that each chunk stays small:
- Each global family moves into an object owned by `Simulation`.
- The old static accessors are kept temporarily. They delegate through a single "current simulation" pointer, so call sites can migrate gradually.
  - As built in D1: one pointer per family in `namespace bridge` (`bridge::current_clock`), set for `Simulation`'s lifetime by a binding member (`ClockBinding`) declared right after the family's object. A single `Simulation*` would need `Simulation`'s full definition in every inline accessor, which `Global.h` can't include. Later D chunks add their pointer and binding next to it; `Simulation` sets them all, so they still act as one current simulation.
- Each chunk:
  1. converts one family
  2. migrates the call sites in the modules it owns
  3. runs `/rename-module` on those modules as a separate commit
  4. runs `/modernize-module` (from M2) on the same modules: a tool-made fix-it commit, then a hand commit for the judgement items (§ Modernisation policy)
- D9 removes the bridge.
- `PROGRESS.md` keeps a table of modules with their rename and modernisation status. Any module the D chunks did not reach is swept before F0.

For each D chunk, **Needs:** the previous D chunk plus B4 and M2. **Gates:** G-exact, G-unit, G-style and G-perf, except where a chunk says otherwise.

| Chunk | Global family → new owner |
|---|---|
| **D1** | `sim::` time statics in `model/sim.h` → `Clock`, a member of `Simulation` |
| **D2** | `util::master_RNG` → an RNG owned by `Simulation`, with the same single stream and draw order |
| **D2b** | Split into per-purpose RNG streams. **Changes draw order on purpose.** Needs S6, S7, V1 and the user's answer to Decision 1. Gate: G-stat (including `statistical-full`) instead of G-exact. Regenerate `test/expected/` only with the user's approval. Agreed design (2026-10-21): separate ChaCha master streams for the population and for transmission; each `Human` gets four Xoshiro streams, seeded from the population master in a fixed order: host (heterogeneity, infection incidence, within-host, infections, pathogenesis, imported infections), clinical (case management, decision trees run by the clinical model, neonatal mortality), intervention (coverage, component sampling, decision trees run by interventions) and monitoring (survey and ctsout diagnostics). The statistical references are kept, as the yardstick for this chunk; `test/expected/` is regenerated at the end of D2b and again after M4. |
| **D3** | `ModelOptions`, `CommandLine` bitsets, `Parameters` → a `ModelOptions` object built once and owned by `Simulation`. *As built:* three `Simulation` members, built at their old points of the init chain: `util::CommandLineOptions` (returned by `CommandLine::parse`), `util::ModelOptionFlags` and `Parameters`; the old static accessors are the bridge. See the D3 entry in `PROGRESS.md`. |
| **D4** | Within-host and infection file statics (`WHFalciparum.cpp:55-79`, `CommonWithinHost`, the `Infection` subclasses) → component instance members. Split by subdirectory if it grows past ~20 files. |
| **D4a** | *Split from D4 at its start (about 35 files).* The P. falciparum within-host layer: the statics of `WHInterface`, `WHFalciparum`, `CommonWithinHost` and `DescriptiveWithinHost` → a `WithinHost::WithinHostModel` owned by `Simulation`, which creates the per-human models; each holds a pointer to its parameters. Bridge: `WHInterface::createWithinHostModel` (called by `Human`). |
| **D4b** | `Infection/` statics (`Infection::s_latentP`, the Descriptive, Empirical, Molineaux, Penny and Dummy parameters, the `CommonWithinHost::createInfection`/`checkpointedInfection` targets) → parameter structs in `WithinHostModel`, handed to each infection by the within-host model that creates it. *As built:* `DescriptiveInfectionParams` (in `DescriptiveWithinHostParams`), and a `CommonInfectionModel` (in `CommonWithinHostParams`) holding the infection kind with the Empirical, Molineaux and Penny params, whose `create`/`load` replace the function pointers; the latent period is `FalciparumParams::latent_p`, copied into each infection. See the D4b entry in `PROGRESS.md`. |
| **D4c** | `WHVivax` statics, including `setHSParameters` (called by the clinical models). *As built:* `VivaxParams` (in `WithinHostModel`), with the latent period from the shared `read_latent_p` and the liverStageDrug values in `VivaxParams::health_system`, which `changeHS` still changes at run time through the static `WHVivax::set_hs_parameters` and a non-const bridge accessor (`bridge::mutable_within_host_model`). See the D4c entry in `PROGRESS.md`. |
| **D4d** | The `Genotypes`, `diagnostics` and `Treatments` registries (used by transmission, clinical and intervention code). *As built:* `WithinHost::GenotypeRegistry` and `WithinHost::DiagnosticRegistry`, `Simulation` members with their own bridge pointers, built at the old init points; the static `Genotypes` and `Diagnostics` (renamed from `diagnostics`) classes remain as facades for other modules. The treatment list is a `TreatmentRegistry` in `WithinHostModel`, extended by `setHS`/`changeHS` through `bridge::mutable_within_host_model()`, like D4c's health-system values. The genotype sampling mode is checkpointed through the registry, passed to `read_checkpoint`/`write_checkpoint`. See the D4d entry in `PROGRESS.md`. |
| **D5** | PK/PD `schedules`/`dosages` and `PerHost::params` → instance state. *As built:* `pk_pd::PkPdParams` (new `PkPd/PkPdParams.h`) in `CommonWithinHostParams`, built where `LSTMModel::init` ran: a `DrugRegistry` (drug types, names, drugs in use) and a `CourseRegistry` (schedules and dosage tables). Each `LSTMModel` holds a pointer to it; the static `LSTMTreatments::find_schedule`/`find_dosages` remain as facades for the clinical and intervention code. The GSL integration workspaces became `thread_local`. `PerHost::params` (`Transmission::PerHostAnophParams`) moved to D7, with the transmission init that sets it. See the D5 entry in `PROGRESS.md`. |
| **D6** | Pathogenesis and clinical statics → instance members |
| **D6a** | *Split from D6 at its start (about 30 files).* The pathogenesis statics (`PathogenesisModel`, `Submodels`) → a `Pathogenesis::PathogenesisParams` in `WithinHostModel`, whose constructor already runs their init; each pathogenesis model and `WHVivax` (non-malaria fevers) holds a pointer to it. *As built:* `PathogenesisParams` with `MuellerParams` and `PyrogenParams`, built at the two old init points; `create` and `sample_nmf` replace the static `createPathogenesisModel` and `sampleNMF`. See the D6a entry in `PROGRESS.md` |
| **D6b** | The clinical model statics (`ClinicalModel`, `InfantMortality`, `CM5DayCommon`, `ImmediateOutcomes`, `DecisionTree5Day`, `ClinicalEventScheduler`, `ESCaseManagement`) and `NeonatalMortality` → an object owned by `Simulation`, changed at run time by `changeHS` like D4c's health-system values. Includes F53 for the neonatal diagnostic. *As built:* `Clinical::ClinicalParams` (new `Clinical/ClinicalParams.h`), a `Simulation` member built where `ClinicalModel::init` ran, with `CM5DayParams`, `ImmediateOutcomesParams`, `DecisionTree5DayParams` and `EventSchedulerParams` (which holds `ESCaseManagement`'s trees); `set_health_system` replaces `setHS`, reached by `changeHS` through `bridge::mutable_clinical_params()`; `create` replaces `createClinicalModel`. `InfantMortality` and `NeonatalMortality` are instance classes, `Simulation` members passed to `Host::update` and the checkpoint functions; monitoring reads the infant mortality through a bridge pointer. `ClinicalModel::hs_memory` stays as a facade for D6c's decision-tree node. See the D6b entry in `PROGRESS.md` |
| **D6c** | The decision-tree library (`CMDecisionTree.cpp`'s `decision_library`, used by the health system and by the decision-tree intervention) → owned by `Simulation`; the trees take the `DiagnosticRegistry` and `PkPdParams` instead of the facades (F53 for `CMDTDiagnostic`, D5's follow-up). *As built:* `Clinical::DecisionTreeLibrary` (in `CMDecisionTree.h`), a `Simulation` member declared before `ClinicalParams` and built right after it, from the `DiagnosticRegistry`, the within-host model's `PkPdParams` and the health-system memory (`ClinicalModel::hs_memory()` went). `ClinicalParams::set_health_system` takes it; `changeHS` and the decision-tree intervention reach it through `bridge::mutable_decision_tree_library()` until D8. See the D6c entry in `PROGRESS.md` |
| **D7** | Transmission and vector statics → instance members, including `Transmission::PerHostAnophParams`' statics and `PerHost::relAvailAge` (moved here from D5). *As built:* those three were the module's only statics. They became `Transmission::PerHostParams` (in `PerHost.h`), a `Simulation` member declared before the population and the transmission model, built where `PerHost::init` ran; species are added by the vector-model factory at the old point, and the percentiles are computed at the old two points. Each `PerHost` and `AnophelesModel` holds a pointer to it; `Human` and the intervention deployments reach it through `bridge::per_host_params()` until D7b and D8. `create_transmission_model` also takes the transmission master RNG (D2b's follow-up) and the `GenotypeRegistry`, whose count the models store (D4d's follow-up). See the D7 entry in `PROGRESS.md`. |
| **D7b** | *Added at the start of D7 (2026-10-23).* The host and population statics no other row owns: `InfectionIncidenceModel`'s file globals (its parameters and model-option flags) and its `ctsNewInfections` counter, and `AgeStructure`'s statics (`PopulationAgeStructure`) → objects owned by `Simulation`. Also `Human` takes the population master RNG by injection instead of `bridge::master_rngs()` (D2's follow-up). Renames and modernises `model/Host/InfectionIncidenceModel` and `model/PopulationAgeStructure`. *As built:* `Host::InfectionIncidenceParams` (built where `InfectionIncidenceModel::init` ran, from the `Parameters` and `ModelOptionFlags`; `create` replaces `createModel`), `Host::NewInfections` (the ctsout counter, passed to `Host::update` and the checkpoint functions at its old position) and `AgeStructure` as an instance class (the fit state in a file-local struct handed to GSL), all three `Simulation` members. `Human` takes a `HumanParams` (the `PerHostParams` and `InfectionIncidenceParams`) and the population master RNG, held by `Population` with the `AgeStructure`; `bridge::master_rngs()` lost its last user and went. See the D7b entry in `PROGRESS.md`. |
| **D8** | Static `InterventionManager` → an instance per `Simulation`. *As built:* every static of `model/interventions`: the manager's six (an instance class, a `Simulation` member declared before the population, filled by `init` at the old point), the `removeAtIds` global (a member, `remove_at_ids(code)`), the ITN, IRS and GVI `componentsByIndex` registries and `VaccineComponent::params` (each per-human part holds a pointer to its component) and `VaccineComponent::reportComponent` (a flag on the first vaccine component). The `PerHostParams`, `ClinicalParams`, `DecisionTreeLibrary`, `DiagnosticRegistry` and `PkPdParams` are passed in, so `bridge::per_host_params()`, `bridge::mutable_decision_tree_library()`, `bridge::mutable_clinical_params()`, `Diagnostics::get` and the `LSTMTreatments` facades went. Other modules (Human, PerHost, decision-tree cohort and deploy nodes, treatments' triggered deployments, monitoring cohorts) and the vaccine checkpoint load reach the manager through `bridge::intervention_manager()` until D9. See the D8 entry in `PROGRESS.md`. |
| **D9** | `mon::internal::runtime` → owned by `Simulation`. Remove the bridge pointer. Add the G-two-sims test. Gates add G-two-sims. *Split at its start (2026-10-23) into D9a–D9f*: the bridges reach about 90 files (the clock alone 371 call sites in 54 files). |
| **D9a** | `mon::internal::runtime` and `mon::Continuous` → `Simulation` members; G-two-sims for simulations run one after another; rename and modernise `model/mon`. *As built:* `mon::MonitoringState` (the runtime state, behind `bridge::monitoring()` for its ~160 record sites until D9d) and `mon::Continuous` as a class, injected where callbacks are registered (`Simulation`, `register_continuous_population_callbacks`, `TransmissionModel` and `VectorModel` through `create_transmission_model`) and into the checkpoint functions. G-two-sims is the ctest `two_sims`. `deploy::Method` became `enum class DeployMethod`. See the D9a entry in `PROGRESS.md`. |
| **D9b** | The cold bridges: `CommandLine`, `ModelOptions`, `ClinicalParams`, `InfantMortality`, `InterventionManager` and `WithinHostModel` (with `mutable_within_host_model`) → passed in through `HumanParams`, factories and constructors. *Split at its start (2026-10-23) into D9b1 and D9b2* (about 35 files). |
| **D9b1** | The flag bridges and infant mortality: `ModelOptions` (20 reads in 8 files) and `InfantMortality` → passed in, both bridges removed; every `CommandLine` static read passed in except UnitParse's and AgeGroupInterpolation's (D9e), and the `output_name`, `output_format`, `ctsout_name` and `lookup_resource` statics removed. Owns no new module (CommandLine, ModelOptions, Transmission, interventions and mon are already renamed and modernised). *As built:* `HumanParams` holds the `ModelOptionFlags`; `create_transmission_model` and `InterventionManager::init` take the flags and the `CommandLineOptions` and pass them on (the transmission constructors and `AnophelesModel::init_eir` take `VACCINE_GENOTYPE` and `--print-EIR` as bools, the manager keeps `verbose`); `Clock::init` passes the options to `read_survey_dates`; `Continuous::init` takes the ctsout name; `write_survey_data` takes the options and the `InfantMortality`. `util::ModelOptions`, `bridge::model_options`, `bridge::infant_mortality` and their bindings are gone. See the D9b1 entry in `PROGRESS.md`. |
| **D9b2** | The object bridges: `InterventionManager`, `ClinicalParams` and `WithinHostModel` (with `mutable_within_host_model` and `WHVivax`'s `bridge::command_line()`) → passed in through `HumanParams`, factories and constructors; they interlock through `Human`, the treatments' triggered deployments and the health-system setup. Rename and modernise `model/Host/Human.{h,cpp}` and `model/Population.{h,cpp}`. *As built:* `HumanParams` also holds the within-host model, the clinical params and the manager; `Human` keeps the manager pointer (removal lists, checkpoint read). Each per-human within-host model holds the `TreatmentRegistry`. The health-system setup (`ClinicalParams::set_health_system`, also from changeHS) takes the mutable within-host model and the manager; `VivaxParams` stores the deprecation-warnings flag. `DecisionTreeLibrary` holds the manager for its cohort and deploy nodes; `PerHost::has_active_interv`, the PerHost and vaccine checkpoint reads and `mon::init_cohorts` take it. The three bridges, their bindings, `WHInterface::add_treatment`/`create_within_host_model` and `WHVivax::set_hs_parameters` are gone. See the D9b2 entry in `PROGRESS.md`. |
| **D9c** | `Genotypes` and `Diagnostics` → passed to the within-host params and the infections (per-infection hot path: G-perf). *As built:* `FalciparumParams` holds pointers to both registries (no new per-human member: the falciparum models already hold their params), and `Infection::is_hrp2_deficient` takes the genotype registry as an argument. Off the within-host path: `VaccineComponent` (through `InterventionManager::init`), `mon::init_reporting` (the false-positive check, and the genotype count to the report stores), `ClinicalParams` (ImmediateOutcomes' diagnostic) and the patent-hosts ctsout callback take them; WHVivax's one-genotype assert moved to `WithinHostModel`'s constructor. Both bridges, their bindings and the `Genotypes`/`Diagnostics` facades are gone. No module to rename or modernise (all already done). See the D9c entry in `PROGRESS.md`. |
| **D9d** | D9a's `bridge::monitoring()` → the `MonitoringState` passed to its record sites. *As built:* two routes. Every `mon::` function not given a human takes the state as a parameter (info, management, condition, cohort and checkpoint functions, `record_stat` without a human, `record_event` by survey, `mon/init`), passed by `Simulation`, `Clock::init`, the checkpoint functions, the `WithinHostModel` constructor (the init-time `is_used` checks), `InterventionManager::init` (conditions) and `TransmissionModel::summarize` (forwarded to `AnophelesModel::summarize`). The overloads that take a human record into that human's state: `HumanParams` holds a pointer and `Human` keeps it (`Human::monitoring()`), so the ~130 per-human call sites did not change. `Episode` holds the pointer, since it reports from its destructor; `ClinicalParams::create` passes it. The bridge and both bindings are gone. No module to rename or modernise (all already done). See the D9d entry in `PROGRESS.md`. |
| **D9e** | The clock (`Sim::` accessors that read it) → passed in. Split by module at its start if needed. Also UnitParse's and `AgeGroupInterpolation::outputSamples`' `CommandLine::option` reads (moved here from D9b: both read the clock too, so their ~40 callers are threaded once), then remove `CommandLine::option`, the CommandLine bridge and `CommandLineBinding`. *Split at its start (2026-10-27) into D9e1–D9e5*: 408 call sites in 61 files. Three routes: init-time code takes `const Clock&`; run-time objects keep a `const Clock*` in the params or owner they already hold (`HumanParams`, the within-host and clinical params, `DecisionTreeLibrary`, the transmission model, the intervention components); leaf objects with no params pointer (infections, vivax broods) take the time as an argument. |
| **D9e1** | The conversion layer and the CommandLine bridge: `UnitParse`, `DecayFunction` and `AgeGroupInterpolation` take the clock and the `CommandLineOptions` (about 45 call sites, through `Clock::init`, `mon/init`, `Continuous::init`, the within-host and clinical params, `set_health_system`, `DecisionTreeLibrary`, `InterventionManager::init`, the ChangeHS deployment and `PerHostParams`); then remove `CommandLine::option`, the CommandLine bridge and `CommandLineBinding`. Gates add G-cli. *As built:* every function of the three takes `(const Clock&, const CommandLineOptions&)` (`parse_date` the clock only); `Clock::init` passes itself. `DecayFunction` keeps the clock pointer for `sample_age_of_decay`, so its run-time callers did not change; `DecisionTreeLibrary` and the changeHS deployment keep pointers to both; `Continuous::init` takes the options in place of the ctsout name. G-cli's script arrives with M3, so the console A/B was done by hand (as in D3). The four files had not been renamed or modernised: they were done here (`UnitParse` → `unit_parse`, `DefaultUnit` an `enum class` behind `using enum`). See the D9e1 entry in `PROGRESS.md`. |
| **D9e2** | Host and Clinical: `HumanParams` holds the clock (`Human::clock()`); `Human`, `Population`, `PopulationAgeStructure`, `NeonatalMortality`, `InfectionIncidenceModel`, `ImportedInfections`, the clinical models and `Episode` read it. *As built:* `Human` keeps the pointer from `HumanParams` (`Human::clock()`, which `Episode::update` and the uncomplicated decision-tree node also use) and `Population::clock()` serves the ctsout callbacks. `ClinicalParams` and `InfectionIncidenceParams` keep the clock their constructors take, for the clinical models and the incidence models' `one_ts`; `ImportedInfections` keeps the one `init` takes, so `InterventionManager` is unchanged. `AgeStructure`, `NeonatalMortality` and `InfantMortality` take it at construction, and `NeonatalMortality::update` takes it from `Simulation`; `InfantMortality::all_cause` loops to its vector's size. `ImportedInfections.h`, the last Host file not yet done, was renamed and modernised; its sort projects on `Rate::time` because the tool's `ranges::sort(rate)` did not compile. A new A/B variant covers a decision tree deploying a cohort that expires. See the D9e2 entry in `PROGRESS.md`. |
| **D9e3** | WithinHost and the infections (per-infection hot path: G-perf): the within-host params hold the clock; `Infection`, `DescriptiveInfection` and `VivaxBrood` take the times they need as arguments. *As built:* `FalciparumParams` and `VivaxParams` take the clock at construction and keep a pointer to it (`WHFalciparum::clock()`); the pathogenesis params, `Treatments` and `DescriptiveInfectionParams` use the init-time clock they are given. The infections hold no clock: `Infection` and the common infection models take their start date, `blood_stage` takes `latest_ts0`, `DescriptiveInfection::expired` takes `ts0`, and the descriptive constructor and `determine_densities` take the clock, since they also need the step length. `VivaxBrood` reads the clock of the `VivaxParams` its constructor and `update` are already handed, so it gains neither a member nor an argument; `is_patent` takes `latest_ts0`. No rename or modernise was due: no new identifier broke the naming rules, and every file was done in D4 and D6a. Three new A/B variants cover stage-specific clears between steps (common and descriptive models) and vivax `nTransmit`. See the D9e3 entry in `PROGRESS.md`. |
| **D9e4** | Transmission: `TransmissionModel` (and `VectorModel`, `NonVectorModel`, `AnophelesModel`) hold the clock, set by `create_transmission_model`; `PerHost`. `AnophelesModel::update(d0, …)` keeps the step's `ts0`, not `d0`. *As built:* `TransmissionModel` keeps the clock its constructor takes (`clock()`); `VectorModel` and `NonVectorModel` forward it from `create_transmission_model`, which `Simulation` passes its clock. `AnophelesModel` (and `SimpleMPDAnophelesModel`) take it at construction from `create_anopheles_model`. The create functions and `PerHostParams::adult_age` take it for their init-time reads, and the vector-stat sums take it for the step length. `PerHostInterventionData`'s constructor takes the deploy time, and GVI, IRS and ITN pass `Sim::now()` until D9e5 (F87). `update` keeps `ts0` (F91). No rename or modernise was due (both done in D7). Three new A/B variants cover the vector model's `changeEIR` and the required-days bound of both models (F92). See the D9e4 entry in `PROGRESS.md`. |
| **D9e5** | interventions and mon: `InterventionManager`, the deployments and components (the per-human GVI/IRS/ITN/vaccine objects through their component), `Continuous`, `mon/init` and the unit-test suites' direct reads; then remove the clock facades from `Sim`, `bridge::current_clock` and `ClockBinding`. *As built:* the `TimedDeployment` base keeps the clock its constructor takes (`clock()`), and every deployment forwards it. `ContinuousHumanDeployment`, the ITN, IRS, GVI and vaccine components, and `InterventionManager` and `mon::Continuous` (both set in `init`) keep a `sim_clock`. The per-human GVI, IRS, ITN and vaccine objects read their component's clock. `TriggeredDeployments` and its sub-lists take the clock at construction, and the per-human deploys read `human.clock()`. `mon::init_reporting` is unchanged: only `init_age_groups`, called from `read_survey_dates`, reads the clock. The unit-test suites read `UnittestUtil::clock()`. Then the stateful `Sim::` facades, `namespace bridge` and `ClockBinding` went. The pure `Sim::` constants and conversions stay, and the time-variable doc comments moved to `Clock`. So D9f's removal of `namespace bridge` and README's bridge text are done here. F87 was reproduced in Debug, not fixed. Six new A/B variants: three for F87, and three for clock reads no variant reached. See the D9e5 entry in `PROGRESS.md`. |
| **D9f** | Remove `namespace bridge` and the bindings; G-two-sims with interleaved simulations; README's bridge text. *As built:* the bridge removal and README text were done in D9e5. D9f adds `Simulation::set_step_hook` (called by `run_until` after each step) and `openMalaria-two-sims --interleave`: one thread per simulation, one running at a time, handing the turn on round-robin after each time step, so constructions, steps and destructions interleave in a fixed order. ctest `two_sims_interleaved` runs seven scenarios that way, with 1-day and 5-day steps and one scenario twice; `two_sims.py` kills a hung driver after `--timeout` seconds. See the D9f entry in `PROGRESS.md`. |

## Stage E: Config boundary (Phase 3)

**Pattern for every E chunk:**
- Define plain `om::config::<Area>` structs.
- Add the XML → config translation under `model/io/xml/` (or `src/io/xml/` after F0).
- Make the area's components consume config, never `scnXml::`.

For each E chunk, **Needs:** the previous chunk; E1 needs D9. **Gates:** G-exact, G-unit, G-style.

| Chunk | Area |
|---|---|
| **E1** | Health system, including replacing the runtime XML uses: `ClinicalModel::setHS` and `TimedChangeHSDeployment`. *Split at its start (2026-10-31) into E1a and E1b* (about 30 files). Config structs live in `OM::config` (`model/config/`; the tree's namespace is still `OM`), translators in `OM::io::xml` (`model/io/xml/`). A translator is structural only: it does not throw, warn or read the clock. Strings that carry units stay strings, and the components resolve and validate them where they do today, so errors (including a bad changeHS, which fails when deployed) keep their text and timing. |
| **E1a** | Decision trees: `config::DecisionTree` and its translator; `DecisionTreeLibrary::create` and the `CMDT*` nodes take config; `CMDTDeploy` gets a config sibling of `HumanIntervention`'s `DTDeploy` constructor. The health-system setters translate their trees in place until E1b. *As built:* `config::DecisionTree` holds a `std::variant` over the node kinds (an empty tree is `std::monostate`; the list actions are `std::vector`s, and an empty one is still "unterminated"), children in a copyable `config::Box`; `multiple` keeps one list per child kind, the order the model builds them in. Config and translator files are `snake_case` (`config/decision_tree.h`, `io/xml/decision_tree.cpp`). The MDA `DecisionTreeComponent` also translates in place (until E5). Unused `name` attributes are not carried. Catch2 `XmlConfigTests.cpp` checks the translation. F100 found (a tree's `treatPKPD delay_h` is ignored). See the E1a entry in `PROGRESS.md`. |
| **E1b** | The rest of the health system: `config::HealthSystem`, `config::Clinical`, and the shared `AgeGroupValues`, `TreatmentOption` and `LiverStageDrug`, with config overloads of `AgeGroupInterpolator::set`, `TreatmentRegistry::add` and `VivaxParams::set_health_system` (their scnXml overloads stay for other areas' callers until E3/E5). `TimedChangeHSDeployment` holds a `config::HealthSystem`; `InterventionManager::init` translates changeHS (a bridge until E5). End state: no `scnXml` in `model/Clinical`. *As built:* `config::AgeGroupValues` has its own header (`util` includes it); `AgeGroupInterpolator::set` takes config only, so its callers outside the health system (`CommonWithinHost`, `PathogenesisModel`, `PerHost`) translate in place until E3/E4, rather than `util` keeping an XML overload. `TreatmentOption` extends `TriggeredDeployments` in the schema, so its config carries the triggered-deploy lists; `interventions::TriggeredDeployments` (only subclass: `Treatments`) takes them, and `HumanIntervention` gains a component-id sibling for its `SubList`. `TreatmentRegistry::add` and `VivaxParams::set_health_system` take config outright (no other callers). `ClinicalParams` is built from `config::Clinical` and the initial `config::HealthSystem` instead of the whole `scnXml::Scenario`. `UnittestUtil.h`'s dummy `scnXml::HealthSystem` stays (part of a whole dummy scenario no clinical code reads) and `ESCaseManagementSuite.h` stays (not compiled). F101 found (a `changeHS` is validated only when deployed). See the E1b entry in `PROGRESS.md`. |
| **E2** | Transmission and vectors, including `changeEIRIntervention` *Split at its start (2026-10-31) into E2a and E2b*: the transmission code reads two shared `util` types, the samplers and `DecayFunction`, that within-host, PK/PD and interventions also use, and moving them with transmission would make it about 30 files. |
| **E2a** | The shared types transmission reads: `config::DecayFunction`, `config::SampledValueCV`/`SampledValueLN` and `config::BetaMeanSample`, with translators. `DecayFunction::make_object`, `SimpleDecayingValue::set`, `createSampler` and `BetaSampler::setParams` take config only (as `AgeGroupInterpolator::set` did in E1b, so `util` does not depend on `io/xml`); their callers translate in place: transmission (`PerHost`, `AnophelesModel`) until E2b, `WHVivax` and `LSTMDrugType` until E3, interventions until E5. `NormalSampler` and `WeibullSampler`, which transmission does not use, wait for E3/E5. *As built:* as planned. `config::DecayFunction` nests its children in a `std::vector` (no `Box` needed); `config::SampledValueLN` extends `SampledValueCV`, as the schema does; the translators share `io/xml/optional_attribute.h`. The legacy `createSampler`/`setParams` names carry `NOLINT` until util's rename. A/B variants cover the decay functions and sampler forms no scenario uses. F102 and F103 found in E2b's code. See the E2a entry in `PROGRESS.md`. |
| **E2b** | Transmission itself: `config::Entomology` (mode, scaled annual EIR, non-vector EIR, the anopheles species with seasonality, simpleMPD, mosquito and non-human-host parameters), `config::VectorIntervention` and `config::VectorTrap`; `create_transmission_model`, `PerHostParams`, `init_vector_interv`, `init_vector_trap` and `change_eir_intervention` take config, and `TimedChangeEIRDeployment` holds it. `InterventionManager::init` translates changeEIR, the vector-population interventions and traps (bridges until E5). End state: no `scnXml` in `model/Transmission`. *As built:* as planned, in three code steps (the non-vector EIR and changeEIR first, since they share `average_eir`; then the factories and per-host parameters; then the vector-population interventions and traps). `config::Entomology` holds a `std::variant` over non-vector and vector data and `config::Seasonality` one over Fourier, monthly and daily values, as the schema's choices; only fields the code reads are carried (not `lifeCycle`, the vector-level `nonHumanHosts`, F104, or `EIRDaily@origin`). `init_vector_interv` takes the whole `config::VectorIntervention` (name and species). `NonVectorModel`'s constructor drops its unused entomology parameter. `model/Transmission` includes no `schema/` or `io/xml/` header either. See the E2b entry in `PROGRESS.md`. |
| **E3** | Within-host, infection and PK/PD. *Split at its start (2026-11-02) into E3a and E3b, and E3c added at the start of E3b* (about 30 files: 7 in `model/PkPd`, 13 in `model/Host/WithinHost`, the samplers, `Simulation.cpp` and the unittest fixtures). |
| **E3a** | PK/PD: `config::Pharmacology` (the drugs, with PK and PD phenotypes, and the treatment schedules and dosage tables) and its translator; `DrugRegistry`, `LSTMDrugType`, `LSTMDrugPD`, `CourseRegistry` and `PkPdParams` take config. `WithinHostModel` translates the pharmacology in place (a bridge until E3b). End state: no `scnXml`, `io/xml/` or `schema/` in `model/PkPd`. *As built:* as planned. `config::Pharmacology` holds the drugs, schedules and dosage tables; the drug and treatment parts are in `config::pkpd` (`config/pharmacology.h`). `PkPdParams` takes `std::optional<config::Pharmacology>` (empty registries when absent, as before). `Dosages` keeps the `age`, `bodymass` and `multiply` fields side by side, as the code tests them, so the checks the XSD makes unreachable stay. `PD@locus` is not carried (F105: never read). The unittest drug fixtures (`UnittestUtil.h`'s `drug_helpers`, `GenotypesSuite`) build config. A/B variants pin the IC50 log correlation's value with an IC50 CV. See the E3a entry in `PROGRESS.md`. |
| **E3b** | Within-host: `DiagnosticRegistry` (the diagnostics and the surveys' detection limit or diagnostic), `GenotypeRegistry` (parasite genetics; whether the vector model and dynamic mode are used from `config::Entomology`), `VivaxParams` (with `WeibullSampler` on config), `CommonWithinHostParams` (weight), `PathogenesisParams` (NMF incidence from `config::Clinical`) and `WithinHostModel` (latentP) take config. End state: no `scnXml`, `io/xml/` or `schema/` in `model/Host/WithinHost`. *Asked at its start (2026-11-02):* the user chose to delete the uncompiled `DescriptiveIPTInfection` files and their no-op hook `DescriptiveInfection::ipt_attenuate_asexual_density` (F45; `EmpiricalInfection`'s two uncalled functions stay), and to move `Parameters`, `ModelOptionFlags` and `ModelNameProvider` in a new chunk E3c. latentP (an attribute of `model/parameters`) is carried as an optional string until E3c. *As built:* as planned. `config/within_host.h` holds `Diagnostic` (a variant over the deterministic and stochastic tests; the schema-unreachable "neither" error moves into the translator), `SurveyDiagnostic`, `ParasiteGenetics`, `Vivax` (with `HypnozoiteReleaseDistribution : SampledValueLN`), `HumanWeight : AgeGroupValues` and `WithinHost` (latentP, vivax, weight, pharmacology, each optional); `config::WeibullSample` is in `config/sampled_value.h`. Translators in `io/xml/within_host.cpp`. `Simulation` translates the entomology once, before `GenotypeRegistry` (its translator's only error is unreachable, so the order of errors is unchanged), and `config::Clinical` once for the within-host and clinical models. The unittest diagnostics and genotype fixtures build config. A/B variant `registries/diagnostics_stochastic_zero_dens50`. `git grep -E 'scnXml|io/xml/|schema/' model/Host/WithinHost` is empty. See the E3b entry in `PROGRESS.md`. |
| **E3c** | Model parameters, options and name (added 2026-11-02, at the start of E3b): `Parameters`, `ModelOptionFlags` and `ModelNameProvider` take config (`model/parameters` with its `interval`, `latentP` and parameter list, `modelOptions`, `modelName`), with their unittest fixtures; latentP moves from E3b's within-host config into the model parameters' config. **Needs:** E3b. Also F106 (added 2026-11-02, after E3b): delete the uncalled `NormalSampler::setParams(const scnXml::SampledValueN&)` and `util/sampler.h`'s `schema/util.h` include. End state: `Parameters.h`, `util/ModelOptions.{h,cpp}`, `util/ModelNameProvider.h` and `util/sampler.{h,cpp}` include no `scnXml`, `io/xml/` or `schema/` header. *As built:* as planned, except F106. `config/model_setup.h` holds `ModelSetup` (optional name, optional `ModelParameters` with interval, latentP and the numbered values in order, and the options in order); `io::xml::model_setup_config` translates `scnXml::Model` once in `Simulation`. `ModelNameProvider` takes the optional name, `Parameters` the optional parameters, `ModelOptionFlags` the options, `Clock::init` the optional parameters for the interval, and `WithinHostModel` the optional parameters for latentP (removed from `config::WithinHost`). F106: the overload has two callers (ITN, IRS), so instead of a delete `NormalSampler::setParams` takes a new `config::SampledValueN`. New A/B group `model_setup` (16 variants). See the E3c entry in `PROGRESS.md`. |
| **E4** | Demography and population. *As built:* `config/demography.h` holds `Demography` (population size, maximum age in years, the age groups' upper bound and percentage in order; not the name or `ageGroup@lowerbound`, F109, which nothing reads), translated once in `Simulation` by `io::xml::to_config`. `AgeStructure` takes it, `Clock::init` takes it for the maximum age (it still takes `scnXml::Scenario` for the monitoring dates, E6), and the population size comes from it. `NeonatalMortality` takes the `config::Clinical` from E1b (its optional diagnostic name). `Host/ImportedInfections.h` is an intervention (E5). End state: no `scnXml`, `io/xml/` or `schema/` in `PopulationAgeStructure.{h,cpp}` or `Host/NeonatalMortality.{h,cpp}`. A/B `host` gains three demography variants. F110 found (no ctest output depends on the neonatal diagnostic). See the E4 entry in `PROGRESS.md`. |
| **E5** | Interventions. *Split at its start (2026-11-04) into E5a, E5b and E5c* (about 35 files: 9 in `model/interventions`, `Host/ImportedInfections.h`, `Simulation.cpp`, the new config and translators, and F101's dry run). *Also (added 2026-11-02, F101; done in E5c):* validate every `changeHS` at load, after `InterventionManager::init` (decision trees can name intervention components), by replaying the list in date order through the health-system setters into scratch `ClinicalParams`, treatment registry and decision-tree library (the real ones must not gain entries early: their order reaches checkpoints), so a bad late `changeHS` fails at start-up with the same message; A/B `clinical/io_changehs_bad_timesteps`, `io_changehs_bad_cfr` and `es_changehs_wrong_section` show the earlier failure (`util/ab_expected.py` transform), and valid scenarios do not change. |
| **E5a** | The human intervention components: `config::HumanComponent` (id, optional `subPopRemoval`, and a `std::variant` over screen, treatSimple, treatPKPD, decision tree, vaccine (PEV, BSV, TBV), ITN, IRS, GVI, recruitmentOnly and clearImmunity), with translators in `io/xml/interventions.{h,cpp}`; `VaccineComponent`, `ITNComponent` (with its survival and attractiveness factors), `IRSComponent`, `GVIComponent`, `ScreenComponent`, `TreatSimpleComponent`, `TreatPKPDComponent` and `DecisionTreeComponent` take config, with the same checks, messages and order (F111, F112 unchanged). `InterventionManager::init` translates each component in place (a bridge until E5b). End state: no `scnXml`, `io/xml/` or `schema/` in `Vaccine.*`, `ITN.*`, `IRS.*` and `GVI.*`. *As built:* `config/interventions.h` holds `HumanComponent` and the component types; PEV, BSV and TBV are three types over one `config::Vaccine`, so the variant tells them apart; the XSD choices (ITN deterrency, plain or logit effects, two-stage entering and attacking) are variants and the values with in-code defaults (`usage`, `holeIndexMax`, the GVI effects) optionals. The `DTTreatPKPD` and `DTTreatSimple` translators moved from `decision_tree.cpp`'s anonymous namespace to its header and are reused. Nine A/B variants were added first for branches no test reached. `ScreenComponent` uses the `std::vector<std::string>` `HumanIntervention` constructor, and the `sequence<scnXml::Component>`-only one is gone. See the E5a entry in `PROGRESS.md`. |
| **E5b** | Deployments and the rest of `InterventionManager::init`: `config::Interventions` (changeHS, changeEIR, the human components and deployments with their conditions, imported infections, uninfectVectors, vectorPop, addNonHumanHosts, nonHumanHostsModifications, vectorTrap; times and durations stay strings), translated once in `Simulation`; `InterventionManager::init`, `HumanIntervention`, the deployment classes and `ImportedInfections` take config. **Needs:** E5a. End state: no `scnXml`, `io/xml/` or `schema/` in `model/interventions` or `Host/ImportedInfections.h`. *As built:* `config::Interventions` and its parts are in `config/interventions.h`; a field is optional only where the loader acts on its presence beyond iterating (the four vector lists, imported infections, and the `timed` lists of vectorPop and nonHumanHostsModifications; addNonHumanHosts' too until F115's fix); deployments inherit `config::Deployment`, as `Pev` does `Vaccine`. `io::xml::to_config(scnXml::Interventions)` reuses the existing health-system, EIR, component, vector-intervention, trap and decay translators; `Simulation` calls it just before `init` (no translator throws, so errors keep their order). `HumanIntervention`'s component+condition constructor takes ids and `config::DeploymentCondition`s; the non-human-host decay is translated once, not per deploy; the disabled R_0 block (`#if 0`) that named `scnXml` is gone. Four A/B variants were added after the code, for translator plants only Catch2 caught. See the E5b entry in `PROGRESS.md`. |
| **E5c** | F101: validate every `changeHS` at load, as in E5's row, after the initial health system is set. The scratch `ClinicalParams`, within-host treatments and vivax health-system values, and decision-tree library are built fresh (none is copyable), and the dry run uses a command line without deprecation warnings or `--sample-interpolations`, so valid scenarios do not change. **Needs:** E5b. *As built:* `Clinical::check_health_system_changes` replays the initial health system first (so the vivax `pHumanCannotReceive` check and the clinical model's kind start from the real state), then `InterventionManager::health_system_changes()` (the `changeHS` health systems in the stable-sorted deployment order, so the dates are not parsed again); the within-host scratch is a default `WithinHostModel` with vivax deprecation warnings off. A bad `changeHS` dated after the last survey, never deployed before, now fails at load too. The `util/ab_expected.py` transform is `f101`; four new A/B variants (`io_changehs_two_bad_out_of_order`, `io_changehs_unknown_component`, `io_changehs_bad_after_end`, `vivax/changehs_diff_continuous`, the last for F116). See the E5c entry in `PROGRESS.md`. |
| **E6** | Monitoring. Then enforce the boundary: `model` no longer links the `schema` target directly, and `grep scnXml` matches only `io/xml`. *Split at its start (2026-11-04) into E6a and E6b* (about 28 files, about 20 of them non-mechanical: the monitoring consumers, config and translator, then the whole-scenario loader, `Simulation`, its callers and the CMake split). |
| **E6a** | Monitoring: `config::Monitoring` (start date, continuous options, survey options, survey times as strings, age groups, cohorts) and its translator `io/xml/monitoring.{h,cpp}`; `read_survey_dates`, `init_reporting`, `init_cohorts`, `Continuous::init` and `Clock::init` take config, with the same checks, messages and order; `init_reporting` gets the species and drug counts from `config::Entomology` and the pharmacology config. `UnittestUtil.h`'s dummy scenario becomes a `config::Monitoring`. End state: no `scnXml`, `io/xml/` or `schema/` in `model/mon` or `Clock.*`. *As built:* as planned. `config/monitoring.h` holds `Monitoring` with `Continuous` (period string, optional `during_init`, `ContinuousOption`s), `SurveyOptions` (each `SurveyOption` with its optional output number and `by*` categories), `Surveys` (raw `SurveyTime` strings with `reported` and optional repeat strings, and the existing `SurveyDiagnostic`), `MonitoringAgeGroups` and optional cohorts (`CohortSubPop::number` is `long long`, as `xs:integer`, so a number above 2^32 is still rejected). `Clock.h` forward-declares `config::Monitoring`; `Simulation` keeps only the optional `config::Continuous` for the run, and now translates the within-host config before `init_reporting` (for the drug count; no translator throws). `mon/Monitoring.cpp`'s unused `schema/` include is gone. A/B `monitoring` gains 14 variants. F117 found (the false-positive check's message says sensitivity). See the E6a entry in `PROGRESS.md`. |
| **E6b** | The boundary: `config::Scenario` and `io::xml::load_scenario` (the old `util::loadScenario`, then the old `XMLChecker` check, then one translation of the whole scenario; no translator throws, so errors keep their order); `Simulation` takes `config::Scenario`; `util/DocumentLoader.*` and `util/XMLChecker.h` go (`SCHEMA_VERSION` stays in `model`); `model/io/xml` becomes a library `io_xml` that links `schema`, and `model` no longer depends on `schema` or sees its headers. **Needs:** E6a. End state: `git grep scnXml -- model` matches only `model/io/xml/`; `test/two_sims.cpp` and `unittest/UnittestUtil.h` name no `scnXml`. *As built:* `SCHEMA_VERSION` moved to `model/util/version.h.in`; `io_xml` links `model` publicly and `schema` privately (its headers only forward-declare `scnXml`), and the unit tests link `schema` too, since `XmlConfigTests.cpp` and two CxxTest suites build `scnXml` objects. The XSD and Xerces headers stay reachable from `model` where they share an include prefix with GSL (F118). See the E6b entry in `PROGRESS.md`. |
| **E7** | Named models (F107; added 2026-11-03, after E4, at the user's request as a chunk of its own). One function in `config/` expands a named model (its interval, parameter values and options) into an explicit `config::ModelSetup`, applied once in `Simulation` before `Clock`, `Parameters` and `ModelOptionFlags`, which then read plain values and no longer take `ModelNameProvider`; their three unreachable "No pre-set … for the specified model name" errors go. Not in the XML translator (translators are structural only). The A/B group `model_setup` (E3c) checks messages and their order; outputs unchanged. **Needs:** E6 (so `Clock::init` is changed once). *As built:* the expansion returns a struct of its own, `config::ExpandedModelSetup` (interval, `preset_parameters`, options), not a `ModelSetup`: the named model's parameter values are presets the scenario's `<parameters>` override, and the "described twice" check sees only the scenario's list, so the two lists stay apart; and a named model without `<parameters>` needs an interval while `parameters` stays absent (latentP falls back to 15d only then). `config::expand_named_model` is in the new `model/config/model_setup.cpp` (config's first `.cpp`, and its first dependency outside the standard library: `util/errors.h` for "Unrecognized model name"). The base model's options are the four legacy defaults turned off, ahead of the scenario's, which gives the bitset `get_base_model_options` returned (a unit test pins every option off). `Clock::init` takes the interval, `Parameters` the presets and the scenario's parameters, `ModelOptionFlags` the expanded options; `ModelNameProvider.h` is deleted. New Catch2 file `unittest/ModelSetupTests.cpp`; new A/B variant `model_setup/name_unknown_bad_start_date`, so the expansion's place ahead of `Clock::init` is checked. See the E7 entry in `PROGRESS.md`. |

Decision 3 (whether XML stays the main format) must be answered before E1.

## Stage F: Layout and component registry (Phase 4)

| Chunk | Do |
|---|---|
| **F0** | Mechanical move into the target layout (§ Target layering) with `git mv`. Split CMake into per-layer targets whose link dependencies enforce the dependency rule. Make one commit and add it to `.git-blame-ignore-revs`. *Split at its start (2026-11-05) into F0a and F0b. The pre-F0 sweep had not been done, and the include graph breaks the dependency rule (F120), so the move cannot enforce it on its own. The user chose targets that follow the real graph plus an include check with an allowlist, and the file mapping in F0b.* |
| **F0a** | The pre-F0 sweep: `/rename-module` and `/modernize-module` on the modules no D chunk reached (`model/Global.h`, `model/main.cpp`, `model/util/{errors, checkpoint, checkpoint_containers, mod.h, sampler, SpeciesIndexChecker, StreamValidator, vectors.h, random_variates.h, logging}`), and dry runs on `model/config/` and `model/io/xml/`. A row per group in the module status table. *As built:* `model/util` in a tool rename (65 identifiers) plus a hand text rename of the names the tool cannot reach (used in `errors.h`'s macro bodies, the NOLINT'd `setParams`/`createSampler` config overloads, `fromMeanCV`, and code compiled only with `OM_STREAM_VALIDATOR`), a tool modernise and a hand commit; `Global.h`'s guard renamed and its unused `PI` removed; `config/` (keeping `m_exponent`, the XML attribute's name) and `io/xml/` had nothing to rename or modernise. `rename_module.py` now covers `test/`. Three A/B variants reach `SpeciesIndexChecker`'s messages. Found F121 and F122. See the F0a entry in `PROGRESS.md`. |
| **F0b** | Needs F0a. (1) Logic commits removing F120's three core → upper edges: `Clock::init` takes the survey end (`Simulation` calls `mon::read_survey_dates` first), `UnitParse.cpp` drops `mon/Monitoring.h`, the `ComponentId` checkpoint overloads move to `interventions`. (2) One tool-made move commit (in `.git-blame-ignore-revs`): `git mv` per the mapping, every `#include` rewritten relative to `src/`, CMake paths updated, still one target. Mapping (file names unchanged): `Global.h`, `sim.h`, `Clock`, `Simulation`, `Parameters.h` → `src/core/`; `util/` → `src/core/util/`; `config/` → `src/core/config/`; `Host/WithinHost/` → `src/components/within_host/`, its `Infection/` → `src/components/infection/`, its `Pathogenesis/` → `src/components/clinical/pathogenesis/`; `Clinical/` and `Host/NeonatalMortality` → `src/components/clinical/`; `Transmission/` → `src/components/transmission/` (`anopheles/`); `interventions/` → `src/components/interventions/`; `PkPd/` → `src/components/pkpd/` (`drug/`); `Host/Human`, `InfectionIncidenceModel`, `ImportedInfections`, `Population`, `PopulationAgeStructure` → `src/components/host/`; `mon/` → `src/monitoring/`; `io/xml/` → `src/io/xml/`; the root `checkpoint.{h,cpp}` → `src/io/checkpoint/`; `main.cpp` → `apps/cli/`. (3) CMake targets following the real graph: `om_core` (src/core without `Simulation.cpp`), `om_components` (components and monitoring, until G1), `om_simulation` (`Simulation.cpp`, `io/checkpoint`), `om_io_xml`, `openMalaria` in `apps/cli`. (4) `util/layers.py`, a ctest that checks every `#include` against the dependency rule with an allowlist of F120's remaining edges; a planted violation must fail it. (5) Tool and doc paths (`util/style.sh`, `.clang-tidy`, `.pre-commit-config.yaml`, `.claude/hooks`, `util/{gates.sh, chunk.py, bridges.py, bench.sh, rename_module.py, modernize_module.py, update-header.py}`, the skills, `config.doxygen`, README, `test/stats/foi_scale.patch`). *As built:* (1) `mon::read_survey_dates` needs the clock's start date and interval, so it cannot run before `Clock::init`: `init` sets everything but the end, and `Simulation` passes the end to the new `Clock::set_end_date`. The `ComponentId` overloads were dropped, not moved: the `set` pair had no user and the `map<ComponentId, SimTime>` pair writes what the generic `map<K, V>` templates write (checkpoint files byte-identical). (2) The move is made by `util/move_layout.py`, kept in the tree; it also rewrites the same-directory includes (`"Episode.h"`) and the CMake paths. (3) As planned; `openMalaria` stays at the build root, and `nm` shows no link edge against the layering. (4) 52 allowlisted edges, including `main.cpp`'s (core, `Simulation`, `io/xml`, `<xsd/…>`) and `io/checkpoint` → `monitoring`; the check also fails on unresolved includes and on allowlisted edges that are gone. (5) `test/stats/foi_scale.patch` had not applied since the D renames (F123) and was regenerated. See the F0b entry in `PROGRESS.md`. |
| **F1** | Registry core (name → factory, with typed config) plus unit tests. Nothing is migrated yet. *As built:* `OM::Registry<Product, Args...>` in `src/core/registry.h` (error messages in `registry.cpp`). `add<Config>(name, factory)` records each entry's own config type; `create(name, config, args...)` checks it and forwards the shared context arguments, returning `std::unique_ptr<Product>`. `add` builds nothing and nothing iterates the registry, so creation order stays the call sites'; `names()` keeps registration order. A plain value: no global instance, no static self-registration (which would be process-wide state, and which static libraries drop at link time). Unknown names, duplicates and config type mismatches throw `TracedException` (code errors until H1/I let users name components). Catch2 `unittest/RegistryTests.cpp` (`[registry]`). Meant for per-component dispatch at setup, never per human or per infection. See the F1 entry in `PROGRESS.md`. |
| **F2** | Within-host and infection through the registry. Replaces `WHInterface::createWithinHostModel` and the `CommonWithinHost::createInfection` function pointer. *As built:* the D chunks had already replaced both with `WithinHostModel::create` and `CommonInfectionModel::Kind`; what F2 replaced is the option-flag if-chain in `WithinHostModel`'s constructor. *Asked at its start (2026-11-06):* the user chose `Simulation` as the registries' owner, filled by an explicit `register_default_components()`. `ComponentRegistries` (`src/components/registries.h`) holds two families: `WithinHostModelRegistry` (`descriptive`, `common`, `vivax`) builds the per-simulation `WithinHostModel`, and its `common` factory asks `InfectionModelRegistry` (`dummy`, `empirical`, `molineaux`, `penny`) for the `CommonInfectionModel`. `WithinHost::model_names(options)` maps the flags to the names with the old precedence; `WithinHostSetup` (pointers to the setup context, like `HumanParams`) is both families' config type. Each factory makes the old branch's calls in the old order. The per-human and per-infection `switch`es stay. A/B variants cover the dummy model, which no ctest scenario uses, and the order of setup errors. See the F2 entry in `PROGRESS.md`. |
| **F3** | Clinical and pathogenesis through the registry (`createClinicalModel`). *As built:* D6b had already replaced `createClinicalModel` with `ClinicalParams::create`; what F3 replaced is the two setup-time kind choices, in the `ClinicalParams` and `PathogenesisParams` constructors. `ComponentRegistries` gains two families. `PathogenesisModelRegistry` (`pyrogen`, `mueller`, `predetermined`) builds the `PathogenesisParams` from a `PathogenesisSetup`, and the within-host factories take it as a second shared argument, with its name in `WithinHostSetup`; vivax builds only the NMF part (`nmf_params`, which replaces `nmf_only`). `ClinicalModelRegistry` (`decision_tree_5day`, `immediate_outcomes`, `event_scheduler`) builds the `ClinicalParams` from a `ClinicalSetup`; `check_health_system_changes` builds its scratch through it. `Pathogenesis::model_name` (Predetermined, then Mueller, else Pyrogen; since F125 was fixed after F3 the pair is rejected, so the order is no longer observable) and `Clinical::model_name` (the event-scheduler flag, then the health-system variant) keep the old precedence, and each factory makes the old calls in the old order. The per-human `switch`es stay. A/B variants cover the flag precedence of both choices and the pathogenesis read order. See the F3 entry in `PROGRESS.md`. |
| **F4** | Transmission through the registry (`createTransmissionModel`). *As built:* the function was already `Transmission::create_transmission_model`, choosing on the entomology config variant rather than on flags. `ComponentRegistries` gains `TransmissionModelRegistry` (`non_vector`, `vector`), whose config type is `TransmissionSetup` (pointers to the entomology config, genotypes, options, clock and command line, plus the population size) and whose shared arguments are the three mutable objects (`PerHostParams&`, the transmission `MasterRng&`, `mon::Continuous&`). One config type serves both entries: per-alternative configs would have changed the `create_*_model` signatures, which also read the mode. `Transmission::model_name(entomology)` maps the variant; the `non_vector` factory keeps the `VECTOR_*_MODEL` check before building. The new `create_transmission_model(registry, setup, …)` in `transmission.cpp` then scales and prints `--print-EIR` as before, and `Simulation` calls it at the same point. The product is built once per simulation, so no `switch` stays behind. A/B variants cover the other half of the non-vector option check and `--print-EIR` with a non-vector `scaledAnnualEIR`. See the F4 entry in `PROGRESS.md`. |
| **F5** | Interventions through the registry (the if-chain at `InterventionManager.cpp:140-183`). *As built:* the chain was a `std::get_if` chain over `config::HumanComponent::Kind`, at `InterventionManager.cpp:134-165`. `ComponentRegistries` gains `HumanComponentRegistry = Registry<HumanInterventionComponent, ComponentId, ComponentSetup&>` (`src/components/interventions/component_registry.{h,cpp}`), the first family whose entries take their own config types: one entry per `Kind` alternative, in the variant's order. `component_name(kind)` maps each alternative's type to its name (the same `name_of<Config>` names the entries) and throws the old scenario error for `std::monostate`; `create_human_component` visits the variant and passes the alternative as the config. `ComponentSetup` holds pointers to what the constructors read, plus `first_vaccine`, which the vaccine factories clear as the chain's local did, so the setup is a forwarded non-const argument. `InterventionManager::init` takes the registry; its loop keeps its order. No generic `std::visit` helper went into `core/registry.h`: only this family keys entries by variant alternative. The component classes were declared in `HumanInterventionComponents.h`, which also held out-of-line definitions and so could be included only once (F126); a mechanical commit first moved those definitions into `InterventionManager.cpp`, the one file that included it. An A/B variant covers the blood-stage vaccine configured first. See the F5 entry in `PROGRESS.md`. |
| **F6** | An explicit host interface for interventions, instead of reaching into `Human`'s sub-objects. *As built:* *Asked at its start (2026-11-07):* the user chose an abstract class over free functions on an opaque `Human`. `interventions::InterventionHost` (`src/components/interventions/intervention_host.h`) names what intervention code does to a human, one method per former reach-in: age, clock, monitoring state, the intervention RNG stream (`rng()`), sub-population and cohort membership, `record_deploy` and `record_event`, diagnosis, simple and PK/PD treatment, clear-immunity, running a decision tree, the per-human vaccine state, deploying a vector component, the entomological availability (plain and raw, as spans), the copula samples and the continuous-deployment cursor. `Human` derives from it and is `final`, and each override makes the call the intervention code made before. Component deploys, `HumanIntervention` and `TriggeredDeployments`, the deployment filters in `Deployments.h`, the continuous cursor and the per-step `PerHostInterventionData::update` (and `PerHost::update`) take `InterventionHost&`. The timed deployments still iterate `vector<Human>`, so `Deployments.h` and `InterventionManager.cpp` (through `Population.h`) still include `Human.h`. No intervention file names a `Human` member. A Catch2 fake host (`unittest/InterventionHostTests.cpp`) deploys components with no `Human` behind it. An A/B variant pins the screen's RNG stream, which no test did (F127). See the F6 entry in `PROGRESS.md`. |

Each F chunk needs the previous one; F0 needs E6. **Gates:** G-exact (registry dispatch must keep the creation order), G-unit, G-style, G-perf.

## Stage R: Re-scope the redesign stages

Added 2026-11-07, after M5, at the user's request. The rows of stages G–J were written against the code before D. In F2–F5, each chunk found at its start that the D chunks had already done most of its row, and G1's "per-`Simulation` `Monitor`" is the same: `mon::MonitoringState` has been per-simulation since D9a.

### R1: Rewrite the G, H, I and J rows against today's code
- **Needs:** F6, M5. **Read:** stages G, H, I, J and M (M7b, M8); § Mapping; § Target layering; FINDINGS F56, F78, F80, F93, F95, F126; the F6 follow-ups in `PROGRESS.md`.
- **Do:**
  - For each chunk in G1–G3, H1–H3, I1–I3, J1–J4 and M7b, find what is left to do in `src/`, `apps/` and `test/`: the files it changes, roughly how many are non-mechanical, and an end state that a `git grep` or a test can check.
  - Rewrite each row as a *Do* that starts from the current code. Split any chunk that would grow past about 20 files of non-mechanical change, now rather than at its start.
  - List the questions each chunk will have to ask the user (Decision 4 for I2, the `python/` directory for J1, the public shape of `InterventionHost` for H1). Ask the ones whose answers change the rows now, and leave the rest marked in their chunks.
  - Plan under § Change policy. In particular:
    - a `Model`/`Simulation` split, so setup and checking happen once and replicates and Python sweeps share the result;
    - typed library config with one validation pass. The XML translator then parses units and dates, and components stop parsing strings;
    - what each chunk deletes: the `Simulation` constructor's legacy init chain and its pointer-bag setup structs, `CommandLineOptions` threaded into components (I2), facades and overloads kept only for old callers, and dormant code (F128).
    - Also list simplifications that belong to no chunk (e.g. the 53 entries of `util/layers_allowlist.txt`, `Human` as the hub that within-host, clinical and monitoring code reach into), as new chunks or as tasks inside existing ones.
  - Tooling (allowed in this chunk): give `util/ab_scenarios.py` a comparison mode for error variants that checks only that the run is rejected and the exit-code class, so reordered checks don't need a transform per variant.
  - Record the size of `src/` and `apps/` at R1's base as the baseline for § Change policy's line count.
- **Done when:** every remaining row of G–J and M7b describes work against the current code, with its file list, what it deletes and its end state, and `util/chunk.py next` prints G1's new text.
- **Gates:** none for the docs; G-unit and the A/B self-check for the tooling change; `util/chunk.py check-docs` is clean.
- *As built:* the rows of G1–G3, H1–H3, I1–I3, J1–J4 and M7b are rewritten from three inventories of the code (monitoring; `Simulation`, setup structs, options and config; checkpoint, CMake, tests and tooling). Each stage starts with an *As of R1* note of the facts it relies on. H1 is split into H1a–H1e, and H1c into H1c1 and H1c2. New chunks: R2 (dead code and old tests), R3 (the error-reporting findings) and K1 (optional: narrow host interfaces for within-host and clinical code). § Target layering gains `src/simulation/`, and the recorder moves into core. M7b uses a `std::thread` pool, so Decision 6 moves to M8. Asked: F41 (print flags stop after printing), F8/F66 (register the old scenarios that run, delete the rest) and Decision 4 (legacy flags stay as aliases). The public shape of the config types is left to the start of H1e. There is no `python/` directory any more. Tooling: `util/ab_scenarios.py --error-class` (also through `ab_cli.sh`, `gates.sh` and `plant.py`). See the R1 entry in `PROGRESS.md`.

### R2: Dead code and old tests
Added by R1 (2026-11-07). Cheap deletions that belong to no other chunk, done first so later chunks start smaller.
- **Needs:** R1. **Read:** FINDINGS F4, F5, F6, F8, F34, F42, F66, F93.
- **Do:**
  - Delete `util::StreamValidator`: `src/core/util/StreamValidator.{h,cpp}`, its `OM_STREAM_VALIDATOR` blocks in 19 files and the CMake option. It has not compiled since D3 (F42) and is process-wide state (F93).
  - Delete the `WHVivaxSamples` blocks (`WHVivax.cpp`), the `USE_DERIVATIVE` block (`AnophelesModel.cpp`), the two `#if 0` R_0 blocks (`HumanComponents.h:125`, `Vaccine.cpp:231`) and the `DebugVectorFitting` flag, which is set and never read.
  - Remove `using namespace std` from the 14 headers that have it, qualifying names where that breaks.
  - Old scenarios (F8, F66; the user's choice, 2026-11-07): try each of `test/old/scenario{2,3,IPT,VT,MultiVecPopInterventions,R_0,VecLCMonthly,VecLCTest}.xml` and `test/scenario12a.xml`. One that runs moves to `test/`, gets its expected output from this chunk's base build, and joins `OM_BOXTEST_NAMES` (show that a plant fails it). One that is rejected is deleted, with any expected files.
  - F34: delete `test/expected/ctsoutGenotypes.txt`, and make `run.py` fail when an expected ctsout exists but the run wrote none. Fix F4, F5 and F6 in `run.py`.
  - Condense README.md's A/B row into a table of `util/ab_scenarios.py`'s groups (group, variant count, what it pins), as § Practical notes allows.
- **End state:** `git grep -nE 'StreamValidator|WHVivaxSamples|USE_DERIVATIVE|DebugVectorFitting|^#if 0' -- src apps` and `git grep -l '^using namespace std' -- 'src/*.h'` are empty, and `test/old/` is gone.
- **Size:** about 35 files, nearly all deletions; 3 non-mechanical (`run.py`, `test/CMakeLists.txt`, README).
- **Gates:** G-exact, G-unit, G-style, G-perf, G-two-sims, A/B, G-cli.
- *As built:* as planned, with these differences. `ESCMTest` was also in `test/old/` and was tried and deleted with the others; all nine were rejected, and `12a`'s expected output was regenerated. Removing `DebugVectorFitting` removed `--debug-vector-fitting` (the user's choice, 2026-11-07), which changes the help text and the checkpointed flag string (`util/ab_expected.py` transform `r2`, F131). The `using namespace std` removal reached 113 files, not the ~35 estimated, all mechanical (the user chose qualifying over per-file directives). The global `using std::…` declarations in six more headers (F132) were removed the same way after the close, at the user's request. See the R2 entry in `PROGRESS.md`.

### R3: The error-reporting findings
Added by R1 (2026-11-07). These are the fixes § Change policy allows without asking.
- **Needs:** R2.
- **Do:** fix each finding in its own commit, with an A/B variant where none reaches it, and show the change with `--error-class` or an `ab_expected` transform:
  - F3 (a negative `popSize` reported as a C++ bug), F76 (a small parameter 16 under `NEGATIVE_BINOMIAL_MASS_ACTION`), F98 (an ITN `interactionFactor` of 0) and the "Drug added twice" part of F55: report them as input errors (`XmlScenarioError`), checked where the input is read.
  - F117: correct the false-positive check's message.
  - F119: `expand_named_model` rejects a setup with neither a name nor parameters.
  - F121: give `util::TracedException` a correct copy (copy the frames, or make it move-only).
  - F54: `LSTMModel::checkpoint` checks each drug index it reads and throws `CheckpointError`.
  - F96: tell a missing schema file from a nonconforming scenario without `errno`.
- **End state:** each finding listed is in FINDINGS § Closed with its commit.
- **Size:** about 12 files, all small.
- **Gates:** G-exact, G-unit, G-style, G-two-sims, A/B and G-cli with `--error-class`.
- *As built:* as planned, in 13 files plus the two A/B scripts. Each check sits where the core consumes the config (`Simulation`, `InfectionIncidenceParams`, `RelativeAttractiveness`, `DrugRegistry`, `expand_named_model`), not in `io/xml`, so a scenario built in code gets it too. F3's variant uses `popSize="0"`: the base hangs on a negative one. F98 rejects `interactionFactor ≤ 0` on read although the base can run such an ITN to the end in some cases (the user's choice, 2026-11-08). F54's variant crashes the base, so it is shown with the `f54` transform, not `--error-class`. F121 copies the frames and moves their parsing into `format_frame`, compiled on every platform. One new finding, F134. See the R3 entry in `PROGRESS.md`.

## Stage G: Monitoring as Reporters (Phase 5)

As of R1 (2026-11-07): `mon::MonitoringState` (`src/monitoring/Monitoring.h:82`) has been per simulation since D9a. It holds both the survey configuration (dates, age groups, cohorts, conditions) and the data: `stores`, one flat array per measure, indexed by survey × age group × cohort × species × genotype × drug. Accumulation (`record_value`, `Monitoring.cpp:310`) and writing (`write_rows`, one template for text and binary; `write_survey_data` at the end of the run) are already separate functions on that one struct. Components make 123 record calls: 96 pass a `Human`, of which the record functions read only the age group and cohort set, and 28 pass the state. 31 ctsout callbacks write tab-prefixed text to an `ostream`. Monitoring and components include each other: 25 of the 53 allowlisted edges.

| Chunk | Do |
|---|---|
| **G1** | **Needs:** R3. Recording in core, without `Human`. (1) Move the recording side to `src/core/monitoring/`: the measure table (`OutMeasures.h`), the stores and the `record_*` functions, as a per-simulation `mon::Recorder`. Every component records, as every component reads the clock, so it belongs in core. `src/monitoring/` keeps the survey setup and the writers. (2) Replace the `const Human&` overloads with a value key, `mon::HostKey` (age group, cohort set), which `Human` returns from `monitoring_key()`. The 96 call sites in 18 files change mechanically, and `record_deploy`'s one-line wrapper goes. (3) Split `MonitoringState` into the survey configuration (dates, age groups, cohorts, condition definitions; part of the `Model` from H1c1) and the data (stores, survey index, condition values). (4) Remove monitoring → components: `init_reporting` takes the genotype count and a bool for "the monitoring diagnostic allows false positives", `init_cohorts` takes a component-id lookup, and `write_survey_data` takes the infant mortality rates as values. (5) F80: checkpoint the condition values. Checkpoint bytes may change (free); the checkpoint tests must stay byte-exact, and if F80 moves any scenario's output, ask. (6) Delete `nNMFTreatments` (never recorded), the `out_id == 0` "any store" convention in `record_value` (in favour of an explicit optional output number), `Continuous.h`'s includes of `Human.h` and `Population.h` (forward declarations are enough), and the stale `mon::recordStat` comment. *End state:* nothing under `src/core/` or `src/monitoring/` includes `components/`; `layers_allowlist.txt` loses its 25 monitoring edges; `git grep -n 'Host::Human' src/core src/monitoring` is empty. *Size:* about 30 files, about 8 non-mechanical (`Monitoring.{h,cpp}`, `init.{h,cpp}`, `Human.{h,cpp}`, `Simulation.cpp`, `checkpoint.cpp`). *As built:* `src/core/monitoring/` holds `OutMeasures.h`, `recorder.{h,cpp}` (`mon::Recorder`, `HostKey`, the stores and `record_*`), `surveys.{h,cpp}` (`mon::Surveys`, a core type so `Human` reads its age groups and cohort bits; condition definitions in `Surveys`, values in the `Recorder`) and `cts_columns.h` (`mon::CtsColumns`, the ctsout registry components register with: needed for the end state, since `Population`, `TransmissionModel` and `VectorModel` included `Continuous.h`). The `Population&` and `vector<Human>&` callback overloads went; VectorModel's three population columns register through `TransmissionModel::register_population_columns`. The pathogenesis and PK/PD `summarize` take the recorder and a `HostKey`, not a `Human`. The `out_id == 0` convention moved to the XML reader: a decision-tree `report`'s schema-default `outputNumber` 0 still means every `nCMDTReport` store (F135). `nNMFTreatments` was already rejected (as unrecognised); it is now an obsolete option. End-state greps match only `src/core/Simulation.*`, which H1c1 moves; 26 allowlisted edges remain. See the G1 entry in `PROGRESS.md`. |
| **G2** | **Needs:** G1. Reporters. (1) `mon::Reporter` in `src/monitoring/`: told the survey layout at the start, given each ctsout row as values, given the survey tables (and the infant mortality rates) at the end, with a checkpoint hook for reporters that keep state. (2) The 31 ctsout callbacks (`Population.cpp` 11, `VectorModel.cpp` 15, `TransmissionModel.h` 4, `Simulation.cpp` 1) return values instead of writing text; the ctsout writer formats them as the stream did, so `ctsout.txt` stays byte-identical. Delete the `vector<Human>&` callback overload, which duplicates the `Population&` one. (3) `SurveyFileReporter` (text, binary, gzip: today's `write_rows`) and `CtsoutFileReporter` (with its checkpointed file offset). `apps/cli/main.cpp` attaches them, so it now reads `--output`, `--output-format`, `-z` and `--ctsout`; `test/two_sims.cpp` attaches the same. `Simulation` opens no file, and monitoring reads no `CommandLineOptions`. *End state:* `git grep -nE 'ofstream\|ogzstream' -- src` matches only the writers in `src/monitoring/` and `src/io/checkpoint/`. *Size:* about 15 files, about 8 non-mechanical. *As built:* `mon::Reporter` (`begin`, `ctsout_row`, `end`, `checkpoint`) and `Continuous`, now the ctsout row scheduler with no file, are in `src/core/monitoring/`, since `Simulation` and `checkpoint.cpp` need them; the file reporters are in `src/monitoring/file_reporters.{h,cpp}`. A column appends its values (`mon::CtsValue`, an `int64_t` or a `double`, so each prints as before) to the row rather than returning them. The `vector<Human>&` overload had already gone in G1. Monitoring no longer reads the output options, but still reads `CommandLineOptions` for unit parsing and `--print-survey-times` until H1d; the end-state grep also matches `AgeGroupInterpolation.cpp`'s `--sample-interpolations` CSV, which H1d moves. Checkpoint bytes are unchanged. See the G2 entry in `PROGRESS.md`. |
| **G3** | **Needs:** G2. In-memory results. `mon::MemoryReporter`: the surveys as one long table (measure name, survey index and date, age group, cohort, species, genotype, drug, value), and ctsout as named columns of values. Catch2 tests run a few scenarios with the file and memory reporters attached together and check that the two agree value for value. These are the results the public API (H1e) and Python (J1) return. *Size:* about 6 files. *As built:* `mon::MemoryReporter` in `src/monitoring/memory_reporter.{h,cpp}`. `SurveyTable` is columnar: measures as a list (name, output number, integer or double, dimensions) that rows index; survey 0-based and its date; age group, species, genotype and drug 0-based; cohort as `output.txt`'s cohort number; values as doubles; all-cause IMR as an optional scalar, not a row. `CtsoutTable` holds the simulation steps (during init only), the intervention steps (empty for `nan`) and one typed column per title, `int64` or `double` as the values came. It checkpoints its ctsout rows, so a stopped and resumed run gives the whole table. The survey walk is shared with the file reporter (`src/monitoring/survey_values.h`). Tests: five scenarios cut to 20 humans (about 3 s). See the G3 entry in `PROGRESS.md`. |

**Gates:** G-exact (byte-exact), G-unit, G-style, G-perf, G-two-sims, A/B, G-cli.

## Stage H: Public API and packaging (Phase 6)

As of R1 (2026-11-07):
- **Simulation constructor.** It is still the old init chain (`src/core/Simulation.cpp:79-202`, 22 steps). It draws no random numbers: the draws start in `run()` → `start_new` (the initial humans, `init2`, warmup, EIR calibration). So construction can be split into a validated, immutable `Model` and a running `Simulation` without moving any draw.
- **Setup structs.** Components are built from six structs of pointers (`WithinHostSetup` 12 fields, `ComponentSetup` 10, `HumanParams` 8, `ClinicalSetup` 7, `TransmissionSetup` 6, `PathogenesisSetup` 5). Every one except `HumanParams` carries `CommandLineOptions`.
- **Command-line options.** `CommandLineOptions` is named in 70 files, but read in about 25 places:
  - deprecation warnings: 10
  - the `--print-*` flags: 6
  - verbose and progress: 5
  - output names: 4, which G2 moves
  - `--sample-interpolations`: 2
  - `lookup_resource`: 2

  The checkpoint stores the flags and the resource path.
- **Unit strings.** 31 calls in 11 files parse durations and dates; each needs the clock and the options.
- **Input checks.** About 208 throws in components and monitoring check input.
- **Health systems.** changeHS changes the clinical params, the treatment registry, the decision-tree library and the vivax health-system values while the simulation runs. `check_health_system_changes` rebuilds them in scratch copies to validate at load.

H1 was split into H1a–H1e by R1 (H1c into H1c1 and H1c2), each about one session. H1c1 was split into H1c1a–H1c1c at its start (2026-11-11).

| Chunk | Do |
|---|---|
| **H1** | *Split by R1 into H1a–H1e.* The public C++ API: a validated `Model` shared by any number of `Simulation`s, typed config, results from G3, no command-line state in the model. |
| **H1a** | **Needs:** G3. Typed config. (1) Durations and dates in `src/core/config/` become typed: a duration with an explicit unit, a date, and survey times as values. `src/io/xml/` parses the unit strings (`unit_parse`'s grammar moves there) and emits every deprecation warning, including the six that are about XML features (`ClinicalModel`, `NeonatalMortality`, `Diagnostic`, `WithinHostModel`, `Parameters.h`, `ModelOptions.cpp`). `--no-deprecation-warnings` becomes an option of the loader. (2) Core converts a typed duration to steps with the interval; the 31 parse calls become those conversions. *End state:* no duration or date string in `src/core/config/`; `git grep -n unit_parse -- src/components src/monitoring` is empty; only `src/io/xml/` reads the deprecation-warnings option. *Size:* about 25 files, about 15 non-mechanical. An invalid unit string is now rejected by the translator, earlier than before (A/B with `--error-class`). *As built:* `config::Duration` (value and unit), `config::Date` and `config::TimePoint` (a date or an offset from the start) in `src/core/config/time.h`; `Clock::to_steps`, `to_days` and `to_date` convert; `src/io/xml/time.{h,cpp}` parses, and `io::xml::LoadOptions` carries the deprecation switch to every translator that needs it. The six XML-feature warnings are emitted by `scenario.cpp` after translation, not by each translator. `unit_parse` is deleted, and with it the `CommandLineOptions` parameters that only reached it. The warnings' order changed, and for four A/B variants their number (F139). See the H1a entry in `PROGRESS.md`. |
| **H1b** | **Needs:** H1a. Health systems built once. At setup, build the initial health system and every changeHS, in the order runs reach them today (the initial one, then changeHS in date order), into one treatment registry and one decision-tree library, so the indices that reach decisions and checkpoints are unchanged. changeHS at run time then selects a built health system: the current health system becomes per-simulation state that holds an index. This gives F101's validation for free, so `check_health_system_changes`, its scratch rebuild and the `mutable` paths into the within-host and clinical params go. `--sample-interpolations` writes its CSVs for every health system at setup; the change in timing is shown with an `ab_expected` transform. *End state:* `git grep -n check_health_system_changes -- src` is empty, and no within-host or clinical params setter is called after setup. *Size:* about 12 files, about 8 non-mechanical. *As built:* `Clinical::HealthSystemParams` holds what one health system sets (CFR and sequelae interpolators, the 5-day, immediate-outcomes and 5-day-tree values, `EventSchedulerHealthSystem`, the vivax liver-stage drug values); `ClinicalParams::health_systems` holds them in build order and `Clinical::CurrentHealthSystem` (index, per simulation) is what clinical models hold. `InterventionManager::init` returns the changes in deployment order. 19 files, 22 with tests. F141 is fixed here too; F140 is left for H1e. See the H1b entry in `PROGRESS.md`. |
| **H1c** | *Split by R1 into H1c1 and H1c2.* `Model` and `Simulation`. |
| **H1c1** | *Split at its start (2026-11-11) into H1c1a–H1c1c: about a dozen objects meant for the Model read the current time through the one `Clock`, `GenotypeRegistry` switches mode at run time, and `InterventionManager::init` changes the per-run transmission model and recorder, so a shared Model needs those removed first. The text below is the goal of the three.* **Read:** § Mapping, § Target layering. (1) `OM::Model`, built from `config::Scenario` and immutable afterwards, so threads can share it. Every input error is raised while it is built, and building a `Simulation` or running it raises only run-time failures (vector warmup, numerical errors). It holds everything the constructor builds today that a run does not change: the registries' products, `Parameters`, `ModelOptionFlags`, the clock settings, the age structure (its GSL fit), the per-host params with their species and availability percentiles (computed with their fixed-seed RNG while the Model is built, not in `start_new`), the infection-incidence params, the health systems from H1b, the genotype and diagnostic registries, the survey configuration from G1, the intervention definitions and the entomology config. (2) `Simulation(std::shared_ptr<const Model>, seed)` holds only run state: time, RNG streams, recorder, population, transmission model with its calibration state, intervention run state (cursors, removal lists), infant and neonatal mortality, and the new-infections counter. `seed` defaults to the scenario's `iseed`. (3) Move `Model` and `Simulation` from `src/core/` to `src/simulation/` (the `om_simulation` target), and change § Target layering to simulation → core, components, monitoring. Their allowlisted edges go. (4) `two_sims_parallel` builds one Model per scenario and runs its simulations from it on several threads, under ThreadSanitizer. *End state:* every `Model` accessor is `const` and it has no `mutable` member. *Size:* about 20 files, about 12 non-mechanical. |
| **H1c1a** | **Needs:** H1b. Run time out of the objects meant for the Model. (1) `Clock` splits into `TimeSettings` (interval, start and end dates, maximum age, and the conversions) and the run `Clock`, which derives from it and adds the time; holders that need only the settings take `const TimeSettings*`. (2) No object meant for the Model reads the current time through a stored clock: the within-host params (`FalciparumParams`, `VivaxParams`) and `ClinicalParams` lose their clock, the clinical models read it through `CurrentHealthSystem` (per run), within-host code through the `Human` or a parameter, and the vaccine, ITN, IRS and GVI components through the time their callers pass. (3) `GenotypeRegistry` is immutable: the sampling mode follows the run clock's phase, so `pre_main_sim_init` and its checkpoint field go (checkpoint bytes shown with an `ab_expected` transform). *End state:* no `const Clock*` member in within-host, clinical (except `CurrentHealthSystem`), the vaccine, ITN, IRS and GVI components or `InfectionIncidenceParams`; `git grep -n 'pre_main_sim_init' -- src/components/within_host` is empty. Deployments and `InterventionManager` keep theirs until H1c1b. *Size:* about 20 files non-mechanical. *As built:* `class Clock : public TimeSettings`, so the settings calls on a `Clock` did not change. Within-host methods given a `Human` use `human.clock()`; `import_infection`, `prob_transmission_to_mosquito` and `diagnostic_result` take the clock as a parameter (no per-human pointer). The vaccine factor and the ITN, IRS and GVI effects and deployment take a `SimTime`. The setup structs' clock fields (`WithinHostSetup`, `ClinicalSetup`, `PathogenesisSetup`) and the settings-only constructor parameters stay `const Clock` until H1c1c. Two things outside the plan: F144 (`gates.sh` had hidden an aborting Debug Catch2 test since F6) and `util/chunk.py`'s chunk-ID pattern, which stopped at D9b2's depth. 53 files with tests, `.h` and `.cpp` counted apart; about half are call sites passing the clock or the time. See the H1c1a entry in `PROGRESS.md`. |
| **H1c1b** | **Needs:** H1c1a. The intervention and transmission inputs of the Model (the `InterventionManager` split, moved here from H1c2). (1) `InterventionManager` splits into definitions and run state: the timed-deployment cursor, the imported-infection cursor, and the clock passed to `deploy`; changeHS selects the run's `CurrentHealthSystem` passed at deployment, and changeEIR does not consume its definition. The vector interventions, traps and non-human-host reductions it now sets up inside the transmission model are applied by each run. (2) `PerHostParams`' species are built from the entomology config outside the transmission factory, and the availability percentiles are computed there, with their fixed-seed RNG, not in `start_new`. (3) The recorder's condition layout comes from the survey configuration, so building the intervention definitions does not write a run's recorder. *End state:* no deployment or `InterventionManager` member is written after setup except in the run-state type; nothing calls a non-const method of `PerHostParams` after setup. *Size:* about 20 files. *As built:* the run state is `interventions::DeploymentState` (the timed and imported-infection cursors), owned by `Simulation`; deployments take a `DeployContext` of pointers (population, transmission model, the run's `Clock` and `CurrentHealthSystem`) and are `const`. The vector definitions are `transmission/vector_interventions.{h,cpp}`, applied by `VectorModel::apply_interventions` in `Simulation`'s constructor; `SimpleDecayingValue` shares their decay functions. `PerHostParams` comes from `Transmission::make_per_host_params`, which shares `sorted_anopheles` and the pure `availability_rates` with the vector factory. For (3), only the conditions moved: `mon::add_condition_stores` builds their stores from `Surveys` after `init`; the rest of the recorder's layout still comes from `init_reporting`, because within-host reads it while it is built (F146), which H1c1c settles. `ComponentSetup`, the deployments and the components take `TimeSettings`. See the H1c1b entry in `PROGRESS.md`. |
| **H1c1c** | **Needs:** H1c1b. `Model` and `Simulation`, items (1)–(4) of H1c1: the two classes, `Simulation(std::shared_ptr<const Model>, seed)`, the move to `src/simulation/` (a `simulation` layer in `util/layers.py`, its allowlisted edges gone), the setup structs' settings-only clock fields as `TimeSettings`, and `two_sims_parallel` sharing one Model per scenario under ThreadSanitizer. *End state:* H1c1's. *As built:* `Model(config::Scenario, CommandLineOptions)` and `Simulation(std::shared_ptr<const Model>, seed)` in `src/simulation/`. The Model keeps the private members in one `Parts` struct, each with a `const` accessor. It also keeps the options until H1d (F131), the resolved neonatal diagnostic, the annual EIR and the human warmup length. By the user's choice at the start (2026-11-18), it builds one transmission model as a probe and discards it, so the transmission input errors are raised while the Model is built (F148). The changeEIR checks still fire at deployment (F147). The recorder's layout comes from `Surveys` (`mon::make_recorder`), and within-host reads `mon::measure_reported`. `TransmissionSetup` keeps the run's `Clock`, because the transmission model is run state. The `simulation` layer also uses `io/checkpoint`. `two_sims` shares one Model per scenario in all three modes. See the H1c1c entry in `PROGRESS.md`. |
| **H1c2** | **Needs:** H1c1c. The setup structs and `HumanParams` collapse into references to the `Model`, or are deleted where a factory needs only one or two of their fields. (`InterventionManager`'s split moved to H1c1b.) Facades and overloads left for old callers go, as does the legacy init chain's commentary. *End state:* `git grep -nE 'struct (WithinHost\|Clinical\|Transmission\|Pathogenesis\|Component)Setup\b' -- src` is empty. *Size:* about 30 files, about 10 non-mechanical. |
| **H1d** | **Needs:** H1c2. Command-line options out of the model. (1) The `--print-*` flags become CLI functions over `Model` accessors: model options, annual EIR after scaling, genotypes, interventions, survey times. By the user's choice on F41 (2026-11-07), `--validate-only` and every `--print-*` exit after printing, without simulating; this is shown with an `ab_expected` transform (the base's printed text, with no output files). (2) Verbose becomes a log level. Progress becomes a step callback the CLI uses, so F95's stray `\r` moves to the CLI. (3) For `lookup_resource`, the loader reads the Descriptive and Empirical infection data files into config, with the resource path as a loader argument. (4) `--sample-interpolations` becomes a `Model` query whose result the CLI writes as CSVs. (5) The checkpoint no longer stores the options (F131). (6) `util/CommandLine.{h,cpp}` moves to `apps/cli/`. *End state:* `git grep -n CommandLineOptions -- src` is empty; F41 and F95 are closed. *Size:* about 30 files, mostly a dropped parameter; about 10 non-mechanical. |
| **H1e** | **Needs:** H1d. Public headers under `include/openmalaria/`. **Decide at its start with the user:** whether the config types become public as plain structs (recommended: the library's input is free, and Python binds them in J2) or sit behind a builder. Contents: `Model` (from an XML file, or from `config::Scenario`); `Simulation` (`run`, `step`, `run_until`, seed, reporters); results (G3's tables, as plain types); error types classified as input, run-time and code errors; and the logging callback (M3). `Model` and `Simulation` use pimpl, and no public header names an internal or third-party type: a ctest compiles each public header on its own with only `include/` on the path. `apps/cli/` and `test/two_sims.cpp` use only the public API, so `main.cpp`'s allowlisted edges go. `InterventionHost` stays internal; its public form waits until user-registered components are wanted (F6 follow-up). *Size:* about 15 files. |
| **H2** | **Needs:** H1e. Library and install. (1) An `openmalaria` library target, static or shared through `BUILD_SHARED_LIBS`, with position-independent code and hidden visibility plus an export macro on the public API. (2) Dependencies stay private: GSL until M6; Xerces and xsd through `om_io_xml`; spdlog; Eigen, header-only, with its install rules off. (3) `install()`, `export()` and a package config (`openmalariaConfig.cmake`). (4) `test/consumer/`: a small out-of-tree CMake project that ctest builds against the install tree and that runs a scenario through the public API. F10's licence note goes in DEPENDENCIES.md. *Size:* about 8 files. |
| **H3** | **Needs:** J3 (order) and H1e. Versioned checkpoints. Keep the `operator&` idiom: it is compact, and a serialisation library would touch 52 files for no gain in output. (1) Add a format version to the header, and reject any other version with a clear message. (2) Fix F56 (checkpoint `LSTMDrug::vol_dist`, `LSTMDrugConversion::vol_dist_metabolite` and `last_bm`, and `CommonInfection::kn`), then move PkPdModels to `OM_BOXTEST_NAMES` so it runs with `--checkpoint-stop`. (3) F78: a round-trip test that checkpoints a population with deployed ITNs, IRS, GVI and vaccines. (4) `Simulation::save()` and `load()` to bytes in the public API, and `get_state`/`set_state` in Python. *Acceptance (set 2026-11-07):* the A/B variants that compare checkpoint bytes are expected to differ and are not a gate here. Instead: a write–read–write round trip gives identical bytes; stop and resume equals an uninterrupted run for every scenario, PkPdModels included, which is G-exact's checkpoint test; an old-format or truncated checkpoint is rejected with a clear message (A/B variants that pin it); and every changed A/B variant is listed in `PROGRESS.md`. *Size:* about 15 files. |

**Gates:** all available gates.

## Stage I: CLI rewrite (Phase 7)

As of R1 (2026-11-07): `util/CommandLine.cpp` (344 lines) parses `argv` by hand; H1d moves it to `apps/cli/`. Decision 4 is answered (2026-11-07): the legacy flags stay, as aliases, indefinitely.

| Chunk | Do |
|---|---|
| **I1** | **Needs:** H3 (order). A CLI11 app at `apps/cli/` on the public API. `openMalaria run`, also the default when no subcommand is given, takes `--seed`, and every legacy flag is an alias with the same meaning. The hand-written parser is deleted. CLI11 comes in through `om_dependency` and is recorded in DEPENDENCIES.md. S1's runner (`test/stats/run_replicates.py`) uses `--seed` instead of rewriting the XML. |
| **I2** | **Needs:** I1. The subcommands `validate`, `print <model\|eir\|interventions\|survey-times\|genotypes\|interpolations>` and `resume`; the legacy flags map onto them. *Acceptance (set 2026-11-07):* G-cli variants are expected to change where the CLI does; each change is shown with a `util/ab_expected.py` transform, and every legacy invocation that Decision 4 keeps still gives byte-identical `output.txt` and `ctsout.txt` and the same exit-code class (I3 makes that a test). |
| **I3** | **Needs:** I2. A ctest group that runs every legacy invocation used in `test/`, `util/` and the stats tools, and checks that its `output.txt` and `ctsout.txt` are byte-identical and its exit code is in the same class. |

**Gates:** all available gates.

## Stage J: Python bindings with nanobind (Phase 8)

As of R1 (2026-11-07) there is no `python/` directory in the fork, tracked or untracked, so the old question for J1 is moot. The bindings live in `bindings/python/`.

| Chunk | Do |
|---|---|
| **J1** | **Needs:** H2. A nanobind module and `pyproject.toml` (scikit-build-core, `STABLE_ABI`), with the library linked statically into the extension. It exposes `Model.from_xml(path)`, `Simulation(model, seed=None)`, `run()` and `step(n)`; the survey and ctsout results from G3 as NumPy arrays (`nb::ndarray`); and a Python logging sink through M3's callback. Smoke tests use pytest, registered with ctest. |
| **J2** | **Needs:** J1. Input from Python: bind the config types, so a `Model` can be built, or a loaded one changed, in Python without XML. Decide at its start between hand-written bindings of the plain structs and a generated layer; if all of it is too large for one session, start with what sweeps need (model parameters, demography, entomology EIR, intervention deployments and coverage). Results also as pandas DataFrames. |
| **J3** | **Needs:** J2. A pure-Python `openmalaria.app` layer: replicates (in processes until M7b), parameter sweeps, and smoke tests that compare the Python results with the CLI's `output.txt` and `ctsout.txt` on several scenarios. |
| **J4** | **Needs:** J3 and M6. Wheels with cibuildwheel in CI (Linux x86-64 and arm64, macOS arm64), with no GSL; Eigen's and spdlog's install rules are kept out of the wheel. |

**Gates:** all available gates, plus the Python smoke tests from J1 onward. Decision 2 answered (2026-11-07): Python is a primary goal, so J1–J3 come straight after H2 (before H3 and I), and J4 after M6.

**Later and optional:** R bindings. (The threaded "Platform" and the move off CxxTest are now M8 and M9.)

## Stage K: Optional simplifications

Added by R1 (2026-11-07): simplifications that no required chunk needs.

| Chunk | Do |
|---|---|
| **K1** | **Needs:** H1c2. *Optional.* Narrow host interfaces for within-host and clinical code, which still reach into `Human` (`treat_simple(Human&)`, `CMHostData`), on the model of F6's `InterventionHost`. Components can then be unit-tested with fakes, and `Human` shrinks. Gates: G-exact, G-unit, G-style, G-perf, G-two-sims, A/B. |

## Stage M: Modernisation (libraries and practices)

Read § Modernisation policy before any M chunk. Each library enters in its own chunk, behind a thin `om::` wrapper wherever its types would otherwise spread, and is recorded in `docs/refactor/DEPENDENCIES.md` (version, licence, reason, which layers may link it). Public headers (stage H) never expose a third-party type.

| Chunk | Needs | Do | Gates |
|---|---|---|---|
| **M0** | B5, Decision 5 | Dependency mechanism: `cmake/Dependencies.cmake` using `FetchContent` with `FIND_PACKAGE_ARGS`, so an installed package is used first and a pinned tag and hash is fetched otherwise. Raise `cmake_minimum_required` to 3.24. Write `DEPENDENCIES.md`, listing the existing GSL, Xerces-C, xsd, zlib, gzstream, R_nmath and CxxTest too. Update the CI style job's install step. No new library is used yet. | G-exact, G-unit, G-style |
| **M1** | M0 | Catch2 v3 as a second unit-test target, registered with ctest, so G-unit covers both. Port one small CxxTest suite as the pilot. From here on, new tests (F1, G3, every G-diff) are written in Catch2. | G-exact, G-unit, G-style |
| **M2** | B4 | `.claude/skills/modernize-module/SKILL.md` plus `util/style.sh modernize <dir>`, modelled on `rename-module`: module-wide safe `modernize-*` and Core Guidelines fix-its as one tool-made commit (listed in `.git-blame-ignore-revs`), then a hand commit for the judgement items in § Modernisation policy. Pilot on `model/PkPd/`. | G-exact, G-unit, G-style, G-perf |
| **M3** | D9, M0 | Logging on spdlog (with `SPDLOG_USE_STD_FORMAT`, so no separate fmt). `Simulation` owns an `om::Logger`, handed to components like the clock and RNG are after D. The CLI sink uses the pattern `%v`, so console text is unchanged; Python (J) can attach its own sink. Replace the ~130 `cout`/`cerr` diagnostics in ~32 files; survey and ctsout writers are not logging and stay. Compile out debug levels with `SPDLOG_ACTIVE_LEVEL`. Add `util/ab_cli.sh` (G-cli) first. Fix the `print_progress` bug noted in C2 here, if the user agrees. May split into M3a (infrastructure + G-cli) and M3b (call sites). *Split at its start (2026-10-30) into M3a and M3b. The user chose peterspackman/occ's design (`core/log`) over a logger owned by `Simulation`: one process-wide logger, free functions at the call sites, a callback sink for Python. Handing a logger to components would have touched about 51 files, and about 76 counting `unit_parse` and its callers; this needs no signature change. The user also chose to fix F1, F2 and F55 here, and to give the informational stderr messages of F94 their level.* | G-exact, G-unit, G-style, G-perf, G-cli |
| **M3a** | D9, M0 | G-cli first (`util/ab_cli.sh`); spdlog through `om_dependency`; `util/logging`; `main`, `Simulation` and `checkpoint` converted byte for byte; F1; F2. *As built:* G-cli is the `cli` group of `util/ab_scenarios.py` (34 variants: each flag, each `--print-*`, error paths, a truncated and an extended checkpoint resumed), which now compares raw bytes (it used to translate `\r` to `\n`). spdlog 1.17.0 always fetched (`om_dependency`'s new `NO_FIND_PACKAGE`: packaged spdlog is built against fmt) with `SPDLOG_USE_STD_FORMAT`. `OM::logging` (not `log`: 15 unqualified `log(` calls) keeps spdlog out of its header, routes info to stdout and warn and above to stderr with a flush per message, and compiles out debug and trace above `SPDLOG_ACTIVE_LEVEL`. The progress meter stays on `cerr` (F95). Deliberate changes are checked by `util/ab_expected.py` (candidate = transform(base) on every variant). See the M3a entry in `PROGRESS.md`. | G-exact, G-unit, G-style, G-perf, G-cli |
| **M3b** | M3a | The remaining call sites (about 24 files, plus `CalcNvO.cpp`'s `printf`, which the count of `cout`/`cerr` missed), grouped by module; a `logging` group in `ab_scenarios.py` for converted messages no variant reaches; the F94 levels (checkpoint line info, cum deployment and TSMD debug); F55's typos; close F14. `GenotypesSuite` captures through a callback instead of swapping `std::cout`'s buffer. *As built:* 23 files in five module commits, byte for byte (doubles as `{:g}`, an ostream's default `%.6g`); `CalcNvO`'s `printf` at info. Not converted: `util/CommandLine` (I1), the progress meter (F95), `StreamValidator` (F42), the `WHVivaxSamples` block (F93). Also fixed, by the user's choice: F97, found here (`--print-genotypes` left `std::fixed`/`setprecision(3)` on `cout`). The `logging` A/B group (9 variants) reaches the converted messages no variant did. `ab_expected.py` transforms `f97` (reruns the base without `--print-genotypes`), `f94`, `f55`. See the M3b entry in `PROGRESS.md`. | G-exact, G-unit, G-style, G-perf, G-cli |
| **M4** | D2b, S7 | Portable random distributions. `random.h` wraps the RNG as a `gsl_rng` to use GSL's `gsl_ran_*` samplers. Replace them with in-tree samplers (or Boost.Random) on the `Simulation` RNG. **Not** the `std::` distributions, whose output differs between libc++, libstdc++ and MSVC, which would break cross-platform reproducibility. Changes draws on purpose. *As built:* in-tree samplers in `util/random_variates.h`; normal and Poisson (mean < 10) draws are unchanged, since GSL used the same algorithms; G-diff in `unittest/RandomVariatesTests.cpp`. See the M4 entry in `PROGRESS.md`. | G-stat, G-diff (moments and KS tests per distribution), G-unit, G-style, G-perf |
| **M5** | F6, Decision 7 | Linear algebra on Eigen: `gsl_vector`, `gsl_matrix` and `gsl_blas` in `util/vectors.h`, `CalcNvO`, `TransmissionModel` and `PopulationAgeStructure`. Use fixed-size Eigen types where sizes are known (vector life-cycle matrices). *As built:* the linear algebra was only in `CalcNvO`. `TransmissionModel.h` had an unused include and `util/vectors.h` a commented-out declaration, both dropped. Eigen 3.4.1 comes through `om_dependency` as `om_eigen` (with `EIGEN_MPL2_ONLY`) and is used directly inside the component, with the helpers in `CalcNvODetail.h`. No size is known at compile time (`eta` depends on the scenario's EIP and resting durations), so every type is dynamic. `PopulationAgeStructure`'s `gsl_vector` and `CalcNvO`'s `gsl_multiroot` boundary stay for M6, because only GSL's solvers need them. G-diff: Catch2 `[M5]` against a test-only GSL copy, `unittest/CalcNvOGslReference.*`, over 13 parameter sets. G-exact stayed byte-exact (70/70), so Decision 1's stop point was not reached. See the M5 entry in `PROGRESS.md`. | G-diff, G-stat, G-unit, G-style, G-perf |
| **M6** | M5 | The rest of GSL and R_nmath: root finding, multiroot, minimisation, integration, CDFs and splines (`AnophelesModel`, `CalcNvO`, `WHFalciparum`, `AgeGroupInterpolation`, `sampler`, `LSTMDrug*`, `ITN`, `IRS`, and `PopulationAgeStructure`'s Nelder–Mead fit, whose `gsl_vector` M5 left in place because only `gsl_multimin` needs it), plus `gsl_sf_choose` and `gsl_strerror` in `CalcNvO`, on Boost.Math (header-only, BSL) or Eigen-based solvers. Split M6a (vector model calibration) and M6b (the rest) if needed. When the last use goes, drop GSL (`cmake/FindGSL.cmake`, and M5's G-diff reference copy `unittest/CalcNvOGslReference.*`) and `contrib/R_nmath` from the build. *Output policy (Decision 1, amended 2026-11-07):* the quadrature in the PK/PD drug models, the root solvers in the EIR calibration and in `WHFalciparum`, the normal CDF in ITN, IRS and the copula, and the age-structure fit all reach scenarios, so outputs will differ in the last bits. M6 may fail G-exact if it passes G-diff for each routine plus `stat_*` and `statfull_*`. Regenerate `test/expected/` once, at the end of M6 (after M6b if it is split), in its own commit that lists which scenarios and measures moved, as M4 did; this is approved in advance. Before that commit, G-exact still holds on every scenario the commits so far do not reach. | G-diff, G-stat (both labels), G-unit, G-style, G-perf |
| **M7** | D9, M0, Decision 6 | Replicate-level parallelism with oneTBB (or the Decision 6 alternative): an `om::run_replicates` batch API built on `task_group`, used by the S1 runner and later by Python. Extend G-two-sims: N simulations in parallel equal N serial runs. No change inside a simulation. *Split before its start (2026-10-30) at the user's choice into M7a, the thread-safety gate with no new library, now, and M7b, the library and the batch API, just before M8. An `om::run_replicates` written after D9 would be built on `scnXml::Scenario` and `CommandLineOptions`, which E and I replace, and its only user until J would be a test driver; oneTBB is a compiled dependency every CI and wheel build would carry from here on, and replicates need no work-stealing. M8's nested per-human parallelism is what would justify it, and Decision 6 is a distribution question best answered with H2 and J4 in view.* |
| **M7a** | D9, M0 | Thread-safety gate, no new library. `openMalaria-two-sims --parallel N`: the scenarios are parsed one at a time on the main thread (Xerces), then a pool of N `std::thread`s constructs and runs the simulations at once. ctest `two_sims_parallel`: more simulations than threads, the same scenario more than once, the model families of `two_sims_interleaved`. A ThreadSanitizer build (`build-tsan/`, configured with `-DOM_SANITIZE=thread`) runs it, through `util/gates.sh --tsan` (part of `--all`). Show with `util/plant.py` that a planted shared scratch variable, which leaves every serial and interleaved run byte-identical, is caught. No change inside a simulation. *As built:* `two_sims_parallel` runs 18 simulations on 4 threads (TriggeredMSAT and VecTest twice each, started together; Molineaux, Empirical, Vivax, VivaxPQ, ESTS, DecisionTree5DayDielmo, EffectiveDrug, PkPdModels, 2ITNs, IRS30, GaussianCopulaGamma, SimpleMPDTest, NoInterv, Cohort). `build-tsan/` is RelWithDebInfo; `gates.sh --tsan` builds only the driver there and runs all three two-sims tests (about 2 min), which get 1200 s instead of 120 s in a sanitizer build. `util/plant.py --tsan` runs the same in a plant. Two plants: a per-human local made `static` fails `two_sims_parallel` in Release and under ThreadSanitizer, while every serial and interleaved test passes; a write-only `static` fails only under ThreadSanitizer. Found F99 (`unimplemented_exception::message()` has no terminating NUL). See the M7a entry in `PROGRESS.md`. | G-exact, G-unit, G-style, G-two-sims |
| **M7b** | J3 (order), M7a | Replicate batch API, rewritten by R1 (2026-11-07): `run_replicates(model, seeds, threads)` runs N simulations from one shared `const Model` (H1c1) and returns G3's results, in the public API and in Python. Replicates need no work stealing, so a pool of `std::thread`s is enough and no library is added; Decision 6 (oneTBB's licence) is then needed only if M8 is done. The two-sims driver's `--parallel` moves onto it. No change inside a simulation. | G-exact, G-unit, G-style, G-two-sims |
| **M8** | G3, M4, M7b | *Optional (2026-11-07): the last chunk, done only if there is time and M7b's replicate-level parallelism is not enough.* Parallel human update, the OpenMM "Platform" (serial and threaded). Needs counter-based per-human RNG streams keyed by (human, step, purpose), using the ChaCha generator already in `contrib/`, so results do not depend on thread count; per-thread monitor accumulators reduced in a fixed order; no shared mutable state in `Host::update`. Changes draws on purpose. Record the speed-up curve in `PROGRESS.md`. | G-stat, G-threads, G-unit, G-style, G-perf (serial platform ≤ +3%) |
| **M9** | M1 | Port the remaining CxxTest suites to Catch2, including the 4 suites that are not compiled today, or delete them with a reason. Remove `contrib/cxxtest`. | G-exact, G-unit, G-style |

---

# Part 3: Reference (read the sections a chunk names)

## Workspace facts
- The fork has two remotes: `origin` (blake-armstrong/openmalaria) and `upstream` (OpenMalaria-Org/openmalaria).
- It is currently on `core-only`. `.cache/` and `python/` are untracked and not in `upstream/main`, so they carry over when switching branches untouched.
- The local `upstream/main` ref is stale (#430), so a fetch is required.
- `--no-track` means a bare `git push` can never target the upstream org repo.

## Mapping
| OpenMM | OpenMalaria equivalent |
|---|---|
| `System` | `om::Model`: an immutable, validated description built from plain config types, shared by any number of simulations (H1c1) |
| `Force` / `ForceImpl` | Component definitions plus per-simulation `*Impl`, chosen through a name-keyed registry |
| `Integrator` | `Stepper`: the ordered per-step update (interventions → transmission → humans → population → survey) plus the phase logic |
| `Context` | `om::Simulation`: owns the clock, RNG, population, transmission, interventions and monitor; several can exist per process |
| `State` | `om::State`: a snapshot plus a versioned checkpoint blob |
| `Platform` | Later: serial vs. threaded updates (M8, optional) |
| `app` / Reporters | `om::io` loaders and writers, plus `Reporter` observers |

## Target layering
```
include/openmalaria/   public C++ API
src/core/              clock, RNG, registry, errors, config, the recorder (core/monitoring/, G1)
src/components/        within_host/, infection/, clinical/, transmission/, interventions/, pkpd/, host/
src/monitoring/        survey setup and Reporters (G1, G2)
src/simulation/        Model and Simulation, the composition root (H1c1)
src/io/xml/            the only place scnXml:: is used
src/io/checkpoint/     versioned State serialisation
apps/cli/              CLI (public API only)
bindings/python/       nanobind module + openmalaria.app   (name to be confirmed, see J)
.claude/skills/        cpp-style, cpp-lint, rename-module
```
Dependency rule: `components` → `core`. `monitoring` → `core`. `simulation` → `core`, `components`, `monitoring` and `io/checkpoint` (R1: `Simulation` composes every component, so it cannot live in core; moved by H1c1c, which added `io/checkpoint` because the run writes its own checkpoint). `io` → `core`, `components` and `schema`. CLI and Python → the public API only.
Third-party libraries follow the same rule (§ Modernisation policy): only `io/xml` sees Xerces-C and `scnXml`; CLI11 only in `apps/cli`; nanobind only in `bindings/python`; spdlog, Eigen and Boost.Math stay inside `src/`; TBB only in the platform and batch code. No public header includes any of them.

## Modernisation policy

**Language baseline.** The tree already builds as C++20. Use it: `std::span` for array views, `std::format` (never `printf`), `std::numbers` for `M_PI` and friends, concepts in place of SFINAE, designated initializers for the E-stage config structs, `std::optional`/`std::variant` for optional or alternative XML elements. Move to C++23 (`std::expected`, `std::print`, `std::mdspan`) only when every CI toolchain, including the manylinux one for J4, supports what is used; revisit at H1.

**Libraries.**

| Need | Library | Licence | Replaces | Chunk |
|---|---|---|---|---|
| CLI | CLI11 | BSD-3-Clause | `util/CommandLine` | I1 |
| Logging | spdlog (std::format backend) | MIT | `cout`/`cerr` diagnostics | M3 |
| Linear algebra | Eigen 3.4 | MPL-2.0 | `gsl_vector`, `gsl_matrix`, `gsl_blas` | M5 |
| Special functions, roots, quadrature, distributions | Boost.Math (standalone) | BSL-1.0 | the rest of GSL, `contrib/R_nmath` | M6 |
| Random variates | in-tree samplers (or Boost.Random) | BSL-1.0 | `gsl_ran_*` via the `gsl_rng` adapter | M4 |
| Parallelism | oneTBB (Decision 6) | Apache-2.0 | none (new) | M7b, M8 |
| Unit tests | Catch2 v3 | BSL-1.0 | CxxTest | M1, M9 |
| Python | nanobind | BSD-3-Clause | none (new) | J1 |
| Checkpoint format | decided in H3 (own versioned binary, or e.g. zpp_bits/cereal) | | `operator&` idiom | H3 |

Licence notes: OpenMalaria is GPL-2.0-or-later. MIT, BSD, BSL and MPL-2.0 code may be combined with it. Apache-2.0 (oneTBB) is compatible with GPLv3 but not GPLv2, so a binary that links oneTBB can only be distributed under GPLv3. That is Decision 6. GSL is GPL, so dropping it is a packaging and API choice, not a licence one.

**Rules for adding a library:**
- One library per chunk, added through `cmake/Dependencies.cmake` (M0), pinned by tag and hash, and recorded in `DEPENDENCIES.md`.
- Behind a thin `om::` wrapper wherever its types would otherwise spread through the model (logger, linear-algebra aliases, task API). Header-only numeric code can be used directly inside one component.
- Swaps that change floating-point results or draws are gated by G-diff plus G-stat, never by "it looks the same".
- G-perf applies. A library that is slower on the hot path is not adopted there.
- Every new dependency must build in CI and, from J4, in cibuildwheel.

**Practices the per-module pass (M2, `/modernize-module`) migrates:**
- Tool-made fix-it commit: `nullptr`, `override`, `using` for `typedef`, `= default`/`= delete`, `make_unique`, range-for, default member initializers, `emplace`, redundant `void`, bool literals, `std::numbers`.
- Hand commit (judgement):
  - owning raw pointers and `new`/`delete` (~90 `new` sites in `model/`) → `std::unique_ptr` or values
  - C arrays → `std::array`, and pointer + length → `std::span`
  - `printf`-family and `ostringstream` formatting → `std::format`
  - macros → `constexpr` or `inline` functions
  - plain enums → `enum class`, except where the integer value is checkpointed or mapped from XML (keep those until H3/E)
  - output parameters → return values or structs
  - remaining `const` gaps (Con.1–4)
- Not in this pass: the checkpoint `operator&` idiom (H3), `scnXml` uses (E), and file statics and globals (D).

## Code style
- Follows the ISO C++ Core Guidelines (isocpp.github.io/CppCoreGuidelines).
- Classes, structs, enums, type aliases and template parameters: `PascalCase`.
- Functions and methods: `snake_case`.
- Variables, parameters, members and namespaces: `snake_case` (NL.10), with no member prefix.
- Constants and enumerators: `PascalCase`. This is assumed; adjust if you prefer otherwise.
- `.clang-tidy` enables `cppcoreguidelines-*`, `bugprone-*`, `modernize-*`, `performance-*` and `readability-identifier-naming`. Every disabled check is recorded with its reason, e.g. hot-loop or checkpoint `operator&` idioms.
- CI runs clang-tidy in diff mode, so legacy code never blocks a change.
- Renames happen per module, as separate commits made by tools, each listed in `.git-blame-ignore-revs`.
- Because the C++ names follow these rules, the nanobind bindings match PEP 8 with no renaming layer.

## Statistical tests

**Why.** The byte-for-byte tests fail on any change in RNG draw order, even a correct one. These tests instead check that a single run falls inside the range that many replicate runs of the reference code produce.

**Facts they build on:**
- The seed comes only from `<computationParameters iseed="N"/>` (`model/main.cpp:154`).
- `output.txt` rows are `survey, group, measure, value`; `output1.txt` has 792 rows.
- Reuse `test/run.py` and `util/compareOutput.py` rather than writing new parsers.

1. **References.** For each scenario:
   - Run N = 500 replicates with seeds 1001…1000+N.
   - For each cell, compute the mean, the SD and the empirical q2.5/q97.5. This is a 95% *prediction* interval for one new run.
   - Use empirical quantiles rather than mean ± 1.96·SD or a fitted distribution, because the outputs are skewed counts and often zero.
   - Leave-one-out: count each replicate's misses against the interval built from the other N − 1, and store all N counts. They are the yardstick for how many misses a correct run has, and they already include the correlation between cells (F17).
   - The key aggregates (clinical episodes, severe episodes, deaths, mean prevalence, mean EIR) get Bonferroni-widened intervals whose family covers 99%. Their quantiles are Hyndman–Fan type 6, whose expected coverage of one new run is the nominal one; type 7 (used for the cells) is too narrow at these far tails (F18, settled in S6).
   - Write a CSV with a metadata header: N, seeds, commit, schema version and date.
2. **Checking a build.** Settled with the user in S3, replacing the original exact-match rule for zero-width cells (F15).
   - **One run fails** if any of these hold:
     - (a) its miss count m is improbable: `p = (1 + #{leave-one-out counts ≥ m}) / (N + 1) ≤ 1%`
     - (b) an aggregate is outside its interval
     - (c) a *fixed* cell differs: a non-zero (or NaN) cell of a survey measure or ctsout column whose every cell was the same in every replicate, such as the input EIR echoed back. A cell that was 0 in every replicate is a rare event, and a non-zero value there is just a miss under (a). So is a constant cell in a measure or column that varies elsewhere, such as ctsout `recent births` (F28, settled in S6).
   - A correct run fails one of these about 2% of the time. Missing or extra cells are an error, not a statistical failure.
   - **Rerun rule, fixed in advance.** Run 1 uses the scenario's own `iseed`, which is outside the reference range. If it passes, the test passes. If it fails, run K = 5 fixed seeds (2001–2005); the test fails if at least one of them also fails. A correct build then fails about 0.02 × (1 − 0.98⁵) ≈ 0.2% of the time; a change that makes every run fail is always caught. Seeds are fixed, so the verdict for a build is deterministic.
   - **Group test** (`--replicates`, added in S7 after F31): K = 20 seeds (2001–2020) run up front. For every *group quantity* (each aggregate, and each survey measure's total over surveys and age groups, whole-population and cohort/genotype groups separately), z = (mean of the K runs − reference mean) / (reference SD · √(1/K + 1/N)). The check fails if the largest |z| exceeds the scenario's threshold, or if any run fails (c). The threshold is the 99.99% quantile of the largest |z| under leave-K-out on the reference replicates (10⁶ resamples of K against the other N − K), so each scenario's family false-failure rate is 0.01% whatever the skew or correlation of the quantities. A quantity is tested only if at least 10 replicates differ from its most common value. Reference format 4 stores every replicate's value of every tested quantity and the threshold. It is the test for changes expected to move outputs only slightly, and it tests means only, not spreads or shapes.
   - The report lists misses sorted by |z|.
3. **Integration.** Each scenario is a CTest test `stat_<scenario>` with label `statistical` (the single-run check with reruns), and `statfull_<scenario>` with label `statistical-full` (the group test), registered for the configuration `full` only, so plain `ctest` skips it: `ctest -C full -L statistical-full`.
   - The byte-for-byte tests stay the oracle for pure refactors.
   - Checkpoint-and-resume stays exact, comparing against the same build and seed.
4. **Validation.**
   - False failures of the whole procedure, reruns included, must be ≤ 0.5%, estimated from the per-run failure rate over 200 fresh seeds.
   - A power study (perturbations of 5%, 10% and 20%, and an intervention switched off) records each scenario's minimum detectable effect, with and without `--replicates`.
5. **Updates.** References are regenerated only for intended changes in behaviour. The regeneration goes in its own commit, with a summary of which measures moved.

## Key risks
- **Reproducibility.** Pure refactors keep G-exact. Deliberate draw-order changes rely on G-stat, which only catches shifts above the minimum detectable effect measured in S6 and S7 (`test/stats/README.md`), and only changes of means.
- **Statistical test cost.** About 50 scenarios × 500 runs is a large one-off job. Batch it using the A2 timings.
- **Performance.** The per-human loop is hot. Dispatch per component, not per human per step, and check G-perf.
- **Scale.** About 32k lines. The bridge pattern and chunk splitting keep each session small.
- **Compatibility.** Users depend on the XML schema and the output formats; keep both stable.
- **Rename churn.** Renames happen per module, in separate commits made by tools.

## Open decisions (ask the user before the chunk that needs them)
1. **Before D2b:** which changes may give up byte-for-byte equality and rely on G-stat instead? (Recommended: only chunks whose purpose is to change draw order.) **Answered (2026-10-21): only chunks whose purpose is to change draws: D2b, M4, M8.** Every other chunk, M5/M6 included, stays G-exact. Since G-exact became byte-exact (b7b057e1), a library swap in M5/M6 will likely differ in the last bits even with the same draws; if it does, bring it back to the user before M5 rather than loosening the check. **Amended (2026-11-07):** M5 stayed byte-exact. M6 is added to the chunks that may give up G-exact, under the output policy in its row, because its swaps reach scenarios and cannot be bit-identical.
2. **Before H1:** are Python bindings a primary goal? If so, move stage J to directly after H2. **Answered (2026-11-07): yes.** J1–J3 come straight after H2, before H3 and I; J4 comes after M6. M8 is optional and goes last.
3. **Before E1:** does XML stay the primary user format, or is YAML/JSON or Python-built config added? **Answered (2026-10-31): XML stays the only format.** E keeps the config structs plain (no `scnXml` types, buildable directly in C++), so a Python-built or JSON front end can later be one more translator beside `io/xml`; none is added in E. **Restated (2026-11-07):** XML stays the CLI's only input format for now. The library has full flexibility in its input and output (§ Change policy).
4. **Before I2:** must the existing CLI flags stay backward compatible, and for how long? **Answered (2026-11-07, in R1): yes, indefinitely, as aliases of the new subcommands; I3 tests them.**
5. **Before M0:** how are third-party libraries obtained? (Recommended: CMake `FetchContent` with `FIND_PACKAGE_ARGS`, i.e. an installed package first, otherwise a pinned fetch. Alternatives: a vcpkg manifest, which also suits cibuildwheel and Windows; or system packages only.)
6. **Before M8** (moved from M7b by R1, since M7b adds no library): oneTBB is Apache-2.0, so binaries that link it can only be distributed under GPLv3, not GPLv2. Is that acceptable? (Alternatives with no such issue: Taskflow (MIT), or OpenMP through the compiler.)
7. **Before M5:** how far does GSL go? (Recommended: all the way, i.e. Eigen + Boost.Math + in-tree samplers, then drop GSL, which simplifies wheels and a Windows build. Alternatives: only linear algebra; or keep GSL and only wrap it.) **Answered (2026-11-07): all the way.** M5 moves the linear algebra to Eigen; M6 moves the rest to Boost.Math and small in-tree solvers, then GSL leaves the build.
