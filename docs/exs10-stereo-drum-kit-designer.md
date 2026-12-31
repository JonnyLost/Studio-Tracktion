# EXS10 — Stereo Drum Kit Designer recovery

EXS9 is the baseline. Older stereo kit definitions have a complete
seven-bank hi-hat openness matrix with a corroborated 120-byte group layout.
Extend the existing CC4 note-on profile to those layouts where each bank
has identical keys and a complete, non-overlapping velocity partition.
Ordinary drum notes and every authored zone remain unchanged. This is a
manual seven-band CC4 approximation, not Apple's pedal DSP or continuous
transition behavior. Existing source choke/exclusive-group and other
untranslated performance rules remain reported; they are not reconstructed.

Recognize the alternate edited single-snare header only when the entire
definition has the observed one-group/one-recording ordinal layout, the
specific header flags, and the unpitched single-note zone record shape.
Legacy explicit-ID parsing is unchanged otherwise.

The local definition-only audit of 595 source definitions identifies 17
newly complete candidates (15 full stereo kits, two standalone snares,
26,207 zones). The other definitions did not change. This validates
mapping coverage, not the availability of local recordings or actual audio
playback. Complex brush, nonmatching selector layouts, overlapping
velocity rules and other unsupported definitions remain blocked.

Synthetic parser and native conversion tests cover alternate stereo kit
profiles, rejection of unknown/overlapping banks, edited snare ordinal
references, and preset persistence. The user-provided original definitions
and recordings are not included in the repository.
