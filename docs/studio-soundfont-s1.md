# Studio SoundFont S1 development report

Status: development branch; acceptance is incomplete. Do not merge or distribute
this build as an accepted production release. No Obsidian branch was merged.

## Starting point and architecture audit

S0 commit: `7229fa96a5ff47514463daa6efdbc5285d082e69`. Its integrated application
baseline is `2313ee1fca1a7c731c4490ba738d4a85c3159e4e`, also the inspected remote
`integration/studio-0.2-complete-stage-instruments` head. Tracktion is pinned to
`c6293127cdc0a8488aea2ae0907f4709ee89c228`, JUCE submodule to
`7ff644f65d7daa1428c34b9738ebb5c449dc9172`.

Read S0, the ctypes probe and sound-bank conversion documentation first.
Inspected native Synth and Sampler registration, preparation/publication,
ValueTree persistence and render paths; InstrumentBrowser catalog/dispatch,
InstrumentLibrary import/conversion, InstrumentWorkspace editor ownership,
AtelierInspectorPanel discovery, StudioMixing instrument/meter/routing,
StudioResources attribution, ComposerBounce snapshot/export and FilmCueRender.
SpatialRouting excludes synths from its effect classification and continues to
route the normal stereo track chain. No Stage DSP changes are required or made.
Existing SF2/SF3/DLS extraction remains a separate sampler feature. Direct DLS
playback is not added. Obsidian is absent from this baseline; future merges may
conflict in factory registration, browser entries, workspace recognition and
CMake source lists. Do not merge Obsidian to resolve these conflicts.

## Implementation

`SoundFontEngine` owns a FluidSynth synth, with no audio or MIDI driver. One part
per instance accepts channel voice messages from all input channels and maps them
to one engine channel. Exact bank/program lookup prevents fallback to another
preset. Channel type changes for bank 128 percussion. Bank Select follows MMA
`MSB * 128 + LSB`; UI numbers are zero based. Default gain is FluidSynth's 0.2,
CC7=100, CC11=127, pan=64. No extra output attenuation, dynamics processor or
normalizer is added. Reverb and chorus are off by default. CC91/93 are sends and
only sound when their corresponding internal effects are enabled.

Native factory type: `studioSoundFont`. Controls use stable Tracktion automation
IDs `sfVolume`, `sfPan`, `sfExpression`, `sfModulation`, `sfReverbSend`,
`sfChorusSend`. Standard controller traffic goes to FluidSynth, including RPN,
NRPN, pedals, pressure, pitch bend and reset commands. Advanced MIDI routes add a configurable CC source for each performance target
(0 disables the extra route). These retain original bank CC/modulator traffic;
logical UI/automation controls bypass additional source routing. Controller
assignments are saved with the instrument. Advanced settings include voice limit,
engine gain, interpolation, bend range and additive envelope/filter generator
offsets; zero offsets preserve the bank. These advanced edits prepare a new
engine and terminate the previous part's notes when adopted.

The Perform editor provides open/relink, preset search, explicit load and double
click, previous/next, controller sliders, keyboard, numeric peak/voice readout.
It implements NativeInstrumentEditor for existing docking and floating behavior.
Global appearance metrics and Studio colors are used. Layout screenshots and
largest-text usability remain acceptance gates, not inferred from code.
Advanced slider labeling needs visual review.

Recent banks persist as a small catalog at the platform application-data
`Studio/SoundFontRecent.xml` (16 banks, no folder scanning). Presets enter the
existing Instrument Browser, search and favorites machinery. Identity keys use
file fingerprint, bank and program, not names. Fingerprints use FNV-1a over the
whole bank, twice around loading; they identify accidental changes, not hostile
collision resistance. SoundFont audio is never embedded in the project.

Projects retain the file path, fingerprint, exact preset, advanced settings and
six automatable controls. Workspace session infrastructure retains editor view
and geometry. Relink requires the original fingerprint and retains bank/program;
Open explicitly accepts a different bank and starts at its first catalog preset.
Missing or changed banks on restore yield silence with an error; failed user
replacement keeps the working bank. Undo restores the serialized native state.
MIDI Program Change updates the sounding preset indicator; saved base selection
remains the user selection, as with ordinary playback automation.

