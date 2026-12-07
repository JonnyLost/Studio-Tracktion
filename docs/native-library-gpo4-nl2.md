# NL2 — GPO4 Standard programming audit (first pass)
Date: 2026-12-06. Accepted NL0 base 73ee06d11f26d90da1967b464e897730550f6110 (Intel 59/59 and Linux 57/57; owner accepted browser). NL1.2 converter base 66c137338ca3882f7a481989561f8fe2e34865f1 is a separate branch; its code need not be merged into NL2. This is a research-only milestone: no runtime or preset schema changes, no proprietary archives, sample data or instrument mappings committed.

## Source and method
Read original owner-supplied Instruments.zip, Banks.zip, GUI.zip locally; CRC verified. Read complete NL1.2 analysis and conversion JSONs. Quote-aware bank attribute extraction accepts legacy literal MIDI markup without rewriting original XML, overlays element-specific Define values on bank values, expands macros for audit, maps the installation sample_dir to the report-relative Samples root, strips SFZ comments, scans section headers and key/value assignments, and overlays control/global/master/group/region values. Case-insensitive unique path resolution is explicit. This is a first-pass dependency and feature audit, not a complete SFZ interpreter or ARIA emulation. One unresolved macro remains symbolic; sample paths in that definition are independently resolvable. GUI param IDs extracted from original markup, not rendered vendor GUI or strict XML validation.

## Inventory and dependency findings
- 27 Standard banks, 295 distinct Standard program entries and 295 distinct definitions; 294 Notation entries excluded. Total archive: 311 SFZs, 54 banks, 30 GUI XMLs. 19 distinct Standard GUI XML paths resolved case-insensitively; unique Bass Clarinet definition casing mismatch recorded. No missing SFZ or GUI paths after unique case resolution.
- 25,568 Standard region instances including the 60 choir regions with unresolved controller macro. 25,508 regions in the 294 macro-resolved definitions. All 25,568 sample references resolve to full report-relative paths, covering 3,282 of 3,303 converted recordings; 21 unreferenced recordings retained in original recovery folder. No fallback basename matches needed in this pass.
- All 3,303 conversion entries report converted, have source and WAV SHA-256, and match analysis output path, frames, bits, channels, rate and screening score. 3,275 distinct source hashes and 3,275 distinct output hashes; PCM payload 2,104,195,252 bytes, total duration 14,073.16 seconds. 1,379 16-bit mono, 1,892 16-bit stereo, 3 24-bit mono, 29 24-bit stereo, all 44.1 kHz LE.
- 2,709 recordings with literal inherited loop_start/loop_end/offset/end positions were checked; none of those nonnegative integer positions exceed the reported frame length. Not equivalent to validating loop start/end ordering, special negative values, exclusive end semantics, sample contents, tuning or actual playback. Converter itself parsed 0/311 standalone SFZs, so these are independent offline checks, not converter SFZ validation.
- Choir bank omits legato_cc referenced by choir definition; don't silently borrow another bank's value. Resolve using authorized original context or explicitly documented approximation and acceptance.
- Standard family counts: woodwinds 53, brass 83, percussion 16, harps 10, keyboards 7, pipe organ 13, solo strings 45, section strings 67, choir 1.
- Two definitions exceed native 1,024-zone cap (1,189 and 1,105); raise limits or redesign indexed immutable region storage, not truncate. Audit unique condition signatures and independent round-robin sequences before deciding group architecture; native maxGroups=16 and unsigned-short masks currently couple selection to storage.

