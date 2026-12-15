# NL7.4.8 — Concert D native review

Baseline 6d908db; NL7.4.7 owner report 506/507. Exact Standard bank and
Concert D definition SHA scope the adaptation. Source audit: 1584 attack
regions (792 each pedal-up/down), 639 release regions (keys 21–91, nine
velocity layers). All 1143 distinct referenced paths exist in the verified
conversion inventory. Estimated compact per-recording float PCM/cache
upper bound approximately 214.3 MiB, below 256 MiB instrument ceiling.
Actual PCM validation, streaming and memory checks remain mandatory.

Schema 20 persists three rt_decayN dB/s rates and two segment durations.
Per-held-note timestamp is latched at note-on; elapsed rendered time at
release/damper closure computes cumulative attenuation with bounded
arithmetic at trigger, not per sample. Reference: https://sfzformat.com/opcodes/rt_decayN/
Existing piano sustain defers release until damper closure, original
pedal-up/down attack conditions retained. Retrigger policy uses latest
strike, not an exact ARIA multi-strike history. No new callback allocation.
Negative rates not supported in this scoped import; all source rates positive.

Release Volume=127 (no extra attenuation), Release Decay=44 (curve 10
between 40/60, 3.04 seconds + 0.01 base), Release Xfade=63.5 (zero
bipolar offset), Dynamic Range=63.5 (unity curve) fixed at source defaults.
Native linear attack/decay envelope approximates original shapes.
No actual virtual knob implementation; exact voice stealing, one-shot
attack behavior, pedal/restrike response and musical fidelity remain
review items. Every original key/velocity/sample mapping is retained;
no invented release samples outside authored 21–91 range.

Synthetic regression tests cover source-decay import, save/reload,
incomplete mapping rejection, pedal-selected attacks, timed release
gain and pedal-up release scheduling. Target 507/507 review candidates;
not a claim of identical ARIA sound. No increased memory ceiling,
factory registration, private recordings or source files committed.
