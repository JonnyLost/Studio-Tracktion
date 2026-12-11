# Studio native audio editor

Development starts at U2.4.1, `da81e3cfecdadbd290a7755e03182be3f1207b02`, on `feature/studio-native-audio-editor`. Integration into the unified branch requires product-owner authorization.

## Baseline audit

| Area | U2.4.1 implementation and reuse |
| --- | --- |
| Arrangement | `CMakeLists.txt` configures Studio's copy of Tracktion's example editor. `RegionEditing.inc` owns mouse selection, context menus, trim and group move. The pinned engine's `AudioClipComponent` and `SmartThumbnail` paint arrangement waveforms. There is no Audio Editor double-click path. |
| Commands and history | `Studio.cpp` uses the shared `SelectionManager`, `ClipTrack::splitClip`, `ClipCopy` and Edit undo/redo for arrangement actions. Musical snapping uses the tempo sequence. Audio joins and range editing lack Studio commands. |
| Dock and appearance | `StudioView` owns rail navigation, the resizable workspace viewport, compact/split/expanded layouts and scroll restoration. Piano Roll follows selection and transport. `AppearanceMetrics.h` and `StudioUI.h` provide shared sizing and theme controls. |
| Recording | U2.4.1 provides separate audio and MIDI input menus, arm/monitor actions and deferred macOS permission. The owner confirmed recording. The current transport disables recording while cycle is active. Tracktion take, comp and punch facilities need Studio workflow and persistence verification. |
| Files and projects | `StudioProjectPackage.h` manages package creation, owned asset directories and backups. `Studio.cpp` imports, resolves and relinks arrangement media and tests package relocation. Follow those paths when adding rendered media. |
| Sampler and instruments | `SamplerEditor.cpp` uses an adaptive JUCE thumbnail for streamed zones and a separate in-memory waveform for resident zones. Zone markers are source frames. `InstrumentDesigner.h` and import workflows work with library assets and sampler mappings. Share source analysis and preview primitives while leaving zone editing, licensing and instrument state in their current hosts. |
| DSP | Tracktion AudioClipBase supplies clip gain, fades, looping, speed and clip effects. Tracktion supplies render, time stretching, warp and comp primitives. Studio FX1 supplies native DSP and hosted plugin state. Convolution Workshop has its own source/prepared views. Offline FX1 needs explicit support for state snapshots, sidechains, latency, tails and channel layouts. |
| Lifecycle | `cmake/ProjectLifecycle.cmake`, U2.4.1 lifecycle probes and the Intel workflow remain the reference. The owner's NL7.3.9 timings of roughly 3 s open, 1 s save and 2 s Save and Quit are the target for a comparison on the same project. |

## Shared design

- The host binds editing commands to project generation and an Edit item ID. It owns selection, transport and undo. Views consume an immutable source description and use half-open frame ranges. Convert to timeline coordinates at command dispatch with current clip state. Tracktion stays authoritative for clip positions, offsets, tempo, fades and routing. Transformed clips need a verified piecewise mapping before exposing source-frame operations.
- Source workers accept files or a future resident-source adapter. Cache by path and file identity, then channel layout, frame window and resolution. Keep decode blocks and published waveform envelopes bounded. Asset opening, decode, statistics and processing run off the UI and audio threads. Coalesce viewport changes, cancel obsolete requests and discard stale results. Start workers only when an editor requests data. Avoid waveform reads during project opening.
- Keep analysis separate from drawing. Waveforms use min/max envelopes and frame detail. Analysis workers can later supply zero crossings, peak, RMS, loudness, transient markers and STFT tiles under separate budgets. Maintain distinct channels and preserve ordering and layout in exports. Source views do not own project objects.
- Processing jobs consume immutable input and parameter snapshots. A job can inspect, render preview, render output or cancel. Progress reflects completed frames and finalization. Design each operation around range, channel policy, required pre/post context, latency and output length. Render in bounded blocks where possible, use unique staging files, validate channel/frame counts, then publish managed media and apply clip mutations as a single undo transaction. Undo changes references. Keep published media reachable for redo and across save/reopen. Cancel and failure delete staging files only. Guard apply against a changed project, region, source or selection.
- Use existing project and clip schemas wherever possible. Version future additions for tempo analysis, transient anchors and restoration metadata. Keep derived caches outside the edit state. Older projects retain their current interpretation when new nodes are absent. A project may close or switch while analysis runs, so workers hold source descriptors and cancellation state only.

