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
Global appearance metrics and Studio colors are used. Perform, Advanced and
MIDI-route captures were generated at both requested sizes and both text scales;
representative largest-text captures were inspected. Full-application layout and
physical MacBook usability remain acceptance gates.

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
return explicit plugin errors. A Linux/glibc interposer exercised MIDI/render paths with effects enabled,
voice exhaustion, presets and all CC numbers across 15 rate/buffer combinations
for both generated formats and TimGM. With the declared OpenMP-disabled build,
it recorded zero allocations and non-null frees. See the
[probe and scope](../tools/soundfont/rt-allocation-probe.md). This does not certify
every application callback, allocator API or library lock. Malformed banks are handed to the pinned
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
film export use explicit blocking preparation outside audio rendering. Hosted-device changes at 44.1/48/96 kHz were exercised in the native integration
test; physical-device changes and other renderer entry points remain acceptance
checks.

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
- An installed real bank, TimGM6mb (Debian package, GPL-2), was checked without
  committing the bank or its rendered audio. All 136 presets rendered finite,
  non-silent output in the standalone probe; its 5,969,788-byte bank loaded in
  85.8 ms in that run. The production C++ backend also loaded the bank through
  its memory/identity guards and rendered preset 0:0 at 48 kHz (finite output,
  peak 0.0373443). See [provenance and scope](soundfont-s1/timgm-compatibility.json)
  and [full probe](soundfont-s1/timgm-standalone-probe.json). This is an automated
  compatibility check, not subjective audition or physical-device acceptance.
- Portable C++ engine tests passed: enumeration, exact preset lookup/rejection,
  stereo difference, sustain release, expression attenuation, panic, repeated
  preset changes, exclusive-group release, preserved-mtime cache replacement rejection, SF3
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
  1/4/8/16/32 instances. Shared Linux worker, OpenMP disabled.
  2 nominal deadline overruns, worst block 22.0305 ms, process high-water RSS
  57,984 KiB. RSS is cumulative process high-water, not per-case instrument RAM.
  These replace preliminary measurements from an inherited OpenMP-enabled local
  build. No inference about Intel MacBook deadlines is justified.
- A standalone CLI fast-render comparison of the original three-note chord
  found a 64-frame leading delay in the MIDI-file reference. After alignment,
  the first 20,000 frames differed by RMS `1.75549e-5` (PCM16 reference versus
  wrapper float output), consistent with PCM16 quantization and no additional
  gain attenuation. See [comparison](soundfont-s1/reference-comparison.json),
  `tools/soundfont/reference.cpp` and the original reference MIDI fixture.
- [Original demonstration](soundfont-s1/original-standalone-demo.wav): four seconds,
  mono, linked stereo, velocity-layer and percussion presets. Standalone engine
  render, not evidence of Studio export or subjective audition.

Linux application integration passed: native registration/discovery, direct
callback audio and sub-block MIDI offset, transport-stop voice termination,
preset undo/redo, SF3 native callback playback, state-copy and Studio command
track duplication, copied-project reopen, save and reopen, exact-identity moved/
renamed-bank relink, rejection of mismatched relink, latest-request preset switching, failed-load preservation, actual hosted
device changes at 44.1/48/96 kHz, Stage/Room Return wet output and a non-silent
native offline WAV. Additional checks passed for concurrent render/load handoffs,
controller reapplication after engine replacement, controller settings on reopen,
strict rejection of corrupt numeric project state, dock/float/redock, saved
editor view and recall of all three Advanced generator controls. Pending Advanced
edits retain their displayed values until preparation finishes. Device-change
tests pump both callbacks and the message loop until the prepared rate matches;
macOS may defer graph initialization to the first callback. Sampler test-only
modal checks wait for actual dismissal instead of assuming a 20 ms delay. Engines use unique lifetime tokens so allocator address reuse cannot
skip controller reapplication. See [native log](soundfont-s1/linux-native/integration.log)
and [Studio-rendered audio](soundfont-s1/linux-native/SoundFont%20Native%20Bounce.wav).

The full built Linux suite passed **53/53 tests** in 40.62 seconds, including
Sampler, Synth integration, importers, MIDI, bounce, transport, spatial routing,
acoustic checks, film workspaces, instrument docking/workspace and unified Stage.
See [full log](soundfont-s1/linux-full-ctest.log) and [JUnit](soundfont-s1/linux-full-ctest.xml).
This does not certify physical audio recording or macOS Audio Unit/ARIA playback.

