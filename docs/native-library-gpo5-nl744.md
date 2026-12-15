# NL7.4.4 — first remaining-blocker correction pass

Baseline 2e6690a: 486/507 Standard review candidates, 21 blocked.
- Bounded round-robin IDs 128 to 1024. Schema 19 required for larger IDs
  or explicit compact streaming preference. Existing presets readable.
- Exact local bank/definition checksum-gated Tuba Solo KS length repair
  using standalone staccato companion's sample/position inventory.
- Missing alto flute curve 12 from two identical local companions;
  missing piccolo KS curve 13 from local non-vibrato companion plus
  equality check against the KS's existing curve 12.
- Full Organ 2 undefined standalone custom_effect insertion left empty
  for review only; original effect selection remains unknown.
- Explicit compact layout for Full Choir KS and 10 Violins Sustains,
  persisted on reopen. Existing sample and shared pool budgets retained.
- Remaining: three mismatched RR coverage programs, choir sampleless
  attacks and polyphony, three concert pianos. No silent dropping.
- Regression tests for high sequence ID render and XML compatibility.
  Owner translation, audition, streaming performance and CI still pending.
  No proprietary source files, factory registration or merge.
