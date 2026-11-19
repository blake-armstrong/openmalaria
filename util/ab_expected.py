#!/usr/bin/env python3
"""Check a deliberate console change: run util/ab_scenarios.py variants with a
base and a candidate openMalaria and require, for every run, that the
candidate's exit code, stdout and stderr equal the named transform applied to
the base's, and that the files they write are equal (or what the transform
expects instead). A transform may also use the base's runs of the same variant
without one of its flags, or stopped by --checkpoint-stop."""

import argparse
import copy
import gzip
import os
import re
import shutil
import sys
import tempfile

import ab_scenarios as ab

PROGRESS_SEGMENT = re.compile(r"\r\d+%\t")
DEPRECATION_PREFIX = "Deprecation warning: "
STALE_PERROR = re.compile(r"OpenMalaria: No such file or directory\n\Z")
LOADED_CHECKPOINT = re.compile(r"^\d+t loaded checkpoint\n", re.M)
AFTER_LOAD = re.compile(r"^(Starting |Time step: |deploy::)", re.M)
DEBUG_LINE = re.compile(r"^(cum deployment: prop protected |TSMD hit limit:).*\n", re.M)
SPECIES_ANNUAL_EIR_LINE = re.compile(r"^Annual EIR for .*\n", re.M)
ANNUAL_EIR_REQUIRED = "Error: entomology.anopheles.seasonality.annualEIR is required at the moment\n"
PRINT_GENOTYPES_LINE = re.compile(r"(\||Phenotype mapping for drug .*:$|-+$|$)")
PREDETERMINED_SET = '<option name="PREDETERMINED_EPISODES" value="true"/>'
MUELLER_SET = '<option name="MUELLER_PRESENTATION_MODEL" value="true"/>'
NMF_MUELLER_INCOMPATIBLE = "NON_MALARIA_FEVERS=1 is incompatible with flags:\tMUELLER_PRESENTATION_MODEL=1"
MUELLER_PREDETERMINED_INCOMPATIBLE = "MUELLER_PRESENTATION_MODEL=1 is incompatible with flags:\tPREDETERMINED_EPISODES=1"


class Context:
    def __init__(self, base, variant, text, work, base_files):
        self.base, self.variant, self.text, self.work = base, variant, text, work
        self.base_files = base_files
        self.files_done = set()
        self.reruns = {}
        self.files = None

    def without(self, flag):
        if flag not in self.reruns:
            v = copy.copy(self.variant)
            v.args = [a for a in v.args if a != flag]
            self.reruns[flag] = ab.run(self.base, v, self.text, os.path.join(self.work, "without" + flag))[0]
        return self.reruns[flag]

    def with_text(self, key, text):
        if key not in self.reruns:
            self.reruns[key] = ab.run(self.base, self.variant, text, os.path.join(self.work, key))
        return self.reruns[key]

    def without_all(self, flags):
        key = "without" + ",".join(sorted(flags))
        if key not in self.reruns:
            v = copy.copy(self.variant)
            v.args = [a for a in v.args if a not in flags]
            self.reruns[key] = ab.run(self.base, v, self.text, os.path.join(self.work, key))
        return self.reruns[key]

    def stopped_at_checkpoint(self):
        if "stop" not in self.reruns:
            v = copy.copy(self.variant)
            v.args = v.args + ["--checkpoint", "--checkpoint-stop"]
            self.reruns["stop"] = ab.run(self.base, v, self.text, os.path.join(self.work, "checkpoint-stop"))[0]
        return self.reruns["stop"]


def collapse_progress(ctx, index, code, stdout, stderr):
    out, last, pos = [], None, 0
    for m in PROGRESS_SEGMENT.finditer(stderr):
        out.append(stderr[pos:m.start()])
        if m.group() != last:
            out.append(m.group())
        last, pos = m.group(), m.end()
    out.append(stderr[pos:])
    return code, stdout, "".join(out)


def f95_no_stray_return(ctx, index, code, stdout, stderr):
    if "--progress" in ctx.variant.args:
        return code, stdout, stderr
    return code, stdout, stderr.replace("\r", "", 1)


QUERY_FLAGS = {"--validate-only", "--print-model", "-m", "--print-EIR", "--print-interventions",
               "--print-survey-times", "--print-genotypes", "--sample-interpolations"}


