# Instant Orchestra IO1 — source audit and recording conversion

Base: GOS7/8 verified commit 87f4c70375a1e85af13bf06a6a05b0040e1c4313.
Scope: privately owned Instant Orchestra definitions; no proprietary assets
or program definitions are included in this repository.

## Source inventory

The supplied Standard bank has SHA-256
`3d092ef4ac8d825387f53f712b2400f29d28d95a4aa3905005744d9b6f735107`.
All 259 unique registrations contain one SFZ element and resolve to a
local definition. There are 356 SFZ files, including includes and unregistered
definitions.

The existing native SFZ parser (ordered bank macros, case-insensitive source
resolution, mixed include roots, 512 include limit) parsed 240/259 programs
unchanged, yielding 13,978 regions and 2,043 distinct recording paths.
The remaining 19 fail on non-comment leading prose or separator lines.
A read-only audit, treating only isolated hyphen separators and the identified
uncommented descriptive line as comments, yielded 259/259 programs,
14,441 provisional regions, 2,156 distinct relative recording paths
and no sampleless regions. Largest mapping: 214 regions. This is dependency
inventory, not a claim of native playback completeness.

| Source suffix | Distinct referenced paths | Proposed format |
|---|---:|---|
| 0001102c | 49 | 16-bit mono, 44.1 kHz LE |
| 0002102c | 2,047 | 16-bit stereo, 44.1 kHz LE |
| 0002182c | 60 | 24-bit stereo, 44.1 kHz LE |

These are suffix-based proposals, not proof of encoding; sample bytes have
not been supplied. Actual sample-root inventory can contain more recordings
than the Standard dependency inventory. Preserve the complete relative tree.

## IO1 converter

The standalone Sample Converter now has a separate Instant Orchestra profile.
Select the original IO sample root, a separate empty output parent, and Analyze.
Valid supported WAV containers use their headers. For raw recordings, audition
and explicitly approve each of the three observed candidate layouts, then
Convert All; the converter skips unapproved/unrecognized raw files. Unknown
suffixes require a separate, independently verified manual batch. Keep the
conversion JSON. The existing family-specific approval, integrity, path,
collision, non-overwrite, and cancellation checks are retained. GPO4/GPO5 and
Custom remain available.

The translator and native library registration will be a separate IO step
after the local conversion receipt confirms the actual source inventory.
IO-specific parser normalization and source modulation/offset semantics
require review, including CC-controlled blends, note/octave offsets, envelopes,
filters, and effects. Keep existing sampler behavior and defer deduplication.
