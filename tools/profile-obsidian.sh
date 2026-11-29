#!/usr/bin/env bash
# Equivalent-patch before/after CPU and legacy PCM comparison; no JUCE needed.
set -euo pipefail
cd "$(dirname "$0")/.."
root="$PWD"
output="${1:-$root/build/obsidian-z11-profile}"
mkdir -p "$output"
output="$(cd "$output" && pwd)"
profile_temp="$(mktemp -d "${TMPDIR:-/tmp}/obsidian-profile.XXXXXX")"
trap 'rm -rf -- "$profile_temp"' EXIT
git archive f20a7376e9e19e9e32102b0bd396b4bb0d11a8b9 SynthEngine.cpp SynthEngine.h ObsidianEngine.cpp ObsidianEngine.h SynthDSP | tar -x -C "$profile_temp"
mkdir -p "$profile_temp/tests"
cp tests/ObsidianBench.cpp tests/ObsidianBenchFixtures.h tests/ObsidianLegacyRender.cpp "$profile_temp/tests/"
for mode in release debug; do
  opt=-O2
  if [[ "$mode" == debug ]]; then opt=-O0; fi
  (cd "$profile_temp" && c++ -std=c++20 "$opt" -I . -I SynthDSP/include tests/ObsidianBench.cpp ObsidianEngine.cpp SynthEngine.cpp SynthDSP/src/*.cpp -o "$output/before-$mode")
  c++ -std=c++20 "$opt" -I . -I SynthDSP/include tests/ObsidianBench.cpp ObsidianEngine.cpp SynthEngine.cpp SynthDSP/src/*.cpp -o "$output/after-$mode"
done
(cd "$profile_temp" && c++ -std=c++20 -O2 -I . -I SynthDSP/include tests/ObsidianLegacyRender.cpp SynthEngine.cpp SynthDSP/src/*.cpp -o "$output/legacy-before")
c++ -std=c++20 -O2 -I . -I SynthDSP/include tests/ObsidianLegacyRender.cpp SynthEngine.cpp SynthDSP/src/*.cpp -o "$output/legacy-after"
"$output/legacy-before" "$output/legacy-before.f32"
"$output/legacy-after" "$output/legacy-after.f32"
cmp "$output/legacy-before.f32" "$output/legacy-after.f32"
# All compilation finishes before timing; execute sequentially, not concurrently.
for mode in release debug; do
  "$output/before-$mode" > "$output/before-$mode.csv"
  "$output/after-$mode" > "$output/after-$mode.csv"
done