def f41_queries_exit(ctx, index, code, stdout, stderr):
    if not QUERY_FLAGS & set(ctx.variant.args):
        return code, stdout, stderr
    if code != 0:
        runs, files = ctx.without_all(QUERY_FLAGS)
        if runs[index][0] != code:
            raise ValueError(f"{ctx.variant.name}: the base fails only with its query flags")
        ctx.files = files
        return runs[index]
    files = ctx.base_files if ctx.files is None else ctx.files
    ctx.files = {k: v for k, v in files.items() if k.endswith(".csv")}
    return code, LOADED_CHECKPOINT.sub("", stdout), stderr.replace("\r", "", 1)


def drop_stale_perror(ctx, index, code, stdout, stderr):
    line_start = stderr.rfind("\n", 0, len(stderr) - 1) + 1
    if stderr.startswith("Command-line error: ", line_start):
        return code, stdout, STALE_PERROR.sub("\n", stderr)
    return code, stdout, STALE_PERROR.sub("", stderr)


def unformatted_after_genotypes(ctx, index, code, stdout, stderr):
    if "--print-genotypes" not in ctx.variant.args:
        return code, stdout, stderr
    plain = iter(ctx.without("--print-genotypes")[index][1].splitlines(keepends=True))
    lines = [line if PRINT_GENOTYPES_LINE.match(line) else next(plain, "")
             for line in stdout.splitlines(keepends=True)]
    return code, "".join(lines) + "".join(plain), stderr


def f94_levels(ctx, index, code, stdout, stderr):
    stderr = DEBUG_LINE.sub("", stderr)
    loaded = LOADED_CHECKPOINT.search(stderr)
    if loaded:
        stderr = stderr[:loaded.start()] + stderr[loaded.end():]
        after = AFTER_LOAD.search(stdout)
        at = after.start() if after else len(stdout)
        stdout = stdout[:at] + loaded.group() + stdout[at:]
    return code, stdout, stderr


def f55_typos(ctx, index, code, stdout, stderr):
    return code, stdout, stderr.replace("restrictions toorestrictive", "restrictions too restrictive").replace(
        "compartment2 or  conversion", "compartment2 or conversion")


def f117_false_positive_message(ctx, index, code, stdout, stderr):
    return code, stdout, stderr.replace(
        "may not be used when monitoring diagnostic sensitivity < 1",
        "may not be used when the monitoring diagnostic can give false positives (specificity < 1 or a "
        "deterministic limit ≤ 0)")


F54_CHECKPOINT_ERROR = ("Checkpoint error: drug index 2 is out of range: the scenario describes 1 drugs "
                        "(pos -1 of -1 bytes)\nCall stack:\nsorry, no trace from this platform!\n")


def f54_drug_index_checked(ctx, index, code, stdout, stderr):
    if ctx.variant.name == "checkpoint_fewer_drugs_on_resume" and index == 1 and code < 0:
        return 68, stdout, stderr + F54_CHECKPOINT_ERROR
    return code, stdout, stderr


def f103_no_species_before_error(ctx, index, code, stdout, stderr):
    if stderr.startswith(ANNUAL_EIR_REQUIRED) or ("\n" + ANNUAL_EIR_REQUIRED) in stderr:
        stdout = SPECIES_ANNUAL_EIR_LINE.sub("", stdout)
    return code, stdout, stderr


COPULA_INPUT_ERROR = re.compile(r"^Error: \[Gaussian copula\]: (both coverageCorr and coverageVar must be present|"
                                r"negative variance is not allowed)\n", re.M)
F111_BY_VARIANT = {
    "itn_prop_active_half": ("GVI.description.propActive", "ITN.description.propActive"),
    "irs_prop_active_half": ("GVI.description.propActive", "IRS.description.propActive"),
    "irs_fecundity_base_factor": ("IRS.description.anophelesParams.prekillingFactor",
                                  "IRS.description.anophelesParams.fecundityReduction"),
    "timed_min_age_above_max": ("timed intervention must have 0 <= minAvailability <= maxAvailability <= 100",
                                "timed intervention must have 0 <= minAge <= maxAge"),
}
ITN_ENTERING_NOTE = ("Note: since the following bounds are not met, the {0} could make humans more\n"
                     "attractive to mosquitoes than they would be without {1}.\n"
                     "{2}: bounds not met:\n  0<insecticideFactor≤1")


