# GOS2 — deeper comparison and source diagnostics

GOS1 owner run compared standalone GOS_Samples (7654 WAVs) with only the
GPO5 Orchestral Strings subfolder (4063 WAVs). A to B: 4042 exact PCM,
3604 no exact/name match, 8 unsupported. B to A: 4019 exact PCM, 44
unmatched. No non-identical basename candidates in this run. All eight
unsupported files are first-violin half/whole trill recordings, high
register D6, F6, A6, C7. No encoding inferred from the generic error.

GOS2 retains the original read-only exact matching path. It adds
independent RIFF format/data header inspection even for unreadable WAVs
(format tag, bits, channels, rate, block alignment, valid bits, raw
extensible subformat GUID, declared data size, RIFF completeness). It
does not silently reinterpret unsupported files. Rerun using the full
GPO5 Converted Samples root. Compare bounded same-shape buckets for
possible renamed processed recordings (12 max); report cap and actual
comparison count, preserve normalized-name search. Strong aligned
waveform candidates are not proven duplicates. Additional processing
indicators: RMS gain in thirds, crest factor ratio and first-difference
energy ratio normalized by overall signal energy. No EQ identification,
time shift search, spectral matching or resampling in this revision.

Source archive audit (local owner files; no archive contents committed):
592 standalone SFZ files, 320 in GPO5 Orchestral Strings; 195 relative
paths correspond case-insensitively. Direct opcode-bearing file counts
(not expanded instrument or region counts): gain 353/284, offset 176/90,
ampeg 59/1, LFO 33/0, EQ 14/13, filter 8/1. GPO5 uses common includes
outside its Orchestral Strings folder, so these counts do not imply
missing runtime features. Full Strings Gentle uses standalone authored
envelope/vibrato controls and group_amplitude=70; GPO5 adds volume=10.7,
offset_oncc119=8000 and shared controls/mute/velocity attack includes.
Gentle 2 analogous with volume=10.1. Silky explicit EQ unchanged in
both (1614 Hz -4.6563 dB, 10171 Hz +6.06876 dB). Standalone bank is
not strict XML: an embedded literal <midi> in an attribute needs
reviewed normalization. Native GOS translation and cross-library pool
assembly not implemented yet. Preserve both sources until verified.

CI tests cover original exact/name behavior, renamed gain candidate,
section metrics, and diagnostic inspection of unsupported format.
Actual full-root comparison and encoding identification pending.