## Workflow design

Double-click a waveform region, open Audio Editor from its context menu, or choose Audio Editor on the rail. When open, follow the selected audio region. Drag a waveform range, inspect range boundaries and duration, zoom around the cursor, fit the selection or region, and audition the range through Studio's transport. Scroll the waveform independently of the arrangement. Use the selected range for editing commands. Keep less common operations behind contextual controls and retain the Studio dock modes. Confirm results with the common timeline and undo history.

Create an Audio Track to reveal the Inspector Input control. Use the existing Audio device / channels menu and enable input only on request. Choose a source, confirm arming and monitoring, record, then double-click the recorded region. When a source is missing, show its identity and use Studio's media relinking workflow.

## Implementation dependencies and gates

| Series | Implementation and acceptance gate |
| --- | --- |
| AE1 | Dock, region selection and seek, source mapping, bounded waveform cache and sample detail, dual ruler modes, range transport, metadata and missing-media feedback. Test format/channel reading, precision, viewport bounds, stale jobs and basic recording-to-editor regression. |
| AE2 | Start with non-destructive trim and split on Tracktion clips. Add source-offset changes, zero-crossing and grid snap, range clipboard, range delete, group/ripple planning and source-contiguous joins. Render consolidation after managed rendering lands. Verify offsets, linked automation and saved project state after each command and undo. |
| AE3 | Add Tracktion region gain and edge fades, then overlap-aware crossfades and narrow-range gain. Add bounded peak/RMS and BS.1770 loudness analysis. Validate curve endpoints, overlapping fades, clipping, multichannel weighting and normalization targets before exposing loudness controls. |
| AE4 | Add managed processing jobs with preview, cancellation, progress and redo. Implement reverse, silence, DC removal, gain, polarity, channel operations, conversion, dither and silence processing. Wrap eligible FX1 operations after offline latency, sidechain and tail contracts pass. |
| AE5 | Evaluate Tracktion's already-pinned open algorithm paths on Intel first. A dependency review must cover OSS license, maintenance, supported CPU targets, quality and memory. Separate resampling/varispeed from independent pitch and duration. Test transient placement, tempo alignment, warp and pitch/formant quality against representative material. |
| AE6 | Qualify Tracktion take/comp and recording recovery APIs. Add loop/punch/preroll, count-in and persistent comp selection. Use a common sample clock and one grouped transaction for phase-coherent edits. Verify on a physical interface and measure input-to-recorded latency. |
| AE7 | Add cached STFT tiles and spectral ranges on the worker infrastructure. Validate resynthesis and selection edges, then profile noise reduction, hum, clicks, crackle, clipping and de-essing against clean references and listening tests. Expose production algorithms after quality gates. |

For each buildable milestone, run the Intel Release and Linux regression workflows. Compare open, save and Save and Quit before and after on the same owner project and device. Report median and worst of repeated runs, peak process memory, waveform-ready time and cancellation latency separately. Record fixture duration, codecs, sample rates, channels, machine, commit and build mode. The portable fixtures and CI results supplement physical acceptance.

## First milestone handoff

The dock opens by audio-region double-click, the region context menu or the Audio Editor rail button. It displays source metadata, uses separate waveform lanes, and groups channels in pages of eight. The overview and viewport detail decode separately with 4,096-frame blocks and at most 8,192 peak bins per channel per resolution. Waveform data stays in memory and reuses the two most recent complete source overviews, keyed by file path, size and modification time. Switch to sample view for individual decoded samples. Arrow keys step the edit cursor, and Shift extends the range. The vertical zoom changes display amplitude only.

Use **Play Range** for arrangement audition through Tracktion's section player. Its stop boundary is checked on the engine's 25 Hz section timer. **Cycle Range** sets Studio's cycle markers and requires 120 ms, as with the arrangement. Trim, split and range deletion act on a single ungrouped, unlinked region while stopped. Deleting an interior range leaves a gap and keeps both surrounding clips and their source offsets. The Snap submenu offers source samples, the arrangement grid and 10 ms steps. Hold Alt to use sample snapping temporarily. Tracktion requires a minimum 1 ms from an existing split boundary. Transformed regions display a source preview, with source-frame commands disabled. Missing files can be located through **Edit → Relink missing arrangement audio**.