def f111_element_names(ctx, index, code, stdout, stderr):
    stderr = stderr.replace("ITN.description.usage:", "IRS.description.usage:")
    stderr = stderr.replace("ITN.description.proportionUse:", "ITN.description.usage:")
    stderr = stderr.replace(ITN_ENTERING_NOTE.format("IRS", "IRS", "IRS.description.anophelesParams.deterrency"),
                            ITN_ENTERING_NOTE.format("ITN", "a net",
                                                     "ITN.description.anophelesParams.twoStageDeterrency.entering"))
    if ctx.variant.name in F111_BY_VARIANT:
        stderr = stderr.replace(*F111_BY_VARIANT[ctx.variant.name])
    if COPULA_INPUT_ERROR.search(stderr):
        code = 69
        stderr = COPULA_INPUT_ERROR.sub(lambda m: m.group() + "In: WORK/scenario.xml\n", stderr)
    return code, stdout, stderr


ITN_KILLING_INSECTICIDE_BOUND = re.compile(r" baseFactor\+(\S+)×insecticideFactor≤1")
ITN_DETERRENT_COMBINED_BOUND = re.compile(r" baseFactor\+holeFactor\+\S+×\(insecticideFactor\+interactionFactor\)≥0")


def f112_bounds_clauses(ctx, index, code, stdout, stderr):
    if ctx.variant.name == "itn_killing_bounds_message":
        stderr = ITN_KILLING_INSECTICIDE_BOUND.sub(
            lambda m: m.group() + f" baseFactor+holeFactor+{m.group(1)}×(insecticideFactor+interactionFactor)≤1",
            stderr)
    elif ctx.variant.name == "itn_attacking_bounds_message":
        stderr = ITN_DETERRENT_COMBINED_BOUND.sub("", stderr)
    return code, stdout, stderr


def f114_spelling(ctx, index, code, stdout, stderr):
    return code, stdout, stderr.replace(" has multiple deplyoments at date ", " has multiple deployments at date ")


F122_NAMES = {"species_params_duplicate": "ITN", "species_params_unknown": "ITN", "species_params_missing": "ITN",
              "species_params_unknown_irs": "IRS intervention", "species_params_unknown_gvi": "GVI intervention",
              "vector_component_non_vector": "GVI intervention"}


def f122_intervention_names(ctx, index, code, stdout, stderr):
    if ctx.variant.name in F122_NAMES:
        stderr = stderr.replace('Intervention ""', f'Intervention "{F122_NAMES[ctx.variant.name]}"')
    return code, stdout, stderr


R2_DEBUG_VECTOR_FITTING_HELP = ("    --debug-vector-fitting\n"
                                "\t\t\tShow details of vector-parameter fitting. The fitting methods used\n"
                                "\t\t\taren't guaranteed to work. If they don't, this output should help\n"
                                "\t\t\twork out why.\n")


CHECKPOINT_HEADER_BYTES = 22
R2_DEBUG_VECTOR_FITTING_BIT = 9
CHECKPOINT_DATA = re.compile(r"checkpoint.*\d(\.gz)?\Z")


TRUNCATED_GZIP = b"truncated gzip"


def gunzip(data):
    if data[:2] != b"\x1f\x8b":
        return data
    try:
        return gzip.decompress(data)
    except EOFError:
        return TRUNCATED_GZIP


def unzipped(files):
    return {k: gunzip(v) for k, v in files.items()}


def checkpoints_once(ctx, key, change):
    if key not in ctx.files_done:
        files = ctx.base_files if ctx.files is None else ctx.files
        ctx.files = {k: change(v) if CHECKPOINT_DATA.match(k) else v for k, v in unzipped(files).items()}
        ctx.files_done.add(key)


def r2_without_flag_bit(checkpoint):
    if checkpoint == TRUNCATED_GZIP:
        return checkpoint
    start = CHECKPOINT_HEADER_BYTES
    length = int.from_bytes(checkpoint[start:start + 8], "little")
    flags = checkpoint[start + 8:start + 8 + length]
    removed = length - 1 - R2_DEBUG_VECTOR_FITTING_BIT
    if flags[removed:removed + 1] != b"0":
        raise ValueError("R2: the base checkpoint has --debug-vector-fitting set")
    flags = flags[:removed] + flags[removed + 1:]
    return checkpoint[:start] + (length - 1).to_bytes(8, "little") + flags + checkpoint[start + 8 + length:]


