# Audio Editor development handoff — December 11, 2026

Branch: `feature/studio-native-audio-editor`. No Unified merge or other departmental branch changes. Verified starting SHA: `33daa1e5e5a2039de68c643698b84e759ae1a3ef`. The accepted AE1 recovery point `242b89e9cb1a97592aec8a475776de881c92f99a` and U2.4.1 baseline remain ancestors.

All six supplied recovery commits were verified as ancestors. The exact downloaded commit used for the owner's 12-pass AE1 physical test remains unknown. That acceptance does not constitute physical acceptance of these new builds or the newer AE2/AE3 features.

## Recovery commits and build evidence

- `ae3257f0027ef627f7886fcef7348fad03f1faa3`: pinned shared libsndfile 1.2.2 for macOS FluidSynth, explicit dependency discovery and bundle resolution, MPEG exclusion confined to SoundFont decoding, Xiph feature checks, redistribution notices. Homebrew upgrade suppression and macOS 14 verifier preserved.
- `1439657bf7b523af59c7a04019606f5c42c104fe`: source sample peak/RMS/headroom analysis, cached-detail zero-crossing snapping, independent fade-in/out curves, regression fixtures, embedded codec notices and corresponding libsndfile source archive. Full local Release compilation and seven relevant suites passed.
- `9f8c5d7827b5d3a9485412b6b202c094e45f6a19`: corrected GLib/Homebrew resolved-SPDX notice discovery, preserving missing-notice rejection. Added a portable CMake notice-layout regression that passes locally and runs before Intel compilation.
- `40f71912f53b3b80bd959d9378fdaf7bb3b34ab1`: loader-relative installed FluidSynth RPATH for the pinned sibling libsndfile, with an early standalone SF2/SF3 smoke gate before full Intel compilation. Linux `$ORIGIN` equivalent passed without library-path overrides; loader tracing confirmed the pinned runtime.

Recovery Linux run: https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48702382218 — **PASS**, 63/63 tests, 91.70 s test runtime. Recovery Intel run: https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48702382196 — application compilation passed with pinned libsndfile 1.2.2, then the newly added notice collector rejected GLib's resolved SPDX filename. Deployment verification, application regression and packaging did not run. The corrected collector handles the observed upstream COPYING symlink/Homebrew target-basename behavior and still rejects missing notices.

Run 48705885136 at `9f8c5d7` compiled/bundled the application, passed the unchanged macOS 14 compatibility/signature verifier, and passed 64/65 regressions, including bundled SoundFont integration and the expanded native-project tests. The sole failure was unbundled StudioSoundFont: dyld could not resolve `@rpath/libsndfile.1.dylib` because installed FluidSynth had no LC_RPATH. No application archive was published. Every one of the 11 bundled dylibs was x86_64 with macOS 14.0 minimum: FluidSynth, libsndfile, PCRE2, GLib, gthread, gettext/libintl, FLAC, Ogg, Vorbis, Vorbisenc and Opus. Neither mpg123 nor LAME remained in that closure. Linux at the same SHA passed all 63 regressions in 91.98 s.

Verified application source SHA: `40f71912f53b3b80bd959d9378fdaf7bb3b34ab1`. Intel: https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48708673913 — **PASS**, all 65 application regressions in 212.49 s, plus the early standalone SF2/SF3 smoke gate, PCRE2 checks, compilation, bundling, compatibility/signature verification, archived Launch Services launch, Release artifact publication and remaining benchmarks. Linux: https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48708673968 — **PASS**, 63/63 regressions, 100.53 s test runtime.

The final handoff/standalone-probe commit uses `[skip ci]` to avoid rebuilding unchanged product code. It changes documentation and standalone characterization evidence only; application source and runtime recipes remain identical to verified `40f7191`. The final branch-tip SHA is reported in the delivery message and downloadable verification metadata. Do not mistake the separate Signalsmith qualification failure for an application regression failure, or infer AE5 completion from the probe.

Intel Release application artifact (contains the Release ZIP and SHA-256 checksum):

https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48708673913/artifacts/16485687570

The workflow uses ad-hoc signing and verifies the extracted archive before launching it through macOS Launch Services. It does not establish Developer ID notarization or a physical test on macOS 14; the hosted runner is Intel macOS 15 targeting the unchanged macOS 14 baseline. New feature acceptance and actual target-machine testing remain outstanding. Artifact expiry is March 11, 2027; retain a local download for permanent use.

Local pinned libsndfile and FluidSynth compiled with user-local CMake 4.5.1 and extracted Debian development headers. SF2/SF3 engine tests passed against that closure. ELF inspection found Ogg, Vorbis, FLAC and Opus with no mpg123/LAME. Optimized waveform/signal tests and AddressSanitizer/UndefinedBehaviorSanitizer passed. LeakSanitizer cannot operate under the sandbox's ptrace restrictions and was disabled explicitly. All local Release targets compiled. All **63 cumulative local regressions passed in 96.96 s**, using the MPEG-free SoundFont closure, including decoded range levels, stale-source rejection, source checksums, curve undo/redo, save/reopen, relocation and missing media. Earlier focused core/integration runs also passed. The notice-layout regression passed separately. Three further synthetic lifecycle performance runs passed.