Composer and film exports explicitly prepare their snapshot's SoundFont engines
before graph rendering; preparation errors abort export. Host event timestamps
split rendering within blocks. FluidSynth internally renders in 64-frame quanta:
this is not a claim of sample-accurate synthesis. Measure the resulting latency
and event boundaries before acceptance.

## Real-time safety assessment

One dedicated loader per instance serializes requests; a single pending request
and single completed result bound the load queue. Serial numbers discard stale
results. Filesystem access, hashing, enumeration, engine construction, bank
loading and destruction occur outside applyToBuffer. A sequence-consistent hazard
pointer protects the borrowed engine; retired engines are reclaimed on the message
thread. The callback uses fixed 512-frame stereo scratch, a bounded 256-event
preview queue and at most 4096 host MIDI events per block. It takes no application
mutex and does no application file I/O or buffer allocation.

This is not a completed hard real-time certification. Studio configures its owned FluidSynth backend's process-global log sinks to
null once during native registration, before playback; this bypasses formatting
and stdio even on voice-exhaustion paths. Load/initialization failures still
return explicit plugin errors. Library internal allocation/locking under every
MIDI message has not yet been instrumented. Malformed banks are handed to the pinned
parser, not sandboxed. File size is capped at 1 GiB. Non-RT RIFF/sample-header and Ogg-page inspection
bounds a conservative stored-plus-decoded sample budget to 512 MiB before
FluidSynth parses/allocates the bank. SF3 chained streams, invalid page bounds,
missing end pages and unbounded granules are rejected. Ordinary mono Vorbis
streams and linked stereo pairs are supported. Each synth owns its preset/voice state. The pinned default loader internally
shares resident PCM through FluidSynth’s process-wide, reference-counted sample
cache (filename, modification time and sample-layout key). S1 uses this supported
default mechanism without sharing font/synth pointers. A non-RT identity lease
rejects changed contents at a live path when its second-resolution modification
time is unchanged, to prevent stale cached PCM from being accepted as a different
bank. Normal edits with a new timestamp receive a separate native cache entry.
No disk streaming is claimed. Frequent
preset changes currently rebuild/reload a whole engine. This increases switching
latency and peak memory. Worker cancellation only skips superseded queued work;
a bank already loading finishes before the latest request begins. Shutdown joins
the loader and may wait for an in-progress parse.

Sample-rate changes silence an incompatible instance while a non-RT replacement
is prepared. The message timer schedules this replacement. Offline Composer and
film export use explicit blocking preparation outside audio rendering. Device
change and other renderer entry points require application tests.

Diagnostics distinguish measured voice counts and numeric output peaks from
a conservative resident-memory budget estimate: complete file bytes plus
decoded Vorbis frames, 32 KiB per configured voice and 1 MiB engine allowance.
This is not measured RAM or an allocator-exact measurement. Shared PCM can be
charged to several instances, and encoded Vorbis data is deliberately counted
conservatively alongside decoded data. The Resource Inspector and editor label
the estimate; process footprint remains a separate measured value.

## Executed evidence

- FluidSynth 2.4.4 built from commit
  `8a76c4f8c1cfa1476bbb3106dbfae5a6fc047fff` on Linux, with libsndfile/Vorbis.
- S0 probe independently reproduced against original generated SF2 and SF3;
  all 8 presets in each bank produced finite non-silent audio. See
  [SF2 results](soundfont-s1/probe-sf2.json) and [SF3 results](soundfont-s1/probe-sf3.json).
  The user's original S0 bank was not present and was not reproduced.
- Portable C++ engine tests passed: enumeration, exact preset lookup/rejection,
  stereo difference, sustain release, expression attenuation, panic, repeated
  preset changes exclusive-group release, preserved-mtime cache replacement rejection, SF3
  decoded-budget rejection, and 32-voice bound at 44.1/48/96 kHz with 64/128/256/512/1024 frames.
- ASan/UBSan wrapper tests passed with `ASAN_OPTIONS=detect_leaks=0`.
  FluidSynth itself was a Release dependency, not sanitizer-instrumented.
  LeakSanitizer failed because this environment traces processes; it did not pass.