def r2_no_debug_vector_fitting(ctx, index, code, stdout, stderr):
    checkpoints_once(ctx, "r2", r2_without_flag_bit)
    return code, stdout.replace(R2_DEBUG_VECTOR_FITTING_HELP, ""), stderr.replace(R2_DEBUG_VECTOR_FITTING_HELP, "")


def h1c1a_without_genotype_mode(checkpoint):
    if checkpoint == TRUNCATED_GZIP:
        return checkpoint
    pos = CHECKPOINT_HEADER_BYTES

    def skip_list(item_bytes):
        nonlocal pos
        pos += 8 + item_bytes * int.from_bytes(checkpoint[pos:pos + 8], "little")

    skip_list(1)
    skip_list(1)
    pos += 8
    skip_list(8)
    pos += 4
    skip_list(4)
    skip_list(4)
    if int.from_bytes(checkpoint[pos:pos + 4], "little") not in (0, 1, 2):
        raise ValueError("H1c1a: no genotype sampling mode where the base checkpoint should have it")
    return checkpoint[:pos] + checkpoint[pos + 4:]


def h1c1a_no_genotype_mode(ctx, index, code, stdout, stderr):
    checkpoints_once(ctx, "h1c1a", h1c1a_without_genotype_mode)
    return code, stdout, stderr


def f131_without_options(checkpoint):
    if checkpoint == TRUNCATED_GZIP:
        return checkpoint
    pos = CHECKPOINT_HEADER_BYTES
    for _ in range(2):
        pos += 8 + int.from_bytes(checkpoint[pos:pos + 8], "little")
    return checkpoint[:CHECKPOINT_HEADER_BYTES] + checkpoint[pos:]


def f131_no_options(ctx, index, code, stdout, stderr):
    checkpoints_once(ctx, "f131", f131_without_options)
    return code, stdout, stderr


CHECKPOINT_STOP_LINE = "Checkpoint test: checkpoint written; exiting...\n"
F101_FAILS_AT_DEPLOY = {"io_changehs_bad_timesteps", "io_changehs_bad_cfr", "io_changehs_two_bad_out_of_order",
                        "io_changehs_unknown_component", "io_changehs_wrong_section", "es_changehs_wrong_section",
                        "dt5_wrong_section", "changehs_diff", "changehs_diff_continuous"}
F101_NEVER_DEPLOYED = {"io_changehs_bad_after_end": "Error: .../clearInfections/timesteps: timesteps must be ≥ 1 or "
                                                    "have special value -1\nIn: WORK/scenario.xml\n"}


def f101_changehs_fails_at_load(ctx, index, code, stdout, stderr):
    name = ctx.variant.name
    if name in F101_FAILS_AT_DEPLOY:
        error = stderr[stderr.rindex("Error: "):]
    elif name in F101_NEVER_DEPLOYED:
        code, error = 69, F101_NEVER_DEPLOYED[name]
    else:
        return code, stdout, stderr
    ctx.files = {}
    _, start_stdout, start_stderr = ctx.stopped_at_checkpoint()[index]
    return code, start_stdout, start_stderr.removesuffix(CHECKPOINT_STOP_LINE) + error


def f125_predetermined_with_mueller(ctx, index, code, stdout, stderr):
    if PREDETERMINED_SET not in ctx.text or MUELLER_SET not in ctx.text:
        return code, stdout, stderr
    runs, files = ctx.with_text("with-nmf", ab.model_option("NON_MALARIA_FEVERS")(ctx.text))
    code, stdout, stderr = runs[index]
    if NMF_MUELLER_INCOMPATIBLE not in stderr:
        raise ValueError(f"{ctx.variant.name}: the base did not reject NON_MALARIA_FEVERS with Mueller")
    ctx.files = files
    return code, stdout, stderr.replace(NMF_MUELLER_INCOMPATIBLE, MUELLER_PREDETERMINED_INCOMPATIBLE)


def g1_nnmftreatments_obsolete(ctx, index, code, stdout, stderr):
    return code, stdout, stderr.replace("unrecognised survey option: nNMFTreatments",
                                        "obsolete survey option: nNMFTreatments")


H1B_CHANGE_AFTER_END = {"io_changehs_sample_interpolations_late": ('<timedDeployment time="1000">',
                                                                  '<timedDeployment time="0">')}
HEALTH_SYSTEM_CSVS = ("CFR.csv", "pSequelaeInpatient.csv")


