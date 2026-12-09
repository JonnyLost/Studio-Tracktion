# NL7.3.8 — Owner acceptance corrections

Baseline: accepted-for-testing NL7.3.6 51e7b66b955868564cb222fc9f327426885a2ea6.
Owner verified opening dialog, restored project, resource columns, C-1
keyboard, note labels, audible physical/virtual/Inspector/dock/Piano Roll
articulations. Physical and onscreen keyswitch states diverged. Moving
notes hit the lead-in warning and rolled back. Save and quit eventually
succeeded but beachballed for roughly a minute each.

## Native articulation

Stopped, non-rendering MIDI audition shares keyswitch selection across
all channels only for banks with no explicitly channel-bound keyswitch
groups. Ordinary musical MIDI and sequenced playback preserve channels.
During playback/recording the merged MIDI path cannot yet distinguish
all live and sequence sources; no general shared-live claim in that mode.
Generated keyswitches are at the assigned note onset, with a positive
pulse length bounded by the next onset/end. Native render processing
applies same-frame switch events before musical attacks, with a bounded
4096-event budget and no allocation or host buffer modification.
Standard MIDI export inserts generated switch messages before musical
notes at equal timestamps. Existing earlier generated events remain
valid until edited. Notes can be assigned at the beginning of a clip.
True conflicting simultaneous assignments, manual switches, invalid
mapping and unsupported clip modes are rejected, with status-bar
feedback rather than a modal warning. No independent per-note channel
allocation, host/CC articulation expansion or continuous seek claimed.

## Project lifecycle

Prepare native states by presence of their private serialized state
property rather than case-sensitive plugin type. Show track name during
definition decoding; display actual instrument/region completion and
number prepared during installation. Count consumed preparations and
log background vs install time. Reuse the already parsed worker XML
for ARIA state capture instead of parsing it a second time on the UI
thread. Tracktion retains its standard load path. Index sample reuse
candidates by file path rather than scan unrelated regions for every
entry. Existing source checks, budgets and priming remain.

Save and Save-and-Quit now paint an indeterminate status before
Tracktion's synchronous state flush/write and a separate closing phase.
A failed save must not be treated as permission to quit. Tracktion
requires Edit teardown on the message thread (pinned source
c6293127cdc0a8488aea2ae0907f4709ee89c228, Edit::~Edit); do not move
live Edit/Audio Unit work to a worker. The feedback can stop animating
during these operations. Save and shutdown bottlenecks remain unmeasured
on the owner's machine; no claim of eliminating their beachballs.
Local Studio/workflow-timing.log in JUCE userApplicationDataDirectory
records recording finalisation, Tracktion save, opening stages,
prepared/reused counts, UI detachment and total window/engine teardown.
The log has bounded retention and contains no preset data/sample paths.
No proprietary assets changed or merged.

## Acceptance

1. With transport stopped, select Pizzicato from Oxygen and play
   onscreen; select Tremolo onscreen and play Oxygen, and reverse.
2. Assign first note in a linear clip, move/quantize to its first beat,
   play, undo/redo, save/reopen; test two incompatible chord assignments.
3. Check generated MIDI export and first-beat audio selection.
4. Open existing seven-instrument project and note actual prepared count.
5. Save and quit; record separate elapsed durations and review
   workflow-timing.log if pauses remain.
6. Retest NL7.3.5 piano and resource changes; no Unified merge.
