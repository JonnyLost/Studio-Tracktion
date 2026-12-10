# NL7.4.1 — first owner translation report triage

Owner run 2026-12-10, NL7.4 at 3be791f: 507 Standard programs, 311
review candidates, 196 blocked, zero unprocessed. 25,446 candidate regions,
9,790 distinct candidate recording references; 12,066 verified recording
paths including some checked before a program was blocked. Every candidate
was reported with limitations. No musical acceptance or registration.

First blocking errors (not necessarily the only issue per instrument):
175 unsupported offset routes, 6 offset bounds/preload, 6 source volume
above +12 dB, 3 piano conditions (3,807 omitted regions), 3 missing CC1
curves, 2 sequence coverage, 1 undefined effect macro. No first error
reports missing regular WAVs. Remaining media closure is not yet verified.

NL7.4.1 initial correction:
- GPO5 review only: accept authored volume through +24 dB (observed maximum
  blocked value +22.1), using existing serialized source gain above +12 dB
  and common instrument attenuation. Existing native validation and
  GPO4 bounds remain. Synthetic test covers +22.1 and exact reopen.
- Add authored route details and sample/preload bounds to failure messages.
  Do not reinterpret virtual CC135/260 as ordinary MIDI CCs, discard
  offsets, relax stream bounds, or publish omitted regions.
- Actual sources show auto-legato virtual source 260 and choir source
  135. Their event behavior must be established before native mapping.
  Large physical-CC offset ranges need prepared streaming coverage under
  existing memory budgets. Distinguish these from virtual/multiple routes.
- Keep piano triggers, donor curve evidence, round-robin coverage and
  organ macro as distinct gates. Custom Organ Console structurally
  translated (6,916 regions); musical behavior is unverified.
- No proprietary source, paths, recordings, or review presets committed.
  No assembly or Unified merge. CI and owner rerun required.
