#!/usr/bin/env bash
# Linux / GCC. The pinned JUCE and Tracktion checkouts are the only sources.
set -eu
modules="$(cd "${1:?Pass the Tracktion checkout}/modules" && pwd)"
root="$(cd "$(dirname "$0")/../.." && pwd)"
out="${2:?Pass a test object directory}"
mkdir -p "$out"
flags=(-std=c++20 -ffunction-sections -fdata-sections -g0 -O0
       -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_WEB_BROWSER=0 -DJUCE_USE_CURL=0
       -DJUCE_STRICT_REFCOUNTEDPOINTER=1 -DTRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
       -I"$modules" -I"$modules/juce/modules" -I"$root")
objects=()
for mod in juce_core juce_core_CompilationTime juce_events juce_data_structures juce_audio_basics; do
    g++ "${flags[@]}" -c "$modules/juce/modules/${mod%_CompilationTime}/$mod.cpp" -o "$out/$mod.o"
    objects+=("$out/$mod.o")
done
g++ "${flags[@]}" -c "$root/tests/notation/midi.cpp" -o "$out/midi.o"
g++ -Wl,--gc-sections "${objects[@]}" "$out/midi.o" -lpthread -ldl -lrt -o "$out/midi"
"$out/midi" "$root/assets/instrument-designer/catalog-v1.json"
