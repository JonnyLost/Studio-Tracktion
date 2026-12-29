# EXS5 — manual native performance profiles

Based on accepted EXS4. Uses existing native sampler gates, sample streaming, envelopes and voice limits; no new engine dependency or source audio duplication. Apple performance-engine behavior is not replicated: instead expose verified cohorts as explicitly selectable native MIDI controls.

* Guitar: only recognize a corroborated 7-cohort complementary CC1 map plus six tap cohorts. CC20 selects normal keyboard mode (0–8), strings 1–6 (9–62), taps 7–12 (63–116); acoustic ungrouped low-note chord bank uses 117–127 to avoid double-triggering with strings. CC1 0–79 selects normal and 80–127 selects muted at note-on where authored. Extended rules with unrelated or overlapping group keys remain excluded. Chord banks with nonoverlapping keys retain the default cohort. The source's string allocation, automatic strums and performance scripts are not reproduced. Existing group voice limits and zone ranges are preserved.
* Hand percussion: recognize a complete three-tempo matrix with 3 or 4 articulation rows, matching source group labels, distinct and ordered tempo variants, a single common original trigger note, one-shot unpitched recordings and exact full velocity maps. Expose each group on consecutive notes, starting one semitone below the original source note; the original note remains the middle tempo of the first stroke. No tempo synchronization or automatic rhythmic performance. Native keyboard trigger ranges change intentionally. Report lists every assigned note.
* Mixed hi-hat drum kit: recognize seven labelled openness cohorts with identical complete key/velocity partitions, disjoint from the remaining drums. Manual CC4 chooses bank ID 1–7 at note-on, evenly divided across 0–127. CC4 thresholds are a native approximation; direction and sound must be checked locally. Other kit mappings are preserved. Existing exclusive/choke rules, additional synthesis and modulation remain unresolved; do not imply exact parity.

## Verification
Read-only local audit, 60 supplied definitions / 7,851 zones:
- EXS4: 3,752 unflagged zones; 43 fully unflagged, 2 partial, 15 wholly flagged.
- EXS5: 7,851 structurally unflagged zones, all 60 definitions fully mapped at parser level; all zones also have a nonempty group/zone key and velocity intersection.
- Actual local recordings have not been opened or heard here; file availability, sample metadata, unusual voice behavior, dynamics and fidelity require application verification.

Synthetic parser, native gate playback and save/reopen fixtures added. Local parser and engine test suites passed. No commercial instrument definitions or sample audio included in source control. No change to core audio playback to address the reported mouse glissando distortion; track separately for sampler-wide testing.
