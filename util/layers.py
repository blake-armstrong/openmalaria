#!/usr/bin/env python3
"""Check every #include in src/ and apps/ against the dependency rule.

The rule is PLAN § Target layering: components and monitoring use core only,
io uses core and components, simulation uses core, components, monitoring and
io/checkpoint, only src/io/xml sees the generated schema/
headers, Xerces-C and XSD, and apps/ uses the public API (include/openmalaria/)
only. Edges that break it today are listed in util/layers_allowlist.txt, one
"includer -> include" per line, as --list prints them. Exit 1 if an include
breaks the rule and is not listed, or a listed edge no longer exists.
"""

import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOWLIST = os.path.join(ROOT, "util", "layers_allowlist.txt")
SCAN_DIRS = ("src", "apps")
SOURCE_EXT = (".h", ".cpp", ".hpp")

LAYERS = [
    ("include/openmalaria/", "public"),
    ("src/core/", "core"),
    ("src/components/", "components"),
    ("src/monitoring/", "monitoring"),
    ("src/simulation/", "simulation"),
    ("src/io/xml/", "io_xml"),
    ("src/io/checkpoint/", "io_checkpoint"),
    ("apps/", "apps"),
]

ALLOWED = {
    "public": {"public"},
    "core": {"core"},
    "components": {"core", "components"},
    "monitoring": {"core", "monitoring"},
    "simulation": {"core", "components", "monitoring", "io_checkpoint", "simulation"},
    "io_xml": {"core", "components", "io_xml", "schema"},
    "io_checkpoint": {"core", "components", "io_checkpoint"},
    "apps": {"public", "apps"},
}

GENERATED = {"core/util/version.h": "core"}
SCHEMA_PREFIXES = ("schema/", "xsd/", "xercesc/")
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^">]+)[">]', re.M)


def layer_of(path):
    for prefix, layer in LAYERS:
        if path.startswith(prefix):
            return layer
    return None


def sources():
    for top in SCAN_DIRS:
        for directory, _, files in os.walk(os.path.join(ROOT, top)):
            for name in files:
                if name.endswith(SOURCE_EXT):
                    yield os.path.relpath(os.path.join(directory, name), ROOT)


def target_layer(includer, delimiter, name):
    if name.startswith(SCHEMA_PREFIXES):
        return "schema"
    if delimiter == "<":
        return None
    if name in GENERATED:
        return GENERATED[name]
    for candidate in (os.path.join(os.path.dirname(includer), name), os.path.join("src", name),
                      os.path.join("apps", name), os.path.join("include", name)):
        candidate = os.path.normpath(candidate)
        if os.path.isfile(os.path.join(ROOT, candidate)):
            return layer_of(candidate)
    if os.path.isfile(os.path.join(ROOT, "contrib", name)):
        return None
    return "unresolved"


def edge(includer, delimiter, name):
    shown = f"<{name}>" if delimiter == "<" else name
    return f"{includer} -> {shown}"


def violations():
    found = set()
    unresolved = []
    for path in sorted(sources()):
        source_layer = layer_of(path)
        with open(os.path.join(ROOT, path), encoding="utf-8") as f:
            text = f.read()
        for delimiter, name in INCLUDE.findall(text):
            target = target_layer(path, delimiter, name)
            if target is None:
                continue
            if target == "unresolved":
                unresolved.append(edge(path, delimiter, name))
            elif source_layer is None or target not in ALLOWED[source_layer]:
                found.add(edge(path, delimiter, name))
    return found, unresolved


def read_allowlist():
    if not os.path.isfile(ALLOWLIST):
        return set()
    with open(ALLOWLIST, encoding="utf-8") as f:
        return {line.strip() for line in f if line.strip()}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--list", action="store_true", help="print every edge that breaks the rule, allowlisted or not")
    args = parser.parse_args()

    found, unresolved = violations()
    if args.list:
        for line in sorted(found):
            print(line)
        return 0

    allowed = read_allowlist()
    new = sorted(found - allowed)
    stale = sorted(allowed - found)
    for line in unresolved:
        print(f"unresolved include: {line}")
    for line in new:
        print(f"breaks the dependency rule: {line}")
    for line in stale:
        print(f"allowlisted but gone (remove from {os.path.relpath(ALLOWLIST, ROOT)}): {line}")
    if unresolved or new or stale:
        return 1
    print(f"layers: {len(found)} allowlisted edges, no new ones")
    return 0


if __name__ == "__main__":
    sys.exit(main())
