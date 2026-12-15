# Playback-disabled MuseScore build

A source rebuild of the pinned Qt-free MuseScore 4.7.4 engine passed offline WebKit editing tests when built with `MS47_WITH_PLAYBACK=OFF`. It uses the same OurTextScores revision `1511e516a8b23d282118b9884092aaa3added6a5`, MuseScore revision `7688c005ad963ba09ee715aae53dbc7e8c9d5ef8`, eight upstream patches and Emscripten 4.0.7. The build retains following, positions and tempo conversion. Its browser capabilities reported stream handle version 0 and SoundFont generation disabled. The engine-only target excludes the audio engine and MPE link branch when configured this way.

| Resource | Verified app pin | Playback-disabled scratch build |
|---|---:|---:|
| Raw WASM | 13,637,382 bytes | 12,260,651 bytes |
| Resource pack | 13,754,257 bytes | 13,754,257 bytes |
| Adapted engine.js | 36,848,541 bytes | 34,990,446 bytes |

The raw WASM shrank by 10.1%. The resource pack had the same SHA-256. The scratch engine SHA-256 was `0d26e3c82b0dc743715a4b01ffb8326003884b5587eea3afd54ed217236d6529`. Its underlying WASM SHA-256 was `c0f9c35aa06a5ce62fbc2cd3842d34c8ca3ac965c345310a0907cf01165db49b`. The test covered the offline worker, MusicXML editing and export, layout, linked host messages and no network requests. [Test output](without-playback.txt)

The app ZIP still carries the original pinned package. A separate Intel WebKit run and a dependency/link-map inventory are needed before changing the pinned package. Stripping the audio build targets does not resolve Studio's combined-work or font obligations.

## Linux WebKit comparison

Two alternating fresh-browser passes per engine used the same synthetic eight-bar continuous scores and the same local editor code. The worker was warm before the timed load. The measurements cover load, layout, SVG and image decode. These medians are descriptive. The small sample and the differences in observed memory and processing time do not support a general performance improvement. [Raw results](without-playback-scale.json)

| Staves | Shipped pin wall / peak RSS | Playback-disabled wall / peak RSS |
|---:|---:|---:|
| 10 | 1.184 s / 892.0 MiB | 0.744 s / 863.0 MiB |
| 30 | 1.323 s / 942.0 MiB | 1.250 s / 926.0 MiB |
| 60 | 1.339 s / 1026.0 MiB | 1.107 s / 1023.0 MiB |
| 100 | 1.939 s / 1084.5 MiB | 1.789 s / 1080.5 MiB |

## Reproduce

Use a disposable checkout of each upstream revision and the published Emscripten version. The build needs CMake, Ninja, Python 3, Node/npm and `xxd`. Prepare the location variables before running these commands from the Studio root. [Upstream build script](https://github.com/OurTextScores/OTS_WebEditor/blob/1511e516a8b23d282118b9884092aaa3added6a5/tools/musescore/build.sh)

```sh
MS47_SOURCE="$MUSESCORE_CHECKOUT" MS47_BUILD="$SCRATCH_OUTPUT/build" \
MS47_RESOURCE_ROOT="$SCRATCH_OUTPUT/resources" MS47_EMSDK="$EMSDK_407" \
MS47_WITH_PLAYBACK=OFF MS47_FAST_LINK=OFF MS47_JOBS=2 \
bash "$OTS_CHECKOUT/tools/musescore/build.sh"

node "$OTS_CHECKOUT/tools/musescore/bundle.mjs" "$SCRATCH_OUTPUT/bundle" "$SCRATCH_OUTPUT/build"
python3 tests/notation/stage_variant.py "$PWD" "$SCRATCH_OUTPUT/bundle" "$SCRATCH_OUTPUT/studio-ui"
cp notation/{index.html,editor.js,score.js,style.css} "$SCRATCH_OUTPUT/studio-ui/"
python3 tests/notation/webkit.py "$SCRATCH_OUTPUT/studio-ui" "$SCRATCH_OUTPUT/screens"
```

The first fast-link attempt compiled the sources but generated unminified JavaScript. The pinned post-link packaging fix expects the optimized wrapper. Linking normally resolved that mismatch. The variant staging script reuses Studio's worker adapter against local freshly built inputs. The normal application staging script still enforces the original upstream hashes.
