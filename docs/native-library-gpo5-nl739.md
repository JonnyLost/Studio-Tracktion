# NL7.3.9 — Project lifecycle performance

Baseline NL7.3.8 d0e3416c04d724fe8f2853e7b791841d04fecb36.
Owner log December 9: background 47.826 s, installation 35.350 s
(35.029 s Tracktion construction; 0.318 s audio setup), prepared/reused
7/7. Save 40.936 s, save before quit 41.175 s, teardown 1.663 s.
No sample reconversion. Root cause hypothesis: expensive JUCE XML
attribute decoding. The pinned parser appends every escaped fragment
to an expanding String; String::appendCharPointer finds its previous
terminator and reallocates as needed. Embedded native sampler XML
contains many thousands of escaped entities. Tracktion also parses
saved XML when constructing an EditSnapshot for its save API.

## Candidate fixes
- Narrow JUCE optimization at configure time: original plain-attribute
  fast path; decode escaped spans into an amortized-growing UTF-8
  MemoryOutputStream, using the original readEntity implementation.
  One final append instead of repeated growing-String appends. No
  project-format changes or library/preset migration.
- Reuse prepared project XML when constructing the Tracktion Edit using
  the pinned loader's public legacy normalization and Edit::Options
  sequence; preserve original file retriever, project identity rules,
  ARIA backup and exact prepared-instrument matching.
- Save-and-quit skips a redundant write only after an explicit successful
  save in this open session, stopped/clean transport, and exact equality
  of the fully flushed current project XML with disk. Hosted plugin
  state is flushed too. Mismatch, failure or unknown state saves normally.
  Explicit Save remains the original Tracktion transactional save.
- Remove misleading 0% on synchronous save. Main-thread plugin/graph
  operations retain their original thread affinity. No claim of
  fully asynchronous saving or third-party AU optimization.
- Local timing log separates XML parse, discovery, native definition
  decode and sample/cache preparation; edit normalization and
  construction; save snapshot creation, individual plugin state
  flushes, XML serialization/write, and snapshot refresh. The log may
  contain plugin product names but no state payload or media paths.

## Dependency build decision
CMake applies exact-anchor reversible edits to a **dedicated** pinned
Tracktion checkout (c6293127cdc0a8488aea2ae0907f4709ee89c228, JUCE
7ff644f65d7daa1428c34b9738ebb5c449dc9172). No external repository is
modified remotely. Use a separate checkout per build; do not build
concurrently from the same checkout. STUDIO_OPTIMIZE_PROJECT_XML=OFF
and STUDIO_LIFECYCLE_PROBES=OFF restore the matched upstream blocks.
Unexpected source anchors fail configure rather than guessing. These
are downstream GPL-compatible source adaptations, not an upstream fix.
Review before updating dependencies or integrating into Unified.

## Verification
StudioProjectXml creates synthetic embedded definitions with 7, 32,
100 instruments x 805 regions and one 8192-region instrument; records
write/parse times and exact XML round-trip. Escaped entities, Unicode,
and line endings are checked. A 30 s parse ceiling is a broad
regression guard, not the owner latency target. Build opt-out baseline
and candidate in separate dedicated checkouts; --small compares
7 x 100 regions. Existing application/library/ARIA tests remain. The instrument-workspace
review now opens the persisted fixture through the prepared-XML path
and requires all native states to be consumed before checking restored
instrument identity, mapping, keyswitch and workspace state.
Actual owner project acceptance still required. Target opening <10 s,
saving <2 s, shutdown <5 s; no claimed hardware measurements yet.
No proprietary material, project file or Unified merge.
