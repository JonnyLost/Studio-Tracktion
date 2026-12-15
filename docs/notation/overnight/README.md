# Studio Notation overnight acceptance

Department 04 · Composition & Film Scoring

The work started at `e9776d554b4a42077cdf8b91ffff6a2107d10a02` on `research/studio-notation-engine-n0`. The base remains Unified U2.6 at `9e503092dd45b4e6c42c4a14b8cf2dd81a0f9060`.

## Build and scope

The verified application source is `dda805162db1992ea0066f0cb0253ee9ecd2e7a7`. The Intel x86_64 build uses the existing macOS 14.0 deployment target. The experiment uses a separate app identifier and Studio preferences directory. Expand the nested app ZIP and run it from a separate folder with a copy of a project. [Download the Intel app](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49457546782/artifacts/16843217385) · [Build and test run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49457546782) · [Archive inspection](final-inspection.txt)

The outer Actions ZIP SHA-256 is `34354ef774c4557e77e1f8d27a4210dbffd8acd2e9b629f287661049b1420757`. The inner app ZIP SHA-256 is `e9025fb469f28121e602be2ecd1faca075b9194f0d8777fdff6a6b24f35b15fa`. The artifact requires GitHub sign-in and expires December 22, 2026 at 04:22 UTC.

The final Intel application passed both direct Studio tests and all **68 CTest tests**. The app test verified hosted synth audio and recording, Piano Roll routing, split and copied regions, repeated saves and reopen. The dock test exercised Navigate, Split and Expanded in the real Studio view, including Deep Black and Film Scoring landmarks. Codesign and bundle checks passed in CI. The download was independently checked for architecture, deployment target, archive integrity and matching offline resources. [Test evidence](final-intel.txt)

![Five staves after recording and region edits in the verified Studio app](recorded-ensemble.png)

[Deep Black dock capture](studio-dock.png) · [Both original captures](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49457546782/artifacts/16843561368). The dock screenshot shows the top of the score at 100% zoom. Scroll or reduce score zoom to show more music in the dock.

| Area | Implementation | Boundaries |
|---|---|---|
| Studio workspace | Rail and Navigate entry, Split and Expanded layouts, Studio themes and interface/text scale, cream score, score zoom, native transport and Space | Compact hides the editor. The score panel has its own scrolling and zoom |
| Written editing | Independent MusicXML pitch and length, chord addition, voices, notes and rests, ties, slurs, triplets, tempo, meter and markings, undo/redo | Imported MusicXML retains its own document history. Some notation constructs need manual review after interchange |
| Ensemble | Up to 16 existing MIDI tracks and 64 non-overlapping eligible regions, aligned to the Tracktion tempo map. View full ensemble, one staff or an instrument family. Region clips share a staff with silence between them | Linear MIDI only. Omissions are counted for incompatible or overlapping regions. Linked grand staves, pickup handling and transcription across overlapping takes remain open |
| Musical identity | Track and clip IDs scope performed events. Touched notes store written IDs, spelling, optional written durations and markings. Independent MusicXML, layout and zoom use a versioned project subtree | Untouched notes use temporary IDs. Independent written objects and voices do not yet have Studio-owned per-object identities. The stored score is a MusicXML snapshot |
| Written and performed pitch | Per-track C, B♭, F and E♭ transposition with a concert view and sharp/flat spelling. Tracktion reports the performed pitch and retains the original sounding data | Transposition presets are explicit. The app does not infer transposition from a plug-in or handle arbitrary octave/staff transpositions |
| Tracktion | Cursor and transport seek, note selection routed to Piano Roll, edits on the original event, linked note entry/deletion, duration deltas, existing Studio transport and audio graph | Physical MIDI and MacBook audio-device behavior require the steps below. Score-only marks never write a keyswitch |
| Universal Instrument System | Reuses validated profile names and instrument family, excludes existing keyswitches/named performance events, displays score-only words for unsupported techniques | A read-only prototype checks exact concepts and composer choices against verified profile elements, protects manual expression and treats dynamics/hairpins as written marks. No playback generation. [Review results](instrument-review.txt) |
| Film | Cue and hit-point menu, source timecode labels and MusicXML rehearsal marks. Seeking converts authoritative picture time to Tracktion beats | Film Scoring Core owns frame math. The score cannot move picture cues or update the film tempo map |
| LilyPond | Publish Score dialog with PDF/SVG, conductor and parts, paper and staff size, title/composer, progress and cancellation. Final results appear in a new output folder | Requires local LilyPond and Python 3 on the application's PATH. Preview uses the generated files. The build includes the launcher script and retains external tools as local dependencies |
| Rendering | Draw visible pages first. Prefetch near the viewport, evict off-screen images, discard obsolete page objects and retain the current geometry for cursor updates. Close Score terminates its worker | Editing still invalidates page images and some layout work touches the whole score. Continuous mode renders a single wide SVG. Leaving a dock retains the editor for that project |

