# G1.9 — Continuous CC1 orchestral dynamics

Development branch from G1.8 commit 6ce32ef645ca2bfe509a9b736f5e96beb5e178bf. The owner successfully recovered and played GPO4 Celesta; Flute Solo V converted with 58 regions, 29 recordings, zero omitted or unavailable regions, but its modulation wheel did not change volume. G1.8 remains intact. No merge.

## Native translation

The existing channel CC1 state now drives optional per-region native gain tables during held notes. Five-millisecond exponential smoothing reduces abrupt gain changes. CC7/CC11 and existing note velocity, gating, sustain, pitch bend and non-SFZ modulation behavior remain independent. Instruments without a CC1 gain mapping retain previous behavior.

Managed SFZ recovery supports CC1 amplitude and volume/gain depth (including supported aliases), CC1 gain/power crossfade endpoints, set_cc1 and set_hdcc1 defaults, built-in linear/bipolar/inverted curves, and locally defined custom curves using piecewise-linear interpolation. Built-in concave and power curves 4–6 are approximated, gain is bounded to 16x, and negative amplitude is clamped at zero. Missing/conflicting curves and invalid endpoints/defaults fail instead of silently guessing. Other curve applications and controller opcodes remain reported as limitations. Source-defined amplitude can start at zero when modulated. Tables are stored in sampler schema 6 only when used; older schema versions remain readable. Original PCM and audio approval files are unchanged.

## Flute-specific fallback

The owner's supplied GPO4 flute bank confirms the exact Standard/1. Woodwinds/1. Flutes/Flute Solo Vib program and Flute Solo V.sfz association. The actual original flute SFZ was not available for inspection during implementation. Only when that GPO4 program and bank file match and no supported CC1 gain opcode is present anywhere in its parsed definition does recovery offer the labeled fallback. It multiplies the original native region gain by a linear 3–100% CC1 factor, with an initial value of 96 unless source defaults specify otherwise. Partial-mapping approval is mandatory. It is an approximation, not a reconstruction of the original Garritan controller curves or timbral dynamics. Source-defined CC1 mappings take precedence; malformed explicit mappings remain blocked. No instrument name alone triggers the fallback.

## Acceptance

Reanalyze using the same source and destination roots, select Flute Solo V, approve partial mappings, and reconvert. This publishes a new immutable recovery revision and preserves prior revisions and checksum-bound audio approvals. Add the latest recovered instrument to a new track (an old project instance may retain its previous preset). Hold a note and sweep CC1 from low to high and back; verify smooth audible changes, consistent CC7/CC11, note velocity, loops, and save/reopen. Compare with ARIA where available. Test Celesta remains unaffected. Synthetic parser, live-render and recovered-preset round-trip regressions added; CI and real-instrument acceptance required. Filter modulation, other continuous controllers, exact ARIA legato/vibrato and extended controller curves remain future work. No merge.