def h1b_health_systems_sampled_at_setup(ctx, index, code, stdout, stderr):
    move = H1B_CHANGE_AFTER_END.get(ctx.variant.name)
    if move is None:
        return code, stdout, stderr
    _, reached = ctx.with_text("h1b-reached", ab.rep(ctx.text, *move))
    files = ctx.base_files if ctx.files is None else ctx.files
    ctx.files = files | {name: reached[name] for name in HEALTH_SYSTEM_CSVS}
    return code, stdout, stderr


TRANSFORMS = {
    "progress": (collapse_progress, "F1: one progress segment per percent, not per step"),
    "f103": (f103_no_species_before_error, "F103: no species is initialised (nor prints its annual EIR) before "
                                           "a missing annualEIR is reported"),
    "f95": (f95_no_stray_return, "F95: the CLI clears the progress line with '\\r' after a run only with --progress; "
                                 "the library writes none"),
    "f41": (f41_queries_exit, "F41: --validate-only, --print-* and --sample-interpolations exit after building "
                              "the model and printing, without simulating: no output, ctsout or checkpoint files, no "
                              "run output; a variant the base rejects shows the base's run without those flags"),
    "f131": (f131_no_options, "F131: the checkpoint no longer stores the command-line flags and the resource path"),
    "f2": (drop_stale_perror, "F2: no trailing perror; Command-line error ends its line"),
    "f111": (f111_element_names, "F111: the ITN and IRS usage and propActive, IRS fecundity, timed age and ITN "
                                  "two-stage entering messages name their own element; the Gaussian-copula input "
                                  "errors are scenario errors (exit 69 and the In: line)"),
    "f112": (f112_bounds_clauses, "F112: the ITN bounds message lists the "
                                  "baseFactor+holeFactor+pmax×(insecticideFactor+interactionFactor) clause when that "
                                  "bound fails, and only then"),
    "f101": (f101_changehs_fails_at_load, "F101: a bad changeHS fails at load, after the output the base prints "
                                          "before a --checkpoint-stop and with no files, even when the base never "
                                          "deploys it"),
    "f125": (f125_predetermined_with_mueller, "F125: PREDETERMINED_EPISODES with MUELLER_PRESENTATION_MODEL is "
                                              "rejected with the incompatible-options error the base gives "
                                              "NON_MALARIA_FEVERS with Mueller, at the same point and with no files"),
    "f122": (f122_intervention_names, "F122: the ITN, IRS and GVI species-checker messages name their "
                                      "intervention instead of an empty string"),
    "r2": (r2_no_debug_vector_fitting, "R2: --debug-vector-fitting, which did nothing, is gone "
                                                     "from the help text and the checkpointed command-line flags"),
    "f114": (f114_spelling, "F114: deployments spelt right in the duplicate timed-deployment date error"),
    "f117": (f117_false_positive_message, "F117: the log-density measures' false-positive error names "
                                          "specificity and the deterministic limit, not sensitivity"),
    "f54": (f54_drug_index_checked, "F54: a resume whose checkpoint names a drug index the scenario does not "
                                    "describe fails with a checkpoint error (exit 68) where the base crashed"),
    "f55": (f55_typos, "F55: the missing space in toorestrictive and the double space before conversion"),
    "f94": (f94_levels, "F94: the loaded-checkpoint line on stdout (before the run's first verbose line); cum "
                        "deployment and TSMD hit limit at debug, absent from a Release build"),
    "g1": (g1_nnmftreatments_obsolete, "G1: nNMFTreatments, which nothing recorded and the base rejected as "
                                       "unrecognised, is reported as an obsolete survey option"),
    "h1b": (h1b_health_systems_sampled_at_setup, "H1b: --sample-interpolations writes every health system's CSVs "
                                                 "at setup, so a changeHS the run never reaches still writes them, "
                                                 "as the base does when the run reaches it"),
    "h1c1a": (h1c1a_no_genotype_mode, "H1c1a: the checkpoint no longer stores the genotype sampling mode, which "
                                      "follows the clock's phase"),
    "f97": (unformatted_after_genotypes, "F97: stdout lines outside the --print-genotypes tables as in the base's "
                                         "run without that flag"),
}


