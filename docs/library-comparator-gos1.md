# GOS1 — read-only comparative library audit

Separate development branch from the verified NL7.4.8.1 baseline.
Standalone native Intel macOS utility, not a change to the DAW or importer.
Select standalone GOS_Samples and GPO5 Converted Samples (entire WAV root).
Save a new JSON report outside both roots. No source files or audio uploaded,
written, moved or deduplicated. No subscriptions or external services used.

Scan validated 16/24-bit mono/stereo PCM WAVs in bounded chunks. Non-PCM,
unsupported container/encoding or corrupt WAV is explicitly unreadable.
Reject nested roots and symlinks. Exact PCM normalized to signed 24-bit;
rate, channel count and frame count must match. A 64-bit FNV index is
only a lookup accelerator; full sample equality establishes exact audio.
Full WAV byte comparison distinguishes header/metadata differences.
Exact counterpart searches work across renamed files in both directions.
Path-based matches use normalized basename and known Garritan suffixes,
never arbitrary fuzzy renaming. Up to eight candidates per non-exact file.
Aligned correlation, least-squares gain, residual, peak, RMS and DC are
evidence for possible gain/polarity or processing differences. Different
lengths compare only shared prefix at matching rate and channel count.
No sample-rate conversion, offset alignment, spectral/EQ identification,
or proof of source lineage in this milestone. Identical PCM does not prove
identical playback programming. Unmatched is not proof of exclusive audio.
Exact WAV vs exact PCM are overlapping subsets of exact audio coverage.
A-to-B and B-to-A file counts are not unique recording counts.

Synthetic tests cover renamed WAV, changed bit depth/header, gain,
polarity, length, unmatched, corrupt WAV, fingerprint collision,
cancellation and nested roots. Actual owner library comparison pending.
No storage-saving claim or deletion recommendation until a separate
verified library assembly and dependency audit.
