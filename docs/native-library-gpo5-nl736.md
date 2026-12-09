# NL7.3.6 — Native articulation workflow, first implementation

Baseline NL7.3.7 ea7612377c60cb0cbc7d9c2d3bce5e002c3b615f.
Includes NL7.3.5 piano/diagnostic fixes and NL7.3.7 preparation.

Native Inspector and dock indicators now read actual channel-specific
keyswitch meters. Native omni UI commands retain all-channel routing.
Immutable per-channel alias tables reserve available MIDI notes 0–11
(C-1 with C4=60) in group order; authored switch domains and all mapped
musical pitches take precedence, including missing samples. More than
12 techniques require original keys/pads. Aliases apply to all native
input events including recorded low notes; exported raw aliases are
not translated to vendor pitches. The virtual keyboard extends to C-1
for eligible native instruments; scroll left to access blue labels.

Native sampler keyswitches matching the clip channel are available via
Piano Roll Articulation dropdown and right-click Set articulation.
Selected notes store ID, name, original switch pitch, value and channel.
Generated short MIDI pulses stay in the real sequence for playback and
MIDI export and are hidden from musical selection. Piano Roll
move/resize, delete and quantize rebuild pulses in the same undo
transaction. Unassigned notes inherit. Chords can share a switch;
conflicting simultaneous switches are rejected. A small lead-in is
required before an assigned note; existing conflicting manual switches
are rejected rather than removed. Existing draw/insert workflow remains.
Studio's tag-copy helper preserves assignment metadata. Additional
region-level copy/trim/merge/channel-change validation is required.

Playback started through Studio's Play command restores the latest
eligible generated or authored keyswitch on each channel. The pending
revision-bound command is consumed after engine reset on the first
playing callback, before ordinary MIDI processing. The sequence owns
events at the exact start position. This is not continuous seek, loop,
offline bounce or arbitrary external transport chase.

Not complete: exact clip-start notes, CC/compound and hosted per-note
mappings, groove, looping, takes, MPE, arbitrary overlapping clips,
full hosted Inspector synchronization and CC readback.
No claim of full Logic-equivalent articulation architecture.

Tests: synthetic alias collision and actual original-pitch behavior,
app review fixture for per-note generation, move and clear. Owner should
test Cello 2 Solo KS from the Inspector, dock, original hardware keys
and C-1 aliases; assign notes after lead-in in a disposable linear clip;
test playback, labels, move, quantize, undo/redo, save/reopen and export.
Retest NL7.3.5/7.3.7 in the cumulative Release build. No private files
modified or committed; no Unified merge.
