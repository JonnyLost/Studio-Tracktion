# NL7.3.5 — Product-owner corrections, first pass

Baseline: NL7.3.4 8aca3e5b6ff2381b51759be289fc72a58e01da31.
December 8 owner testing: native GPO4 project loaded but beachball and no
progress; Steinway streamed 134 recordings (35.1 MB resident, 105.4 MB
cache, 511.9 MB full decoded streamed audio, zero reported misses/errors).
Standard sustain approximately 50 repeated strikes without distortion;
Native piano distorted near strike 13 even with the mixer fader at -12 dB.
Both modes preserved physically held keys on pedal lift. Solo flute and
cello response subjectively excellent and wider mod-wheel dynamics than
ARIA. Native UI articulation buttons did not change perceived sound.

## Implemented candidate corrections

- Native piano only: each restrike halves earlier released same-pitch
  voices' target amplitude with a 5 ms ramp. Retire below 1/32 target.
  Does not modify the authored ADSR, incoming strike gain, other pitches,
  channel fader, Standard sustain, or orchestral expression. This is an
  empirical string-energy approximation, not a proof of clipping or
  physical acoustic equivalence. Synthetic 50-strike regression verifies
  bounded accumulation, voice retirement, held-key response and no
  allocation. Rapid pathological MIDI events or other layers can still
  exceed internal headroom; retest actual Steinway with both modes.
- Resource Inspector: dedicated numeric columns for resident sample PCM,
  cache allocation, and full decoded streaming audio. Total RAM includes
  sample/cache allocations; shared recordings can appear in multiple
  tracks. Stream audio is not additional RAM or live disk traffic.
  Numeric sorting and explicit tooltip definitions.
- Native omni keyswitch UI commands: route to every MIDI channel for an
  omni group instead of defaulting to channel 1. Explicitly authored
  channel mappings and CC commands remain unchanged; direct MIDI note
  switches remain channel-specific. This addresses one confirmed routing
  discrepancy, not a verified explanation of the owner's observed failure.
  Queue capacity checked for the complete command. Test dock and Inspector
  on the actual Cello 2 Solo KS, with physical keyboard and onscreen MIDI.
  The existing synthetic UI test now checks channels 1, 2 and 16.

## Remaining work

Nonblocking project loading with truthful progress requires Department 01
project lifecycle integration and safe off-thread preparation; a progress
overlay on a blocked message thread would not resolve the beachball.
Per-note articulation identity, playback chase, editing, MIDI export,
and a standardized C-1 UI/physical keyboard mapping need a separate
coordinated implementation. Preserve authored MIDI pitches and protect
musical low notes from accidental keyswitch collisions. Synchronize
Inspector, dock and actual sampler selection; verify exact source mapping
and physical MIDI routing before declaring keyswitch issue fixed.
The new columns and piano correction also require local acceptance.

Future Enhanced Instruments: paired vibrato/non-vibrato samples with
continuous independently controllable crossfade, matching/calibration,
shared sample references and explicit voice/cache budget. Defer until
faithful native library assembly. No proprietary assets, sample
conversions, library migration or Unified merge in this milestone.
