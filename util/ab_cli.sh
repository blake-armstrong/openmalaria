#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
flags=()
builds=()
for arg in "$@"; do
    case "$arg" in
    -h | --help) builds=() && break ;;
    --error-class) flags+=("$arg") ;;
    *) builds+=("$arg") ;;
    esac
done
if ((${#builds[@]} < 1)); then
    echo "Usage: util/ab_cli.sh [--error-class] BASE_BUILD [CANDIDATE_BUILD]  (candidate default: \$OM_BUILD_DIR or build-rework)"
    exit 2
fi
base="${builds[0]}"
candidate="${builds[1]:-${OM_BUILD_DIR:-build-rework}}"
cd "$ROOT"
exec python3 util/ab_scenarios.py ${flags[@]+"${flags[@]}"} "$base/openMalaria" "$candidate/openMalaria" cli