### Product-owner pass

1. On the Intel MacBook, open the same U2.4.1 session used for timing. Record opening, saving and Save and Quit before and after, and include the workflow timing log if a result regresses.
2. Create an Audio Track. From its Input control, choose a mono channel or a stereo pair. Try enabling input explicitly from an output-only configuration, then check monitoring and arm state. Record and stop. Double-click the new region, and verify dock resize, Compact, Split and Expanded. Repeat with a pre-existing MIDI-only project.
3. Test mono, stereo and multichannel media with identifiable differences between channels. Zoom to samples, step with the arrow keys, drag a range, try both rulers and compare the arrangement and editor playheads. Play and cycle a range while checking normal arrangement playback after audition.
4. Trim a copy of a trimmed recording with a known source offset, then split a range. Undo and redo. Save, reopen and compare region boundaries and playback. Move a copy of the source file aside, confirm the missing-media message, and use the relink control.
5. Import a long recording. Measure waveform-ready time, switch regions during decoding, close the editor and check idle CPU and project close time. Repeat at the largest supported text and interface scales.

The remaining AE2 commands, audio gain/fade tools, offline processing, timing/pitch, advanced recording and spectral restoration require subsequent implementation and acceptance. Keep the feature branch separate from the unified branch pending those gates.

## Contracts for subsequent milestones

### Region transactions and level editing

Build an edit plan from the active IDs, bounds, track locks and channel/group relationships. For a range within one source, split and delete using Edit undo. A ripple plan first computes all affected clips and automation across the chosen tracks, then applies one transaction. A source-contiguous join can extend a single source reference when file identity, interleaving, offsets, rate and processing agree. Other joins use a rendered project asset. Never silently flatten automation, discard fades across an edit or move only part of a microphone group.

Tracktion's `AudioClipBase` owns gain, fade lengths and shapes, and automatic overlap fades. Use its actual fade curves for drawing and validate the current overlap constraints before adding crossfade controls. Range gain needs an explicit region split or an envelope confined to the chosen range. Peak and RMS analysis should accumulate per-channel extrema and double-precision sum of squares in blocks. Reuse the FX1 loudness primitives as a starting point. Qualify BS.1770 weighting, gating and true peak on representative channel layouts before enabling loudness normalization. Bound normalization by measured headroom and distinguish source sample clipping from a downstream meter.

### Offline rendering and preview

Use versioned operation parameters and a job state of queued, running, finalizing, completed, cancelled or failed. Pass an explicit channel map, sample-rate policy and float working format. Reversal reads input blocks from the end. DC removal, normalization and silence estimation can use analysis followed by a rendering pass. Resampling must carry filter state across blocks. Dither at final integer quantization with a reproducible seed in tests. Offline effects instantiate their own DSP from a snapshot and compensate latency and tail lengths explicitly. Mark unsupported sidechains, missing state or incompatible channel layouts before render starts.

Stage new renders with a unique name within the package media filesystem and finalize by an exclusive move to owned audio. Validate source identity and clip state again before applying the result. A preview can use an isolated scratch asset or preallocated producer/consumer buffers and a token for the current audition. Device callbacks consume ready data only. Range changes and cancellation invalidate the token and release temporary media after playback drops its reference.

### Timing, pitch, comping and restoration

Studio currently enables Tracktion's SoundTouch backend. Test that existing path for baseline sound quality and cost. The pinned engine also contains MIT-licensed Signalsmith Stretch, which is a candidate for evaluating independent time and pitch with synchronized channels. Compare multilingual voice, pitched instruments, transients and dense mixes on Intel and Linux, including extreme ratios and phase consistency. A separate Rubber Band evaluation would need explicit third-party build, redistribution and GPL compatibility review. Use the current varispeed path for linked pitch and duration. A warp map uses ordered source-frame and timeline anchors, with monotonicity and minimum-spacing checks. Analysis proposes transient and pitch candidates for review. The map and correction settings remain editable, and formant preservation needs separate listening and measurement gates.

Tracktion exposes recording punch state, transport sync points, wave-clip takes and comp sections. A take is immutable source media plus its captured placement. A comp is a sequence of timeline ranges selecting take IDs. Apply boundaries to all included microphones from one sample clock. Do not unlink alternate takes when changing the comp. Publish recording files and comp state using the existing package and recovery mechanisms. Record latency compensation once at capture alignment. Include input monitoring and count-in in physical testing and cover interrupted writes and missing files in recovery tests.