## Milestone status

| Milestone | Implemented in the branch | Remaining work / acceptance |
| --- | --- | --- |
| AE1 | Existing dock, sample view, range selection/audition/cycle, trim/split/delete, undo and persistence | Owner accepted 12 passes / zero failures. Dedicated long recordings, multichannel and missing-media relinking physical tests remain. |
| AE2, partial | Existing shared range copy/cut/paste, offset-preserving edits, sample/10 ms slip, sample/grid snap; new cached sample-detail zero-cross snap | Graphical slip, source-contiguous join, rendered consolidation, ripple with automation, grouped/linked transactions and multi-recording phase-coherent edits. New snapping needs physical acceptance. |
| AE3, partial | Existing native clip gain, manual fades and both-edge curves; new independent edge curves and bounded per-channel source peak/RMS/headroom reports | Graphical gain/fade handles, range gain/envelopes, overlap-aware crossfades, qualified loudness/true peak and normalization. New features need physical acceptance. |
| AE4 | Architecture and existing package/export primitives audited | Shared managed jobs, preview, staging/publication, cancellation/cleanup, generation/source validation, undo references, all offline processing operations and consolidation. No new processing controls exposed. |
| AE5 | Pinned engine SoundTouch/Signalsmith facilities inspected | Algorithm quality/performance qualification, varispeed/editor workflow, independent stretch/pitch, tempo/transient/pitch detection, warp/correction/formants. No vocal pitch-editor claim. |
| AE6 | Existing hybrid input-target/arming plumbing and count-in identified; engine take/comp APIs inspected | Loop/punch/preroll workflows, take/comp UI and persistence, hardware latency/multichannel/phase/recovery qualification. Cycle recording remains guarded. |
| AE7 | Architecture dependency recorded | Cached spectral tiles, time/frequency selections, validated bypass reconstruction, restoration algorithms and quality fixtures. No placeholder controls exposed. |

## Scope and safeguards

Original media is read-only. Analysis and crossing snap never rewrite a recording. The range worker uses 4,096-frame blocks, at most 64 channels, cancellation checks between blocks and source path/size/modification-stamp validation. Analysis stores only per-channel statistics, allocates no waveform envelope, and never enters the overview cache. Project/clip/selection/mapping changes invalidate presentation. The original waveform cache and background startup policy remain intact.

Analysis reports source frames before clip gain, fades, effects, resampling and routing. RMS is unweighted with a full-scale sine reference of -3.0103 dBFS. Sample headroom is not true-peak headroom. Full-scale sample counts indicate possible source clipping, not definitive clipping or downstream clipping. Invalid samples invalidate a channel's displayed measurement. FX1's existing mono/stereo loudness meter documents outstanding formal BS.1770/R128 qualification; professional multichannel loudness normalization remains unavailable.

Statistics consume JUCE's decoded float stream with double-precision energy accumulation. Raw 64-bit source precision and codec-specific decoder behavior have not been separately qualified. No analytical or listening claim is made for the outstanding restoration or time/pitch features.

An additional standalone AE5 library probe is preserved in `tools/audio-editor/TimeStretchProbe.cpp`, with reproducible instructions and raw data in `docs/audio-editor-verification-2026-12-11`. It compiled and ran on Linux; its strict duplicate-channel qualification **failed for Signalsmith** at the selected `1e-6` absolute tolerance. Two/eight-channel tone-plus-impulse cases gave maximum differences of `4.58e-5` at unity, `2.92e-4` at 1.5× duration and `2.25e-4` at +7 semitones. Changed-duration/pitch differences also occurred outside the initial/final quarter-second. SoundTouch kept duplicate channels identical in these limited cases. Steady tone frequency was approximately 440 Hz, or 659.2 Hz at +7 semitones. Eight-channel processing of three seconds took roughly 109–198 ms for Signalsmith and 89–125 ms for SoundTouch in the recorded run; these are standalone Linux timings, not Intel, real-time safety, wrapper or perceptual-quality qualification. Signalsmith's output latency/tail is explicitly retained in these figures, while SoundTouch buffers input internally. The probe intentionally returns 1 on the observed strict null failure; it is not part of the 63 passing application regressions. Neither Signalsmith nor new AE5 controls were enabled. Further phase/layout/latency/quality investigation is required, including SoundTouch's 16-channel ceiling versus the source viewer's 64-channel ceiling.

