# EXS13 — consolidated recovery

Baseline: EXS12 f2842591099d43a92980fab184fef0d375079215.
The 595-definition local parser audit increased from 539 to 564 complete mappings, with no previously eligible region lost. African Marimba also now has nine mapped round-robin groups (three chains). These are definition-only counts, not verified finished installations.

- Empty loops at the end of a valid trim are unlooped, including trimmed source containers with audio after the trim.
- Classic drum kits retain the source velocity layers and keyboard mapping; source random selectors are not replicated.
- Named percussion performance kits have explicit CC20 pages, with original note and velocity ranges. Groups whose keys overlap are isolated in different pages; the report lists each page's group names. Isolated timbales use MIDI notes 36–44.
- The Strings sets have manually selectable CC20 articulations/takes; soft and loud legato pairs share one bank. Vintage Tron timbres/slots are selectable by CC20; source slot blending is not reproduced.
- African Marimba: the three known mutually linked later takes are normalized to three independent chains only when named banks and all range sets corroborate the mapping.
- Original samples are not modified or copied. No automatic tempo/gesture scripts, random selection, synth modulation, or exclusive/choke behavior is claimed.

Unknown/incomplete mappings and missing media remain blocked. Reimport both library roots with EXS13; audition representative recovered instruments and check the new compatibility reports. Synthetic parser checks and native persistence tests cover manual page separation; CI tests the latter.
