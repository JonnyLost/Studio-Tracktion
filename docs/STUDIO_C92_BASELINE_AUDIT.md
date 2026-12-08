# C9.2 unified acoustic architecture — preliminary baseline audit

Status: preparatory audit only; implementation and C9.2 acceptance build are outstanding.
Baseline: 0ed337b0964abd7b1ef63c32c4a6c93454a6608c (feature/studio-acoustics-interface-c91).
Verified successful baseline CI: Intel macOS run 48143360852; Linux run 48143360807.
Do not merge this branch into Unified before product-owner acceptance.

## Observed architecture
- StudioReverbEffect.h/.cpp: `ReverbPlugin`, serialized type `studioReverbV1`, owns RoomReverb and RoomPlan publication; existing algorithmic stereo effect.
- StudioConvolutionEffect.h/.cpp: `ConvolutionPlugin`, serialized type `studioConvolutionV1`, owns one acoustics::Core per instance, saved selection and published controls. Selection is validated and stopped-only. Preserve this type for legacy projects unless a verified equivalent migration exists.
- StudioSpatialEffect.h/.cpp: `SourcePlugin`, serialized type `studioSpatialSourceV1`, owns source::Processor and optional early::Engine. Do not turn this into a late-reverb engine.
- SpatialRouting.cpp: StageSourcePlugin, RoomPlugin, legacy StagePanPlugin, RoomSendPlugin; registration near registerPlugins, stage ownership checks via hasStageSource/hasRoomSend. Audit actual routing and managed return before changing insert menus.
- AcousticSpaceBrowser.h: already reusable recorded-space browser with validated artwork, categories and collections; extend to deterministic unified algorithmic/convolution/hybrid preset metadata rather than duplicating browser or media assets.
- tools/convolution/AcousticLibrary.h: existing portable preset structure. Inspect schema/versioning and stable IDs before introducing new metadata.
- SpatialHybrid.h and StageConvolution.h: existing complementary early/tail smoothstep weights, default split 80 ms, 40–180 ms range, +/-20 ms half-window. C6 documentation describes wet-only, time-aligned IRs and one shared convolution late field; preserve reference renders and do not sum full IR plus physical early reflections indiscriminately.

## Implementation direction (not implemented)
1. Retain the three existing serialized plug-in IDs and compatibility loaders. Introduce a versioned unified reverb configuration/processor where needed; hide legacy convolution only from NEW insertions after equivalent unified behavior is available. Audit track, group, master, preset and editor dispatch paths, not only one menu.
2. Establish deterministic preset engine metadata and context capabilities; retain existing IDs, provenance, checksums and portable paths. Algorithmic and recorded spaces must be accessible from Stage and unified Reverb without duplicate installation.
3. Reuse the established algorithmic, convolution and complementary hybrid implementations. Allocate only active engine resources; prepare IR off callback; preserve dry/wet, gain, width, delay, bypass, ordering and existing automation where present. C8 documentation reports no parameter automation lanes at that milestone; verify current implementation and do not claim unsupported automation migration.
4. Stage owns managed source positioning, sends, room return and virtual microphones; Spatial owns optional per-channel positioning; Reverb owns insert/aux reverberation. Detect duplicate operations without silently changing deliberate inserts. Test early-reflection and late-tail ownership, mono/stereo/true-stereo routing, gain and bypass.
5. Composer-facing single Reverb editor, advanced mode controls, shared browser and IR Workshop entry points. Preserve C9.1 workflow. Use meaningful controls only; verify 720p, 768p, 1080p and 1260p and larger typography.
6. Recheck four-second cap and stopped-only selection/pre-delay; retain limitations if safe correction needs separate architecture work. Run existing and new compatibility, DSP, routing, offline render, portability, project recall, performance and UI tests. Build Intel macOS and Linux CI; produce one acceptance report and downloadable Intel app. No external IR acquisition, unrelated DSP rewrite, C10 expansion or Unified merge.

This is a partial source-level audit, not exhaustive signal-path analysis. The product owner's complete C9.2 assignment governs scope and acceptance criteria. No production implementation or C9.2 test results are represented by this document.
