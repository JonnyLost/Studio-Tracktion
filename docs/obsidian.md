# Studio Obsidian — Z1 foundation

Obsidian is a separate native Studio instrument. Studio Synth and Sampler remain available with their original presets and projects. This first version combines native synthesis sources through a stereo graph; it requires no commercial plugin, samples or internet connection at runtime.

## Find and play it

1. Open **Instruments**, select **Synth**, then **Obsidian / Studio Obsidian**. Choose **Add as New Track**, or load it onto a selected instrument track.
2. Open that track's instrument editor. Use the native workspace's **Float** control if you prefer a separate window.
3. Choose **Evolving Dialogue Bed** or **Organic Resonance** in the factory selector. Use **Audition C3**, the displayed keyboard, your track's assigned MIDI keyboard, or recorded MIDI notes. Release audition when finished; **Panic** clears held notes and tails.
4. Select a source and adjust **Source gain**, **Source pan**, or **Source enabled**. The low-pass control changes the post-mix stereo filter. These edits preserve active voices and smooth their changes.
5. **Motion** changes each source's saved native macro destinations. This is a single working timbral macro. Tracktion exposes **Obsidian Trim** and **Obsidian Motion Offset** for automation. MIDI velocity, sustain, bend, wheel and pressure use the existing native synthesis response. The physical engine also accepts breath/expression. Exact response depends on the source recipe.
6. Save the Studio project normally. **Save Preset** writes a separate `.obsidian` file; **Load Preset** reopens it. Factory sounds remain immutable. Loading a factory sound asks before replacing an edited patch.

**Evolving Dialogue Bed** layers dark analog and wavetable sources with slow native attacks/releases and wavetable motion. Try C2–C4 and open intervals at a restrained level. Its name describes musical intent, not a functioning long-form Evolution Engine or tested dialogue intelligibility.

**Organic Resonance** layers an acoustic-inspired bowed physical model with quiet FM support. Try C3–C5, lighter velocity, wheel, pressure and expression. It is an original synthetic texture, not an acoustically validated replica.

Preset/topology replacements start fresh source voices and crossfade briefly. Retrigger held notes after a replacement. Continuous mixer/filter edits preserve notes. Transport stop/reset clears the instrument. Offline repeatability is defined for a fresh/reset instance, the same patch, sample rate and sample-timed MIDI/control sequence. Arbitrary mid-note seeking does not reconstruct all historical DSP state.

## Current boundaries

Z1 provides source, mixer, first-order stereo low-pass and output modules. The Perform page edits the demo graph's controls; custom graph topology currently requires editing the versioned preset JSON. There are at most four source modules and twelve nodes. All sources are whole polyphonic engines; routing is after synthesis rather than between arbitrary components of each voice.

There is no dedicated Evolution Engine, Pulse Engine, Drama Loop Designer, vocoder, spectral freeze, BRAAAM Designer, Dialogue Mode, picture anchoring, capture or six-macro performance system yet. External granular audio and sampler nodes are not accepted in Z1. Existing native modulation routes are supported inside source patches; use free-running routes in this milestone (host-tempo integration is not exposed). No nonworking controls for future systems are shown.

Large edited graphs and extreme source levels can exceed unity. Factory recipes use conservative gains, but mix level, sustained chords and listening still require evaluation. No hidden limiter changes the sound.

## Build and launch on an Intel MacBook

Install Xcode command-line tools and CMake, then run from a fresh clone:

```bash
git clone https://github.com/JonnyLost/Studio-Tracktion.git
cd Studio-Tracktion
git switch feature/studio-obsidian-foundation-z1
git init build/deps/tracktion-engine
git -C build/deps/tracktion-engine fetch --depth 1 https://github.com/Tracktion/tracktion_engine.git c6293127cdc0a8488aea2ae0907f4709ee89c228
git -C build/deps/tracktion-engine checkout --detach FETCH_HEAD
git -C build/deps/tracktion-engine -c url.https://github.com/.insteadOf=git@github.com: submodule update --init --depth 1
cmake -S . -B build -G Xcode -DTRACKTION_ROOT="$PWD/build/deps/tracktion-engine" \
  -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
cmake --build build --config Debug --parallel 4
STUDIO_OBSIDIAN_SCREENSHOTS="$PWD/build/obsidian-review" ctest --test-dir build -C Debug --output-on-failure
open build/Studio_artefacts/Debug/Studio.app
```

For representative CPU measurements, build Release and run `build/Release/StudioObsidianTests`. The console timings are informational DSP-only measurements; Studio's complete session adds routing, disk, effects and device costs.

## Hardware acceptance

On the Intel MacBook, listen to both sounds alone, in mono, and with real spoken dialogue. Check quiet chords, releases, voice stealing, sustain, wheel, bend, pressure/breath and expression. Save/reopen a copy of a real project containing Studio Synth and Sampler. Verify automation, realtime and offline bounce, room sends, routing and outputs. Inspect the UI at 1024×640 and 1280×800 with standard/largest text, dock/float transitions and keyboard navigation; VoiceOver needs manual validation. Measure 1/4-track Obsidian sessions with representative orchestral instruments at 48 kHz/256 frames, callback p99, underruns and peak memory. These steps are required before accepting musical usability and hardware performance.

## Developer notes

See [the architecture audit](obsidian-z0-audit.md). `ObsidianEngine.*` is portable; `StudioObsidian.*` owns Tracktion state/publication; `ObsidianEditor.cpp` owns Perform controls. `ObsidianFactory.json` contains original versioned recipes and provenance. Run `python3 tools/obsidian-fixtures.py` after recipe edits: it creates portable fixtures from the exact source parameter metadata rather than manually duplicating parameter defaults.

Run `tools/test-obsidian.sh` for ASan/UBSan graph/audio tests without JUCE. If the execution sandbox prevents LeakSanitizer tracing, `ASAN_OPTIONS=detect_leaks=0 tools/test-obsidian.sh` runs address/undefined checks only; record leak detection as unverified. The full CMake suite adds `StudioObsidianDSP` and `StudioObsidianIntegration` while preserving existing tests. The hosted integration test covers recipe parsing/render, native registration, preset round trip, disk project/automation restoration, Tracktion offline bounce repeatability and editor screenshots at both sizes/text settings. Screenshots are only produced when `STUDIO_OBSIDIAN_SCREENSHOTS` is set.

Schema: `format: studio.obsidian.preset`, envelope and patch `version: 1`, stable factory `preset.id`, `preset.name`, and `preset.patch.nodes`. Each node has positive unique `id`, `type`, stereo `inputs`, `enabled`, `gain`, `pan`, `cutoff`; source nodes contain `source` with one existing native layer and optional existing modulation/mapping data. Source patch receive channel and engine parameter validation are delegated to the established parser. Unknown future graph versions are rejected. Failed edits retain the last valid plan; invalid project restore reports an error and renders silence. Do not save Obsidian content as `.studiosynth`.
