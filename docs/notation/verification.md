# Verification record

## Intel macOS

- [First Studio build](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49435565284) at `bbc02487efa9a86aef12a93a16a36a247e5ccd1d` passed Release compilation, the existing SoundFont smoke test, bundle checks, x86_64, minimum macOS 14.0 and ad hoc codesign verification. ZIP CRC, Mach-O load commands and resource checksums were independently inspected.
- [System WebKit harness](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437799280) loaded the actual offline resources using the JUCE URL scheme, imported the synthetic score, selected the first note, raised it, checked exported MusicXML and took the [Intel screenshot](intel-webkit.png). This harness uses Swift and WKWebView directly. The earlier run's WebKit step also passed.
- [Integrated Studio run](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437418074) uses application commit `4b60bfa593383efcefb823d57e4956ac70987f01`. See below for the result.
- [Native Engrave retry](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49437799280) uses a disposable copy. The original ABI shim contains an explicit unsupported-platform error. The probe omits this shim and its C++ runtime suppression, avoids ELF-specific identical-code folding and keeps the deployment target at 14.0. The [first attempt](https://github.com/JonnyLost/Studio-Tracktion/actions/runs/49436640775) failed in Cairo because the Apple SDK declares strtod_l in xlocale.h. The retry enables Cairo's existing HAVE_XLOCALE_H guard for that file.

## Standalone verification

- **Engrave** — Bazel 9.3.2 on x86_64 Linux built the native public example and the [typed client](../../tools/notation/engrave-probe.cpp). The top-level library target alone ran no compilation actions, so the executable was built and run. The study and 42 templates passed 172 export/reopen checks across MSCZ, MusicXML, MXL and MIDI. Some multi-staff templates emitted barLineSpan warnings. [Round trips](evidence/engrave-roundtrips.txt). The custom client selected a note, changed D5 to G4, rejected the old revision, returned 12 measures, produced 224,493 SVG bytes and 80,420 MusicXML bytes and reopened the XML. The serialized pitch and SVG root were checked. [Probe log](evidence/engrave-linux.txt).
- **WebKit** — [Playwright test](../../tests/notation/webkit.py) under Linux with the same staged assets. Assertions read exported score data after clef, key, meter, second voice, pitch, dynamic, staccato, delete, note and rest edits, undo and redo. Export, reimport, zoom, page/continuous switching and offline requests were checked. A simulated JUCE event channel separately checked the cursor, move request, worker reuse, two-way selection and seek. [Results](evidence/editor.txt) and [clip screenshot with simulated host](clip-projection.png).
- **Tracktion** — A C++20 executable compiled the pinned MidiList and JUCE implementation. It checked a 0.03625-beat offset, 0.853-beat length, velocity 93, CC1, CC11, manual named events, note removal, undo/redo and ValueTree XML rehydration. This focused test exercises the MIDI primitives separately from the app window. A read-only review checked Studio's actual 433-technique catalog, explicit binding, ambiguity, wrong channel and existing manual events. [Results](evidence/midi.txt).
- **Regression scope** — Existing appearance metrics passed all 21 scale/text combinations. Film cue sheet, picture sync, cue delivery and stem delivery tests passed. Ostinato Core passed 68,526 checks. These are selected tests, not the full Unified regression suite.
- **Publishing** — Converted [the edited score](edited.musicxml) with musicxml2ly and LilyPond 2.24.4. Produced a conductor score and separate Flute, Violin, Viola and Cello outputs in both [PDF and SVG](parts). Each PDF reopened as one page with embedded fonts. Inspected the rendered pages and parsed SVG roots and paths. Initial overlapping dynamics in the synthetic test were corrected by placing the second dynamic later. The final run emitted no conversion warnings. This is a local command-line publishing worker. There is no in-app publish button or bundled LilyPond.

## Performance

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
bash tools/notation/engrave-probe.sh build-engrave-probe
python3 tools/notation/publish.py docs/notation/edited.musicxml build-publication --bin "$LILYPOND_BIN"
```

Use fresh output directories for publishing and Engrave. The publisher accepts only trusted partwise MusicXML. It does not require reading or editing LilyPond syntax. Review output for page turns, transpositions, cues, part names and expression before performance use.
