# Studio Notation N4.9 acceptance

Department 04 · Composition and Film Scoring

Development started at `adf6eaf83e911ac9e6465b6052fa962e901ff36c` on `research/studio-notation-engine-n0`. The verified N4.8 application was built from `ee8d8eba9660d054a0f4aeff36fcd5b233868b68`. [N4.8 recovery and checksum](../n4.8/README.md) · [N4.8 download](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634/artifacts/16935287028)

## Experimental Intel build

The app was compiled from `437d758d606aeb921a489c2583630ab1a07484ee` for x86_64 with a macOS 14.0 deployment target. Its bundle ID is `org.studioproject.tracktion.notation-experiment`. Inspection of the downloaded archive verified the exact archived source, resources, pinned engraving engine and Bravura Text notice. GitHub retains the application artifact through December 23, 2026, at 12:40 UTC. [Direct application download](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49792548881/artifacts/16999745996) · [Packaged app verification](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49798930825) · [In-app screenshots and test output](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49792548881/artifacts/16999076698)

| File | SHA-256 |
|---|---|
| `Studio-Notation-Intel.zip` (inner application) | `6ef1a3ed76676a5529575c0c6adced8b345d4b5f3f1a534ff4a42273da994798` |
| GitHub Actions download (outer archive) | `7f758d707c49b8e7c20d0376193c989891ed315f26e0e0b7bf693b0dc0afd98c` |

## What changed

| Area | Behavior |
|---|---|
| Continuous editing | Score selection spans adjacent regions. Hairpins, slurs and eligible ties can connect anchors on the same staff across a region boundary. The editor resolves a split endpoint by its persistent note ID when exactly one match remains on that staff. A region-qualified ID disambiguates copies. A tie needs adjacent positions, equal pitch and a shared written voice. |
| Orchestral passages | Copy and paste map the selected staves to consecutive visible destination staves, including gaps between selected staves. Each note targets its own destination region. The whole paste validates before anything changes and undoes together. It preserves sounding pitch, offsets, velocity, written markings and spanners with both anchors in the copied passage. Ambiguous destinations, missing regions, crossing performed notes and same-pitch collisions are rejected. |
| Written rhythm | Choose a toolbar note value and dots, then use **Write duration** on a single note, chord or selection. **From MIDI** restores derived notation. Whole through 128th values, including dotted and double-dotted values, use exact written divisions. These actions preserve performed note onsets, lengths and velocity. |
| Native expression | Follow Score uses compatible authored CC1 gain curves or native CC11 gain across linear, non-overlapping MIDI regions on one sampler channel. At each region start it writes the inherited or interpolated score-owned value. Manual events on the chosen controller take precedence. Other manual controllers are preserved. Changing a written dynamic or hairpin can update the entire curve in the same undo transaction. |
| New Score | **Browse Library** opens Studio’s existing searchable Library Manager for the chosen part. It uses the Manager’s native preparation, family filters, installed-library catalog and recording checks. **Choose native preset** and the explicit Studio Synth fallback remain available. Templates include string orchestra, concert band, SATB choir and a 16-staff symphony lineup in addition to the existing solo piano, chamber and film-scoring choices. |

Written ties and slurs leave the performed releases and onsets intact. Follow Score dynamics and reviewed sustained articulation are distinct controls. Performed one-note accents, staccatissimo, automatic legato and pedal interpretation still require verified mappings.

## Current boundaries

- A cross-region spanner stays on one staff. Crossing overlapping regions or creating an overlapping hairpin or slur of the same type is rejected. Regions omitted from the Score workspace remain in the arrangement.
- Paste creates notes in existing destinations. A note whose performed duration would cross a destination region edge is rejected. Clipboard contents include note timing, velocity and written notation. Track controller lanes and per-note expression curves stay outside the notation clipboard. Moving notes between destination clips with the horizontal nudge remains open.
- Direct rest objects, new linked tuplets and grace notes, explicit voice ownership, unified piano grand-staff MusicXML, and measure insertion or removal remain open. Linked tempo still uses the Studio tempo map. Tempo entry, additional score symbols and score-level part replacement or reordering remain open.
- Follow Score regenerates after Score commands. After editing regions in the DAW, return to Score and reapply dynamics to reconcile the written relationships with the new arrangement. Multiregion technique bindings remain unchanged from N4.8. Gains for different instruments depend on the loaded authored patch.
- The portable build still uses the pinned offline WebKit renderer. The regular Intel scaling suite measures independent scores. Concurrent editing and playback on the physical MacBook remain a separate acceptance check.

## Automated verification

All 64 Linux regression tests passed at `42497c2`. The current artifact retains that application code and includes the subsequent Intel clipboard fixture correction. The final Intel workflow passed all 68 CTest cases and both standalone application tests. A second Intel runner extracted the exact downloadable ZIP, confirmed its signature and SHA-256, then repeated both application tests and passed all three hosted Composer transport attempts. In Studio's actual Tracktion session, the quartet retained its cross-region hairpin and tie after splitting, saved and reopened a newly written cross-region slur, and pasted a two-staff passage into three destination regions. A double-dotted written change left the performed lengths intact. [Linux workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49687126737) · [Final Intel workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49792548881) · [Final packaged retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49798930825)

