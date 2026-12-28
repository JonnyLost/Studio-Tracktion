# EXS3 — advanced instrument programming

Build on accepted EXS2 (a18bffe). No changes to the core sampler engine, recordings, or Apple source definitions. Native preset conversion references local files as before.

* Apple group envelope offsets within documented bounds are applied to the EXS2 amplitude profile as milliseconds (attack, decay, release) or sustain percentage points. Clamp at native bounds. Without a verified base envelope the offset is not applied. This is an approximate mapping to the same envelope profile accepted in EXS2; Apple envelope naming differs across documentation, and exact curves DSP and sample-level output are not proven.
* Group voice limits use the existing independent native source-polyphony scopes, capped at 128. Exclusive classes remain unresolved; do not simulate them by choking every note in a group.
* Release-trigger groups use native physical key-up, not deferred sustain-release. Release-trigger decay-time curves are still flagged, not inferred.
* An empty forward loop exactly at its source end is interpreted as unlooped only when the referenced source's frame count matches; normal import still verifies file metadata. This recovers 25 bass regions. Split sustain segments and tail positions in consolidated pianos remain flagged.
* Positive classic instrument crossfade amount is translated conservatively for contiguous velocity stacks with identical key ranges in one group, with expansion bounded to half each adjacent layer. Only the existing equal-power native curve is used; it is an approximation, not a replication of source curve type. Group-specific crossfade encoding, source-select modulation routes, live controller fades, and ambiguous stacks remain unresolved. The supplied local instrument archive contains no positive classic crossfade amount, so this path is synthetic-tested only.

## Local read-only audit

60 definitions / 7,851 regions parsed. 3,257 regions unflagged (EXS2: 3,232); 41 definitions with all regions unflagged, four partial, 15 entirely flagged. 1,824 unflagged regions have group envelope offsets, 1,739 have group voice limits, 77 have release triggers. Counts are parser-level, not actual audio or completeness validation. No commercial definitions or sample audio in source control.

Synthetic tests cover signed offsets, voice limits, exact-EOF empty loop, adjacent velocity fades, native import/persistence. Full app build and user playback checks remain separate. Suggested tests: French Horns+ (including staccato release), Fingerstyle Electric Bass (previously excluded zones), release-triggered instruments with sustain pedal.

References for parameter units and behavior:
- https://c7.zzounds.com/media/LogicPro7_PlugInReference-25e92e5f07cddd20f0a626405ebbf187.pdf#page=567
- https://help.apple.com/logicpro/mac/10.4/en.lproj/lgsifc861a0d.html
- https://help.apple.com/logicpro/mac/10.4/en.lproj/lgsifc8649f5.html
- https://github.com/git-moss/ConvertWithMoss/tree/main/src/main/java/de/mossgrabers/convertwithmoss/format/exs (binary field layout, independently implemented)
