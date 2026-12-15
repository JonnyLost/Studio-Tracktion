# NL7.4.3 — GPO5 native Offset control

Owner report NL7.4.2: 507 Standard programs, 415 candidates, 92 blocked,
41,831 regions, 12,442 verified paths, zero unprocessed. First errors:
83 source 260 routes (41 with CC119, 36 alone, 4 with CC64, 1 with
random 135, 1 with random 135 and CC119), 3 piano trigger failures,
3 absent CC1 curves, 2 RR coverage, 1 effect macro.

Evidence from owner-provided sources (not distributed): AutoLegato_L
defines offset_oncc260=25000. GUI definitions for brass, choir and GOS
label parameter 260 "Offset" and display a percentage; long-string
controls explicitly initialize set_cc260=64. Layer selection is separate,
using source controller gating. Do not implement 260 as an overlap
detector, a MIDI CC, or a global note delay.

Implementation:
- GPO5 review only, map one source 260 route in addition to one physical
  MIDI CC and one random route. Keep signed frame depth, per-zone
  initial value, and independent instrument override. When source
  default is absent use 64/127 as an explicit review fallback, not
  verified ARIA behavior. UI Build > Advanced > Source Offset; Source
  restores individual defaults. New notes only.
- Schema 18 for source offset or override. Earlier presets remain
  readable. Validate full reachable three-route range before playback
  and use existing immutable prefix preparation and memory limits.
  Suppress redundant native manual legato skip where source 260 is
  authored. No extra allocation or I/O in the audio callback.
- Existing physical CC layer gating and randomization preserved.
  Actual ARIA pitch glide, extended envelopes, GUI timing controls
  and auto-legato behavior are not claimed to be reproduced.
- Synthetic bank import, XML roundtrip and engine render tests added.
  Actual candidate counts, sonic fidelity, and interface review pending.
- No changes to original archives, no factory registration, no merge.
