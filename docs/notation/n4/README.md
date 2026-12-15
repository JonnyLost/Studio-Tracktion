# Studio Notation N4 acceptance

Department 04 · Composition and Film Scoring

Development continues on `research/studio-notation-engine-n0`. This pass started at `1bcc05e108460196db030d5755f038d5d3daedb5`. [Verified N3 recovery point](../n3/README.md)

## Intel checkpoints

The current experimental app was built from `b4548bbaa12a48d263606768fe6eab788ae36563`. The downloaded package was checked for x86_64, a macOS 14.0 deployment target, the separate experimental bundle identifier, source revision, matching offline resources and Bravura Text with its OFL notice. GitHub retains this artifact through December 22, 2026, at 17:06 UTC. [Intel app download](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49592693768/artifacts/16909015080) · [Intel workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49592693768)

| File | SHA-256 |
|---|---|
| `Studio-Notation-Intel.zip` (inner application) | `61ed386bb241f2a83dbd3bb3fa437c60840914c662a75f08806ca621cee70456` |
| GitHub Actions download (outer archive) | `f9bdc855c4368648dcc1455dedc1ada4c9eedc151d901ab149e11cad9be78324` |

The initial N4 recovery build at `8cfc1db4ff21d950d34f0377e2ca65734b848aba` passed the Intel workflow, including both in-app tests and all 68 CTest tests. The inner application ZIP SHA-256 is `936b1b10d4115f27f6525d0141584c2070912d079fd0e3c21c37380fa3983879`. [Recovery download](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49552205159/artifacts/16888187830) · [Workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49552205159)

## Milestones

| Milestone | Implemented | Limits |
|---|---|---|
| N4.1 Score workspace | Dedicated main canvas, shared Studio transport and previous DAW dock restoration | Hardware acceptance remains |
| N4.2 Musical symbols | Accessible note, rest and accidental palettes using verified Bravura Text from the offline pack | Part of the palette still uses text labels |
| N4.3 Written expression | Persistent linked crescendo, diminuendo, slur and manual tie endpoints, with MusicXML projection. Written ties join contiguous same-pitch notes in one voice | Ties and slurs preserve performed onsets and releases. They are written marks. Duration, pitch or voice changes can invalidate a projected tie |
| N4.4 Expressive playback | Explicit CC11 gain, supported authored CC1 curves, reviewed native sustained techniques, and an opt-in to follow technique edits. Note edits can regenerate notation-owned switches in the same undo transaction. Manual CCs and Piano Roll assignments retain ownership | Linear single-region native sampler tracks. The user deliberately chooses the expression controller. Automatic one-note articulation playback, recorded performance reconciliation across overlapping regions, and automatic legato need further work |
| N4.5 Native score instruments | Each template part can load a converted local `.studiosampler` file. Studio prepares it in a background worker, uses its original sample references, and labels the Studio Synth fallback. Woodwind quintet and film-scoring ensemble templates augment the initial choices | The file chooser accepts converted presets from the user's existing libraries. Library and technique discovery inside New Score, a full symphony template, and physical Garritan audition remain open |
| N4.6 Engraving | Playback-only snapshots reuse rendered pages and score geometry. Transport reuses its cursor element. Visible-page drawing and off-screen image eviction remain in the working renderer | Pitch and rhythm edits still require engraving. The 100-staff benchmark uses an independent score. Engrave remains a standalone candidate |
| N4.7 Working modes | Compose groups entry and expression. Engrave provides fit-page, continuous and page views plus independent-score spacing. Publish opens MusicXML export and the offline LilyPond workflow | Spacing controls apply to the independent score. Linked layout persistence and an in-app print proof remain open |

CC11 changes amplitude. CC1 is offered when the loaded native instrument contains compatible authored gain curves with a common initial position. Native patches can use different gain tables for separate recorded layers. Controller choice is explicit, and existing events on the selected controller block generation. A preset with conflicting CC1 gates, offsets or unrelated modulation stays on the CC11 path. The synthetic DSP test measured the separate 220 Hz and 440 Hz layers at low, middle and high CC1 and verified that changing manual CC11 still scaled the result independently. This exercised the sampler engine directly on Linux. [DSP readings](linux-native-curves.txt)

## Regression and checkpoints

The Intel N4 recovery app at `b4548bb` passed all 68 CTest cases and both in-app tests. Native sampler RMS was 0.015855 at the soft opening, 0.032110 at fortissimo, 0.003326 at pizzicato, and 0.028070 at the arco return. Pizzicato reached 0.003326 after seeking into the note and 0.003325 across a loop wrap. The authored CC1 fixture reached 0.007922 at pp and 0.017912 at ff while preserving independent manual CC11. The hosted tests used original synthetic samples and verified assignment of a local native preset. [Test output and app captures](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49592693768/artifacts/16906283949)

- All 64 applicable Linux CTest tests passed at `b4548bbaa12a48d263606768fe6eab788ae36563`. The earlier Linux implementation checkpoint also passed all 64. Linux WebKit also passed the graphical palettes, independent spacing, linked preview, written marking projection, viewport lifecycle and offline publication UI tests. The WebKit tests simulate Studio events at the app boundary. [Current Linux regression](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49593712469) · [Earlier checkpoint](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49581977629)
- The starting Intel revision compiled and passed the dock scenario and 67 of 68 CTest tests. The hosted expression check sampled the UI's cached transport position and did not consistently capture every sounding passage. The repeated packaged test registered a fortissimo and pizzicato signal. The corrected test uses Tracktion's playback-context position to associate PCM with a passage.
- The first implementation build caught an unavailable `std::jthread` in the Intel toolchain. The corrected revision uses the established cancellable `std::thread` pattern. [Starting run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49577007054) · [Packaged failure reproduction](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49584764913) · [Compiler diagnostic](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49581884686)

