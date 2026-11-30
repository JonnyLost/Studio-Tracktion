# Studio SoundFont S1.1 — MacBook feedback

Starting point: S1 d1bd94c12e314e36277100a4912983d12e3d9816. Separate draft; no merge.

The owner reported successful playback and a rejection of the 699.5 MB Advanced Orchestra Percussion & Harp bank. S1 rejected resident sample estimates above 512 MiB. S1.1 makes the per-bank sample ceiling configurable through an editable Memory selector, persisted in application preferences. Automatic is one-quarter installed RAM, capped at 2 GiB; explicit 128–4096 MiB values are capped at half installed RAM (4 GiB maximum). Unknown RAM uses 512 MiB. This is a conservative installed-memory policy, not current free memory or aggregate admission control. Existing SF3 metadata/decompression checks and 1 GiB source-file cap remain; never remove bounds to accept a malformed bank. The original 699.5 MB file was not supplied for testing. Changes to the policy affect subsequent preparation, not a currently playing instance. Retry retains the rejected request and its identity requirements.

UI: larger preset names/rows, active preset first in shortened header, memory policy selector, compact keyboard and status moved above the preset list, Details dialog and Retry. Custom track names are preserved; generic Studio SoundFont track names and names previously assigned automatically follow explicitly loaded presets, not MIDI program changes or restoration. No Stage or audio-render changes.

## Measured standalone cache behavior
Linux, installed FluidSynth 2.4.4, user-supplied 62,044,034-byte Orchestra HQ SF2, four simultaneous synths, same exact path, resident loading, effects disabled, one CPU core. Process VmRSS in MiB: before 97.10; after first load 161.13; second 164.77; third 168.39; fourth 171.98; after teardown 112.83. Additional instances added about 3.6 MiB each versus 64.0 MiB first load. Supports sharing for this bank/path and setup. Not a measurement of the full Studio application or the Advanced Orchestra banks; per-instance resource estimates still conservatively count shared PCM. Aggregate memory pressure, true dynamic free-memory budgeting, larger file caps and large real-library sharing remain open.

## Acceptance
Added tests for policy clamping, sparse 700 MiB RIFF metadata (not playable audio), and host preference/automatic track naming/manual name preservation. Native CI must compile and pass before use; existing S1 results do not certify this branch. Dedicated workflow includes S1.1 base and skips redundant full timing matrix for this branch; full regression, bundling and relocated playback remain. No new benchmark run claimed for Studio.

On Intel Mac:
1. Open the corrected S1.1 artifact, add Studio SoundFont, load the earlier known-good bank.
2. Set Memory to 512 MiB and try the larger bank. Confirm existing sound remains and Details explains the error.
3. Choose Automatic or 1 GiB, then Retry. Check real playback, RAM and CPU; do not increase limits if memory pressure is high.
4. Switch presets, check automatic names, rename track manually, switch again, save/reopen.
5. Test the small dock at normal/largest text and floating window; check status, keyboard, preset names, error and retry.
6. Load multiple tracks from the same larger bank and compare process footprint in Activity Monitor; test different banks separately.

Build instructions: follow docs/studio-soundfont-s1.md but clone feature/studio-soundfont-player-s11 into a fresh folder. Do not distribute as an accepted release until tested.
