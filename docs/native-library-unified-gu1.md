# GU1 – Garritan Unified integration candidate

GU1 combines the verified U2.8 clean-install baseline with the current department branches for IO4.1/JABB6/COMB3/WORLD3/HARPS3 and the Designer Surfaces preview. The earlier GPO4/GPO5/GOS translators and assembly remain in place. The existing Unified and departmental references are not overwritten.

| Registered package | Accepted programs |
| --- | ---: |
| GPO4 Standard | 295 |
| GPO5 Standard | 507 |
| GOS | 261 |
| Instant Orchestra | 259 |
| Jazz and Big Band 3 | 343 |
| Concert and Marching Band 2 | 284 |
| World Instruments | 299 |
| Harps | 37 |

Counts are the accepted review inventory, not assertions about any local installation. World excludes the single previously documented damaged source program. No replacement recording is synthesized. Existing installed packages and source audio are not modified by the build. Registration uses the matching original reviewed manifests and media; no fresh conversion is necessary for already assembled libraries.

## Compatibility

The departmental preset schemas 22–26 and Unified U2.8 schemas 22–32 developed independently. GU1 accepts both and writes schema 35 when expanded native modulation/random gates/silent chokes/note-overlap gates/expanded World zones or velocity offsets are present. Other features retain their existing schema requirements, including designer schemas 33–34. A legacy schema 26 without an Obsidian layer is accepted only if it has an expanded native zone inventory or an explicit velocity-driven offset. FX slot identities survive mixed native/designer presets. Prior app versions should not open schema 35; use Save As when editing an existing instrument for the first time.

The browser has a stable source ID for each of the eight packages and only exposes individual filters for actual registrations, including offline registrations. Clean installation does not show empty library choices. No commercial sample recording, preset, user project or artwork is bundled.
 
## Verification

Portable sampler engine, SFZ parser/playback, World overlap, and converter tests passed locally. Pinned dependency syntax checks cover the changed importer, browser, codec and Garritan regression unit. Full Intel release and Linux regression runs are required before acceptance. On the user's Mac, rescan existing library registrations, verify each source filter, load a representative patch from each package and confirm controller/keyswitch/loop behavior. Recheck IO CC25 and the World exception. Reopen a copied custom instrument using the independent designer layouts. Do not reconvert existing libraries solely to test GU1.
