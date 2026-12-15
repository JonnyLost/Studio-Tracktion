# Studio Notation N3 acceptance

Department 04 · Composition and Film Scoring

The research branch started at `1a41f8d57c62dc18996a5c5b0dd719d78a25115a` on the Unified U2.6 baseline. This checkpoint focuses on direct composition and native instrument assignment.

## Experimental Intel app

The binary was built from `ec1e1cc30524c4975218d2bf6a34b4c46f443785`. It targets macOS 14.0 and later on x86_64 and uses a separate Studio notation experiment bundle ID. Expand the Actions artifact and then the nested application ZIP. Access requires GitHub sign-in. The artifact expires December 22, 2026 at 11:53 UTC. [Download the Intel app](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49529532932/artifacts/16877016629) · [Build and test run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49529532932) · [Exact app source](https://github.com/JonnyLost/Studio-Tracktion/tree/ec1e1cc30524c4975218d2bf6a34b4c46f443785)

- Actions artifact SHA-256 `0c80fad78929b61e301e26198b816c127caa6bffe9a89deb80379ff12528d02a`
- Nested `Studio-Notation-Intel.zip` SHA-256 `28d00dc712827916eaf1174611f449e18ec1fde6fe60bd3deef515cccf18b207`

The bundle passed its codesign check. The downloaded archive matched the source commit and bundled notation files. The separate retest verified the same nested ZIP hash and reran both Studio integration scenarios. New Score created four native instrument tracks. Staff and keyboard entry reached Tracktion. The injected MIDI chord retained each note's velocity and undid as one action. Hosted playback peaked at 0.06858, and the score reopened from disk. The existing scenario also passed hosted MIDI recording and the dock test passed Deep Black and Film Scoring landmarks. [Archive inspection](intel-app-inspection.txt) · [Packaged app retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49534686858)

![New quartet with staff, keyboard and injected MIDI chord entry in the packaged Intel app](studio-notation-composition.png)

[Deep Black Studio dock screenshot](studio-notation-dock.png) · [Complete Intel screenshot archive](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49534686858/artifacts/16877972645)

## What to test

| Area | Implemented | Current limits |
|---|---|---|
| Score entry | Click a staff or enter A–G with the score canvas focused. Shift+A–G adds a chord tone at the previous entry position. Option-click adds a chord tone at the clicked position. Whole through 128th durations. Linked entry supports dotted and double-dotted values | Linked rest entry advances the cursor through silence. Existing performed notes stay intact. Independent MusicXML accepts written rests and single dots. Courtesy accidentals, manual linked ties, slurs and tuplets are still open. Sustained notes automatically engrave ties over barlines. A linked edit must refresh before the next step |
| MIDI step entry | Enabled physical Tracktion MIDI inputs can enter notes and chords while the transport is stopped. An attack keeps its original velocity. Normal recording still uses Studio's transport | Physical keyboard compatibility and chord timing need MacBook acceptance. The automated MIDI step test injects note-on and note-off messages |
| Score setup | New Score sets title, subtitle, composer, rights, key, meter, tempo and initial measure count. Templates create one MIDI region and one built-in Studio Synth instance per part | Solo flute, piano, string quartet, brass quintet, chamber orchestra and a 13-part orchestra. Universal Instrument catalog identities label parts. The built-in sounds are factory patches. Garritan assignment, arbitrary instrumentation, pickup measures and staff and measure structural edits remain open |
| Written and sounding data | Written staff pitch, written/concert switch, durable IDs for new notes, attack velocity, and distinct written enharmonic spelling. Existing timing, controllers and keyswitches stay with Tracktion | Piano uses two braced MIDI staves. Independent grand-staff MusicXML import and export passed. The linked projector allows 16 staves and 64 eligible regions, with visible omission counts. Linked voices are inferred from overlap. Cross-staff editing, persistent voice identities and the full linked score model remain open |
| Workspace | Split and Expanded, cream paper, Studio appearance, staff and family filters, notation zoom, and shared transport. An independent-score palette exposes the engraver's hairpin, pedal, grace-note and clipboard operations | Some toolbar music symbols use fallback glyphs on Intel. Shortcut configuration and score-canvas fit in short docks need more work. The independent-score engine owns its object and range selection |
| Performance and publishing | The technique review prototype and local LilyPond workflow remain available. Publish the restored linked score as conductor and individual parts, PDF and SVG | The technique review has no automatic playback generation. Publishing requires local LilyPond and Python. Preview uses generated files |
| Candidate engine | MuseScore/WebKit remains the interactive engine. The native Engrave helper has independent test and recovery paths | Full score reloads still occur on linked edits. Native Engrave remains outside the app. Use equivalent end-to-end results before selecting an engine |

## Test evidence

- All 68 Intel CTest tests and both app integration tests passed. The build run's failure status came from an artifact-service timeout during the screenshot upload. The app download succeeded, and the separate packaged-app retest recovered the three screenshots. [Intel test log excerpt](intel-tests.txt) · [Original run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49529532932) · [Successful retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49534686858)
- All 64 Linux application regression tests passed at the first N3 checkpoint. [Linux Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49525102370)
- Linux WPE WebKit exercised actual engraving, linked entry packets, standalone keyboard advancement, selection and MusicXML round trips. The tests used simulated Studio events at the browser boundary. Visible-page tests opened one of nine pages and released it after scrolling to the last page. [Results](linux-results.txt)
- The transposing brass sample passed at 1280×720, 1366×768 and 1920×1080. LilyPond 2.24.4 produced six PDF and six SVG files for the conductor and five parts. [Setup screenshot](new-score-dialog.png) · [Brass score screenshot](brass-1366.png) · [MusicXML](brass.musicxml) · [Conductor PDF](brass-conductor.pdf)

## Intel system WebKit performance

These runs used macOS 15.8.3 and eight measures per fixture. First paint includes SVG decode and two frame callbacks. Edit p95 is the slowest of eight pitch edits. RSS is summed across the host and new WebKit processes. CPU percent is relative to one core. This table uses the score-readiness fix at `ec1e1cc30524c4975218d2bf6a34b4c46f443785`. [Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49529532992) · [Raw observations](intel-final-scale.json)

| Staves | Load/layout | First paint | Edit median / p95 | Page scroll / zoom | Peak / idle RSS | CPU |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 204 ms | 1584 ms | 607.5 / 1778 ms | 588 / 200 ms | 647 / 647 MiB | 195% |
| 30 | 423 ms | 2262 ms | 1016.5 / 3055 ms | 489 / 121 ms | 741 / 737 MiB | 120% |
| 60 | 1488 ms | 3253 ms | 1749 / 2336 ms | 1089 / 114 ms | 810 / 800 MiB | 112% |
| 100 | 1906 ms | 4649 ms | 3256.5 / 5373 ms | 701 / 425 ms | 947 / 934 MiB | 107% |

The complete run peaked at **1,045 MiB** summed RSS and used 137.53 CPU seconds over 122.48 wall seconds. A prior runner measured 3.04 seconds to first paint and 2.33 seconds edit p95 at 100 staves, with 1,179 MiB peak summed RSS over its full run. These single runs characterize latency and variability. Both ran without Studio audio. The earliest harness hit its 90-second timeout before it could publish results. [Prior measurements](intel-scale.json) · [Initial scaling run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49525050303)

A separate Linux WPE lifecycle probe opened and closed a 30-staff score three times. Summed process RSS changed from 848 to 728 MiB, 850 to 698 MiB and 779 to 663 MiB. The empty host began at 609 MiB. Each close cleared the worker reference, pages and images. Browser process caches remain part of the measured RSS.

## Engrave and MuseScore comparison

Both engines loaded the same 10-, 30-, 60- and 100-staff MusicXML files in this Linux diagnostic. Each first page used the same 1280×800 WPE WebKit viewport and image decode and frame callbacks. The native case includes helper calls, SVG file transfer and presentation. The MuseScore case includes worker calls and presentation. Engrave loaded faster in all four trials. At 100 staves it took longer to present the first page and had nearly the same edit median. SVG layouts and output dimensions differ. The Linux native-only helper peaked at 72.6 MiB excluding the display process. The measurements cover one page on Linux. Measuring gains inside Intel Studio requires an in-app comparison. The subsequent helper test checked geometry-based selection of two noteheads at the same chord onset and verified that the requested pitch edit changed exactly one note. Geometry is cached for one measure window and invalidated by an edit or load. The Intel helper passed the same tests and peaked at 109.9 MiB without a display process. [Linux hit-test results](linux-native-hit.txt) · [Intel helper results](intel-native-hit.txt) · [Intel Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49527436624) · [Harness](../../../tests/notation/compare_presented.py) · [Results](linux-presented.jsonl) · [Native protocol results](linux-native.txt)

## MacBook acceptance

1. Expand the Actions ZIP and the nested `Studio-Notation-Intel.zip`. Verify the listed SHA-256 and run the experimental app from a separate folder. Leave the installed Unified app in place. Configure the audio device and enable the physical MIDI input in the experiment.
2. Open an empty Studio project and choose **Notation → New Score**. Create a four-bar string quartet. Enter a title and composer, select 108 BPM and confirm. Check the four named MIDI tracks and their Studio Synth instruments. Repeat in fresh projects for solo flute, piano, brass quintet, chamber orchestra and orchestra.
3. Click **Note**, choose a quarter note and click the first staff at the top line. Check for an F5 audition and confirm that the entry cursor advances. Enter **C** then **Shift+E** to add a chord, and **D** for the next step. Select **Rest** and press **Enter** to move through a rest. Switch to viola and cello to check clef-dependent pitch. Try explicit accidentals and a double-dotted note, then make a fresh export and check the spelled pitch and duration.
4. Enable **MIDI step** in the inspector. Play a note and a chord with different velocities while stopped. Verify one step per gesture and confirm velocity in Piano Roll. Undo and redo the chord. Disable MIDI step, arm the track and record a phrase with the existing Studio record operation. Check that the recorded phrase appears when Studio stops.
5. Press Studio Play or **Space** with the score canvas focused. Check audible output, the cursor, Shift-click measure seeking and an arrangement loop. Watch for audio dropouts while shifting layouts or scrolling. In a brass score, compare a B♭ trumpet or F horn in Written and Concert views.
6. Save twice, close and reopen the project. Confirm notation, title, track instruments, recorded performance and edited notes. Open a copied project with existing music, try **New Score** and check that Studio rejects the operation. Use Piano Roll to edit one note and inspect the projection. Split and duplicate a region to check timing and identity.
7. In **Score file → Publish Score**, choose the local LilyPond binary directory, **Score and parts**, **PDF and SVG**, paper size and staff size. Choose a new output directory. Inspect the conductor score and parts. Cancel a second test while it is processing and check the output directory.
8. At 1280×720, 1366×768 and 1920×1080 compare Split and Expanded, Deep Black and Graphite Red, and interface and text scaling. Open a Film Scoring project with known cue and hit positions, then select both from Notation and confirm the picture frame. Use the [100-staff fixture](../100-staves.musicxml) to evaluate scrolling and zoom separately from real-time playback.

## Integration recommendation

Keep this checkpoint on the research branch for MacBook acceptance. Ask Department 00 to review the workflow after physical MIDI, audio coexistence, linked score persistence and corresponding-source requirements are verified. [Licensing and dependency record](../licenses.md) · [Verified baseline](../overnight/README.md)
