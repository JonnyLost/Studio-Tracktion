# NL7.4.6 — choir source repair, not a new voice allocator

Baseline a848ab5: owner NL7.4.5 report 501/507 review candidates.
Tenors Aah 28 playable + 2 omitted; Tenors KS 66 + 2; Full Choir KS
588 + 2. All three reported mixed default and explicit ungrouped
polyphony. Inspection of the exact local Standard bank, definitions
and shared included tenor Aah mapping shows uniform polyphony 128.
The apparent mismatch occurs because polyphony is counted before
the sampleless region is omitted and the ungrouped region count is
incremented only for surviving mappings.

In the local mapping an active MIDI 58 region has an inline comment
hiding the final sample and loop-end opcodes. It occurs once each
in the normal and legato gate. Unlike intentionally fully commented
regions, the active region is incomplete. The local verified receipt
contains the exact referenced 148070-frame stereo 16-bit/44.1 kHz
recording, with the authored loop endpoint within its frame range.

This review-only correction requires exact bank, definition, include
and receipt checksums, expected path, exactly two matching sampleless
regions, complementary CC64 gates, expected loop start and uniform
polyphony. Restore only the two hidden authored fields in memory.
Preserve all existing regions, including note 58's overlap with the
adjacent mapping; intended original audible behavior is not verified.
Normal PCM verification, loop checks and fail-closed importer rules
remain active. No source file edits or sample generation. Full Choir
KS uses existing compact streaming and shared maximum preload.
No new preset schema or voice allocator changes. No GPO4 change.

Synthetic tests exercise refusal without repair, full region coverage,
128-voice setting, exact inclusive SFZ loop conversion, preset reopen
and rejection of a changed gate. Expected candidate sizes 30/68/590,
subject to actual owner translation and audition. Three concert
pianos remain blocked; no assertion of complete musical fidelity.
No merge or factory registration.

CI correction: match the parser's normalized pitch_keycenter/lokey/hikey
rather than the consumed key shorthand. Preserve exact note-58 coverage.
Print the underlying importer error on synthetic choir failure.