- 38 existing non-application CTest tests passed, including acoustic/spatial DSP,
  sampler, importers, synth DSP, MIDI and film core checks. See
  [CTest log](soundfont-s1/portable-ctest.log) and [JUnit XML](soundfont-s1/portable-ctest.xml).
- 22 separately compiled existing portable tests passed. One initial compile
  omitted the repository include path; correcting that invocation passed.
  See [portable results](soundfont-s1/portable-regressions.txt).
- [Benchmark CSV](soundfont-s1/linux-engine-bench.csv): 75 combinations,
  256 timed blocks each after warmup, 8 held stereo notes per instance,
  1/4/8/16/32 instances. Shared Linux worker, with competing build activity.
  156 nominal deadline overruns, worst block 56.6563 ms, process high-water RSS
  59,156 KiB. RSS is cumulative process high-water, not per-case instrument RAM.
  No inference about Intel MacBook deadlines is justified.
- A standalone CLI fast-render comparison of the original three-note chord
  found a 64-frame leading delay in the MIDI-file reference. After alignment,
  the first 20,000 frames differed by RMS `1.75549e-5` (PCM16 reference versus
  wrapper float output), consistent with PCM16 quantization and no additional
  gain attenuation. See [comparison](soundfont-s1/reference-comparison.json),
  `tools/soundfont/reference.cpp` and the original reference MIDI fixture.
- [Original demonstration](soundfont-s1/original-standalone-demo.wav): four seconds,
  mono, linked stereo, velocity-layer and percussion presets. Standalone engine
  render, not evidence of Studio export or subjective audition.

Application integration, complete CTest results and CI results must be recorded
separately after execution. Native macOS screenshots, Intel application verification,
physical MacBook audition and long-duration stability are not available from this
Linux environment. CI configuration is not a passing CI result.

## Compatibility matrix

| Capability | Engine implementation / evidence | Acceptance remaining |
|---|---|---|
| SF2 / SF3 | Pinned loader, generated fixtures render | Real-library compatibility |
| Mono / stereo links | Original mono/linked fixtures render; channels differ | Reference phase/pan comparison |
| Banks / presets / percussion | 8 presets, bank 1 and bank 128; exact selection tests | UI/recorded bank-event test |
| Velocity / key zones / loops | FluidSynth native programming; fixtures contain velocity zones and loops | Additional velocity/key boundaries |
| Envelopes / filters / modulators | FluidSynth native generators, default modulators; fixtures | Additional envelope/filter comparisons |
| Exclusive groups | Fixture and engine support | Reference choke fade comparison |
| Controllers / pressure / RPN / NRPN | Public FluidSynth MIDI API, expression/sustain asserted | Full behavioral matrix |
| Voice stealing | Fixed polyphony; exhaustion exercised | Allocation/logging and stealing quality |
| Missing/corrupt bank | Exception path and invalid fixture | Relink/undo/reopen application scenarios |
| Stage / Rooms / export | Standard stereo track chain, explicit export prepare | End-to-end routing and render tests |

Additional engine assertions now verify key-zone rejection, real velocity-layer
frequency changes, pitch-bend frequency response, custom CC2 attenuation and
exclusive-group choke completion after the FluidSynth release fade.

## Remaining production gates

Complete and execute the application integration suite, full existing regression
suite, macOS bundling/Intel CI, largest-text layout captures in both themes,
project and track duplication, undo/redo, moved/missing/corrupt libraries, MIDI
offset comparison, simultaneous engine handoffs, sample-rate changes and clean
shutdown. Add behavioral assertions for every required fixture feature, compare
estimates with footprint measurements on real banks, instrument callback
allocation/locking, reduce preset-switch latency and audition real libraries. No S2–S5 work is authorized by this implementation.

## Dependency, licensing and packaging

Studio remains GPL-3.0-or-later. FluidSynth is LGPL-2.1-or-later; its license is
at [cmake/FluidSynth-LICENSE.txt](../cmake/FluidSynth-LICENSE.txt). Retain copyright
notices and provide exact corresponding source/build modifications with released
binaries. Use a replaceable shared library. Review and include the runtime
closure's notices too (GLib, libsndfile, Vorbis, Ogg and any transitive dependencies).
The generated test banks/audio are CC0, contain no commercial recordings, and can
be regenerated from `tools/soundfont/fixtures.py`.