H1A_FEWER_OR_MORE = {
    "interventions/nhh_resting_killing_effect": "decay L without a unit: one warning per attribute, not one per "
                                                "species and effect built from it",
    "interventions/print_non_human_hosts": "as nhh_resting_killing_effect",
    "pathogenesis/pyrogen_nmf_checkpoint": "as nhh_resting_killing_effect",
    "transmission/nhh_checkpoint": "as nhh_resting_killing_effect",
    "units/change_hs_late_date": "the changeHS is never deployed: the base never parsed its durations, the loader "
                                 "warns about them",
    "clinical/io_changehs_sample_interpolations_late": "as change_hs_late_date",
}


def deprecations_first(name, base_rejects, run):
    code, stdout, stderr = run
    if base_rejects:
        return ab.exit_class(code), "", ""
    lines = stderr.splitlines(keepends=True)
    warnings = [] if name in H1A_FEWER_OR_MORE else sorted(line for line in lines if line.startswith(DEPRECATION_PREFIX))
    return code, stdout, "".join(warnings + [line for line in lines if not line.startswith(DEPRECATION_PREFIX)])


NORMALISERS = {
    "h1a": (deprecations_first, "H1a: the loader emits every deprecation warning, so they come first and in the "
                                "loader's order; compared as the same lines the same number of times, with the other "
                                "stderr lines in the same order. A variant the base rejects is compared by exit-code "
                                "class. H1A_FEWER_OR_MORE lists the variants whose warnings differ in number"),
}


INPUT_TRANSFORMS = {
    "f100": (ab.delays_as_schedules, "F100: the base runs each variant with every treatPKPD delay_h written as a "
                                     "copy of its schedule whose doses are that many hours later"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base")
    parser.add_argument("candidate")
    every = TRANSFORMS | INPUT_TRANSFORMS | NORMALISERS
    parser.add_argument("transforms", help=f"comma-separated, applied in order: "
                                           f"{'; '.join(f'{k} ({d})' for k, (_, d) in sorted(every.items()))}")
    parser.add_argument("groups", nargs="*", default=ab.DEFAULT_GROUPS + ["cli"])
    opts = parser.parse_args()
    names = opts.transforms.split(",")
    for name in names:
        if name not in every:
            parser.error(f"unknown transform {name}")
    input_names = [n for n in names if n in INPUT_TRANSFORMS]
    normaliser_names = [n for n in names if n in NORMALISERS]
    names = [n for n in names if n in TRANSFORMS]

    def normalised(variant, base_rejects, runs):
        for name in normaliser_names:
            runs = [NORMALISERS[name][0](variant, base_rejects, run) for run in runs]
        return runs

    def transform(ctx, index, run):
        for name in names:
            run = TRANSFORMS[name][0](ctx, index, *run)
        return run

    root = tempfile.mkdtemp(prefix="ab_expected-")
    changed = failed = total = 0
    try:
        for g in opts.groups:
            for v in ab.GROUPS[g]:
                text = v.transform(ab.read(v.scenario))
                work = os.path.join(root, g, v.name)
                base_text = text
                for name in input_names:
                    base_text = INPUT_TRANSFORMS[name][0](base_text)
                base = ab.run(os.path.abspath(opts.base), v, base_text, os.path.join(work, "base"))
                plain = base if base_text == text else ab.run(os.path.abspath(opts.base), v, text,
                                                              os.path.join(work, "base-original"))
                cand = ab.run(os.path.abspath(opts.candidate), v, text, os.path.join(work, "candidate"))
                ctx = Context(os.path.abspath(opts.base), v, text, work, base[1])
                expected = [transform(ctx, i, r) for i, r in enumerate(base[0])]
                hung = ab.timed_out(base) or ab.timed_out(plain) or ab.timed_out(cand)
                expected_files = base[1] if ctx.files is None else ctx.files
                files_ok = unzipped(cand[1]) == unzipped(expected_files)
                label, base_rejects = f"{g}/{v.name}", ab.rejected(base)
                runs_ok = normalised(label, base_rejects, cand[0]) == normalised(label, base_rejects, expected)
                ok = runs_ok and files_ok and not hung
                total += 1
                failed += not ok
                changed += ok and (cand[0] != plain[0] or cand[1] != plain[1])
                if hung:
                    print(f"FAIL  {g}/{v.name}  timed out after {ab.RUN_TIMEOUT} s")
                elif not ok:
                    print(f"FAIL  {g}/{v.name}  runs as expected: {runs_ok}, files as expected: "
                          f"{files_ok}")
    finally:
        shutil.rmtree(root)
    print(f"{opts.transforms}: {failed} of {total} variants differ from the expected change "
          f"({changed} changed as expected)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
