# NL7.6 — library identification and conservative comparison

Browser dropdown includes GPO4 Standard, GPO5 Standard and other registered
native packages. Each registered preset row identifies its source package
instead of repeating Studio Sampler. Existing stable IDs, favorites and
files unchanged; same-name rows remain selectable. Search includes package.

In Sample Library Manager, open Manage library and click Compare GPO4 /
GPO5. Both packages must be registered and online. Background worker
verifies manifests, all exact WAV checksums and preset checksums, then
compares same-name candidate pairs. Strict native XML signature excludes
only root display/provenance/dirty fields. Retain schema, group names,
settings, zone order and all mappings. Report identical definition+WAV
dependencies, same WAV set with different definition, differing WAV
dependencies, and no same-name candidate. A differing hash may mean
different WAV metadata rather than different audio. No-name-match is not
proof of exclusivity. Multiple candidates counted as pairs. Save a unique
XML report on Desktop; no source files modified or automatically hidden.
Further decoded PCM comparison and curated view pending actual audit.

Current verified NL7.5.4 baseline 852e6c5. Unified independently diverged;
reconcile via separately tested integration after acceptance. Do not merge
until tested. Actual local packages unavailable in CI.