A spectrogram tile is keyed by source identity, channel selection, time span, FFT size, hop and window. Use bounded background FFTs and a consistent overlap-add resynthesis window. A spectral operation carries time and frequency bounds, blend edges and a channel policy. Compare a bypass resynthesis with the source before testing denoise, hum removal, transient repair, declipping and de-essing. Enable individual controls only after a reproducible signal test and an audition on realistic material. Render into managed audio through the same job lifecycle as AE4.

## Linux lifecycle comparison

Three idle runs of Studio's native-project review on the same Linux host compared the published U2.4.1 Release binary and the locally built Release at `b3e82ec`. This small fixture exercises project creation, repeated saves, reopen, package relocation, missing-media handling and teardown. The editor build also exercises trim, range split and deletion, media protection, and multichannel decoding. These stage probes and the full fixture runtime are separate from the Intel MacBook owner's project timing.

| Measurement | U2.4.1 median / max | Editor median / max |
| --- | ---: | ---: |
| Edit construction | 0.4 / 0.4 ms | 0.4 / 0.5 ms |
| Audio graph and device setup | 215.6 / 221.3 ms | 215.2 / 216.5 ms |
| Save flush, write and publish | 2.5 / 2.7 ms | 2.7 / 4.2 ms |
| Close view and worker teardown | 0.5 / 0.8 ms | 0.9 / 5.5 ms |
| Whole test process | 4,329 / 4,333 ms | 4,331 / 4,388 ms |
| Peak process RSS | 44.4 / 44.5 MiB | 46.5 / 46.7 MiB |

The U2.4.1 baseline and the feature snapshot both passed their hosted Linux suites. The portable waveform test also passed with AddressSanitizer and UndefinedBehaviorSanitizer. In a separate decoder check, a synthetic 30-minute stereo 48 kHz, 24-bit sparse WAV produced a correct overview in about 0.41 s, with 128 KiB of peak data. Switching to a five-second file during a second decode delivered the replacement waveform in about 2 ms. Sparse media measures decoding and cache work with minimal physical disk I/O. Physical recording, listening tests and lifecycle comparison on the MacBook remain product-owner gates.

[Baseline Linux run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48378444692) · [Editor Linux run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48398449193) · [Editor Intel Release run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/48398449147)

## AE2/AE3 follow-up: range clipboard and manual clip levels

The Audio Editor Edit menu now offers a non-mutating range copy to the existing arrangement clipboard (paste at the arrangement playhead), clip gain in 3 dB increments with reset, fades defined by selected leading/trailing ranges, short edge fades and clear manual fades. The source WAV is never rewritten. Each level/fade command uses a separate Edit undo transaction. Gain is shown in the source metadata; vertical waveform zoom remains display-only. Range copy initially excludes transformed, grouped/linked, faded and automatic-crossfade clips so source mapping and existing envelopes are not silently flattened. Manual fade edits exclude automatic crossfades and speed ramps. Tracktion may shorten the opposing fade to prevent an overlap. Tests extend the native project fixture to check range-copy state, undo/redo of gain, range and edge fades, and unchanged source hash. These changes need hosted CI and MacBook acceptance. Remaining AE2/AE3 work includes range cut, dedicated paste UI, zero-cross snapping, slip, join, ripple, gain envelopes, overlap-aware crossfade controls, level analysis and normalization.

## AE2/AE3 build recovery — December 10, 2026

The branch tip `aff341aa0a1e633aa29f3a266374e6739b84330d` failed both hosted builds at `Studio.cpp` edge fade calculation. Inspection of pinned Tracktion `c6293127cdc0a8488aea2ae0907f4709ee89c228`, `modules/tracktion_core/utilities/tracktion_Time.h` and `tracktion_TimeRange.h`, confirms `TimeDuration::fromSeconds`, `TimeDuration * double`, and `TimeRange::getLength()` supply the required duration type. Replace the chrono literal in `juce::jmin` with an explicit Tracktion duration; preserve the 30 ms cap and half-clip-length bound. The existing native-project fixture covers edge fades, fade clear and source checksum preservation. Hosted Intel and Linux results for the correction must be checked before further functionality is committed. AE1 accepted recovery point `242b89e9cb1a97592aec8a475776de881c92f99a` remains unchanged. No Unified changes or merge.

