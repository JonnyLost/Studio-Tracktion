# Studio Notation N4.8 acceptance

Department 04 · Composition and Film Scoring

N4.8 began from `b4548bbaa12a48d263606768fe6eab788ae36563` on `research/studio-notation-engine-n0`. The product owner had accepted the N4 Score canvas and requested conventional selection and hairpin editing. [Verified N4 recovery app](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49592693768/artifacts/16909015080) · [N4 test record and checksum](../n4/README.md)

## Experimental Intel app

The app was compiled from `ee8d8eba9660d054a0f4aeff36fcd5b233868b68` for x86_64 with macOS 14.0 deployment. The bundle ID is `org.studioproject.tracktion.notation-experiment`. Inspection of the downloaded archive confirmed its source revision, offline assets, pinned engraving engine and Bravura Text license. The build artifact expires December 22, 2026, at 22:05 UTC. [Download the app](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634/artifacts/16935287028) · [Intel workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634) · [In-app screenshots and test output](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634/artifacts/16937050956)

| File | SHA-256 |
|---|---|
| `Studio-Notation-Intel.zip` (inner application) | `ba3442483af7ae7ff7cdbb89c1d313ae87ccd7dd65ed0009cd9f4eb76c0dfa92` |
| GitHub Actions download (outer archive) | `3133cc779182ac8019499a67210cdc463ba2af74fcc9b8ef8d30a5be81bca35d` |

## Editing the linked score

| Action | Score gesture |
|---|---|
| Select notes | Click a notehead, drag a rectangle, Command-click to toggle a note, or Option-click a note to select its chord |
| Select a passage | Shift-click another note to extend by musical time and staff. Click an empty area of a staff to select its measure. Shift-click another measure to extend it |
| Select all or clear | Command-A selects the displayed notes. Escape cancels the active tool and clears selection |
| Seek | Choose **Seek**, then click a measure. Option-Shift-click also moves the Studio playhead to a measure |
| Place a mark | With notes selected, click a symbol. With an empty selection, choose a symbol and click its intended note, or drag a symbol from the palette |
| Edit a hairpin, slur or tie | Click its engraved line, drag an endpoint to a compatible note, or drag the line to a new onset. Delete removes the selected marking |
| Edit a passage | Use Command-C, Command-X and Command-V on the score canvas. Shift-Left or Shift-Right moves selected notes by a sixteenth note. Command-Z and Command-Shift-Z undo and redo |
| Inspect or publish | Right-click for selection commands. Enter **Engrave** for layout and **Publish** for offline MusicXML, PDF and SVG workflows |

The blue notehead boxes indicate object selection. A shaded staff rectangle indicates a continuous range. Lasso gestures can cross staves. The editor keeps note identities as it changes zoom or layout and uses a separate preview while dragging. It sends one edit after release. In the linked editor, marking endpoints snap to existing notes in the same linear region. A slur requires one written voice. A tie also requires adjacent written notes at the same pitch. Both preserve the performed MIDI note onsets and releases.

Dynamics apply at the first selected onset in each region. Select a native sampler note and enable **Follow score dynamics** to update playback when a dynamic or hairpin changes. Studio chooses compatible authored CC1 gain curves when available and otherwise uses native CC11 gain. Existing events on the chosen controller retain authority. **Advanced playback** contains manual controller selection and the existing reviewed sustained-technique controls. Fermatas and accents remain written markings. Sustained technique playback depends on a verified authored group.

Paste uses Studio's notation clipboard and keeps the performed timing offsets, velocities, and sounding pitches. It can target another staff and keeps the destination instrument and recorded controllers. Fully copied valid spanners get new IDs. A spanner reaching outside the copied passage is left out. Current paste supports material from one source staff into one editable destination region and refuses overlapping replacement. Written voice allocation follows the destination's existing notes. Pitch and duration controls operate on a single selected note.

## Remaining limits

- Linked rests are projected from the arrangement. Rest-only object editing, linked tempo-mark placement, ottava and pedal editing remain open. Project tempo comes from the Studio tempo map.
- Dragging a marking across region boundaries and overlapping same-type linked spanners remain unavailable. Starting a marking uses the next compatible note when a later endpoint is unspecified.
- The new lasso and drag handles are for Tracktion-linked scores. Independent MusicXML keeps the engine's existing editing commands. The notation clipboard is scoped to the score editor.
- The standalone native Engrave helper passed the current Intel probe workflow for hit-testing, atomic edits and process recovery. It remains an experimental comparison target. The build uses the pinned offline WebKit renderer. Note edits and the final release of a spanner still run a score update outside the real-time audio thread.

## Verification