The ensemble selector now follows a note onto its own staff. The dock hands its first score to WebKit only after the component has visible bounds. The direct browser tests also simulate a loop wrap and verify that the cursor moves backward while retaining the page image. The source clip and revision checks reject stale edits. The old full-page render at open drew every SVG. The new 128-bar test drew one of nine pages initially and evicted the first image after scrolling to the last one. Independent import uses an independent worker until the new score loads. [WebKit assertions](webkit.txt)

![Four linked staves and the Studio theme in the WebKit integration harness. Studio events were simulated in this capture.](ensemble-webkit.png)

## MacBook acceptance test

1. Expand the Actions artifact and then `Studio-Notation-Intel.zip`. Verify the checksum in the build record. Keep this ad hoc signed evaluation app in its own folder. Open a copied `.studio` project and confirm the audio output and MIDI device in the experiment's settings. Its preference storage starts separately from Unified.
2. Create or choose four MIDI instrument tracks, such as Flute, Clarinet, Viola and Cello. Add short passages with overlapping musical time and staggered region starts. If testing a fitted Universal Instrument profile, attach it through Studio's existing instrument controls.
3. Open **Notation** on the rail or **Navigate → Notation (Experimental)**. Choose **Ensemble**, then compare Split and Expanded at 1366×768. Switch Deep Black and Graphite Red through Studio's appearance controls. Adjust UI scale and text size, then zoom the score. Scroll a multi-page score and confirm the requested page appears while the view remains navigable.
4. Stop playback and select a note on each staff. Switch to Piano Roll to confirm the same region and event. Raise a performed pitch, undo, redo and audition it. **Entry pitch** is a sounding MIDI number. **Shorter** and **Longer** change the performed length. **Written value**, **Spelling** and **Staff in** change the score representation. Use those controls and compare the original velocity, onset and duration in Piano Roll. Choose Concert to check the sounding pitch. Add a score-only articulation and confirm that no MIDI switch was created.
5. Split a MIDI region between notes. Duplicate a region or copy a track. Confirm notes still appear at the correct times and that editing a copied note leaves the original untouched. Save twice, close the project and reopen. Inspect both the performed edit and written marks.
6. Use Studio's Play, Stop and Cycle while the score is visible. Space in the score canvas uses the same transport. Shift-click a measure to seek. Compare the playhead against the arrangement across a tempo and meter change and a loop wrap. Record a short phrase from a physical MIDI keyboard on an existing track. Stop and check the ensemble and Piano Roll, then check latency and audio continuity during zoom and scrolling.
7. Choose **Open MusicXML** and use [the edited study](../edited.musicxml). Experiment with slurs, ties, triplets and Option-click chord entry in Note mode. Choose **Score file → Store in Project**, save, close and reopen. Verify the independent score and export MusicXML. Reopen that file and check notes, voices and marks.
8. Choose **Score file → Publish Score**. Select a local LilyPond `bin` directory with `musicxml2ly` and `lilypond`. Set PDF and SVG, choose conductor and parts, enter title/composer and select an output folder. Open the results in Preview and a browser. Repeat with Cancel and check that no incomplete publication folder remains.
9. For a picture cue, add the cue and a hit point in Film Scoring, then select the landmark in Notation. Confirm the shared timeline lands at the same picture frame. Use the [100-staff fixture](../100-staves.musicxml) to check viewport responsiveness. Its tall paper is a stress-test setting.

## Intel performance

System WKWebView on GitHub's Intel macOS 15.8.3 runner, using the final application resources. Each score has eight measures across two tall pages. First visible time is measured from the start of score load through SVG decode and two animation frames. Editing times cover eight pitch commands with refresh and decode. The p95 is nearest rank, so it is the slowest of eight. No Studio audio ran in this harness. [Raw measurements](intel-scale.json) · [Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49453990657)

| Staves | Load and layout | First visible from load | Edit median / p95 | Second-page scroll / zoom | Peak / short idle RSS | CPU |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 164 ms | 545 ms | 407 / 458 ms | 122 / 66 ms | 737 / 737 MiB | 188% |
| 30 | 318 ms | 1011 ms | 499.5 / 607 ms | 138 / 69 ms | 813 / 808 MiB | 122% |
| 60 | 519 ms | 1575 ms | 984 / 1303 ms | 289 / 56 ms | 951 / 921 MiB | 115% |
| 100 | 1031 ms | 2769 ms | 1637.5 / 2229 ms | 319 / 61 ms | 1020 / 1006 MiB | 108% |

Peak summed RSS over startup, all workloads and the restored score was **1146 MiB**. The complete run consumed 72.39 CPU seconds over 57.51 seconds. CPU percentage is relative to one core. The test sampled WebKit and the host about every 100 ms. Short idle RSS is the median of 3–4 observed samples during a 700 ms pause. Shared pages may be counted multiple times. The benchmark does not measure physical MacBook thermals, audio callback deadlines or sustained memory over hours. The earlier continuous-mode results used different fixtures. A controlled comparison is needed to quantify savings beyond the page count.

## Native comparison

