# Garritan Library Recovery

G1 builds on Studio Unified at `afffc641fdae4c06bf0b4fbbdcaa369684bc2b58`. It uses the accepted native sampler and SoundFont S1.1 and Obsidian Z1.1 integration. Native project format, Listening Room, and Obsidian Z2.2 continue on their existing branches. G1 does not merge those branches.

## Import an original library

1. For external storage, open **Content Folder → Choose content folder…** in the importer and select a dedicated Studio folder on the mounted drive. **Use default location** switches future installations back to local storage. Then use **Instrument Library → Import Instruments → Import Garritan Library**. Select the folder that contains the original SFZs, their includes, and the recordings. The folder can be on an external drive.
2. Choose the instrument in the scan results. Review the resolved region and recording counts, unavailable dependencies, estimated disk use, and destination. **View Compatibility Report** reveals the JSON inventory.
3. Select **Convert Selected** or **Batch Convert**. Partial-programming approval is required when an instrument uses unsupported non-gating programming. Missing recordings, invalid mappings, omitted conditions, and unrepresentable loops stop publication of that instrument. Cancel stops the current instrument and retains completed installations.
4. Search Instrument Library for the native patch. An SFZ named **Steinway Piano** appears as **Concert Grand Piano** in **Keyboards**. Alternatives keep their source names. Load the result on a new track. Each installed instrument has a **Compatibility.txt** and **Manifest.xml** beside its native preset.
5. For a portable copy, copy the entire revision directory, including **Samples**, to an external drive or the other computer. Open its `.studiosampler` through Studio Sampler's **Load**. To register the portable copy in the catalog on another installation, preserve the `Recovered/<instrument ID>/<revision ID>/` layout under the receiving application's **Imported Instruments** or selected **Content Folder** and reopen the importer to refresh the browser. Project references to previously mounted paths may still need manual relinking. Keep the older package in place until existing projects have been checked.

The regular **Import Library Folder**, ARIA, Audio Unit and other native format workflows remain available. Choose **Import Garritan Library** for self-contained SFZ recovery even when all referenced recordings are standard WAV.

## Audio verification and recipes

Recovery accepts little-endian RIFF PCM WAV with 16- or 24-bit mono or stereo audio, including a complete RIFF WAV stored with an `.audio` extension. It copies the container byte for byte, including any embedded loop information. It reads raw PCM only for an `.audio` file with independently verified layout and a matching SHA-256. Sample lengths, original sample rates, and integer sample resolution are preserved. Raw big-endian words are byte-swapped as needed for WAV. SFZ sample offsets and forward loop endpoints are translated from the definition, with inclusive endpoints converted to exclusive native endpoints. Float, compressed, encrypted, inaccessible, WAV extensible, RF64, and ambiguous formats are outside the recovery decoder. An unknown binary is classified as unverified, since a file extension alone cannot establish that it is encrypted.

Store each verified recipe in **Recovery Recipes**, a sibling of **Imported Instruments** or the selected content folder, using the original root's folder name and the recording's relative path followed by `.pcm.xml`. For example, for `GPO4/Samples/Fixture.audio`, use `Recovery Recipes/GPO4/Samples/Fixture.audio.pcm.xml`. Keep recipes and all commercial files local. A recipe has this form:

```xml
<VERIFIED_PCM bits="16" channels="2" rate="44100" order="little"
              offset="0" frames="1000" sha256="replace-with-lowercase-source-sha256"/>
```

The values above describe a synthetic fixture. `offset` is a byte offset, `frames` is the number of interleaved sample frames, and `order` is `little` or `big`. Derive these values from independent evidence such as authorized format documentation or confirmed recordings and metadata. File size alone cannot establish layout or sample rate. The reported Garritan suffixes `_0002102C` and `_0002182C` have no verified interpretation in this implementation.

## Native translation and packages

Recovery uses Studio's SFZ parser and sample preparation, including nested includes relative to the including file, macro expansion, default sample paths relative to the main definition, and inherited regions. It uses native note and velocity ranges, tuning, gain, pan, offsets, forward loops, amplitude envelopes, velocity tracking and crossfades, simple keyswitch or single-CC conditions, attack/release triggering, compatible round-robin groups, and uniform instrument-wide polyphony up to 128 voices. The native ADSR, pan, and some trigger behavior are approximations. Missing and out-of-root dependencies, circular includes, ambiguous mappings and native limits are reported. Filter and pitch envelopes, proprietary modulation, sostenuto, advanced legato, multi-CC gating and Garritan-specific performance rules require further work. See the per-instrument report for encountered opcodes and the disposition at conversion.

A package contains a versioned manifest, original library name and definition paths, SHA-256 for definitions and recordings, source-to-output mappings, and a native sampler preset. Only converted local media is included. The native preset uses relative recording paths within the package and streams through Studio's existing sampler as needed. Recovery uses a sibling staging directory and a same-filesystem rename to publish only complete revisions. A cancelled import deletes its staging directory. After a process crash, an orphan `.import-*` directory is ignored by the browser. Repeat import can validate and reuse the same revision. Identical converted WAV content shares one recording within an instrument. Disk deduplication across instruments, automatic mounted-library discovery, per-library uninstall and repair UI, signed content packages, and seamless relinking of moved project references are pending. Install identities use the original library folder name and SFZ relative path. Keep those names consistent across computers.

## Intel Mac acceptance

Use the **Intel macOS build** workflow for `feature/studio-garritan-library-recovery-g1`. Download **Studio-G1-Intel-app** from the successful run's **Artifacts** section, extract it, and open **Studio.app** on macOS 14 or later. If running the workflow manually, use `gh workflow run intel-macos.yml --repo JonnyLost/Studio-Tracktion --ref feature/studio-garritan-library-recovery-g1` and monitor the run under **Actions**. Source, packaged app and CI may contain only synthetic or appropriately licensed test content.

1. Open a new project, then scan the original GPO4 folder using the steps above. Select **Steinway Piano** and review dependencies. If the recordings are unverified, retain the report and obtain verified format evidence before trying conversion.
2. Convert the piano. Review the region and sample counts, loop warnings, and opcode report. The historical expectations are 335 regions, 134 recordings, and 88 playable keys, with velocity boundaries at 49/50, 94/95, 106/107, and 116/117. Check these against the actual dependency tree.
3. Load **Concert Grand Piano** on its own track. Verify the track's instrument is **Studio Sampler** with no ARIA instance present. Play low and high notes and test every velocity boundary, sustained passages, pedal down and release, and repeated notes under polyphony.
4. Record an Oxygen 25 MIDI take with pedal and dynamic changes. Play it through the mixer and acoustic stage. Save, close and reopen the project. Recheck the take with the original GPO4 directory unavailable while the recovered package remains mounted.
5. Compare a fixed MIDI take with ARIA where available. Record pitch, envelope, sustain, dynamic transition and loop differences. Measure CPU, memory and audio dropouts using the Resource Inspector with ordinary and dense pedal passages.
6. For issues, record the Studio commit, macOS version, audio buffer size, MIDI key and velocity or controller sequence, observed result, and relevant diagnostics. Share diagnostics with proprietary paths or content removed. Then repeat with Piccolo, Acoustic Guitar, Lyon & Healy Harp, and the Violin sections using their complete dependency trees.

Synthetic tests cover format and payload integrity, mapping, cancellation and package preparation. Actual recording recovery, ARIA comparison, hardware playback, and Intel Mac performance require the owner's recordings and hardware.
