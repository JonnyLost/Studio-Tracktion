# Engrave service experiment

A pinned Engrave executable owns one score at a time and reads sequential newline-delimited ASCII commands from stdin. Each request starts with version `1`. The reply starts with `1 OK` or `1 ERR`. Error replies contain a short stable reason. The caller waits for one reply before sending the next request. Inputs and outputs live in a private working directory chosen by the caller. [Helper source](../../../tools/notation/engrave-service.cpp)

| Command | Result |
|---|---|
| `1 PING` | Version handshake |
| `1 LOAD` | Open `input.musicxml`, return generation, revision, part count and measure count |
| `1 RESUME` | Open `checkpoint.mscz` after process replacement |
| `1 FIRST generation revision` | Return first note ID, staff, voice, page and layout box at 1200 DPI |
| `1 HIT generation revision page startMeasure measureCount x y` | Resolve a note by its page-local box within a window of up to eight measures. Returns the same geometry as FIRST or NONE |
| `1 BARS generation revision` | Return measure count and first measure geometry |
| `1 PITCH generation revision id MIDI [id MIDI ...]` | Apply one atomic batch of up to 16 pitch changes and return the new revision |
| `1 PAGE generation revision page` | Write one bounded `page.svg` and report byte count |
| `1 XML generation revision` | Write bounded interchange MusicXML |
| `1 SAVE generation revision` | Write and rename a bounded native checkpoint |
| `1 QUIT` | End the session |

HIT uses the same 1200-DPI layout units as FIRST. It caches one bounded measure window for the current revision and discards the cache after a successful edit or load. When note boxes overlap, the nearest normalized box center takes precedence. The query operates on note bounds. An SVG client still needs to map its view coordinates to the layout units.

The caller supplies the pinned font/resource directory as the executable's only command-line argument. Documents and output are size-bounded. Protocol validation rejects stale generations and revisions. Reopening a checkpoint preserves native note handles but starts a fresh session and revision sequence. The caller must discard replies and handles owned by the dead process and bind against the new session. A checkpoint acknowledgement protects against helper termination after the rename. Filesystem power-loss durability, process sandboxing, asynchronous cancellation and multiple simultaneous document ownership remain open.

The test used one process for 10, 30, 60 and 100 staves. It queried note and measure geometry, rendered SVG, submitted eight pitches and deliberately failed one batch after providing a valid first operation. It checked that the entire batch rolled back. It then saved the 100-staff score, killed the helper, reopened the checkpoint and checked the note ID and MIDI pitch. Recovery depends on the most recent acknowledged checkpoint. [Test driver](../../../tests/notation/native_service.py) · [Linux output](native-linux.txt)

Build from the repository root with the pinned Bazel 9.3.2 on PATH. The script works in a new directory. Darwin uses the same previously reviewed disposable ABI, Cairo and loia changes. The helper runs independently from Studio's WebKit editor. Studio has no runtime dependency on this binary.

```sh
bash tools/notation/engrave-probe.sh build-engrave-service service
```
