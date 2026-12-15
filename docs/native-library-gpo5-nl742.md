# NL7.4.2 — bounded random and physical sample offsets

Baseline e4ca9e2 (NL7.4.1, both CI platforms accepted). The owner report
has 175 first errors on unsupported routes and 6 on offset bounds.
The installed source archive was inspected locally: offset_cc135 (187
authored occurrences), offset_oncc135 (31), offset_oncc119 (52),
offset_cc34 (2), offset_oncc260 (2). Counts are definitions, not programs.
SFZ extended CC documentation https://sfzformat.com/extensions/midi_ccs/
identifies 135 as unipolar random. It is not an external MIDI CC.
https://sfzformat.com/opcodes/offset_ccN/ describes trigger sample offsets.

- Support one physical linear CC plus one signed unipolar random source.
  Random draws are per voice, deterministic on fresh engine prepare;
  exact ARIA random correlation and sequence are not claimed.
- Schema 17 only when a nonzero random depth is present; earlier schemas
  remain readable. Existing single physical CC serialization retained.
- Validate the entire combined range against the recording, loop/end,
  and immutable preload. Extend the prefix in page increments, off the
  audio thread, with the existing per-sample, bank and shared budgets.
  Cache key includes actual prefix size; preset reopen recalculates the
  largest required prefix per recording. During import a recording can
  have more than one prefix variant, conservatively charged to budgets.
  No disk reads or allocations added to the audio callback.
- Reject unknown virtual source 260, multiple physical routes and offset
  curves/step/smoothing. Do not silently clamp the authored offset range.
- Synthetic fixture covers combined route, extended streamed preload,
  save/reopen and rejection of out-of-recording ranges. Core tests cover
  signed extrema and bounds. Actual GPO5 candidate count pending.
- No proprietary definitions/recordings committed, no library assembly,
  no merge into Unified. CI and owner report required.
