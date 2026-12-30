# EXS7: modern Apple ordinal zone records

Local definition-only audit: 595 EXS files (545 Logic, 50 GarageBand). 79 definitions
were rejected for repeated zone ID zero. All 79 have the recognized Apple ordinal
sample-reference layout, TBOS zone records of 148 bytes, header flags 0, 1 or 2049,
and distinct zone bodies. Some also have nonzero unique editor IDs.

Retain file order and allow repeated zero IDs only in this precise profile;
negative and repeated nonzero IDs, identical zone bodies, legacy duplicate IDs,
invalid links and invalid bounds are still rejected. Do not change the source files.

Before/after parser audit: 77 now have complete supported definition mappings,
2 parse but retain unsupported zones, and 516 other definitions have unchanged
parser status and counts. Actual media availability and playback remain to be
verified by local import. No proprietary definitions or recordings are included.
Synthetic tests cover acceptance and rejection of duplicate, invalid and missing
references.