- The full Intel regression suite passed all 68 tests, including the hosted notation round trip and dedicated workspace. Both application tests also passed as standalone steps and in the independently extracted artifact. [Intel workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634) · [Packaged retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49659507649)
- The 64-test Linux regression suite passed at `ee8d8eba9660d054a0f4aeff36fcd5b233868b68`. The existing offline WebKit editing and publishing tests and the new quartet gesture suite also passed. The new suite uses the real engraving worker and simulates messages at the Studio boundary. [Linux regression](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653311836) · [Gesture tests](../../../tests/notation/direct_manipulation.py)
- The Intel probes passed system WebKit and standalone native Engrave protocol, stale-command rejection, geometry, edits and crash recovery. [Intel engine probes](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288602)

The in-app Intel quartet exercised real Tracktion transactions through Studio's WKWebView. It passed lasso, Shift and Command selection, multiple-note accents, barline resize, written tie and slur, clipboard, undo and redo, and project reopening. The separate dock test passed. An independent Intel runner unpacked the downloadable archive, verified its signature and repeated both application tests. Hosted playback rendered the default quartet's native Studio Synth and used original synthetic recordings for the native sampler expression test. Following the score after a hairpin resize reduced its generated CC1 points from 34 to 27. RMS was 0.007133 at pp and 0.017912 at ff. The test verified that undo and redo restored the corresponding curve together with the written anchor. Removing the hairpin with a newly entered manual CC1 retained that event and an independent manual CC11 event. [Hosted results](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288634/artifacts/16937050956) · [Packaged app retest](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49659507649)

## Performance

In the Linux WebKit quartet test, seven pointer-to-next-frame samples for the hairpin preview were 32, 29, 24, 7, 13, 6 and 11 ms. The median was 13 ms and the interpolated p95 was 31 ms. The gesture test used the real offline engraver and a simulated Studio bridge. Lasso and preview kept the visible SVG image in place. Scrolling can still draw newly visible pages. In a separate 30-move lasso workload, the first page stayed in place for both the four- and 16-staff scores. Both medians were 14 ms. Observed p95 was 36.4 ms and 40.5 ms respectively. [Raw lasso samples](linux-lasso.json)

The Intel system WebKit run measured independent scores with the application audio engine outside the benchmark. Edit latency includes pitch edits, SVG decode and presentation. RSS sums the probe's processes. Percent CPU is relative to one CPU core. [Intel scale workflow](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49653288932) · [Raw results](intel-scale.json)

| Staves | Load and layout | First paint | Edit median / p95 | Cold scroll / zoom | Peak / idle RSS | CPU |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 137 ms | 377 ms | 212 / 271 ms | 91 / 67 ms | 660 / 660 MiB | 203% |
| 30 | 180 ms | 560 ms | 403 / 483 ms | 149 / 66 ms | 772 / 770 MiB | 134% |
| 60 | 1,015 ms | 3,832 ms | 802 / 1,229 ms | 164 / 66 ms | 863 / 859 MiB | 125% |
| 100 | 830 ms | 2,753 ms | 1,678 / 2,055 ms | 299 / 58 ms | 1,000 / 991 MiB | 107% |

Summed RSS reached 1,128 MiB over the complete run. The GitHub runner and sample are specific to this measurement. The MacBook playback and scrolling test is part of hardware acceptance.

## MacBook acceptance checklist

1. On the Mac, expand the GitHub artifact, verify the checksum for `Studio-Notation-Intel.zip`, and extract the app into a separate folder. Open **Navigate → Score → New Score**, choose **String Quartet**, and assign your converted native sampler presets.
2. Enter two measures with a chord, a pair of adjacent same-pitch notes, and notes on at least two staves. Lasso three consecutive notes, Shift-click the next measure, Command-click a note off and on, and Option-click the chord. Repeat a lasso across two staves. Switch between Pages and Continuous and change zoom.
3. Apply accents to the lassoed notes. Clear the selection, click a dynamic, and place it on a note. Drag a fermata from the palette. Add a crescendo to a passage, click it, and drag its end across the barline. Repeat with a diminuendo and test a drag across a system break. Undo and redo the resize.
4. Add a slur between different pitches in one voice and edit its endpoint. Add the valid tie and try a mismatched pitch. Delete one marking and verify that the notes remain.
5. Copy a complete marked phrase to an empty measure, test undo and redo, then try another staff. Verify that incompatible overlaps are rejected. Cut and undo a passage. Check that shortcuts still apply normally in text fields and in the DAW.
6. Enable **Follow score dynamics** on a compatible native part. Listen to a soft and loud passage, resize the hairpin, and compare playback. Repeat with existing manual expression on the same controller. Try pizzicato and arco with reviewed groups. Scroll while Studio plays.
7. Save, close and reopen the project. Confirm the edited markings and copied phrase, export MusicXML, and inspect it in an independent editor. Return to the DAW and verify the same regions, instruments and performance data. Publish through the local LilyPond workflow if installed.

Bring the physical quartet, manual expression and scrolling playback observations to Department 00 before Unified integration. The existing dependency and corresponding-source review still applies. [Licensing record](../licenses.md)
