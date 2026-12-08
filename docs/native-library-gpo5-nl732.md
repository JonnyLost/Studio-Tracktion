# NL7.3.2 — Opt-in native piano pedal and release policy

Baseline: NL7.3.1 09d10ac75a79515caa831f618f21d7f1b64d249c.

This is a reusable native sampler capability, not a claim of Concert D
translation or ARIA equivalence. The original SFZ definitions, GUI
configuration and actual audio are not available to this implementation.
The accepted 15,858 recovered recordings remain untouched.

## Native piano mode

In Build > Advanced > Pedal behavior, select Native piano explicitly.
Standard sustain, disabled and orchestral legato are retained. Piano mode
uses the existing 128-voice limit, source quotas and voice stealing.
Released strikes on a repeated pitch can overlap under sustain. A pedal
lift damps released pitches, but an actively held key keeps that pitch
undamped. Duplicate note-on without an intervening key-up retains the
existing replacement rule. A damper release sample is selected once for the
latest strike, not once per surviving voice; physical key release retains
its separate event. Release sample velocity remains the original strike
velocity. The native rule does not model arbitrary overlapping MIDI note-on
stacks, continuous half-pedal, sympathetic resonance or repedaling.

For native piano mode, standard physical MIDI CC64 and CC67 release-layer
conditions are evaluated at the release event; other controller conditions
and articulation selection remain latched at note-on. Attack-layer
conditions still use the current values at note-on, enabling authored
soft-pedal sample selection without inventing a global gain change.
Legacy pedal modes keep all existing release gates and retrigger behavior.
Changing into or out of piano mode clears active voices and held release
snapshots while retaining MIDI controller state.

Schema 15 is emitted only when native piano mode is selected. Schema 14
and older instruments retain their existing encoding and playback.
A mode-3 field in a pre-15 document is rejected. No new audio-thread
allocation, file I/O or unbounded note-stack storage is introduced.

## Verification

New synthetic tests exercise event-time CC64 and CC67 gates, latched
non-pedal CC conditions, repeated-note sustain, held-key pedal lift,
single release per damped pitch, duplicate events, all sound off, policy
switches, unchanged legacy retrigger and schema roundtrip/rejection.
Run full Linux and Intel workflows before product-owner testing.

## Concert D remaining gates

The existing parser enumerates 2,223 regions; native import is not yet
accepted. The private SFZ/GUI audit must establish exact semantics of
virtual CC256–259, release gain/timing, soft-pedal layers and resonance
routes before connecting them to this infrastructure. Do not treat
virtual CC identifiers as ordinary MIDI CCs or silently ignore them.
No original-player comparison, physical resonance model or half-pedal
mapping was performed here. Validate actual sample availability, the
native region count, pedal events, repeated notes, dynamic response,
streaming and CPU/memory on the owner's Intel MacBook. No Studio Unified
merge or private sample distribution is authorized.