The native service passed the same atomic-edit and recovery test on Intel macOS. It recorded **115.2 MiB** peak child RSS over the workload, including recovery. This is the largest child process, as measured by `getrusage`. The WebKit RSS sample sums multiple processes. [Intel native logs](native-intel.txt) · [Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49453383741)

| Staves | Open | First page SVG | Pitch and SVG median / p95 |
|---:|---:|---:|---:|
| 10 | 8.1 ms | 50.7 ms | 46.7 / 51.1 ms |
| 30 | 17.7 ms | 182.3 ms | 182.2 / 199.2 ms |
| 60 | 46.7 ms | 514 ms | 522.3 / 547.5 ms |
| 100 | 66.3 ms | 1194.6 ms | 1281.8 / 1912.1 ms |

## Candidate engines and handoff

The application continues to use pinned OurTextScores and its Qt-free MuseScore 4.7.4 engine. A separate playback-disabled rebuild passed offline WebKit editing and reduced raw WASM by 10.1%. [Build and licensing follow-up](without-playback.md) The standalone Engrave service runs persistently, with a versioned request stream, typed note geometry, bounded rendering, atomic pitch batches, stale-revision rejection and a native checkpoint. Linux verified recovery after killing the old process. Both benchmark drivers used identical eight-bar tall score fixtures and eight pitch edits. The native timing ends when an SVG reaches disk. WebKit includes image decode and two frame callbacks, so the timings do not establish a direct speedup. [Native Linux results](native-linux.txt) · [Service protocol and recovery](native-service.md)

Direct engine probes confirmed grand-staff MusicXML round trips, exact pitch for two different clicked chord heads through selection MIME, crescendo/diminuendo and pedal exports, and per-staff system bands with page measure ranges. The linked app still uses the performed-note chooser for ambiguous chord members and ties. These probes identify practical paths for narrower selection highlights, grand-staff projection and additional written controls. [Capability tests](engine-capabilities.txt)

The nightly branch passed Intel CI and is ready for the MacBook acceptance checks before a Department 00 review. Keep the existing integration base intact. Review the app flag, project schema and test log together. Production priorities are stable written identities and conflict resolution across arbitrary region operations, grand staves, measured incremental system rendering, a verified profile-to-performance approval flow and a release-grade source/notice bundle. [Historical baseline](../README.md) · [Licensing record](../licenses.md)

### Other tests and publication evidence

- The Linux WebKit tests exercised actual engraving and exported XML, with mocked Studio events clearly identified. Standalone tests exercise the playback graph and Film Scoring Core. The Intel application tests exercise Studio integration. [WebKit log](webkit.txt)
- Portable reruns covered 21 appearance combinations, Film Scoring state and cue delivery, and 68,526 Ostinato checks. [Results](portable-regressions.txt)
- The native launcher test produced a real conductor PDF and SVG, then cancelled a second run and verified staging-folder cleanup. A separate CLI invocation produced the four instrument parts. [Publisher log](lilypond.txt) · [Publishing fixture and prior PDF/SVG examples](../parts)

### Instrument review prototype

The standalone review resolves exact catalog techniques for pizzicato, arco, staccato, spiccato, marcato, explicitly named bowed tremolo, con sordino and senza sordino. The tests also cover sustain pedal and an explicit legato choice for a slur. Generic tremolo stays unassigned. A written dynamic or hairpin does not imply a device envelope. Named instructions, existing manual expression, ambiguous elements, wrong channels, and notation-only choices prevent automatic use. The review returns a semantic ID and profile element ID, without creating a MIDI instruction. The prototype runs against Studio's real catalog with synthetic user-authored bindings. [Review source](../../../tools/notation/TechniqueReview.h) · [Test evidence](instrument-review.txt)

### First overnight checkpoint

The first overnight app at `90af15adea959c564b3b10f7c54f3970f2d235ab` passed its direct four-staff Studio test and all 67 tests reported by the full CTest suite. This checkpoint predates successive regions, staff transposition, Film Scoring landmarks and the extended recording and dock tests. [Intel run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49452288109) · [Verified checkpoint ZIP](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49452288109/artifacts/16840145693) · [Archive inspection](checkpoint-inspection.txt)

![The first overnight Intel Studio test editing a Tracktion-backed four-staff ensemble](checkpoint-studio.png)

### Hosted audio and recording checkpoint

The next binary at `51e339800cd7f4236f546c8cf24b29fea287e4ef` passed the dedicated hosted test. It edited an actual MIDI note, split and copied regions, produced a synth peak of 0.01657 in Tracktion's hosted audio buffer, and captured a hosted MIDI note that appeared in the ensemble. It wrote the project twice, reopened it from disk and checked the written document, persistent note ID and performed pitch. The separate dock assertion failed because it checked the Deep Black rail color for the canvas. The follow-up derives the expected canvas color from Studio's palette and defers WebKit navigation until the panel has visible bounds. [Hosted test log](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49453990742/job/152234245624)

The final build repeated the hosted scenario and produced the same ensemble image shown above.
