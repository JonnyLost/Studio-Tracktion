# FX1 — Native effects collection: baseline and implementation notes

Status: preliminary inspection; no FX1 production DSP implemented or tested yet.
Source: feature/studio-unified-acoustics-c92 @ c76a6fb30dfb0fa1e972f9e3d10bb0c22a44a022.
Baseline CI: Intel macOS 48192839379; Linux 48192839594; convolution 48192839304; all successful.
C9.2 product-owner acceptance is not yet confirmed. Preserve it as a separately testable baseline; do not merge either branch into Unified without authorization.

## Preliminary repository findings
- Studio.cpp track insertion menu (around line 6733) already exposes Tracktion EqualiserPlugin, CompressorPlugin and DelayPlugin, plus Studio Spatial and unified Studio Reverb. The group menu (around line 3904) exposes the same three Tracktion effects plus Reverb. Existing generic effect editors are reachable through plugin windows; custom spatial editors have dedicated dispatch. Audit master and all insertion/editor paths before expanding the menus.
- StudioMixing.h/.cpp already provides MixControls, ChannelInspector, InspectorDrawer, InspectorChannelStrip, StudioMixer, volume/pan, track and group actions, and metering integration. Extend these surfaces; do not create a second channel DSP chain.
- CMakeLists.txt uses a pinned external Tracktion/JUCE checkout. Inspect its actual DSP, automation, latency, sidechain and preset capabilities before deciding what to reuse; no claim of feature completeness is made by this preliminary inventory.
- StudioReverbEffect, StudioSpatialEffect, StudioConvolutionEffect, SpatialRouting and UnifiedAcousticSpace implement the C9.2 architecture. Keep the legacy serialized IDs, Stage behavior, common library and original audible behavior. Do not reintroduce a competing convolution entry.
- Studio Spatial already provides position, distance, stereo width/focus and optional early reflections. Audit before designing a stereo utility; keep intentional non-positional channel operations distinct.
- Apple AU effects remain an optional external workflow; they are not substitutes for native FX1 capabilities.
- Existing appearance tokens, project generation checks, undo transactions, plugin identity resolution, frozen-track and stopped-transport guards are important integration constraints.

## Implementation guidance
The complete product-owner FX1 assignment governs requirements. Deliver one coherent cycle, not sequential product-owner gates.
1. Finish the baseline audit against the pinned engine source and test current processors. Reuse adequate implementations; extend or replace new insertions only where warranted; retain original serialized plugin types for older projects.
2. Establish shared parameter definitions, versioned state, host automation, smoothing, metering and preset infrastructure. Validate actual Tracktion sidechain and latency compensation before advertising these features. Use one parameter source for editor, automation and DSP, and never duplicate mutable processor state between instances.
3. Implement EQ, compression, multiband dynamics, limiting, gate/expansion and de-essing; then delay, modulation, saturation and any distinct stereo utility, using common DSP. Provide meaningful original presets. Keep latency-heavy paths inactive unless selected. Expose only functioning controls; explicitly report deferred capabilities.
4. Shared analysis: validate peak/RMS/true peak, spectrum, phase/correlation and loudness against appropriate reference signals and the applicable BS.1770/R128 algorithms; do not advertise compliance without verification. Analysis must not block or allocate in callback.
5. Channel strip controls must address actual native insert instances, preserving user ordering, routing, automation, and undo. Coordinate with Department 01 without overwriting its changes. Unify effect browser and editor language on track, group, master contexts.
6. Run deterministic DSP tests, actual hosted plugin/automation/latency/sidechain/save-recall tests, offline render, sample-rate and block-size tests, appearance review, and reproducible performance comparisons. Preserve C9.2 reference renders. Report executed tests, limitations and actual target-machine measurements separately.
7. Package a complete Intel app tied to the final commit, run Linux and Intel CI, provide direct artifact link, test checklist, capability/preset inventory and Master Development handoff. No merge or specialized-processing/mastering-workspace scope expansion.

This is not an exhaustive audit or implementation completion report. The new branch is a safe starting point for the authorized implementation.
