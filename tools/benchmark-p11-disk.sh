#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 || ( $# -eq 2 && "$2" != "--quick" ) ]]; then
    echo "Usage: $0 RESULTS_DIRECTORY [--quick]" >&2
    exit 2
fi

root="$(git rev-parse --show-toplevel)"
baseline=12a4767b02e62f1e7d69d421da0b858a94f5dc25
mkdir -p "$1"
results="$(cd "$1" && pwd)"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/studio-p11-disk.XXXXXXXX")"
trap 'rm -rf "$scratch"' EXIT
mkdir "$scratch/p1"
git -C "$root" archive "$baseline" SamplerEngine.cpp SamplerEngine.h SamplerStream.h \
    SamplerModulation.h SamplerTimbre.h | tar -x -C "$scratch/p1"
{
    uname -a
    date -u
    git -C "$root" rev-parse HEAD
    "${CXX:-c++}" --version
} > "$results/environment.txt"

for revision in baseline candidate; do
    source="$root"
    if [[ "$revision" == baseline ]]; then source="$scratch/p1"; fi
    "${CXX:-c++}" -std=c++20 -O3 -pthread -I "$source" "$root/tests/SamplerP1Bench.cpp" \
        "$source/SamplerEngine.cpp" -o "$scratch/$revision"
done

# Generate the complete fixture once. All timed renders share the same WAVs.
"$scratch/baseline" paced 1 3 2 -9 "$scratch/wavs" 128 create > "$results/baseline-piano-chamber.tsv"
"$scratch/candidate" paced 1 3 2 -9 "$scratch/wavs" 128 reuse > "$results/candidate-piano-chamber.tsv"

if [[ $# -eq 1 ]]; then
    for revision in baseline candidate; do
        "$scratch/$revision" paced 2 8 2 -9 "$scratch/wavs" 128 reuse > "$results/$revision-scale.tsv"
    done
    "$scratch/candidate" paced 2 8 1 -9 "$scratch/wavs" 24 reuse > "$results/candidate-24-readers.tsv"
    "$scratch/candidate" paced 2 8 1 -9 "$scratch/wavs" 128 reuse 3 > "$results/candidate-longer-preload.tsv"
    "$scratch/candidate" standard 2 8 1 -9 "$scratch/wavs" 128 reuse > "$results/candidate-standard.tsv"
fi
