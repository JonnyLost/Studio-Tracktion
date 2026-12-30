# EXS8: full-range percussion and choir articulation profiles

Baseline EXS7. The supplied local import reports recorded 462 of 595 definitions
installed/reused (432 Logic, 30 GarageBand). EXS8 adds two conservative profiles:
- Apple condition-6 groups with no secondary rule, unique articulation IDs and
  full-range unpitched one-shot zones forming an exact velocity partition. Map
  each stroke to one consecutive MIDI note starting at 36, ordered by source
  articulation ID. Preserve the recorded velocity layers and all recording
  references; automatic source articulation events are not emulated.
- Four named choir vowels, with their explicitly authored CC1 ranges, in
  complete single or male/female banks. Preserve source notes, loops, layers
  and controller intervals. This is native controller selection, not the
  original synthesis/modulation engine or continuous vowel morphing.

Definition-only A/B audit: all 595 definitions, 22 complete newly supported
mappings (16 percussion and six choirs), 2,383 zones; other 573 definitions
have unchanged parser status and zone counts. Actual sample availability and
audio fidelity must be verified locally. Do not alter vendor source files or
register partial mappings. More complex combined selectors, randomized
selection, choke groups, tempo automation and other advanced rules are outside
this change. Synthetic parser and import/persistence regressions are included.
No vendor definitions or media are embedded.
