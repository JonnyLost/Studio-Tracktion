# Studio Alchemy A8 · Intel Mac

Use macOS 14 or later on an Intel Mac. Keep the extracted ACP folder separate
from the recordings. Studio reads local files without launching Logic or GarageBand.

## Import once

1. In Obsidian choose **Alchemy Library → Import Alchemy Library**. Studio
   Sampler also offers it under **Open**.
2. Select the original recording tree, usually
   `/Library/Application Support/Logic/Alchemy Samples`. The destination starts
   at `~/Music/Studio/Alchemy` or the active registration. Confirm both paths.
3. Select **Check storage**, review space and choose **Import and register**
   only for recordings you are authorized to use. Wait for the completion
   report. Review conflicts and copy errors before opening presets.
4. Repeat with the same folders. Identical files should be reused. Conflicts
   remain untouched and excluded from lookup. Correct conflicts manually or
   select an empty destination. Cancellation keeps completed copies and
   leaves the previous registration active.

## Verify the result

- In Obsidian choose **Alchemy Library → Audit ACP Folder** and save the report
  outside the repository. With no registration, the audit inventories only.
- Use **Open Preset / ACP**. Inspect the review before accepting. Estimate uses
  direct playback for mode 0 and two overlapping grains for mode 1. The mode
  assignment is provisional. Try the Samples and Grains overrides separately.
  Audition a multisample at several keys and velocities, then a hybrid patch.
- In Studio Sampler choose **Open → Open instrument or ACP sample layers**.
  Review the direct sample extraction. Sampler uses all matching regions,
  their key and velocity ranges, source pan, tuning, AHDSR and a single
  fully wet low-pass cutoff when compatible. It omits synth layers, grains,
  complex filters, resonance and the original modulation matrix.
- Save native presets and a project. Quit, reopen and play the same MIDI.
  Move a test copy out of the library and reopen. Check for a missing-file
  warning. Restore the copy and reimport. A different destination with
  the same relative tree also works after import. Only one registration is
  active. Do not move the Apple originals.

## Compatibility and diagnostics

A reviewable graph passes validation. Acoustic equivalence is unverified.
Obsidian combines native synthesizers, filters and recorded layers. Recorded
zones use mono playback and the first matching zone per source. The first
valid WAV forward or AIFF forward sustain loop is used. ACP warp markers,
offsets, fades, zone pan, analyzed partials, AAZ, spectral reconstruction,
reverse playback and grain motion are unsupported. The review identifies
estimated parameters and omitted features. Only recognized direct performance
ADSR links are applied. The original FX racks, snapshots and general modulation
matrix are outside A8.

The shared importer supports WAV, AIF and AIFF files under the selected root.
It copies with bounded buffers and compares existing data byte for byte.
The local index records relative names, sizes and modification times.
A missing, changed, symlinked or unregistered recording is unavailable.
A7 flat-pool native patches still use their original root. A8 stores relative
references and requires the registered library on each machine.

Each translated graph allows 32 zones per source, 2,000,000 frames per recording
and 4,194,304 unique frames total, up to 48 MiB of stored stereo plus mono PCM
per graph, excluding transient decodes, extra live banks and engine overhead.
Inputs must have 1 or 2 channels, 128 or more frames and 8–384 kHz sample rate.
The sampler extraction uses the same initial validation, then its native cache.

For a local JSON reopen and render check, run the included tool from Terminal
in the extracted folder. Replace the example ACP folder with your own.

```sh
./StudioAlchemyAudit --registered --render "/path/to/ACP folder" > "$HOME/Desktop/Studio-Alchemy-A8-Audit.txt"
```

Omit `--registered` for a reference-free inventory. Omit `--render` for just
graph validation. The checker inspects up to 2,048 presets of at most 2 MiB
each. Exit 2 indicates an empty, invalid or truncated scan. Exit 1 indicates a
runtime or JSON failure. Quiet probes and full-scale peaks are listed separately.
Keep all recordings, proprietary presets, registrations and audit outputs private.
