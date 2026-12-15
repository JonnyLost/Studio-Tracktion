# N0B–N2 verification record

See the [overnight acceptance package](overnight/README.md) for subsequent builds and benchmarks.

## Intel macOS

### Integrated Studio run passed

[Actions run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437418074) · [App and source](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437418074/artifacts/16832709152) · [In-process capture](studio-notation.png) · [Build and checksum evidence](evidence/studio-intel.txt)

The Release application was built from `4b60bfa593383efcefb823d57e4956ac70987f01` on Intel macOS 15.8.3. The archive's source commit and the application files match the research branch. Later changes add tests, standalone probes and documentation. The existing SoundFont test, dependency checks, bundle and deep signature checks passed. The downloaded archive and its inner app and source ZIPs passed CRC checks. Mach-O inspection confirmed x86_64 and minimum macOS 14.0. The bundled UI matched the archived source and engine.js matched a locally staged copy byte for byte.

The [in-app test](../../tests/notation/Integration.cpp) created a real Tracktion edit, MIDI clip and Piano Roll, selected D5 and invoked the embedded editor's pitch button. The underlying note moved from MIDI 74 to 75. The test verified its persistent ID, 2.03-beat zero-based onset, 0.96-beat duration, velocity 93, CC11 and a manual event. Project undo and redo updated the view. A seek to content beat 5.5 moved the real transport. The test checked cursor presence and captured the embedded view. The test invokes the notation window directly with a synthetic clip and a no-op play callback. It does not test opening the menu, audible playback, live recording, physical MIDI, Gatekeeper, uninterrupted audio or the full Unified suite.

The GitHub artifact expires December 22, 2026 at 01:43 UTC. Verify the outer ZIP against SHA-256 `390d77a893975fff383c505f8f006d79ea566a4fc17f5bc7d192d2249346396e`. The inner app ZIP has SHA-256 `6e8e2b4c7476e2cfb6332898ecc0ff784ddd8f2f57a1719bc12483227d2ae94c`.

### Other Intel checks

- [First Studio build](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49435565284) at `bbc02487efa9a86aef12a93a16a36a247e5ccd1d` passed Release compilation, the existing SoundFont smoke test, bundle checks, x86_64, minimum macOS 14.0 and ad hoc codesign verification. ZIP CRC, Mach-O load commands and resource checksums were independently inspected.
- [System WebKit harness](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437799280) loaded the actual offline resources using the JUCE URL scheme, imported the synthetic score, selected the first note, raised it, checked exported MusicXML and took the [Intel screenshot](intel-webkit.png). This harness uses Swift and WKWebView directly. The earlier run's WebKit step also passed.
- [Native Engrave retry](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437799280) uses a disposable copy. The original ABI shim contains an explicit unsupported-platform error. The probe omits this shim and its C++ runtime suppression, avoids ELF-specific identical-code folding and requests deployment target 14.0 via the environment. The [first attempt](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49436640775) failed in Cairo because the Apple SDK declares strtod_l in xlocale.h. Enabling Cairo's existing HAVE_XLOCALE_H guard solved that problem. Loia 0.23.0 then failed to compile because Darwin lacks pthread_condattr_setclock. The [third run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49439310635) uses pthread_cond_timedwait_relative_np with the remaining monotonic duration. These changes apply solely to the temporary probe checkout.
- **Native Engrave passed** on macOS 15.8.3 Intel at research revision `d2a765e2aea8e8d0dd78fc359794429d9e953d2e`. Bazel completed 1,388 actions. The public C++ client selected the first note by handle, changed D5 to G4, rejected a stale revision, read 12 measure locations and rendered 224,493 SVG bytes. It exported 80,430 bytes of MusicXML and reopened the result. The script verified the exported pitch and SVG root. [Selected log lines](evidence/engrave-intel.txt). This validates a standalone executable. Compatibility with Studio's C++ ABI, universal binaries, minimum OS of the standalone probe, long sessions and thread shutdown under stress remain open. The app does not link Engrave.

## Standalone verification

