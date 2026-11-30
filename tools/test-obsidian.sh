#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
output="${TMPDIR:-/tmp}/studio-obsidian-validation"
mkdir -p "$output"
python3 tools/obsidian-fixtures.py
c++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I SynthDSP/include tests/ObsidianEngineTests.cpp ObsidianEngine.cpp SynthEngine.cpp \
  SynthDSP/src/*.cpp -o "$output/obsidian"
"$output/obsidian"
