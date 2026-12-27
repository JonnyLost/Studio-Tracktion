# WORLD2.2 — source polyphony and flexible-envelope review
WORLD2.1 completed all 300 programs: 5 review candidates, 295 blocked. First errors include 107 mixed default/explicit ungrouped polyphony, 76 group ceiling above global pool, 72 excess flexible envelopes. WORLD2.2 uses an opt-in in-memory preprocessing pass for the exact audited World Standard bank fingerprint. No native engine, sample or preset schema changes.

- Exclude only sampleless dummy switches mapped exclusively to out-of-range MIDI 128 where another recording retains the same switch domain and default. MIDI selection survives, separate UI labels may not. No playable sample region is removed.
- Uniform explicit group-0 polyphony applies to ungrouped regions with no authored cap. Conflicting global or positive-group quotas remain failures. Group ceilings above the global pool become their effective ceiling, preserving source group identity; report records the original and effective limits.
- Defer only EG08/EG09 pitch envelopes with the inspected ARIA-only virtual route templates (202/211, 167/168). Supported targets, extra routes, region mappings and source files are retained. Auto-bend and eventual pitch drift are not reproduced.
- Interpret the inspected EG06 airflow velocity depths of 100 at initial points as normalized 1.0 (100%); audition airflow attack.
- Round fractional MIDI pan default 63.5 to 64.
- Strict mode unchanged. No omitted-region, recording checksum, sample path, or missing-sample bypass. The four-byte bowl remains unavailable. All candidates require owner audition; later blockers may surface.
