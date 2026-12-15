# NL7.4.7 — first concert piano review pass

Baseline 1e6fb62; owner NL7.4.6 report 504/507, all choir candidates.
Inspected the three exact original SFZ definitions in the owner archive.
Intimate D and Resonant B each contain 792 attack regions (88 keys,
nine contiguous velocity layers, MIDI velocity 2–127); Concert D
has 1584 attack regions (pedal up/down) and 639 release regions.

This pass scopes an in-memory review adaptation to exact Standard bank
and the two attack-only definition hashes. Preserve sample names,
pitches, loop bounds, key/velocity coverage and three-voice per-note
quota; use existing native piano mode, 128 voice ceiling, compact
streaming, and existing memory budgets. Convert source dB velocity
curve to normalized native strike-velocity volume route, not linear
velocity. Native ADSR maps 2 ms attack, authored hold, linear decay
(capped at 100 seconds), sustain level and authored release duration.
Virtual controls 258 and 259 are held at authored midpoint (63.5);
original envelope shapes, exact note_selfmask and adjustable GUI
controls are explicitly not reproduced. No musical-equivalence claim.

Concert D remains blocked: release samples rely on note-duration-
dependent rt_decay1/2/3, virtual release gate and volume (256),
release decay (257), crossfade (258), and a different release
envelope. No dropping release layers to manufacture 507/507.
Next pass must implement release scheduling/gain and controls with
audio-engine tests and real-library audition. Candidate target 506/507,
not yet verified. Synthetic import tests cover 88 keys, source curve,
piano policy, quota, loop, native reopen and refusal on changed policy.
No merge, source mutation, factory registration or new schema.

CI correction: compare parsed decimal constants with 1e-9 tolerance.
Exact owner definitions include non-looping attack samples (83 Intimate,
18 Resonant) and release shape values down to -25; accept those audited
variants while preserving their native loop modes. Synthetic fixture
exercises both. No change to envelope approximation or memory ceiling.
