# NL7.3.3 — Native live controller-layer infrastructure

Baseline: NL7.3.2 bf3224deb9dfab98e7edcf7fa281cb312cd823b1.
No proprietary source definitions or recordings were available for this
change. The feature is opt-in, not a GPO5 translation decision.

## Native live controller layers

In Studio Sampler Build > Advanced > Pedal / layer behavior, choose Live
controller layers. This disables sustain-latching and permits simple
sustained MIDI-controller-gated groups to open or close on physically held
MIDI keys. Each group may include additional physical CC conditions.
This supports native organ registrations and simple controller-selected
string/choir layers. It is not a claim that the original organ or choir
changes layers in this way.

The immutable bank builds a group eligibility mask and CC dependency masks
off-thread. Groups with release triggers, keyswitches, missing/invalid
mappings, one-shots, round robin, choke or explicit source voice quotas
retain their original note-on behavior. No complex folder is partly
reinterpreted. Only indexed banks are eligible. New layers start from
their programmed sample start with a short five-millisecond output ramp;
disabled held layers fade within five milliseconds. Other playing groups
and MIDI channels are unaffected. Release sample selection remains
latched at note-on, as before; no new release-event semantics are inferred
from controller changes. UI edits to registration mappings while notes
are held are not live CC events.

Only changed CC values or controller reset evaluate affected groups.
Unchanged gates do not retrigger. New starts use the held-note velocity
and attack index, limited to the existing active voice budget per CC
event. Under voice saturation the existing voice stealing applies;
unstarted candidates are not queued. This is a bounded implementation,
not a measured callback-time guarantee. No audio-thread allocation is
introduced. Key release, all sound off and policy changes cannot
resurrect held notes.

Schema 16 is emitted only for the new policy. Native piano continues
to use schema 15; ordinary presets retain their prior versions. No
automatic SFZ profile opts into the new policy.

## Tests

Synthetic tests cover independent stop toggles, compound CC gates, other
MIDI channels, duplicate CC values, excluded one-shots, controller reset,
key release, panic, unchanged legacy behavior, allocation guards and
preset schema roundtrip/rejection. Run the complete Intel and Linux CI
and benchmark dense registrations on the target MacBook.

## Remaining source-dependent work

- Custom Organ Console (6,916 parsed regions): establish authored live
  stop and envelope semantics, classify actual groups against the native
  eligibility constraints, compare attack/release timing and measure
  callback costs with real samples.
- Full Organ 2: unresolved effect macro. Do not supply an invented value.
- Strings: virtual controller 135/260 offsets and adaptive envelopes
  require source-defined event semantics and verified sample bounds.
- Choir: trace the six sampleless attack records across three programs,
  plus actual vowel and release behavior. Do not manufacture samples.
- Concert D: retain NL7.3.2's outstanding virtual controller and source
  behavior gates. Body responses remain a separate Department 03 gate.

No library conversion or migration is needed, no private files are
committed, and no Studio Unified merge is authorized.
