# EXS11 — Keyboard guitars and isolated percussion strokes

Starting from verified EXS10. The local definition-only audit of all 595
provided Apple EXS definitions identifies six additional complete mapping
candidates, with 274 zones total: three keyboard guitars (106 zones),
Cajon Bass (45), Cajon Snare (95), and Chimes (28). Existing mappings retain
their previous coverage. No vendor definitions or recordings are committed.

The guitar profile accepts only the audited two-bank group layout with
matching nonoverlapping key/velocity coverage. Original CC1 thresholds
(0–79 normal, 80–127 muted) remain note-on conditions.

The Cajon and Chimes profiles require the complete, named variant sets,
specific binary layouts, no unknown group conditions, and one complete
velocity partition per variant. Manual native MIDI notes begin at 36,
preserving recorded regions and one-shot versus gated behavior. Automatic
Apple stroke/tempo performance logic is not reproduced; source playback
behavior must be auditioned in Studio. Reverse/non-forward loops, ambiguous
round robins and other unresolved rules remain blocked; missing samples are
not substituted. Previously installed presets are reused on reimport.

Synthetic parser tests exercise complete and malformed profiles, including
incomplete velocity coverage, unknown fields, and reverse playback.