- **Engrave** — Bazel 9.3.2 on x86_64 Linux built the native public example and the [typed client](../../tools/notation/engrave-probe.cpp). The top-level library target alone ran no compilation actions, so the executable was built and run. The study and 42 templates passed 172 export/reopen checks across MSCZ, MusicXML, MXL and MIDI. Some multi-staff templates emitted barLineSpan warnings. [Round trips](evidence/engrave-roundtrips.txt). The custom client selected a note, changed D5 to G4, rejected the old revision, returned 12 measures, produced 224,493 SVG bytes and 80,420 MusicXML bytes and reopened the XML. The serialized pitch and SVG root were checked. [Probe log](evidence/engrave-linux.txt).
- **WebKit** — [Playwright test](../../tests/notation/webkit.py) under Linux with the same staged assets. Assertions read exported score data after clef, key, meter, second voice, pitch, dynamic, staccato, delete, note and rest edits, undo and redo. Export, reimport, zoom, page/continuous switching and offline requests were checked. A simulated JUCE event channel separately checked the cursor, pitch and time movement, insertion, deletion, dynamics, articulation, worker reuse, two-way selection, play, stop and seek requests. A 6/8 fixture with four overlapping voices, chord, rests, ties and marks survived engraving and MusicXML export. [Results](evidence/editor.txt) and [clip screenshot with simulated host](clip-projection.png).
- **Tracktion** — A C++20 executable compiled the pinned MidiList and JUCE implementation. It checked a 0.03625-beat offset, 0.853-beat length, velocity 93, CC1, CC11, manual named events, note removal, undo/redo and ValueTree XML rehydration. This focused test exercises the MIDI primitives separately from the app window. A read-only review checked Studio's actual 433-technique catalog, explicit binding, ambiguity, wrong channel and existing manual events. [Results](evidence/midi.txt).
- **Regression scope** — Existing appearance metrics passed all 21 scale/text combinations. Film cue sheet, picture sync, cue delivery and stem delivery tests passed. Ostinato Core passed 68,526 checks. These are selected tests, not the full Unified regression suite.
- **Publishing** — Converted [the edited score](edited.musicxml) with musicxml2ly and LilyPond 2.24.4. Produced a conductor score and separate Flute, Violin, Viola and Cello outputs in both [PDF and SVG](parts). Each PDF reopened as one page with embedded fonts. Inspected the rendered pages and parsed SVG roots and paths. Initial overlapping dynamics in the synthetic test were corrected by placing the second dynamic later. The final run emitted no conversion warnings. This is a local command-line publishing worker. There is no in-app publish button or bundled LilyPond.

## Performance

### Intel macOS 15 system WebKit

[Run and timing log](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49438813150) · [Measurements](evidence/intel.json) · [Workload](../../tests/notation/IntelScale.js) · [Process sampling](../../tests/notation/intel.py)

| Staves | Load + line layout | Initial SVG + decode | Pitch edit | Refresh + decode |
|---:|---:|---:|---:|---:|
| 10 | 464 ms | 1,035 ms | 12 ms | 1,111 ms |
| 30 | 1,503 ms | 1,945 ms | 44 ms | 691 ms |
| 60 | 1,927 ms | 2,771 ms | 91 ms | 2,314 ms |
| 100 | 1,925 ms | 2,255 ms | 63 ms | 2,633 ms |

One ascending pass using the bundled editor code, a warm worker, eight bars per size, independent documents and a Swift test host. The harness selected a note, changed its pitch, refreshed the view, checked undo and verified part counts. It then restored the four-part study and verified a pitch change in exported XML. Decode includes geometry, SVG and image loading. Compositor presentation time is excluded. Small differences between sizes are inconclusive.

The host plus newly observed WebKit processes (four processes total) peaked at **1,154 MiB summed RSS** and consumed 50.59 CPU seconds over 35.96 seconds, about 141% of one core. This includes initial startup, all four trials, the restored study and capture. Samples every 100 ms can miss brief peaks and CPU at process exit. Shared pages can be counted twice. WASM heap allocation reported 64 MiB at each size. The runner does not measure a physical MacBook, Studio playback or sustained thermal behavior. A 2.63-second refresh is too slow for interactive orchestral work.

### Linux WebKit

Linux x86_64 cloud guest. Two CPU quota cores, 8 GiB memory, Playwright WebKit. Scores contain eight measures of synthetic repeating four-instrument groups. Results are directional. They exclude the DAW, live playback and physical MacBook thermals.

| Staves | XML load + line layout | SVG generation | Decode | Wall | CPU seconds | CPU % | Peak summed RSS |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 119 ms | 139 ms | 135 ms | 407 ms | 0.80 | 197 | 881 MiB |
| 30 | 478 ms | 327 ms | 189 ms | 1,009 ms | 1.97 | 195 | 955 MiB |
| 60 | 703 ms | 391 ms | 244 ms | 1,384 ms | 2.11 | 152 | 1,036 MiB |
| 100 | 587 ms | 496 ms | 643 ms | 1,806 ms | 2.17 | 120 | 1,093 MiB |

[Raw observations](evidence/worker.jsonl) from one ascending pass, including driver and browser subprocesses. Shared pages may be counted more than once. RSS sampling every 25 ms can miss peaks. 100% CPU means one core. The worker was warm and compiled code and caches carried forward. The 64 MiB WASM heap capacity is not total process memory. The [earlier loader](evidence/baseline.jsonl) peaked at 1,364 MiB for 100 staves. Moving base64 literals outside the serialized worker and transferring buffers cut the observed peak by 271 MiB in the second run. No latency improvement is inferred.

| Staves | Median native pitch command through worker | Median full continuous SVG refresh |
|---:|---:|---:|
| 10 | 5 ms | 58 ms |
| 30 | 7 ms | 176 ms |
| 60 | 14 ms | 321 ms |
| 100 | 23 ms | 566 ms |

