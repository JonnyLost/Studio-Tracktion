# EXS9 — linked round-robin groups

EXS8 remains the baseline. EXS9 recognizes the bounded Apple condition-2
group-predecessor layout: separate roots, one successor per group, no cycles,
complete equal effective note/velocity partitions, and no overlap between
chains. It then assigns native note/velocity sequence counters. Other
conditions and legacy EXS sequence paths are unchanged. Missing takes and
ambiguous chains remain rejected by the complete-only importer.

The local definition-only audit found five previously blocked GarageBand
drum-kit definitions with complete linked chains (188 total zones).
This is not an audio verification or guarantee of a successful installation.
The remaining unresolved source conditions, choke behavior, global group
sequence semantics and synthesis parameters are not reconstructed. Native
per-range counters approximate the source group engine. No third-party
definitions or recordings are included in this commit.

Synthetic regressions cover two independent chains with nonordinal editor
IDs, malformed links, unequal coverage, overlapping chains, branching, and
native preset persistence. Intel macOS and Linux CI are required before
release.
