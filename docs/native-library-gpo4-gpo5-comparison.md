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

NL7.6.1: owner full native audit produced 283 one-to-one candidate pairs:
156 strict identical (all same family), 117 same WAV set but different
native definitions, 10 differing WAV dependencies; 12 GPO4 and 224 GPO5
without same-name match. Curated combined catalog target 646 of 802.
Do not hardcode owner's report or delete any source. Rerun comparison in
this build to persist locally verified signature and preset hash in the
existing catalog. Keep proof through successful verified rescan only if
preset hash unchanged. Default Native Studio hides an available GPO4
version only if an available GPO5 counterpart has the same verified
signature, name and family and passes current filters. Favorite and
current selection exceptions preserve access. Individual package filters,
All Native Versions, legacy view and library manager retain full catalog.
No change to project IDs, preset files, audio pool, or playback engine.
Proof reflects last successful package verification; rescan if files change.
Actual 646 count and browser workflow pending owner testing. Unified not
merged; independent branch reconciliation required.