## AE2/AE3 — range cut/paste, source slip and native fade curves

Following green Intel and Linux CI at `d189ba3a3cae0c342703421c4d6f14c0568d19f2`, extend the existing editor and shared arrangement clipboard. Cut snapshots before changing the Edit, publishes clipboard only after successful range removal, and supports whole-region cut. Paste at playhead creates a separate clip on the selected audio region's track using the existing insertClipCopy path; it is not destructive replacement or ripple. Empty tracks can still receive clipboard material via arrangement Paste. Clipboard history is not project undo state. Source slip shifts the offset in one-sample or approximately 10 ms source steps and clamps to source boundaries, preserving region position and duration. Copy/cut/slip exclude takes, transformed non-linear sources, fades, linked/grouped and frozen regions. Fade curve menu sets both manual gain fade edges to one of the pinned Tracktion linear, convex, concave or S curves, with undo. Keyboard range shortcuts apply when editor has focus. Native project fixture adds cut/paste source offset and undo checks, sample slip placement and undo, fade curve undo. Existing checks still protect original source checksum. New hosted CI and physical testing required. Zero crossings, graphical controls, contiguous join, range/clip analysis, crossfades, normalization and managed processing remain subsequent work. No Unified modifications.

### Intel CI environment recovery

The AE2/AE3 range cut/paste, slip and fade-curve commit `7cbfbeb48082f2893367eedab4fdd1b7611b888d` passed Linux run 48664002514. Intel run 48664002435 was initially cancelled; its retry exited during Homebrew setup, before Studio compilation, after a Python framework symlink conflict (`/usr/local/bin/idle3.15`) triggered by upgrading glib. Reuse existing CMake, pkg-config and installed library formulae, disable automatic Homebrew update/install upgrades, and verify the required pkg-config modules explicitly. Missing dependencies are still installed, and errors still fail the build. No Studio application source changes. Intel and Linux verification of this workflow adjustment remain required.

### SoundFont dependency compatibility recovery — December 11, 2026

Verified clean branch head before implementation: `33daa1e5e5a2039de68c643698b84e759ae1a3ef`. Intel run 48695793891 compiled Studio but rejected Homebrew's transitive `libmpg123.0.dylib` (macOS 15 minimum); application regressions and packaging were skipped. Linux run 48695793699 passed. The accepted AE1 recovery commit remains unchanged.

The macOS dependency script now builds shared libsndfile 1.2.2 at `72f6af15e8f85157bd622ed45b979025828b7001`, with external Xiph codecs enabled and MPEG disabled. This narrower decoder serves FluidSynth SoundFont samples; Studio's JUCE audio-import codecs are unchanged. Rebuilding mpg123 instead would retain an unused SoundFont MPEG path and its additional redistribution/runtime surface. Ogg/Vorbis (SF3), FLAC and Opus remain enabled. Configuration fails if external codecs are unavailable. CMake 4 receives the upstream compatibility-policy minimum without patching upstream source. FluidSynth gets an explicit `SndFile_DIR` and local pkg-config precedence. Bundle resolution also selects the pinned runtime, as it already does for PCRE2. The existing architecture/deployment verifier is unchanged, including the macOS 14 minimum. Reuse of installed Homebrew dependencies and upgrade suppression remain intact.

The bundle copies libsndfile's COPYING/AUTHORS and notices from the resolved Homebrew dependency closure before install-name rewriting. FluidSynth and PCRE2 notices remain included. The shared libraries remain replaceable; pinned sources and build recipes are recorded here and in the scripts. `fixup_bundle`, `verify_app`, signing, Intel/deployment verification, SF2/SF3 unit/integration tests and archive Launch Services checks remain required gates.

Local Linux validation uses user-local CMake 4.5.1, temporary extracted development headers, and installed runtime codecs; no system packages were changed. Pinned libsndfile and FluidSynth compiled successfully, with the intended SndFile config and Vorbis enabled. ELF dependency inspection found Ogg, Vorbis, FLAC and Opus, without mpg123/LAME. The portable waveform regression passed optimized and with AddressSanitizer/UndefinedBehaviorSanitizer (LeakSanitizer disabled because the execution sandbox uses ptrace). Full application compilation, macOS Mach-O compatibility, signing, portability and hosted regression results must be recorded separately; Linux compilation does not qualify a macOS bundle.
