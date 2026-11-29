# Obsidian Z0 — repository audit

Audited 2026-11-29. Scope authorized: Z0 and Z1 only. No merge authorized.

## Authority and baseline

Read the complete design at `7d9e5d70047bade0458a85be1b714fc4a49a11e4:docs/obsidian-master-design.md` before implementation. The user's master handoff controls scope where milestone numbering differs from that brief.

Verified GitHub integration head and local clone: `integration/studio-0.2-complete-stage-instruments`, `2313ee1fca1a7c731c4490ba738d4a85c3159e4e`. This is the proposed integrated Stage/instrument baseline. No workflow runs were returned for that exact SHA; do not infer a green baseline build. Existing workflows remain the regression authority.

PR #124 is open, draft, unmerged; head `448d85375d0836ae4c781028d279f4bc168a4bbf`, same integration base. The GitHub API reports successful Intel macOS and Linux runs on that head (46195603914 / 46195603910). Its own description still records listening/compiled acceptance as pending. Green workflows do not certify sound quality. Its 76-preset expansion is intentionally excluded from this feature branch; the 201 original Studio Synth sounds remain separate.

Feature branch: `feature/studio-obsidian-foundation-z1`; draft PR #125. No unrelated merge, integration-branch write, or main-branch write.

## Reuse map

| Existing implementation | Finding and Z1 decision |
|---|---|
| `SynthDSP/src/StudioAnalogDSP.cpp` | Native polyphonic oscillators/envelopes and prepared internal routing; reuse through `synth::Engine`. |
| `StudioFMDSP.cpp` | Four operators, native MIDI and expression; source adapter. |
| `StudioWavetableDSP.cpp` | Native prepared tables and timbral motion; source adapter. |
| `StudioAdditiveDSP.cpp` | Native partial bank and motion; source adapter. |
| `StudioGranularDSP.cpp`, `StudioSharedPCM.cpp` | Procedural source adapter supported. External PCM requires future Obsidian asset ownership/relink workflow; Z1 rejects file-backed sources. |
| `StudioPhysicalDSP.cpp` | Eight existing excitation families: pluck, struck string, bow, reed, lip/brass, mallet, bell, membrane. Reuse whole polyphonic engine. No acoustic calibration or new physical models in Z1. |
| `SynthEngine.h/.cpp` | Four-layer coordinator, eight voices per layer, 24 modulation routes, 32 MIDI mappings, two global LFOs, envelope, wheel and macro. One layer per Obsidian source; existing synth implementation unchanged. Each source gets independent engine state. |
| `StudioSynth.cpp` | Reuse strict native source patch parser and metadata; independent Obsidian envelope, file extension, state property and plugin identity. Publication uses the existing single-reader hazard-pointer pattern, with retired owners reclaimed on preparation/message thread. |
| `StudioSampler.*`, `SamplerEngine.*` | Separate native plugin with asset/streaming lifecycle. Preserved, not embedded or duplicated. Sampler capture is later work. |
| `OstinatoCore.h` | MIDI note generator with tick-based pattern scheduling. Preserved. No Pulse Engine is implied by native source LFOs. |
| `SpatialStage.*`, `SpatialReverb.*`, `SpatialRouting.*` | Stage source/room graph, up to six microphones. Obsidian enters the ordinary native instrument/mixer path; no duplicated internal Stage or reverb. |
| `FilmScoringCore.h`, `FilmPictureSync.h` | Rational rates, frame anchors, drop-frame conversion, tempo mapping. Suitable for later explicit picture integration, not implemented in Z1. |
| `InstrumentBrowser.*`, `InstrumentWorkspace.*`, `PianoRoll.cpp` | Extend browser selection, native editor docking/floating and piano-roll audition explicitly. Generic Tracktion instrument routing supplies recorded/live MIDI. |
| `ComposerBounce.cpp` | Add Obsidian state-error preflight; native Tracktion offline path remains in use. |

## Architecture boundary

The graph is stereo **post-source** routing: source, first-order stereo low-pass, summing mixer and output. It is not per-voice modular routing or cross-engine audio-rate modulation. Four source slots, twelve nodes, four voices/source in factory patches; engine supports up to eight voices/source. Eight sources are deferred until hardware profiling. All connections use implicit stereo ports; missing IDs, duplicate IDs/edges, cycles, disconnected modules, illegal input counts, unknown kinds and invalid values are rejected before publication.

