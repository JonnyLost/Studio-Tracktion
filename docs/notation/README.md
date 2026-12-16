# Studio Notation · N0B–N2 research

[N4.9 continuous notation and acceptance](n4.9/README.md) · [N4.8 direct score manipulation and acceptance](n4.8/README.md) · [N4 expressive playback, New Score instruments and December 16 acceptance](n4/README.md) · [N3 score-first composition and acceptance](n3/README.md)

Department 04 · Composition & Film Scoring · December 15, 2026

This page preserves the N0B–N2 baseline. The [overnight acceptance package](overnight/README.md) records the earlier docked ensemble build.

**Decision** — Keep the integration experimental. The offline MuseScore 4.7.4 editor can edit multi-part MusicXML and work with one active Tracktion MIDI clip. The two editing paths have different ownership. An imported orchestral score does not create a set of playable Studio tracks.

The branch is `research/studio-notation-engine-n0`. Its sole base is [Unified U2.6](https://github.com/JonnyLost/Studio-Tracktion/commit/9e503092dd45b4e6c42c4a14b8cf2dd81a0f9060), the December 14 Audio Editor and Live Environments candidate. The older unnumbered Unified branch was at `eb584de02bade4cbdc84ef85d2330f5b00a30780`. Neither ref was updated. Notation is off by default. The existing macOS 14.0 minimum is unchanged.

[Build and test record](verification.md) · [Licensing and pins](licenses.md) · [Conductor PDF](parts/Conductor.pdf) · [All PDFs and SVGs](parts) · [Edited score](edited.musicxml) · [100-staff test](100-staves.musicxml)

[Download the Intel Studio test build](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437418074/artifacts/16832709152) · [Successful in-app test](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437418074) · [App source revision](https://github.com/JonnyLost/Studio-Tracktion/tree/4b60bfa593383efcefb823d57e4956ac70987f01)

Sign in to GitHub to download before December 22, 2026 at 01:43 UTC. Expand the artifact and then `Studio-Notation-Intel.zip`. Keep this ad hoc signed, unnotarized build separate from the installed Studio application. Gatekeeper may block it. It uses Studio's existing bundle ID and can share preferences. Use a test project. The minimum OS is macOS 14.0 and the tested runner used 15.8.3.

**Inside Studio on Intel macOS** — The selected D♯5 came from a Tracktion MIDI event. The inspector still shows its onset at beat 3.030 and its performed duration of 0.960 beats. The vertical gold line shows the transport after seeking. The screenshot captures the embedded view inside the running Studio test process.

![Studio Notation linked to a real Tracktion clip after pitch, undo, redo and seek](studio-notation.png)

**Independent MusicXML view** — The same offline editor in the Intel system WebKit harness.

![A selected flute note after a pitch change on Intel macOS in the system WebKit test host](intel-webkit.png)

### Try it in Studio

1. Use the experimental build with a copy of a project. Open **Navigate → Studio Notation (Experimental)**. This creates a resizable native Studio window. Closing it hides it for reuse during the session. Quit releases its worker. The editor loads its scripts, WASM and data from the application bundle.
2. For a playable score, select one simple MIDI region in the Piano Roll. Open Notation for the first time or click **Piano Roll** in the editor to read the current clip. Stop playback before editing. Click a single note or use **Performed note** for a chord or a tied passage. Edit pitch with ↑ and ↓. The left and right buttons move by a sixteenth while retaining the source timing offset. **Note** inserts the chosen MIDI pitch and duration at an existing segment. Delete removes the selected event. The clip control for pitch uses MIDI integers. New notes start at velocity 100.
3. Shift-click within a bar to seek. Use Play and Stop for Studio's transport. A moving line follows Tracktion. Undo and Redo in this mode use **project history**, including non-notation transactions. Save the Studio project to keep the performed notes and written marks. Reload the Piano Roll after recording or editing elsewhere. A changed clip or mismatched note can require a reload.
4. For independent editing, use **Open MusicXML** with an uncompressed partwise .musicxml or .xml file up to 8 MiB. With no eligible clip the editor starts with the original four-part study *North Window*. Select a note, then change its pitch, voice, articulation or dynamics. Choose **Note** or **Rest**, choose a duration and click the staff. Select a location before changing clef, key or meter. Use Pages or Continuous and the zoom buttons. Undo and Redo belong to this score.
5. Use **Export MusicXML** before quitting or replacing an independent score. Choose a filename ending in .musicxml or .xml. This is the independent document's persistence path. The project does not autosave it. Export of a linked clip captures its written projection. Keep the Studio project for exact performance data.

The independent path never sends audio or MIDI. The linked path uses the instruments already on the track. No separate synthesizer, sample download, local server or desktop MuseScore launch is required. Use trusted local files for evaluation. This experimental importer has no hostile-input qualification.

### What is connected

| Area | Implemented | Limit |
|---|---|---|
| Host | JUCE DocumentWindow, WKWebView with a five-file allowlist, native file choosers, Studio interface percentage and score zoom | Floating window and fixed slate colors. No dock or full theme binding |
| Engraving | OTS worker, page and line modes, SVG displayed as images, page-local hit testing, MusicXML export | Full SVG refresh after edits. Dense page layouts need explicit page dimensions |
| MIDI | One active Piano Roll sequence, performed note list, display grid, pitch, move, add, delete and written marks | No simultaneous orchestral track mapping, split staves, transposition model or complete polyphonic transcription |
| Timeline | Content beat conversion through the clip, position polling at 20 Hz while shown, bar seek and follow | Clip-relative bars, starting meter only, no pickup or tempo-map engraving. Timeline authority stays with Tracktion |
| Persistence | Clip event ValueTree properties in project state, separate MusicXML files | No complete independent score model in the project. No lossless round trip for all MusicXML constructs |
| Articulations | Reuse attached profile labels and IDs, skip named and known switch events, protect assigned notes, store score-only marks | No generated switches. Matching prototype is isolated and read-only |

![Continuous layout in the WebKit test](continuous.png)

### Data contract and edit boundaries

The C++ boundary is [Window.cpp](../../notation/Window.cpp). The host reads the active take and projects a bounded snapshot into [score.js](../../notation/score.js). A note carries a temporary ID until a notation edit promotes it to `studioScoreId`. The exact source ValueTree and performed pitch, onset and duration are checked when editing an existing note. On refresh the bridge reuses IDs where possible, issues a new revision, and rejects old revisions. Existing IDs copied by duplication can collide. Temporary IDs and row order are not global identity. The bridge does not lock an entire arrangement or automatically reproject every external change.

The display rounds to sixteenths, closes small release gaps and splits bar-crossing notes into tied fragments. Equal onsets and lengths group into chords. Independent overlaps use up to four voices. Extra voices are rejected. A clip must be linear and unmuted, with a valid sequence, no takes, MPE, groove or clip quantisation, at most 1,024 quarter beats and 8,192 notes. Left-edge sustaining notes, complex clip transforms and negative time need further work. Pitch and move commands modify the existing note via Tracktion setters in a JUCE undo transaction. A move adds a delta. The score never bulk-replaces the sequence. Layout, zoom and engraving cannot write performed timing. Existing velocity, length, controller automation and expression stay on their original events. No tempo is inferred from the notation engine.

Known switches, named performance events and display-only instructions use separate paths. The bridge reuses Studio's validated profile attachment, native sampler mappings and `designer::isNamedEvent`. It refuses changes that collide with reserved pitches or overlap the same pitch. When clips contain assigned per-note articulations, perform note edits in Piano Roll. Unlabelled external switches cannot be inferred safely. `studioWrittenArt` and `studioWrittenDynamic` carry written instructions, and never overwrite manual controller data. [TechniqueReview.h](../../tools/notation/TechniqueReview.h) tests exact catalog semantics against a validated profile. A matching element only becomes a review candidate. Ambiguity, channel mismatch, missing bindings and existing named instructions prevent automatic use.

### Candidate assessment

| Candidate | Evidence | Assessment |
|---|---|---|
| [Engrave](https://github.com/engrave-music/engrave/tree/0ed07c30c3cc1014f3d7f76a3f04b9d005b7aaa4) | MuseScore 5 development fork. C++23 builds on Intel macOS and Linux, public module client, query by typed note handle, expected-revision edit, stale rejection, measure positions, SVG, MusicXML export and reopen. Native code offers checkpoints and explicit atomic batches | Strong native candidate. Own thread per document, page-oriented layout, Bazel/xclang/loia and ABI shim complicate direct linking. The temporary Darwin port passed after changing the ABI setup, Cairo headers and loia condition waits. [Native results](verification.md) |
| [OurTextScores](https://github.com/OurTextScores/OTS_WebEditor/tree/1511e516a8b23d282118b9884092aaa3added6a5) | Qt-free MuseScore 4.7.4, Emscripten 4.0.7, current bridge and worker. Binary assets checked against LFS SHA-256. Actual pitch, entry, selection, layout, interchange and Intel WebKit tests | Chosen for this experiment. Local worker handles engraving. Memory, full redraws, JS API drift and lack of durable cross-engine identities need work |
| [MuseScore directly](https://github.com/musescore/MuseScore/tree/7688c005ad963ba09ee715aae53dbc7e8c9d5ef8) | Reviewed pinned engraving, notation and MusicXML CMake targets. Engraving needs muse::draw, optionally Qt Quick, and resource registration. Notation uses engraving and framework services. OTS carries eight patches including its no-Qt adaptation | Direct extraction would maintain a second framework and resource bootstrap. Reuse the tested fork or isolate a reduced native helper. No independent upstream desktop build attempted |
| [Lomse](https://github.com/lenmus/lomse/tree/2067a01cd652a723e22746683d271b43f8d2ff38) | Independent C++ library, MusicXML support, editing, static/shared CMake builds, FreeType and optional PNG, compression and fontconfig | Fallback. Distinct layout and interaction model. Source and build review only because both derived paths reached actual edits |

### Architecture recommendation

Use Tracktion for performed events and the transport, with a Studio-owned written score beside them. Give each user action one project transaction. A renderer should be able to disappear and recover from a snapshot without losing a note. Keep OTS as the interactive reference while testing the native Engrave client behind a narrow process interface. The Intel port and the small Linux probe justify that comparison. The current app already exercises an editor through WebKit. The native client has yet to demonstrate a complete editor, continuous view, comparable UI responsiveness or safe recovery. Neither engine has been selected for production.

### Proposed production sequence

1. **Identity and transactions.** Give parts, voices, written events and performances separate IDs in a versioned Studio score tree. Persist one-to-many links for ties, chords, ornaments and controller events. Validate duplication, splitting, takes, save/reopen and undo as whole-project operations. Preserve manually programmed events and resolve conflicts explicitly.
2. **Replaceable engine.** Separate a versioned renderer interface from the WebKit presentation layer. Pass immutable score revisions, commands, hit geometry and dirty-system ranges. Keep per-document state on one worker. Compare the same fixtures through a native Engrave helper using atomic batches and the current WASM engine. Bound resources, isolate file access, cancel stale revisions and restore from Studio-owned snapshots on failure.
3. **Orchestral editing.** Add multi-track alignment via the tempo and signature map, automatic staff sizes, transposing profiles, written versus sounding pitch, ties, tuplets, pickup bars and reversible quantisation. Keep dynamics as notation until the user reviews an exact catalog mapping. Use the existing named-performance transaction machinery for approved changes.
4. **Performance and release gates.** Cache immutable SVGs and segment geometry by document revision, part, layout and page. Rebuild dirty systems and visible pages first. Measure first paint, p95 edits, steady memory, idle energy and audio deadline misses on a physical Intel MacBook. Complete source, font, dependency and signing review before deciding on distribution. Add an explicit publish dialog after isolating the LilyPond toolchain.
