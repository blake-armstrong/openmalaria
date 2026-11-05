#!/usr/bin/env python3
"""Move model/ into the src/ and apps/ layout of F0b (docs/refactor/PLAN.md).

git mv's every tracked file under model/ by MAPPING (file names unchanged),
rewrites each #include "X" that resolved to a file under model/ (the
includer's directory first, then the include root model/, as the compiler
searches) to its path relative to src/, and rewrites the CMake paths that named model/.
Run from a clean tree at the commit before the move; it stages nothing beyond
what git mv stages and prints a count per new directory.
"""

import collections
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MAPPING = [
    ("model/main.cpp", "apps/cli/main.cpp"),
    ("model/CMakeLists.txt", "src/CMakeLists.txt"),
    ("model/checkpoint.h", "src/io/checkpoint/checkpoint.h"),
    ("model/checkpoint.cpp", "src/io/checkpoint/checkpoint.cpp"),
    ("model/Global.h", "src/core/Global.h"),
    ("model/sim.h", "src/core/sim.h"),
    ("model/Clock.h", "src/core/Clock.h"),
    ("model/Clock.cpp", "src/core/Clock.cpp"),
    ("model/Simulation.h", "src/core/Simulation.h"),
    ("model/Simulation.cpp", "src/core/Simulation.cpp"),
    ("model/Parameters.h", "src/core/Parameters.h"),
    ("model/util/", "src/core/util/"),
    ("model/config/", "src/core/config/"),
    ("model/Host/WithinHost/Infection/", "src/components/infection/"),
    ("model/Host/WithinHost/Pathogenesis/", "src/components/clinical/pathogenesis/"),
    ("model/Host/WithinHost/", "src/components/within_host/"),
    ("model/Host/NeonatalMortality.h", "src/components/clinical/NeonatalMortality.h"),
    ("model/Host/NeonatalMortality.cpp", "src/components/clinical/NeonatalMortality.cpp"),
    ("model/Clinical/", "src/components/clinical/"),
    ("model/Transmission/Anopheles/", "src/components/transmission/anopheles/"),
    ("model/Transmission/", "src/components/transmission/"),
    ("model/interventions/", "src/components/interventions/"),
    ("model/PkPd/Drug/", "src/components/pkpd/drug/"),
    ("model/PkPd/", "src/components/pkpd/"),
    ("model/Host/", "src/components/host/"),
    ("model/Population.h", "src/components/host/Population.h"),
    ("model/Population.cpp", "src/components/host/Population.cpp"),
    ("model/PopulationAgeStructure.h", "src/components/host/PopulationAgeStructure.h"),
    ("model/PopulationAgeStructure.cpp", "src/components/host/PopulationAgeStructure.cpp"),
    ("model/mon/", "src/monitoring/"),
    ("model/io/xml/", "src/io/xml/"),
]

GENERATED = {"util/version.h": "core/util/version.h"}

SOURCE_DIRS = ("src", "apps", "unittest", "test")
SOURCE_EXT = (".h", ".cpp", ".hpp")
INCLUDE = re.compile(r'^(\s*#\s*include\s*")([^"]+)(")', re.M)
MODEL_PATH = re.compile(r"(?<![\w/.])model/([\w./]+)")

CMAKE_EDITS = {
    "CMakeLists.txt": [
        ("add_subdirectory (model)", "add_subdirectory (src)"),
        ("${CMAKE_SOURCE_DIR}/model ${CMAKE_BINARY_DIR}", "${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}"),
    ],
    "src/CMakeLists.txt": [
        ("${CMAKE_CURRENT_SOURCE_DIR}/util/version.h.in", "${CMAKE_CURRENT_SOURCE_DIR}/core/util/version.h.in"),
        ("${CMAKE_CURRENT_BINARY_DIR}/util/version.h", "${CMAKE_CURRENT_BINARY_DIR}/core/util/version.h"),
        ('"${CMAKE_SOURCE_DIR}/model/*.h"', '"${CMAKE_SOURCE_DIR}/src/*.h"'),
        ("${CMAKE_BINARY_DIR}/model", "${CMAKE_BINARY_DIR}/src"),
        ("${CMAKE_SOURCE_DIR}/model", "${CMAKE_SOURCE_DIR}/src"),
    ],
    "unittest/CMakeLists.txt": [
        ("${CMAKE_SOURCE_DIR}/model", "${CMAKE_SOURCE_DIR}/src"),
    ],
}
CMAKE_SOURCE_ENTRY = re.compile(r"(?<![\w/.${}])((?:[\w]+/)*[\w]+\.(?:cpp|h))(?![\w/.])")


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, check=True, text=True, capture_output=True).stdout


