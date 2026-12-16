#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 || ( $# -eq 2 && "$2" != "--quick" ) ]]; then
    echo "Usage: $0 RESULTS_DIRECTORY [--quick]" >&2
    exit 2
fi

root="$(git rev-parse --show-toplevel)"
baseline=c3225541b2ba3055369da511c47a0b2870778890
results="$1"
mkdir -p "$results"
results="$(cd "$results" && pwd)"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/studio-p1.XXXXXXXX")"
trap 'rm -rf "$scratch"' EXIT
mkdir -p "$scratch/baseline-source"

git -C "$root" archive "$baseline" SamplerEngine.cpp SamplerEngine.h SamplerStream.h \
    SamplerModulation.h SamplerTimbre.h | tar -x -C "$scratch/baseline-source"
{
    uname -a
    date -u
    printf 'Baseline %s\nCandidate %s\n' "$baseline" "$(git -C "$root" rev-parse HEAD)"
    "${CXX:-c++}" --version
} > "$results/environment.txt"

for revision in baseline candidate; do
    source="$root"
    if [[ "$revision" == baseline ]]; then source="$scratch/baseline-source"; fi
    "${CXX:-c++}" -std=c++20 -O3 -pthread -I "$source" "$root/tests/SamplerP1Bench.cpp" \
        "$source/SamplerEngine.cpp" -o "$scratch/$revision"
    "$scratch/$revision" stepped 1 0 2 -9 > "$results/$revision-stepped.tsv"
    "$scratch/$revision" paced 1 0 2 -9 > "$results/$revision-piano.tsv"
    if [[ $# -eq 1 ]]; then
        "$scratch/$revision" paced 2 0 1 -9 > "$results/$revision-duo.tsv"
        "$scratch/$revision" paced 1 3 1 -9 > "$results/$revision-chamber.tsv"
        "$scratch/$revision" paced 2 8 1 -9 > "$results/$revision-orchestra.tsv"
    fi
done

if [[ $# -eq 1 ]]; then
    "$scratch/candidate" standard 1 0 1 -9 > "$results/candidate-standard.tsv"
    "$scratch/candidate" stepped 1 0 1 -12 > "$results/candidate-minus12.tsv"
    "$scratch/candidate" stepped 1 0 1 0 > "$results/candidate-unity.tsv"
fi
