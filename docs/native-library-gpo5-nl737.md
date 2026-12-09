# NL7.3.7 — Responsive native project sample preparation

Baseline NL7.3.5 e809785eeda51bf58eb1a1b59abbe61766e95c42.
NL7.3.6 articulation workflow is separate and not included.

## Implementation

Opening an existing project through File > Open prepares native sampler
states on a background worker before constructing the new Tracktion Edit.
The worker reads the existing project XML, decodes native instrument
definitions, resolves registered media, loads/preloads PCM and primes
streaming pages using the existing sampler preparation path. It does not
create an Edit, touch plugin state, modify a project, or access the UI.
One worker per opening; existing shared sample pool and per-instrument
limits are unchanged. The modal window shows instrument/region counts,
elapsed time and a percentage based on equal-weight instrument and region
completion (not estimated wall-clock time). Cancel during preparation
leaves the existing project installed. The previous project is still
retained in memory, just as in the original synchronous open path.

On the message thread, the completed worker is joined and the preparation
is consumed only for an exact matching serialized native sampler state
and project directory. Entries are consumed individually, including
duplicate instances. An exact match transfers the prepared instrument
without a second sample preparation. No match uses existing synchronous
restore behavior. Project size/modification time are checked before
installation; this is a lightweight change check, not a content hash or
a filesystem lock. Shared PCM references stay alive until consumed or
discarded. Existing ARIA backup/recovery and project replacement behavior
remain intact. The final Tracktion graph, hosted plug-ins, bank indexing,
and UI construction remain on the message thread, with a separate
indeterminate installation status. No claim that all beachballs are gone.

## Tests and local acceptance

Synthetic library fixture verifies exact state matching, duplicate
instances sharing PCM, completed counts, rejection of a changed project
and cancellation. Existing project and library regressions remain active.
On the Intel MacBook:
1. Open the existing seven-instrument GPO4 project via File > Open.
2. Confirm a progress dialog appears during sample preparation; observe
   instrument name, regions, percentage and elapsed time. Move the window
   or use Cancel during this phase; the UI should remain responsive.
3. Reopen and let the project finish. Compare load time and final setup
   pauses separately. Verify all instruments play and sample allocations
   and streaming behavior match the prior build.
4. Check cancellation with a different current project already open.
5. Save a disposable copy, close/reopen, and check missing-media behavior.
6. Test NL7.3.5 piano damping, memory columns and live keyswitch routing
   in this cumulative build.

## Boundaries

Only native sampler media preparation in the interactive existing-project
open path has been moved off-thread. Creation, other restore entry points,
hosted AU initialization, project close, index construction and audio
graph installation can still block. A full asynchronous edit lifecycle
requires Department 01 integration. Do not mutate Tracktion objects on
the sample worker. No source samples or native presets were modified.
No Studio Unified merge authorized.
