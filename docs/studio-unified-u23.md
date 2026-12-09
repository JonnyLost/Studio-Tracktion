# U2.3 — Unified C9.2 acoustics and FX1 integration candidate

December 9, 2026. Department 03 handoff explicitly authorizes integration of C9.2 and FX1. Initial physical effect audition accepted; final integrated acceptance remains with product owner.

## Pinned sources and source qualification
- U2.2 (accepted C10.1 plus U2.1): e34c665e950e5365ce3d70344428fb775c9c0dd0; Intel 48307367786, Linux 48307367760, convolution 48307367669 all passed.
- C9.2: c76a6fb30dfb0fa1e972f9e3d10bb0c22a44a022; source Intel 48192839379, Linux 48192839594, convolution 48192839304 passed per Department 03 handoff.
- FX1: ef3623c49c23030e2c68d5be4f44da6d3fe059b5; source Intel 48286035018, Linux 48286035105, FX core 48286034990 all independently verified successful. FX1 is 13 commits ahead of C9.2 and zero behind. Only FX1 is integrated.
- Common source ancestor: eb584de02bade4cbdc84ef85d2330f5b00a30780.

## Reconciliation
Use U2.2 as primary parent. Retain unchanged nonoverlapping FX1 blobs. Combine CMake project/native effect regression registrations, preserve U2.2 Studio.cpp project lifecycle, keyboard/layout, Obsidian and native instrument flows, and add convolution-window reset to centralized detachProject rather than restoring pre-native-document teardown. Combine source-instrument Stage hints with new acoustic workspace. No DSP redesign. Preserve U2.2 workflow coverage and package verification, add StudioFxCoreTests to explicit Intel targets, dedicated FX1 and convolution checks, and U2.3 artifact with SHA-256 checksum. Preserve existing U2.2, U2.1 and permanent Unified refs. 

## Scope
C9.2 unified Studio Reverb/Spatial/Stage, IR Workshop, shared library, all sixteen original spaces, legacy IDs. FX1 eleven native processors plus Spatial/Reverb (thirteen insertion effects), 56 presets, processor/parameter identity, metering, automation, latency, wet/dry, bypass, A/B, external sidechains and real insert-based EQ/Compressor/Gate shortcuts. Existing U2.2 C10.1 and NL5 retained. NL7.3.8 remains a separate candidate pending final Department 02 integration authorization; no notation engine or vendor samples included. 

## Regression observations and limitations
Investigate reported "Could not insert Studio Synth." without assuming FX1 causation. Check gain staging and downstream output with peak/clipping indication; +3.6 dB peak hold is not independent proof of audible clipping. Source CPU/memory observations are light-session readings, not a stress benchmark. No claim of BS.1770/R128 or true-peak certification, linear-phase EQ, optional compressor lookahead, unsupported complex sidechains, complete channel-strip send/input editing, exhaustive preset listening or orchestral stress qualification. Processor-specific visual design and Effects Toolbox are deferred to Departments 01/03/06.

## Acceptance gate
Full Intel Release, Linux regression, dedicated convolution and FX1 core on exact candidate SHA. Verify package/checksum and physical combined acceptance: launch, legacy and native projects, NL5/ARIA/Obsidian insertion and replacement, all 13 effects on track/group/master, presets, visualizations, sidechains, channel-strip controls, latency, Stage/mics, algorithmic/convolution/hybrid, shared library and IR Workshop, scale/text and keyboard layout, save/reopen with instrument/effect state intact. Check actual output level and reported synth insertion status. No promotion into permanent Unified until cumulative acceptance.
