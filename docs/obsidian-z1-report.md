# Studio Obsidian Z0–Z1 development report

## Delivery and acceptance status

Z0 audit and Z1 implementation are available for review in draft [PR #125](https://github.com/JonnyLost/Studio-Tracktion/pull/125). This is a functioning native audio implementation with original demonstration renders, not a UI mockup. **Z1 acceptance remains open until Intel macOS CI and physical MacBook/listening checks are verified.** No branch has been merged. No later milestone has been implemented.

Repository: `https://github.com/JonnyLost/Studio-Tracktion`. Branch: `feature/studio-obsidian-foundation-z1`. Base: `2313ee1fca1a7c731c4490ba738d4a85c3159e4e` (`integration/studio-0.2-complete-stage-instruments`). Final code revision: `a25c43201329494c3e331dded5d7d843581daf8d`; subsequent report/build-command documentation changes do not change that implementation. Use `git rev-parse HEAD` for the final documentation revision. PR #124 remains separate and unmerged; its head was rechecked as `448d85375d0836ae4c781028d279f4bc168a4bbf`.

## Implemented architecture and workflow

- Independent Tracktion plugin type `studioObsidian`; state property `studioObsidianState`; `.obsidian` files with envelope and graph version 1. Existing Synth/Sampler identities and file formats are untouched.
- Validated stereo DAG, four-source/twelve-node limit, source/filter/mixer/output modules, bounded native voice adapters and post-source routing. Rejects bad IDs, missing/duplicate edges, cycles, invalid values and disconnected modules.
- Immutable prepared plan/bank publication with audio-thread borrow/recheck and message/preparation-thread reclamation. No callback graph allocation, file IO, JSON parsing or locks. Continuous mixer/filter snapshots share voices and smooth over 10 ms. Source/topology replacements crossfade over 5 ms and start fresh voices.
- Reuses the existing six native DSP families through one `synth::Engine` per source. Existing parameter metadata, source schema parser, modulation routes and MIDI response remain the adapter contract.
- Native note/expression handling; preview queue and panic; sample-offset event subdivision; stop/reset/discontinuity policy. Noncontiguous transport clears state rather than pretending to reconstruct arbitrary earlier synthesis history.
- Factory and user preset loading/saving, Tracktion project state/undo, native browser insertion, docked/floating Perform editor, piano-roll audition, generic performance-panel Motion/Trim controls and offline error preflight.
- Perform: factory selection, user save/load, source gain/pan/enable, stereo low-pass cutoff, working Motion macro, audition, panic and keyboard. Shared Studio styling preserves theme distinctions; no future-system decorative controls.

## Original demonstration sounds

**Evolving Dialogue Bed:** analog plus wavetable, slow native envelope and wavetable movement. Restrained underscore intent, not a claim of an implemented long-form Evolution Engine or verified dialogue intelligibility.

**Organic Resonance:** bowed acoustic-inspired physical modeling plus soft FM support. No acoustic realism claim.

Both use four voices/source and procedural native synthesis without external audio. Two 12-second stereo 48 kHz/16-bit review WAVs were generated locally in `build/obsidian-review/`, with peaks 0.02483 and 0.04714 respectively. They are QA/demo artifacts, not an implemented in-app Capture feature. Musical listening approval remains outstanding.

## Executed local verification

| Check | Result |
|---|---|
| Exact factory fixture generation | Generated from embedded factory JSON and existing parameter metadata. |
| Obsidian optimized portable suite | Passed: graph rejection, both sources contributing, linear stereo sum, smooth mute, finite/audible/headroom checks, reset silence, voice budget/panic smoke coverage. |
| Rate/block matrix | Both demos at 44.1/48/96 kHz; 64/128/256/512/1024 frames. Exact sample equality across partitions and repeated fresh-instance runs under the same sample-timed MIDI sequence. |
| Obsidian ASan + UBSan | Passed with `ASAN_OPTIONS=detect_leaks=0`. LeakSanitizer initially failed because this environment uses tracing; leaks are unverified. No tests were weakened or deleted. |
| Original native DSP harnesses | All six passed with ASan/UBSan and leak detection disabled. Physical harness reports all eight models at six rates. |
| Existing portable regressions | Film cue sheet, picture sync, cue delivery, stems, Ostinato (68,526 checks), Stage/reverb, appearance (15 combinations), sampler playback, mapping and articulation passed. |
| Native source syntax | New plugin/editor/host test plus modified piano-roll/performance sources checked against pinned Tracktion/JUCE headers; passed after fixing editor interface and JUCE API mismatches. This is not a linked app build. |
| Full local app build | Not run: environment lacks CMake/JUCE system dependencies; helper unavailable and package install returned filesystem permission errors. |

Two initial manual regression invocations omitted JUCE/include or Stage implementation link inputs. They were corrected; successful portable results above refer to the corrected commands. FilmScoring's JUCE-backed suite remains part of full CI rather than the portable local run.

## CI and hosted checks

The main implementation at `699a3c9` built successfully on Linux and passed **53/53 CTest checks**, including both Obsidian tests and the existing Synth/Sampler/Stage/film regressions. Its eight UI captures cover 1024×640 and 1280×800, normal/largest text, and Deep Black/Graphite. Representative captures were inspected: readable controls and no overlapping panels at these sizes. This inspection also led to a factory-selector placeholder/edited-state refinement. The final code adds invalid-state preset-write protection and rejection of uncompiled runtime plans. Its own Linux build also passed **53/53 tests, zero skipped**, including the new protection check (46.17 seconds total CTest time).

Final-code workflows: [Linux — success](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/46216433447), [Intel macOS — in progress at handoff](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/46216433458). Final Linux artifact: [application, captures and JUnit report](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/46216433447/artifacts/15292710887). The macOS Swift seating job passed; the main application build was still running. No macOS application/test success is claimed.

Earlier source-revision workflows: [Linux](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/46215363157), [Intel macOS](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/46215363161). The earlier Linux workflow is successful; the earlier macOS workflow was superseded by the final safety-fix push. The final handoff is documentation/images only, marked `[skip ci]` to avoid cancelling the ongoing macOS source-revision run. Source tests were not skipped or weakened; their exact verified revision is recorded above. Superseded runs were cancelled by the existing workflow concurrency policy when new commits were pushed; cancellation is not a successful build.

The new hosted integration test is registered in CTest and the explicit macOS build list includes its separate DSP executable. It checks native registration, actual factory parsing/rendering, sample-offset note onset, concurrent valid/invalid graph publication while an audio consumer runs, factory/user preset round trips, project disk save/reopen and automation, repeated actual Tracktion offline WAV bounce, separate Studio Synth identity and editor construction. Screenshots are requested at 1024×640 / 1280×800, text 100% / 130%, Deep Black / Graphite. These checks are written and CI-scheduled; they are not claimed as locally executed.

## Informational performance

Optimized Linux container, 48 kHz/256 frames, two sources/three held notes, 600 blocks with first 101 excluded:

| Patch | Mean | p95 | p99 | Deadline misses |
|---|---:|---:|---:|---:|
| Evolving Dialogue Bed | 237.6 µs | 278.9 µs | 308.7 µs | 0 |
| Organic Resonance | 194.7 µs | 228.8 µs | 298.3 µs | 0 |

The callback budget is 5,333 µs. These short isolated DSP measurements exclude Studio, hardware IO and an orchestral session. They do not establish Intel MacBook performance, memory limits or long-session reliability. Fixed per-sample control updates prioritize block-partition reproducibility; optimize only after profiling preserves this behavior.

## Files

Created: `ObsidianEngine.h/.cpp`, `StudioObsidian.h/.cpp`, `ObsidianEditor.cpp`, `ObsidianFactory.json`, `tests/ObsidianEngineTests.cpp`, `tests/ObsidianFixtures.h`, `tests/ObsidianIntegrationTest.cpp`, `tools/obsidian-fixtures.py`, `tools/test-obsidian.sh`, `docs/obsidian-z0-audit.md`, `docs/obsidian.md`, this report and two review images under `docs/images/`.

Modified: `CMakeLists.txt`, `Studio.cpp`, `InstrumentBrowser.cpp`, `InstrumentWorkspace.cpp`, `InstrumentPerformance.cpp`, `PianoRoll.cpp`, `ComposerBounce.cpp`, `README.md`, `.github/workflows/intel-macos.yml`, `.github/workflows/linux.yml`. Existing native DSP, Synth/Sampler implementations and factory catalog were not modified.

## Decisions and remaining acceptance

Engineering decisions made within authorization: four initial sources; implicit stereo ports; first-order low-pass; whole polyphonic adapters; procedural-only assets; single Motion plus trim automation; JSON topology authoring; synchronized source modulation/picture systems deferred; shared native themes; graph replacements require note retriggering; seek resets state. Details and deviations are recorded in the [Z0 audit](obsidian-z0-audit.md).

Remaining: final-code Intel macOS linked build/hosted test confirmation; Intel MacBook live MIDI recording, wheel/breath/pressure/sustain/bend and panic; real saved-project reopen/bounce; coexistence with Synth, Sampler, ARIA and Stage; actual docked/floating large-text layout and VoiceOver/keyboard checks; preset listening, mono, chords/releases and dialogue mix evaluation; representative orchestral 1/4/8-track session CPU/p99/deadlines/memory; longer lifecycle/thread and leak validation. The editor provides control editing but no graphical graph-topology designer. External assets, eight sources and later roadmap systems are not implemented.

Build, test, launch and composer instructions: [Obsidian guide](obsidian.md), including exact Intel Xcode/CMake commands. Inside Studio: **Instruments → Synth → Obsidian / Studio Obsidian → Add as New Track**, then open its native instrument editor and choose a factory sound.

Recommended next step: close Z1 hardware/listening/build acceptance first. Only after explicit authorization, begin Z2 modulation/envelopes and musical macro mappings. Do not merge this draft or start Z2 automatically.

## Interface captures

Final-code Linux/JUCE captures; native MacBook windowing and accessibility remain manual acceptance.

![Deep Black, 1024×640, largest text](images/obsidian-z1-deep-black-1024-large-text.png)

![Graphite, 1280×800, largest text](images/obsidian-z1-graphite-1280-large-text.png)