Zero-cross snapping operates on stride-one cached detail within at most 5 ms either side of the pointer (4,096-frame radius cap), on the first visible channel. All channels use the resulting single boundary. No crossing or insufficient detail falls back to sample snapping, stated in the UI. Alt temporarily selects sample snap. It does not scan source audio during pointer gestures or infer crossings from overview extrema.

Existing restrictions for transformed sources, groups/links, automatic crossfades, takes, clip effects, speed ramps and frozen tracks remain. Independent fade curves change native Tracktion state in coherent undo transactions; no new project schema is required.

## Audio quality and performance

Synthetic tests cover sine RMS, silence, DC, overrange float samples, non-finite samples, independent channels, block partition invariance and long frame counts. Native project fixtures add decoded four-channel range analysis, cache isolation, source checksums, missing media, undo/redo and curve persistence. These supplement listening and physical capture tests; they do not qualify professional restoration, loudness or time/pitch quality.

An optimized synthetic five-minute stereo 48 kHz statistics reduction took about 178 ms during a concurrent application build, storing 80 bytes of channel statistics. This is an in-memory computation measurement, not disk-decoder or Intel MacBook performance. The original five-minute envelope still uses 128 KiB. The decoder additionally uses its existing bounded block buffer (up to 1 MiB at 64 channels).

Three consecutive warm-cache synthetic native-project regression processes on this Debian 13 Linux Cloud machine (3 virtual CPUs, approximately 9.7 GiB visible memory), Release code `9f8c5d7`, produced the following. Probes aggregate the listed number of operations across all three processes. The fixture includes project editing, save/reopen, relocation, missing media and teardown; its whole-process time is not a project-open time or a Save and Quit measurement.

| Measurement | Count | Median | Maximum |
| --- | ---: | ---: | ---: |
| Whole fixture process | 3 | 3.991 s | 5.337 s |
| Process peak RSS | 3 | 48.20 MiB | 48.27 MiB |
| Edit construction | 42 | 0.5 ms | 5.2 ms |
| Audio graph/device setup | 42 | 217.0 ms | 226.0 ms |
| Save flush/write/publication | 30 | 2.65 ms | 5.3 ms |
| Old project/view detachment | 42 | 0.2 ms | 0.9 ms |

No current owner-project open/save/Save and Quit comparison, long-recording disk-decoder comparison, cancellation-latency distribution, idle CPU, physical playback stability or hardware latency measurements were obtained here. Do not compare these Linux fixture numbers to the owner's 3 s / 1 s / 2 s lifecycle references or infer a regression/improvement against a different machine and fixture.

## Product-owner acceptance checklist

1. Download the verified Intel archive, launch its extracted app on macOS 14 and on the target MacBook, and load both SF2 and SF3 instruments. Check existing MP3, WAV, AIFF, FLAC and Ogg imports supported by the application.
2. Repeat accepted AE1 trim/split/delete/audition/cycle, undo/redo and save/reopen checks. Physically test range copy/cut/paste and slip on offset regions. Confirm immutable original recordings and deliberate rejection of complex regions.
3. Select sample detail and zero-cross snap. Check positive/negative crossings, the first-visible-channel reference, multichannel boundary coherence, Alt override and the stated sample fallback outside detail.
4. Analyse known sine/silence/DC material and a selected subrange. Compare independent channel reports, source-frame bounds and sample headroom. Confirm source measurements stay unchanged when clip gain/fades change. Cancel a long job and switch clips/projects mid-analysis.
5. Choose different fade-in and fade-out curves, audition, undo/redo, save/reopen and confirm the opposite edge remains unchanged. Automatic-crossfade/speed-ramp safeguards must remain enforced.
6. Check Compact/Split/Expanded modes and 50%/75% interface scaling with independent text sizing. Test channel pages, missing-media relinking and a long multichannel recording. Record waveform readiness, cancellation latency, memory, idle CPU and playback stability.
7. On the same owner project/machine, repeat open/save/Save and Quit measurements and compare median/worst results. Verify audio/MIDI input switching preserves existing material and record-arm/monitor behavior. Loop/take/comp workflows are not newly enabled.

## Department 00 recommendation and continuation

Keep this branch separate from Unified. A green hosted bundle is eligible for focused physical testing, not automatic integration or AE2–AE7 completion. Retain both the accepted AE1 point and the final verified code SHA. Next implementation should complete safe AE2 transactions and establish AE4's common managed-media lifecycle before consolidation, normalization renders, time/pitch renders or restoration. Reuse `studio::project::publishExclusive` in `StudioProjectPackage.h`, managed Audio ownership, `studio::bounce::Job` staging/source-validation patterns, the Edit undo manager and project-generation guards; do not create parallel editors or independent media stores.

Architecture detail: [studio-native-audio-editor.md](studio-native-audio-editor.md).

Concrete AE4 reuse/ownership audit and next quality gates: [audio-editor-managed-media-next.md](audio-editor-managed-media-next.md). This document is implementation guidance, not an AE4 completion claim.
