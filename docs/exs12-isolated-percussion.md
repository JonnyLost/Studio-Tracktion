# EXS12 — isolated percussion banks

Base: EXS11 (cfa0e65e8d5f1f4bdb491ec83a9b9b28dbb1c145).

The EXS11 parser audit of 595 local definitions had 526 completely eligible definitions. EXS12 has 539, with no previously eligible regions lost. This is a definition-only audit, not a count of installed presets or verified recordings. Actual sample availability must be checked by importing on the Mac.

Thirteen additional single-instrument definitions are eligible: Snaps, Stomps, Cabasa, Conga Bright High, Maracas, Maracas Dark, Shaker Caxixi, Shaker Heavy, Shaker Studio, Tambourine, Tambourine Vintage, Tambourine Dimple and Shekere.

The converter accepts only corroborated isolated group layouts and complete named banks, with complete velocity coverage and compatible pitch/loop/one-shot settings. It exposes each bank on a separate note beginning at MIDI 36 and reports the mapping. Explicit layered strokes retain their layers. Source automatic tempo selection, performance events, random selection and exclusive/choke behavior are not emulated. Other unsupported groups remain blocked, and existing native playback is unchanged.

Regression tests use synthetic definitions (no vendor recordings). Native preset save/reload tests are included in the hosted integration suite. Reimport the same EXS folders and review the compatibility report; actual playable and blocked counts depend on installed media.