Continuous node gain/pan/enable/cutoff changes share prepared DSP and smooth on the audio thread. Topology/source changes prepare independent runtime state and crossfade over 5 ms; held notes must be retriggered after replacement. Reset/stop clears voices and filter tails. Existing engine MIDI supplies velocity, sustain, pitch bend, CC1, pressure, and physical CC2/CC11; nonphysical CC11 follows the existing Omni/channel policy. Z1 preview uses channel 1.

No graph allocation/destruction, mutex acquisition, file IO or JSON work occurs in render. The published bank owns immutable plan data and shared prepared mutable DSP. One audio consumer per plugin instance is required, as in Studio Synth. Message/preparation operations serialize with a mutex; seq-cst publication/borrow/recheck protects reclamation. Retired snapshots and transition runtimes are released off the audio thread. Rapid writers are bounded to the current bank and the single hazard-held retired bank. Short transition ownership adds at most one previous source runtime per bank.

A one-sample source render/control quantum preserves output independently of callback partitions. This is conservative for timing, but increases CPU cost; measure on Intel before claiming efficiency. Preparation may allocate and build tables and is synchronous. Z1 has no latency-producing nodes or imported assets.

## Persistence and automation

Plugin type `studioObsidian`, ValueTree property `studioObsidianState`, format `studio.obsidian.preset`, envelope/graph version 1, extension `.obsidian`. Embedded source patches use the existing versioned native source schema as an explicit adapter contract; `.studiosynth` is never silently converted. User presets use temporary-file replacement; project ValueTree writes participate in Tracktion undo. Failed preset/graph edits leave the last valid sound intact. Invalid restored project data reports an error and silences Obsidian.

Tracktion automation identities: `obsidianTrim` and `obsidianMacroOffset`. Motion changes the native macro routes in each source; it is not an Evolution/Pulse system. Six advanced musical macros are deferred to authorized milestones rather than shown as nonworking controls. Source modulation is the existing bounded parameter architecture; new envelopes/matrix editing and host tempo-synchronized source modulation are outside Z1. Source sync must not be advertised as picture synchronization.

## Build / risks / acceptance

Dependencies: pinned Tracktion `c6293127cdc0a8488aea2ae0907f4709ee89c228`, its JUCE submodule `7ff644f65d7daa1428c34b9738ebb5c449dc9172`; C++20, CMake 3.22+, macOS Xcode and Swift for seating. Existing CMake test suite includes synth/sampler hosted integration, portable DSP originals, composer/bounce, Ostinato, film and Stage regressions. Existing GitHub Intel macOS/Linux workflows target PRs into this integration branch and are automatically invoked by #125.

Local Linux compiler and sanitizers are available. The initial environment lacked CMake and JUCE system development dependencies; package installation failed with filesystem permission errors. Pinned headers are available for native source syntax checks, but those are not a linked application build. CI supplies complete builds and hosted tests. See the development report for actual executed results, CI status and hardware requirements.

Principal risks: source wrapper limitations; one-sample CPU overhead; synchronous graph preparation; finite native voice/command queues; no asset import; no graphical topology authoring; topology replacement retrigger policy; sound balance not listening-approved; text/keyboard/VoiceOver acceptance on physical macOS still required. Do not infer musical quality, dialogue intelligibility or acoustic realism from automated renders.

## Deliberate Z1 deviations from the target design

- Fixed per-sample adapter control updates give exact host-block partition reproducibility in the portable matrix, at greater CPU cost than the original 256-frame coordinator update. No alteration to Studio Synth's update rate. Profile this before extending sources/modulation.
- Initial graph filters are first-order low-pass processors rather than a full filter library. Original engine voice filters remain inside sources.
- A single working Motion control and trim automation are exposed. Source gain/pan/enable and cutoff are project/preset-backed controls; six musical macros, source-parameter automation lanes and MIDI-learn authoring require later work.
- Preparation is synchronous off the audio callback; UI responsiveness under rapid, expensive source replacements is unmeasured. Retired plans are safely reclaimed off audio, but no hard upper bound on queued preparation requests is needed because preparation serializes rather than queues.
- No arbitrary graph drag editor or external audio sources in Z1. JSON graph authoring is supported and validated. Factory audio is original procedural synthesis.
- No subjective musical, dialogue or acoustic acceptance has been inferred from tests.

Transport policy: Obsidian detects noncontiguous playing/rendering blocks (more than 1.5 samples from the expected next position), clears previous voices/tails and restarts deterministic modulation. It does not chase arbitrary pre-seek sustained notes; host note chasing/retriggering is required. The hosted integration test exercises sample-offset note onset and a real audio consumer concurrently with valid/invalid graph publication. These are tests to execute in linked CI, not evidence of a local hosted run.
