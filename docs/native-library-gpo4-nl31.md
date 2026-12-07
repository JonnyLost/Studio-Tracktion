# NL3.1 — Sampler architecture (implementation pass)
Base NL2 cf0b332995a68f017c2117c7018765a9ee3c89b1; accepted NL0 73ee06d11f26d90da1967b464e897730550f6110. Separate branch; no merge or vendor assets.

## Implemented
- 2,048 indexed regions, 128 articulation groups, 128 independent legacy sequence IDs; 128 voices and 256 MiB resident bank budget unchanged. Note index remains uint16; fixed-capacity audio-thread arrays and bitset release masks replace the 16-bit mask.
- Inclusive last-keyswitch range, optional consumed keyswitch domain, per-channel latching and AND-combined CC gates (up to eight source controllers in the importer). No implicit default key when explicit SFZ default absent. Unsupported conditions continue to omit regions with a report.
- Separate physical key-up release and normal release delayed by sustain. Release conditions sampled at the initiating strike, as in the legacy runtime; repeated key-up does not emit a second physical release.
- Independent exclusive/choke group IDs. For the observed GPO4 timed percussion rule, apply native linear fade within authored off_time, same source/channel, before starting new selected layers. Original shape/curve not emulated. Unsupported modes stay reported.
- Version 9 only for extended presets; older schema loading retained. Imported combined rules and key-up release roundtrip. Simple editor and single-message articulation export do not expose all compound condition editing; compound groups are not misrepresented as single-message articulation mappings.
- Regression fixtures cover 1,189 regions, group ID 127, sequence ID 128, compound switches/CC, key-up and pedal release, choke channel isolation, old behavior and allocation guard. SFZ import/save/reopen test added.

## Remaining acceptance
CI Intel/Linux compile and regressions, performance workload, on-device acceptance, full GPO4 semantic dependency checks and combined-condition count budget. Existing released-first/oldest voice stealing and same-pitch retrigger policy remain; source-specific note priority, arbitrary choke modes/shapes, exact per-source sequence semantics, and full graphical editing of compound conditions are not certified. Controller defaults beyond prior support and advanced articulation/legato semantics remain for later work. No GPO4 instrument translation or registration yet. No source archives, vendor programming or samples committed. Do not mark NL3.1 accepted until tests and musical checks pass.