- The `fa089cc6536c8e8339aa7bdc243f954814b7dfb6` Intel revision built successfully for macOS 14.0 and passed 67 of 68 CTest tests. The standalone round trip and installed-style rerun reproduced one failure while clearing test-generated dynamics after a sampler-state change. The same runs verified audible CC11 gain, techniques, seek, loop and reopen before reaching that assertion. [Intel workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49586618609) · [Packaged retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49591722098)

## Performance

A Linux WebKit test kept the same visible SVG for five playback-only revisions of each linked fixture. At 10 staves, the metadata-only median was 8 ms, compared with 411 ms for a forced reload and visible image decode. At 16 staves, the medians were 5 ms and 505 ms. Studio events were simulated at the browser boundary. Pitch and rhythm edits still need rendering. [Raw results](linux-refresh.txt)

In a separate Linux probe, hiding a 30-staff document cleared its page images and returning restored the same engine session. Summed process RSS for three visible-to-hidden cycles was 867→866, 858→858 and 859→789 MiB. WebKit retained process caches while the document stayed open.

The Intel system WebKit benchmark exercises pitch edits, SVG decode, frame presentation, cold scroll and zoom. Each fixture contains eight measures. CPU percentage is relative to one core. [Current run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49586618290) · [Raw results](intel-scale.json)

| Staves | Load and layout | First paint | Edit median / p95 | Scroll / zoom | Peak / idle RSS | CPU |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 252 ms | 1197 ms | 357 / 652 ms | 142 / 66 ms | 655 / 655 MiB | 194% |
| 30 | 381 ms | 2132 ms | 966 / 1756 ms | 193 / 65 ms | 738 / 737 MiB | 129% |
| 60 | 785 ms | 2329 ms | 1544 / 1682 ms | 351 / 58 ms | 837 / 823 MiB | 114% |
| 100 | 1237 ms | 3503 ms | 3129.5 / 4119 ms | 543 / 61 ms | 1068 / 1056 MiB | 104% |

Across the complete session, summed RSS peaked at 1,198 MiB and the run used 106.65 CPU seconds over 88.32 wall seconds. Separate runs reported 2.40–3.50 seconds to first paint and 3.76–4.61 seconds edit p95 at 100 staves. These hosted runs measure single workloads on different runners. They ran without Studio audio. [Earlier raw results](intel-scale-checkpoint.json) · [CC1 checkpoint raw results](intel-scale-cc1.json)

The standalone Engrave helper passed Intel note hit-testing, atomic edit and recovery tests. At 100 staves, its first SVG write took 2,379 ms and its median edit plus SVG write took 1,911 ms. Its 114.2 MiB peak covers the helper and excludes presentation. The display-side comparison in the N3 record remains the like-for-like Linux measurement. [Intel native workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49581884620) · [Intel native results](intel-engrave.txt) · [Equivalent Linux presentation test](../n3/linux-presented.jsonl)

The Linux publication run used LilyPond 2.24.4 on an original five-part brass sketch. It generated the conductor score and five individual parts as A4 PDFs and SVGs. That run exercised the local publisher, and the WebKit test exercised the application's publication controls through a simulated host. [Original brass score](brass.musicxml) · [Conductor PDF](brass-conductor.pdf)

## December 16 MacBook acceptance

1. Expand the downloaded artifact. Run `shasum -a 256 Studio-Notation-Intel.zip` and compare it with the application checksum above. Expand the inner ZIP into a separate folder, launch the experimental app and select its audio and MIDI devices.
2. Choose **Navigate → Score** and open **New Score** in an empty project. Choose Woodwind Quintet or the Film Scoring Ensemble. Open **Instrument sounds**, select a local converted GPO4, GPO5 or Orchestral Strings preset for a matching part and leave another part on Studio Synth. Confirm the track names, source availability and playback for both paths. Repeat with a disconnected recording source, then select the fallback.
3. Enter music by clicking or typing A–G. Enable physical MIDI step entry while stopped and check chord velocity. Write adjacent same-pitch notes and connect them with a written tie. Add a slur and a hairpin. Test undo, redo, export MusicXML, save, close and reopen.
4. Use a native sampler instrument with reviewed sustained groups. Apply pizzicato and arco, then enable **Follow score technique edits**. Change an onset and check the notes and switches through undo and redo. Try conflicting markings and a pre-existing manual articulation. A conflicting region should retain its prior playback. Start partway through a sounding pizzicato and cycle a short range.
5. Test **CC11 gain** and, for a compatible preset, **Authored CC1**. Compare pp to ff plus crescendo and diminuendo while retaining recorded CCs. Hear whether changes alter gain, a native sample-layer balance, or both on the assigned instrument. Clear generated output to check manual ownership.
6. At 1366×768, compare the main Score canvas and the prior dock after returning to the DAW. Repeat at 1280×720 with interface and text scaling raised. Compare Compose, Engrave and Publish. Fit the page, try an independent MusicXML document for spacing, and listen for dropouts while scrolling a larger score.
7. In **Publish**, export MusicXML, then use the local LilyPond installation to publish a conductor score and parts as PDF and SVG. Open the output and check the title, transpositions, page turns, printed dynamics and part count. Repeat using a Film Scoring project and check that cue and hit locations still agree with Studio. [Brass sample](brass.musicxml) · [Offline conductor PDF](brass-conductor.pdf)

Keep the source and app on the notation research branch for acceptance. Bring the physical MIDI, installed-library and audio-coexistence results to Department 00 before scheduling a Unified integration. [Licensing inventory](../licenses.md)