def new_path(old):
    for prefix, target in MAPPING:
        if prefix.endswith("/") and old.startswith(prefix):
            return target + old[len(prefix):]
        if old == prefix:
            return target
    return None


def plan_moves():
    moves = {}
    unmapped = []
    for old in git("ls-files", "model").splitlines():
        target = new_path(old)
        if target is None:
            unmapped.append(old)
        else:
            moves[old] = target
    if unmapped:
        sys.exit("unmapped files under model/:\n  " + "\n  ".join(unmapped))
    clashes = [t for t, n in collections.Counter(moves.values()).items() if n > 1]
    if clashes:
        sys.exit("two files map to one path:\n  " + "\n  ".join(clashes))
    return moves


def resolve_include(includer, name, moves, tracked):
    local = os.path.normpath(os.path.join(os.path.dirname(includer), name))
    if local in tracked:
        target = moves.get(local)
    else:
        target = moves.get("model/" + name)
        if target is None and name in GENERATED:
            return GENERATED[name]
    if target is None or not target.startswith("src/"):
        return name
    return target[len("src/"):]


def rewrite(path, text_fn):
    full = os.path.join(ROOT, path)
    with open(full, encoding="utf-8") as f:
        text = f.read()
    new = text_fn(text)
    if new != text:
        with open(full, "w", encoding="utf-8") as f:
            f.write(new)
        return True
    return False


def model_paths(moves, text):
    def repl(m):
        target = moves.get("model/" + m.group(1))
        return target if target else m.group(0)

    return MODEL_PATH.sub(repl, text)


def main():
    if git("status", "--porcelain", "--untracked-files=no").strip():
        sys.exit("tree not clean")
    moves = plan_moves()
    tracked = set(git("ls-files").splitlines())
    old_of = {target: old for old, target in moves.items()}

    for old, target in moves.items():
        os.makedirs(os.path.join(ROOT, os.path.dirname(target)), exist_ok=True)
        git("mv", old, target)

    changed = collections.Counter()
    sources = [p for p in git("ls-files", *SOURCE_DIRS).splitlines() if p.endswith(SOURCE_EXT)]
    for path in sources:
        includer = old_of.get(path, path)

        def fix(text, includer=includer):
            text = INCLUDE.sub(
                lambda m: m.group(1) + resolve_include(includer, m.group(2), moves, tracked) + m.group(3), text)
            return model_paths(moves, text)

        if rewrite(path, fix):
            changed[os.path.dirname(path)] += 1

    src_entries = {old[len("model/"):]: target[len("src/"):] for old, target in moves.items()
                   if target.startswith("src/")}
    for path, edits in CMAKE_EDITS.items():
        def fix_cmake(text, path=path, edits=edits):
            for before, after in edits:
                if before not in text:
                    sys.exit(f"{path}: {before!r} not found")
                text = text.replace(before, after)
            if path == "src/CMakeLists.txt":
                text = CMAKE_SOURCE_ENTRY.sub(lambda m: src_entries.get(m.group(1), m.group(1)), text)
            return model_paths(moves, text)

        if rewrite(path, fix_cmake):
            changed[path] += 1

    for directory in sorted({os.path.dirname(t) for t in moves.values()}):
        print(f"{sum(os.path.dirname(t) == directory for t in moves.values()):4} moved  {directory}")
    for where, n in sorted(changed.items()):
        print(f"{n:4} rewritten  {where}")


if __name__ == "__main__":
    main()
