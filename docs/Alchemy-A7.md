# Obsidian A7

## Reproduce an audit

Use the repository’s normal pinned Tracktion and JUCE build configuration.
Build the console target with `cmake --build build --config Release --target StudioAlchemyAudit`.
Run `build/StudioAlchemyAudit --render "/path/to/ACP folder" > audit.txt` (use
`build/Release/StudioAlchemyAudit` with multi-configuration generators).
Omit `--render` for graph validation only. No GUI, device or sample folder is required.
The checker reads up to 2,048 ACP files of at most 2 MiB each, skips directory
symlinks and never opens recording references. Exit 2 indicates an empty,
invalid or truncated scan. Exit 1 indicates a JSON or runtime failure.
Quiet and full-scale probes are listed separately from graph validation.
Keep corpora, recordings, filenames and generated reports outside the checkout.

## Audition and author

Open a version 166 ACP via Obsidian’s preset chooser. Inspect omissions in
the review before importing. The Sources controls include sync, phase, pitch,
hold, additive gain and spread. Two LFOs, mod wheel and envelope routes start
at zero. Pulse width applies to pulse oscillators. Positive Motion raises
the filter cutoffs. A stereo soft ceiling after trim bounds the translated
graph above 0.90 full scale and leaves legacy graphs unchanged. Save an Obsidian preset, switch away, reopen, and test
the same MIDI with and without the eight native scenes and source blend.

If a source needs a recording, choose Samples or Grains for the import.
The selection is deliberate because the ACP playback mode is uncalibrated.
Use only authorized WAV or AIFF files in the user Music folder under
`Studio/Obsidian Samples`, or point `STUDIO_OBSIDIAN_SAMPLES` to an absolute
directory before launch. Use unique basenames. Keep that folder available
when reopening projects. No sample is embedded or copied. A replacement
file with the same name changes playback. Only trusted recordings belong
in the folder. Documents cannot specify a parent directory or symlink.

The resident pool is shared within a graph, limited to 4,194,304 frames
total and 2,000,000 frames per recording. Each source takes up to 32 zones.
First matching key and velocity range wins. The voice uses mono PCM,
zone root and tune, and the first forward WAV loop if present. Grains use
two overlapping windows. ACP loop markers, offsets, fades, per-zone pan,
reverse, stretching and formant analysis are omitted. There is no disk
streaming for this path. AAZ and spectral analyses are unsupported.

## Interpretation

The 39 filter identifiers come from controlled exports. Native coefficients,
Comb PM fractional delay, input-driven FM and three-mode Mech are original
approximations. ID 25 retains a two-section high pass with unverified slope.
Active source stages run in numeric order or equal parallel mix according
to SFiPar. The two master stages use FSerMix. Per-source master sends are
omitted. The first cutoff, motion, source levels and engine settings remain
editable. The full filter chain is stored in the native document.

Named waves use procedural shapes or original harmonic tables, never raw
library data. Additive mode zero uses a bounded 16-partial bank. Unison is
approximated with two oscillators. Sync ratio, timing, gains, tuning and
noise textures are estimates. Synchronized AHDSR scales estimated durations
with project tempo, with 120 BPM in free preview. A single full-depth,
zero-base performance ADSR link may supply its selected value. The remaining
modulation matrix, performance pads, partial effects, sequencer, arp and
effects are not translated. Graph acceptance and the short render probe
cannot establish an acoustic match or performance under a real session load.