`tools/soundfont/build-dependency.sh` fetches the exact reviewed commit and builds
shared playback dependencies with drivers disabled. It requires build-time GLib
and libsndfile with Vorbis; SF3 tests must pass before packaging. On macOS run
`cmake/BundleSoundFont.cmake` on the unsigned finished application, include all
licenses and source offer, then sign and verify the bundle. A build-machine
Homebrew dependency must never remain a runtime requirement. Bundling is
configured but self-contained deployment has not yet been verified on macOS.

## Copy-and-paste Intel macOS build commands (not executed here)

Run in a native x86_64 Terminal on an Intel Mac with Xcode command-line tools:

```sh
brew install cmake ninja pkg-config glib libsndfile
git clone --branch feature/studio-soundfont-player-s1 https://github.com/JonnyLost/Studio-Tracktion.git
cd Studio-Tracktion
git init ../tracktion-engine-s1
git -C ../tracktion-engine-s1 fetch --depth 1 https://github.com/Tracktion/tracktion_engine.git c6293127cdc0a8488aea2ae0907f4709ee89c228
git -C ../tracktion-engine-s1 checkout --detach FETCH_HEAD
git -C ../tracktion-engine-s1 -c url.https://github.com/.insteadOf=git@github.com: submodule update --init --depth 1
tools/soundfont/build-dependency.sh "$PWD/../soundfont-dependency" -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
cmake -S . -B build-s1 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DTRACKTION_ROOT="$PWD/../tracktion-engine-s1" -DCMAKE_PREFIX_PATH="$PWD/../soundfont-dependency/install"
cmake --build build-s1 --parallel 3
ctest --test-dir build-s1 --output-on-failure
cmake -DSTUDIO_APP="$PWD/build-s1/Studio_artefacts/Release/Studio.app" -DSOUNDFONT_LIBRARY_DIRS="$PWD/../soundfont-dependency/install/lib" -P cmake/BundleSoundFont.cmake
codesign --force --deep --sign - build-s1/Studio_artefacts/Release/Studio.app
open build-s1/Studio_artefacts/Release/Studio.app
```

Apple Silicon: use a native arm64 toolchain and dependencies and replace both
architecture arguments with `arm64`. Do not mix Homebrew architectures.

Portable engine-only verification, with the pinned shared dependency installed:

```sh
cmake -S . -B build-engine -DSTUDIO_SOUNDFONT_ENGINE_ONLY=ON -DCMAKE_PREFIX_PATH=/absolute/path/to/soundfont-dependency/install
cmake --build build-engine --parallel 3
ctest --test-dir build-engine --output-on-failure
build-engine/StudioSoundFontBench tests/fixtures/soundfont/original.sf2 > soundfont-bench.csv
```

## Manual checklist

1. Add Studio SoundFont from Instrument Browser. Open `original.sf2`, then SF3.
   Load every preset by double click and by Load. Compare active name and sound.
2. Search names/bank/program, use previous/next, favorite two equal-name presets
   from different banks. Load on existing SoundFont track and as a new track.
3. Play keyboard and MIDI clips with velocity, pitch bend, pressure, CC1/2/7/10/11,
   sustain/sostenuto/soft pedals and program/bank changes. Stop, panic and restart.
4. Try internal effects intentionally; ensure default instances are dry. Check
   gain on chords, quiet notes, percussion, release tails and several tracks.
5. Save/reopen, undo/redo preset changes, duplicate track/project, move a bank,
   relink it, then try a different/corrupt file. Confirm no silent substitutions.
6. Move the instrument on Stage; verify pan, mute/solo, Spatial, Rooms, microphone
   settings, mixer effects, master and exported audio.
7. Change sample rate/buffer, switch presets rapidly and close during loading.
   Measure deadlines, CPU/RAM and leaks on the target Intel MacBook.
8. At 1024×640 and 1280×800, test Deep Black and graphite with largest text.
   Dock/float and confirm arrangement, mixer and lower tools stay usable.
9. Copy the packaged application to a Mac without Homebrew and repeat playback,
   save/reopen/export and shutdown. Check dependency paths with `otool -L`.
