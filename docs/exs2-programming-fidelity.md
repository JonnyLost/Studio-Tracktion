# EXS2 — amplitude and articulation programming fidelity

Baseline EXS1, Unified GU1. Original user-local recordings and definitions are unchanged and not committed or packaged.

## Native conversion

For the verified Apple factory profile, classic parameter blocks of 304 or 1108 bytes are recognized, with bounded structure checks and unique IDs. Known amplitude parameters include master level (accepted range -60..0 dB), attack, decay, sustain, release, optional hold, and velocity sensitivity. The amplitude timing uses a calibrated approximate fourth-power knob law (10 seconds maximum); this is not exact Logic DSP. High-velocity attack time is used when low/high times differ. Unknown/malformed data retains native defaults. Positive master values are not automatically boosted. Other group envelope-offset units, filters, dynamic crossfades, modulation and extended playback remain unresolved. Consolidated piano tail fields are not reconstructed or guessed.

Source articulation ID rules are translated only when every referenced zone uses articulation ID selection, the supported IDs fit within an unused low-note range of at most 12 notes, and other unsupported group rules remain excluded. IDs are sorted onto native MIDI notes 0 onward; the lowest supported source ID is the default. This is a new Studio control mapping, not an original Apple keyswitch assignment. Multiple layers sharing one source ID share one keyswitch. Mixed articulation/channel/normal routing, colliding ranges and unsupported combined conditions are not guessed. Review lists assigned keys and flags any partial imports.

## Local definition audit (not playback)

60/60 definitions parsed, 7,851 regions; 3,232 regions not flagged by the current parser checks versus 2,069 in EXS1. Forty definitions have no regions marked unsupported (previously 24); five have partial regions and fifteen have all flagged. Native playback remains to be tested. Fifty-eight definitions supplied all three amplitude parameter classes; sixteen definitions received native articulation maps, including all eight combined orchestral patches. French Horns+ has 76/76 unflagged regions across three articulation IDs. The native sample resolver and metadata validation are unchanged; actual recordings can still be absent, mismatched, or unsupported.

Optimized synthetic parser tests and ASan/UBSan locally pass (leak detection disabled due ptrace limitation). Added CI app integration coverage for amplitude and articulation mapping and preset persistence using a synthetic EXS and streamed synthetic WAV fixture. No commercial format files are included. Remaining: compare source and native audio at identical velocities, verify these approximate envelopes/master levels, recover dynamic crossfades/group-envelope offsets, piano split-tail semantics and mixed conditions before batch acceptance.

Field-layout references: https://github.com/git-moss/ConvertWithMoss/tree/main/src/main/java/de/mossgrabers/convertwithmoss/format/exs (parameter IDs, condition types, calibrated envelope knob timing) and https://github.com/asatamax/tonverk-elmulti-converter/blob/main/docs/EXS24_FORMAT_SPEC.md . Original native implementation, no external parser dependency.