Twenty-four Linux native editor captures cover Deep Black and graphite, 100%/130% text
and 1024×640/1280×800 component sizes across Perform, Advanced and MIDI routes.
Representative largest-text Deep Black Perform/Advanced and graphite MIDI-route
captures were inspected visually. See [captures](soundfont-s1/linux-native/), particularly
[Deep Black, largest text](soundfont-s1/linux-native/soundfont-7-130-1024.png).
These are native editor captures, not proof of every full-application dock layout.

The [native application benchmark](soundfont-s1/linux-application-bench.csv)
covers the same 75 rate/buffer/instance combinations, with 32 warmup and 256 timed
hosted-device `processBlock` calls per case, eight held stereo notes per instance.
It reached 512 active voices and measured 45 nominal deadline overruns in 19,200
timed blocks, a 35.9741 ms worst block, and 141,608 KiB cumulative process
high-water RSS. These are synchronous virtual-host callbacks on a shared two-core
Linux quota, not physical-device scheduling or Intel MacBook acceptance.
The phase-aligned 32-track sum peaked at 5.67547 full scale; no limiter or
normalization hides the need for mix headroom. See [measurement context](soundfont-s1/linux-application-benchmark.json).

To reproduce native measurements after building Studio:

```sh
STUDIO_SOUNDFONT_BENCHMARK="$PWD/soundfont-application-bench.csv" \
  build-s1/Studio_artefacts/Release/Studio.app/Contents/MacOS/Studio --studio-test-soundfont
```

On Linux use `build-s1/Studio_artefacts/Release/Studio` under a display or `xvfb-run`.

CI results must be recorded separately after execution. Native macOS screenshots, Intel application verification,
physical MacBook audition and long-duration stability are not available from this
Linux environment. CI configuration is not a passing CI result.

## Compatibility matrix

| Capability | Engine implementation / evidence | Acceptance remaining |
|---|---|---|
| SF2 / SF3 | Pinned loader; generated banks and all 136 installed TimGM SF2 presets render | Additional real-library audition |
| Mono / stereo links | Original mono/linked fixtures render; channels differ | Reference phase/pan comparison |
| Banks / presets / percussion | 8 presets, bank 1 and bank 128; exact selection tests | UI/recorded bank-event test |
| Velocity / key zones / loops | FluidSynth native programming; fixtures contain velocity zones and loops | Additional velocity/key boundaries |
| Envelopes / filters / modulators | FluidSynth native generators, default modulators; fixtures | Additional envelope/filter comparisons |
| Exclusive groups | Fixture and engine support | Reference choke fade comparison |
| Controllers / pressure / RPN / NRPN | Public FluidSynth MIDI API, expression/sustain asserted | Full behavioral matrix |
| Voice stealing | Fixed polyphony; exhaustion exercised | Allocation/logging and stealing quality |
| Missing/corrupt bank | Invalid fixture, failed replacement, project reopen/undo, moved/renamed-bank relink and strict numeric-state rejection | Real-library recovery acceptance |
| Stage / Rooms / export | Native host graph, wet Room Return, master output and non-silent offline WAV passed | Physical microphone/room configurations |

Additional engine assertions now verify key-zone rejection, real velocity-layer
frequency changes, pitch-bend frequency response, custom CC2 attenuation and
exclusive-group choke completion after the FluidSynth release fade.

## Remaining production gates

Finish macOS bundling/Intel CI, full-application dock/floating layout acceptance
and physical-device real-library audition.
Linux automated checks cover undo/redo, offsets, missing replacements, state
copy/reopen, actual track duplication, renamed-bank relink, sample-rate changes,
routing and clean test shutdown. Add behavioral assertions for every required fixture feature, compare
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
shared playback dependencies with drivers and OpenMP disabled. An explicit
configuration check rejects OpenMP: an inherited local OpenMP-enabled build
freed runtime memory once per mix call despite one synthesis CPU being selected. It requires build-time GLib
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
mkdir -p build-s1/Studio_artefacts/Release/Studio.app/Contents/Resources/Licenses
cp cmake/FluidSynth-LICENSE.txt build-s1/Studio_artefacts/Release/Studio.app/Contents/Resources/Licenses/
codesign --force --deep --sign - build-s1/Studio_artefacts/Release/Studio.app
tools/verify-intel-studio.sh build-s1/Studio_artefacts/Release/Studio.app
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
