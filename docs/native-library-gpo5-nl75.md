# NL7.5 — GPO5 Standard portable library assembly

Baseline b6f8987 (NL7.4.8.1 verified Intel and Linux). Owner's complete
Standard translation report: 507/507, 60,777 regions, 14,342 referenced
recording paths, 14,193 distinct WAV SHA-256 values; no omitted or
unavailable regions. Exact report SHA-256
4d25cc46a66df46bb28b970b9a8fc8fbcc9494445dd8533561f913187bd2e4aa.
Aggregate conversion SHA-256
9e4c3cd65fa626aeb4aa87d224a0e0d32a2397134604ad35fd0cb1a36b0f8e7e.
All recording hashes reconcile with the aggregate receipt.
Estimated PCM 11,432,440,850 bytes in deduplicated pool (10.65 GiB),
126,549,818 PCM bytes saved; actual WAV and preset bytes measured locally.

Use Import Instruments > Assemble GPO4 / GPO5 Library.
Choose the complete NL7.4.8.1 review directory (Translation Report.xml
and all 507 candidate presets), converted WAV root, verified conversion
JSON, and separate existing destination parent. The report determines
the profile. GPO4's existing NL4.3 workflow remains supported.

Verify complete accepted GPO5 inventory, exact bank hash, approved
review, aggregate receipt and media/preset checksums. Copy full WAV
bytes into a SHA-256-named pool. Preserve all preset zone attributes
except path relocation, library identity and portable display preset
name. Reopen every staged preset with native streaming and validate
all sample dependencies before publishing GPO5 Standard. Do not replace
an existing library. Retain original inputs. No cross-library dedup or
deletion in this milestone. Manifest includes review provenance,
counts, storage and musicalReview=pending. GPO5 family fallback uses
authored ordered bank hierarchy; separate GOS browser family retained.

Actual assembly runs on the owner's Mac, not GitHub CI; review presets
and WAVs not uploaded. Validate actual manifest, 507 portable presets,
14,193 unique WAV files and elapsed/storage report before NL7.6.
Registration infrastructure is reused but owner registration/relocation
and musical audition are later acceptance gates. Four original string
body impulses remain unrecovered. No claim of exact ARIA emulation.

Synthetic tests cover GPO5 aggregate receipt/profile selection,
production inventory rejection, approval gate, portable deduplication,
integrity and bank hierarchy. Existing GPO4 regression tests remain.

NL7.5.1: Intel CI exposed an ancestor-alias mismatch in review directory
validation. Canonicalize the directory and rebase its already-validated
relative report path together. Preserve rejection of reports outside the
review and symlinks inside it. Added an explicit ancestor alias regression.

NL7.5.2: owner screenshot confirms report found but header gate failed.
Rechecked actual accepted owner report SHA above: all header fields match,
507 candidates, 0 blocked/unprocessed, 14342 verified recordings. Exact
selected local report unknown; earlier reviews have the same folder naming.
Choose the XML directly and preflight report revision, counts, approval,
rows and presence of candidate presets before asking for sample roots.
Show every header mismatch and selected path. Keep all production gates,
checksum verification and staging unchanged. Tests assert old revision
and incomplete inventory diagnostics. No source files committed.

NL7.5.3: owner passed report preflight but hit combined preset integrity
error. Preserve all checks, identify the individual candidate, exact
failure type, expected/actual SHA-256 and byte count. Validate candidates
before WAV hashing, then recheck before rewriting. Synthetic tests verify
changed and missing preset diagnostics. Actual owner file mismatch not yet
identified; no automatic checksum replacement or source modifications.

NL7.5.4: owner read-only audit confirmed 506 candidates passed, zero detected
checksum mismatches, missing/unsafe or read failures; one size failure.
Custom Organ Console is 45,276,445 bytes, 6,916 regions, 432 groups, 1,302
recordings. Its SHA-256 was not checked by the audit because size failed
first. Sampler already supports 128 MiB from schema 14; assembly and
registration incorrectly used legacy 40 MiB. Share existing sampler limits
in header, enforce schema-specific bounds across candidate read, staged
write/readback and registration, retain all checksum and region checks.
Synthetic regression exercises the observed size for schema 14 and rejects
same size for schema 13. Actual organ bytes and full assembly pending.

NL7.5.4 follow-up: Linux passed; Intel compiled but StudioGarritanLibrary
hit its 60-second timeout (no failed assertion). The exact timeout point
was not logged. Replace giant comment with 6,916 moderate-sized synthetic
XML elements at the same 45,276,445-byte size; retain SHA-256, expanded
schema acceptance and legacy rejection. Add stderr progress markers and
bound the extended test to 180 seconds. No production code changes.