## Compatibility matrix (source occurrence is per Standard program, not proof of playback equivalence)
| Feature | Source scope | Baseline finding | NL3 work |
|---|---:|---|---|
| Sample mapping, pitch, velocity, offsets, loops | 295 | Native region mapping, loop and streaming support | exact boundary conventions, validation and regression |
| CC1 amplitude and smoothing | 244 | source-defined lookup + smoothing; scoped flute expression approximation | generalize without breaking original curve and maintain nonzero ppp |
| CC1 timbral EQ | 230 | basic native per-region lowpass only, no equivalent CC1 EQ mapping in recovery whitelist | voice/region EQ modulation, curve and smoothing |
| CC21 release | 250 | source curve lookup for release seconds exists | validate against original note-off; 82 also modulate decay and sustain |
| CC64 gates | 246 | single-controller group gate and pedal modes; approximate manual legato | distinguish normal sustain, disabled, source legato, overlapping notes and gated releases |
| Proprietary MIDI Expression | 274 | partial/scoped approximation | characterize source curve, velocity, volume/expression relationships |
| Proprietary MIDI Legato | 236 | approximate legato | characterize attack transitions and note priority, no excess gain |
| Keyswitch range (sw_lolast/sw_hilast) | 72 | basic discrete keyswitch; range aliases not in translated whitelist | range semantics and default selection; combined conditions |
| Round robin | 25 | existing sequence support | verify independent sequence/choke interactions |
| Release / release_key | 3,122 / 192 regions | attack and release supported; release_key omitted | distinguish key-up and pedal-delayed release; source gain, release sample timing |
| EG07 pitch modulation | 208 | no matching imported multi-stage pitch envelope | pitch envelope and portamento with controller sources |
| EG06 amplitude modulation | 173 | basic ADSR/hold only | multi-stage envelopes, shapes, curve and event values |
| LFO06 pitch modulation CC22 | 195 | no corresponding imported modulation graph | generalized LFO, phase/frequency/depth/smoothing and controller destinations |
| CC131 attack modulation | 171 | not supported as ordinary MIDI CC | determine virtual event source semantics, no clamping to MIDI CC |
| CC102 attack/release modulation | 101 | not represented as general envelope controller | implement verified envelope modulation paths |
| EQ effect / stage effect | 295 each | Studio has native Stage/EQ but no proven vendor mapping | use native equivalents with explicit parameter mapping and A/B |
| Saturation effect | 14 | not translated as vendor effect | characterize and compare native substitute |
| Choke off_by | 1 | only neutral group/off rules accepted by recovery | actual exclusive-group behavior |
| Limits | 2 over cap | 1,024 zones, 16 groups, 128 voices, 256 MiB bank | benchmark representative large instruments on Intel before final cap |

GUI Standard coverage: EQ 1200–1204, stage controls 36/103 all 295; CC21 249, CC1 244, CC20 242, CC22 233, CC102 230, CC23 220, CC17 50, CC16 16. Parameter labels/context must be mapped per instrument; GUI numbers above 127 and ARIA virtual controllers are not ordinary MIDI CC numbers. 418 lexical opcode keys after expansion (includes curve points, effect/MIDI metadata and partial choir; not 418 distinct DSP features). 108 distinct oncc/curvecc/smoothcc/stepcc lexical modulation keys in resolved definitions. Treat unsupported gates as blocking, not always-on regions. Existing partial imports are not production acceptance.

## Proposed NL3 order (requires approval)
1. NL3.1 scalable immutable region indexing, condition/keyswitch range model, group and independent sequence limits, release vs release_key, note priority and choke. Preserve old preset compatibility; test large synthetic regions, source-like combined conditions, pedal behavior and RT safety.
2. NL3.2 generalized controller curves, events, envelope and LFO modulation, pitch/portamento and dynamics; preserve source defaults, CC1 nonzero floor as Studio policy explicitly separate from ARIA fidelity; characterize virtual controllers against original player.
3. NL3.3 timbral EQ, filter, pan law, stage and saturation equivalents; distinguish exact, native approximation and unsupported. Benchmark on Intel and validate old projects.
4. NL4 local bank-aware translator, strict source provenance and full loss report. NL5 portable registered library and shared samples; NL6 musical A/B acceptance. No production instrument generation yet.

## Remaining NL2 acceptance gates
Run the actual C++ parser with bank context against all 295 programs locally (including legacy XML/case handling); resolve choir macro or quarantine it, inventory inherited conditional combinations, effective polyphony and keyswitch/sequence signatures; classify each effective opcode and virtual controller with verified semantics; report GUI label/ranges and source effect routing; finalize capacity/CPU/RAM budgets and synthetic acceptance fixtures. Current findings are enough to prioritize engineering but not to certify exact ARIA reproduction. No CI build requested for this documentation-only audit; no branch merge.
