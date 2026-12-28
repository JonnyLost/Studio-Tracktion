# WORLD2.5 — reviewed native World translation
Baseline: WORLD2.4 owner report 20261227-122718, 287/300 review candidates,
13 blocked programs, 5696 verified distinct WAVs.

The repair is intended to unblock twelve programming failures without changing
the owner's original definitions or recordings. The existing sampler remains in
use; no deduplication or sample reconversion is required.

- Exact reviewed source hashes permit in-memory syntax corrections for Bass
  Overtone Flute, Kaekeeke, Bass Harmonica and Doira.
- Sampleless rhythm placeholders in Ibo, Kanjeera and Doira are removed only
  when matched to reviewed recorded-region contexts; ARIA beat-pattern timing
  is not emulated.
- Temple Bells and Temple Blocks retain their verified source recordings and
  channel/group choke behavior, including silent physical-key-release triggers.
- Sarangi and Oud support reviewed strike-velocity sample-offset routes with
  existing offset bounds and preload verification.
- Chu-daiko's 8957 recorded regions fit a 9216-zone limit, with compact
  streaming and unchanged voice count. Preset schema 26 encodes the new
  capacity and velocity-offset route; old preset limits remain readable.
- Reviewed Banjo bipolar pan uses the native output pan clamp.

Local verification: targeted parser/modulation audit passed 14 programs
(including two related controls), 17265 retained regions, no sampleless
regions. Native overlap, syntax, capacity, pan and velocity-offset regression
passed. Intel application build and owner's complete sample-path translation
remain to be verified. The four-byte Tibetan Bowl source cannot supply a
usable recording; no replacement or fabricated audio is introduced.
