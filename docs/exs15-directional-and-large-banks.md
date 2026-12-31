# EXS15 consolidated compatibility recovery

Based on EXS14. No source recordings are copied, altered, or bundled. Existing presets remain in place; retry blocked instruments rather than resetting the library.

- Native reverse playback for the three audited unlooped Apple profiles. The sampler reverses frame indexing inside the original trim and primes the final streaming pages.
- Native alternating loops for the two audited synth patches. The original loop range is retained; alternating crossfade is not reproduced.
- Native transpose validation accepts up to 60 semitones in either direction (EXS Infinity Kit requires 50).
- Native region capacity increases from 9,216 to 16,384; sample pool and voice limits are unchanged.
- Audited ordinal group layouts for Chinese Kit, Taiko Drums, P-Bass iOS small, Upright iOS small, and Guzheng. Manual CC20 pages (CC20 plus CC21 for Guzheng) retain independent playable groups and avoid unrelated simultaneous gestures. Automatic Apple articulation/selection/tempo/channel semantics are not reproduced. Release samples on manual pages are explicit note-on gestures.
- Absolute Zero's single zero-length source-less pad, Taiko's velocity-zero-only zone and three Upright Slap zones outside the original group key range remain silent, not replaced by fictional recordings.
- Bluebird's nonempty source-less zones, Erhu's ambiguous split loops and missing physical recordings remain unresolved.

Local parser and native playback regression tests use synthetic data. Full Intel build and real sample availability are independently verified; a definition audit does not prove playable audio on the user's Mac.