[Three passes](evidence/layout.jsonl) reused a worker and checked successful selection, pitch and undo. The SVG column excludes decoding and repaint. Redrawing a complete system dominates. Keep current geometry for cursor updates. Cache page/system renders and prefetch only the visible neighborhood before scaling up.

**Page fitting** — At default paper dimensions all eight measure rectangles overflowed vertically for 30, 60 and 100 staves. Continuous rendering succeeded. [A separate check](evidence/tall.txt) imported explicit tall conductor pages and decoded all images with zero measure overflows at 10, 30, 60 and 100 staves. The [large fixture](100-staves.musicxml) uses a deliberately oversized sheet. This is a rendering test, not a recommendation for print sizes.

### What can be cached

The [page experiment](../../tests/notation/pages.py) requested deferred loading and `layoutUntilPageState(0)`. Both trials reported every measure already laid out and the same first SVG as a regular load. Do not budget for a first-page speedup without verifying real partial layout. [Raw results](evidence/pages.jsonl).

| Score | After pitch edit | First SVG | All SVGs |
|---|---|---:|---:|
| 4 staves × 128 bars | 8 of 9 pages byte-identical | 39 ms | 546 ms |
| 10 staves × 48 bars | 10 of 12 pages byte-identical | 50 ms | 346 ms |

Only measure rectangles 1–4 changed in each case. Undo restored the exact MusicXML and measure positions, while a residual SVG difference began at a coordinate differing by 0.000000000001. SVG byte equality is a diagnostic. For a practical cache, use revision and layout inputs, invalidate the edited system through the next stable system break, check downstream measure ranges, and discard the cache after broad style, meter or pagination changes. Schedule the visible page first. These trials still generated every SVG to check reuse potential. Continuous view needs its own system or tile rendering path.

### Native Engrave on Linux

[Fresh-process probe](../../tests/notation/native_scale.py) · [Results](evidence/native.jsonl)

| Staves | Wall | CPU | Peak RSS |
|---:|---:|---:|---:|
| 10 | 288 ms | 258 ms | 40.0 MiB |
| 30 | 266 ms | 266 ms | 46.6 MiB |
| 60 | 467 ms | 466 ms | 56.1 MiB |
| 100 | 1,112 ms | 1,109 ms | 69.0 MiB |

Each standalone x86_64 run opened an eight-bar tall score, queried a note, changed its pitch, rejected the stale edit, located measures, rendered page one, exported MusicXML and reopened it. The driver checked every part's measure count, total pitch count, edited pitch and SVG paths. Linux wait4 measured the child only. This excludes WebKit, interactive presentation, image decoding and Studio. The differing workloads preclude a direct speed or memory ratio. The small standalone footprint warrants another native integration trial.

## Reproduce

Use the [Intel workflow](../../.github/workflows/notation-intel.yml) for pinned Tracktion/JUCE and SoundFont dependency preparation. Add these arguments to the standard Studio macOS CMake configure after staging. Use an absolute path for the engine. Resources are generated in the build tree, and do not require networking at runtime.

```sh
python3 notation/stage.py "$PWD/build-score"
cp notation/{index.html,editor.js,score.js,style.css} build-score/
cmake -S . -B build -G Xcode -DTRACKTION_ROOT="$TRACKTION_ROOT" \
  -DCMAKE_PREFIX_PATH="$SOUNDFONT_PREFIX" -DSTUDIO_NOTATION=ON \
  -DSTUDIO_NOTATION_ENGINE="$PWD/build-score/engine.js" -DBUILD_TESTING=ON \
  -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
cmake --build build --config Release --target Studio --parallel 4
```

Follow the workflow's bundling and signing steps before launching the app. The integrated smoke flag is `--studio-test-notation`. Supply an absolute path via `STUDIO_NOTATION_SCREENSHOT` for the in-process capture.

For the portable checks install Python Playwright with WebKit and psutil. The MIDI harness needs Linux, GCC and the JUCE development headers. The engine probe needs Bazel 9.3.2, Python, Git and Node. Each command below runs from the repository root.

```sh
node tests/notation/projection.js
bash tests/notation/run-midi.sh "$TRACKTION_ROOT" build-midi-check
python3 tests/notation/webkit.py build-score build-screens
python3 tests/notation/bench.py build-score
python3 tests/notation/scaling.py build-score
python3 tests/notation/tall.py build-score
python3 tests/notation/pages.py build-score
bash tools/notation/engrave-probe.sh build-engrave-probe
python3 tests/notation/native_scale.py build-engrave-probe/engine/bazel-bin/example_embedder build-engrave-probe/assets
python3 tools/notation/publish.py docs/notation/edited.musicxml build-publication --bin "$LILYPOND_BIN"
```

Use fresh output directories for publishing and Engrave. The publisher accepts only trusted partwise MusicXML. It does not require reading or editing LilyPond syntax. Review output for page turns, transpositions, cues, part names and expression before performance use.
