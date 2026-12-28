# EXS1 — Apple factory definition compatibility

Baseline: Unified GU1 (including native Garritan library support). Original EXS files and recordings remain read-only and are not included in this repository or build.

Apple factory files in the local audit use a little-endian TBOS/JBOS instrument header word 64, sample reference flag 0x00020000 and zero sample object IDs. Zone references are ordinal group/sample block references, rather than editor IDs. EXS1 recognizes this profile and preserves explicit-ID behavior for other layouts. Missing references remain hard failures. Existing sampler limits, streaming, verified source metadata and review-before-replacement remain in effect.

The local audit of 60 supplied definitions at an 8192-zone parser limit parsed all 60 (7,851 zones, 1,531 sample objects, 394 group objects). 24 have no regions marked unsupported by these checks, 5 have a mixture and 31 have all regions flagged by current playback-rule checks. 2,069 regions were not flagged by these checks, 5,782 were flagged. These counts are definition-only, not verified playable samples. GU1 supports 9,216 regions and 512 groups; no global runtime-limit changes were made.

Unresolved Apple extended loop/trim bounds and combined/channel conditions are retained as unsupported, not guessed. Other unsupported articulations, selection rules, envelopes, crossfades and instrument-wide synthesis parameters retain existing warnings. In particular, consolidated piano tail fields need further investigation and combined plus patches need faithful articulation routing. Do not accept an incomplete piano or combined patch as a finished conversion. Missing recordings are resolved locally by the existing bounded resolver and metadata checks. Local playback and fidelity are unverified.

Regression: synthetic fixtures cover repeated zero sample IDs, non-contiguous group IDs, ordinal reference mapping, missing links, unsupported loop and group conditions, and old fixtures. Optimized parser tests passed locally; ASan/UBSan passed with leak detection disabled because the local environment runs under ptrace. CI tests use synthetic fixtures only. No proprietary source definitions or audio are committed.

Next: verify a single legato/staccato orchestral preset against the installed recordings; extend confirmed Apple group conditions and split-tail loop semantics; then add batch discovery and reporting.