The initial full Intel run passed 67 of 68 tests. `StudioComposerTransport` reported that Stop did not retain the hosted MIDI take. The same test then passed three times from the exact N4.9 ZIP and three times from the N4.8 recovery ZIP. Both retest jobs also verified the package signature and repeated the in-app notation and workspace tests. [Initial run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49687128622) · [N4.9 transport retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49786181820) · [N4.8 transport retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49786178060)

The fresh Intel build at `fd140e5` exposed a timing gap in the hosted quartet fixture during the standalone clipboard scenario. The fixture could send keys before the newly projected score finished engraving. The test now waits for the canvas to become interactive. The offline WebKit test also delays the engraving response and verifies that a paste is accepted using the new revision once the canvas is ready. The full `fd140e5` Intel CTest suite passed all 68 cases, including Composer transport and both notation scenarios. The workflow’s overall status reflects its earlier standalone clipboard failure. Its signed package passed both notation scenarios and all three Composer transport attempts on the independent retest. [Fresh build](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49786546944) · [Independent packaged retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49792296926)

The native sampler test split a crescendo at the region seam and found a score-owned boundary value of CC1 81. It preserved manual CC11. The hosted PCM measured RMS of 0.007922 at pp and 0.017912 at ff using an original synthetic recording. The earlier controller-ownership, native technique, undo, seek, loop and preset-fallback tests ran in the same app. [Native test output](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49792548881/artifacts/16999076698)

Browser tests exercised region-split selection identity, hairpin resizing across a clip boundary, multi-staff clipboard routing, double-dotted written rhythm, and the Library Manager request. They used the pinned real WebKit engraving worker with a simulated Studio message boundary. The projection test covered qualified hairpin, slur and tie endpoints and piccolo octave transposition. The real Studio test fixture covers written relationships across Tracktion splits and sampler audio using synthetic original recordings. [Browser tests](../../../tests/notation/direct_manipulation.py) · [MusicXML projection tests](../../../tests/notation/projection.js) · [Studio workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49687128622)

The offline publishing fixture used a four-part score with a cross-region hairpin, tie and slur plus double-dotted rhythm. The real engraving worker exported and reopened its MusicXML. LilyPond 2.24.4 created an A4 conductor score and four extracted parts in PDF and SVG. [Round-trip MusicXML](quartet.musicxml) · [Conductor PDF](quartet-conductor.pdf)

## Intel engraving comparison

The runs used the same independent-score workload and the existing visible-page renderer. Pitch edits include SVG output, decode and presentation. The figures compare two separate hosted Intel runs. The probes did not run Studio audio. [N4.9 scaling workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49687128454) · [N4.9 raw data](intel-scale.json) · [N4.8 baseline](../n4.8/intel-scale.json)

| Staves | First paint, N4.8 → N4.9 | Pitch edit p95, N4.8 → N4.9 | N4.9 median edit | N4.9 scroll / zoom | N4.9 peak / idle RSS | N4.9 CPU |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 377 → 500 ms | 271 → 324 ms | 240 ms | 101 / 65 ms | 664 / 664 MiB | 205% |
| 30 | 560 → 739 ms | 483 → 499 ms | 450 ms | 127 / 66 ms | 735 / 735 MiB | 123% |
| 60 | 3,832 → 1,375 ms | 1,229 → 1,495 ms | 1,224 ms | 279 / 67 ms | 795 / 792 MiB | 113% |
| 100 | 2,753 → 3,676 ms | 2,055 → 2,885 ms | 2,377 ms | 497 / 53 ms | 900 / 888 MiB | 105% |

Summed peak RSS was 1,031 MiB for N4.9 and 1,128 MiB for N4.8. CPU averaged 116% of one core on the N4.9 run. The 100-staff latency and cold scrolling were slower in this comparison. Large-score audio coexistence and repeatability on the same hardware remain open.

## Physical acceptance

1. Verify the inner app checksum with `shasum -a 256 Studio-Notation-Intel.zip`. Extract it to a separate folder and open **Navigate → Score**. Keep the N4.8 package as a recovery build.
2. Start a quartet, use **Browse Library** for at least two native instruments, and leave one part on Studio Synth. Use the Manager’s family and search filters. Try an unavailable recording and verify the explicit fallback. Repeat New Score with Solo Piano and the Symphony template.
3. Enter a phrase, create a hairpin and two adjacent same-pitch notes with a tie, then split the violin region between those notes in the DAW. Return to Score, check the markings, add a slur across the split, drag an endpoint and undo and redo. Export MusicXML and reimport it independently.
4. Lasso across three staves straddling the split. Copy to matching empty measures and try an overlapping destination. Check that the rejected paste leaves all staves untouched. Try a double-dotted written value, compare Piano Roll durations, then reset from MIDI.
5. On a compatible native patch, enable **Follow score dynamics**, add a crescendo across two regions, seek into the second, and listen for expected dynamic balance. Resize the span and test undo. Repeat with manual expression present. Check playback during scrolling and against the physical MIDI/audio setup.
6. Save and reopen. Check the DAW regions, score marks and film cue navigation. In Publish, render the conductor score and individual parts with the installed local LilyPond tools.

## Continuation

The next implementation checkpoint should model editable written rests and explicit voices independently of performed MIDI, then extend structural editing and round-trip coverage. Native patch replacement, tempo-map changes with film-frame acceptance, and authored technique playback across regions need separate verification before any Unified handoff.
