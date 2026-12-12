# NL7.4.5 — dense keyswitch sample sharing and round-robin scope review

Baseline 6f90701. Owner NL7.4.4 report: 494/507 Standard candidates,
13 blocked, 12,442 verified recording paths, no unprocessed programs.

First errors: four GOS keyswitch banks report unavailable RR samples
without the actual loader failure; three GOS programs report differing
RR coverage; three choir programs report mixed ungrouped polyphony
with two omitted sampleless regions each; three pianos omit all regions
(2223, 792, 792). Do not assume a generic missing sample error means
that the verified WAV files have disappeared.

This pass:
- Exact inspected bank and definition hashes gate dense KS import
  changes for 1st/2nd violins, violas, cellos and basses KS. Use existing
  compact streaming, and plan the maximum offset prefix per requested
  recording before decoding any regions. No increase to 256 MiB
  instrument / 768 MiB shared PCM budget; existing schema 19 persists
  compact preference, existing reopen path plans maximum prefixes.
  Actual mapping still validates all authored routes, loop and file
  bounds. Precise filename and loader failure on unavailable RR sample.
- For those KS and the two standalone detache definitions, permit
  whole-articulation sequence merge ONLY after fragment coverage fails
  and complete combined note/velocity masks agree for all positions.
  Retain all source regions, position values and folder trigger gates.
  Shared counter phase is a review approximation; real unequal coverage
  remains blocked rather than remapping missing notes or dropping layers.
- Synthetic tests for shared preload, successful full-scope coverage,
  strict old policy and genuine uncovered notes.
- Choir/pianos remain explicitly blocked. The locally inspected tenor
  Aah mapping has an active line with sample and loop_end behind a
  comment; intended behavior is unverified. Do not invent a sample or
  delete regions to satisfy the candidate count.
- Actual owner candidate counts, sonic fidelity, memory and disk
  performance remain unverified. No source archive changes or merge.
