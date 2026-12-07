# Obsidian Z2.2 — Audio-derived synthesis (first implementation)

Separate feature branch from Z2.1 successful commit 05dd718016252834e7c2149a97602017e8c98ed1. Existing 22 factory presets untouched.

## Workflow

Open Obsidian, scroll to Import Recording, select a supported mono/stereo audio file (JUCE basic formats, WAV/AIFF are the recommended formats), choose start/length in seconds, channel (mix/left/right), normalize, reverse, optional 5 ms wrap crossfade, reference frequency in Hz, synthesis method and provenance credit. Choose Create Instrument; the existing dirty-document confirmation protects unsaved edits. Keyboard and Audition C3 audition the result. Grain Settings applies seven controls to the first granular source together. Save User Preset stores a single portable .obsidian file. Embedded PCM is also saved inside the project; original paths are not required. The prepared waveform thumbnail and source region/credit are retained.

## Methods and constraints

- Granular: actual selected recording, mono 16-bit little-endian PCM base64, using the existing shared immutable PCM granular engine. Stereo is selected/downmixed before import; granular DSP already operates on mono. Source audio is limited to 524,288 frames across an instrument (about 10.92 s at 48 kHz; choose regions of longer recordings); document ceiling 2 MiB. No streaming of long recordings. No implicit external path resolution.
- Wavetable: reconstructs a custom native 16-partial waveform from the magnitude spectrum of a central reference-frequency cycle. It does not retain original waveform phase or arbitrary raw wavetable frames.
- Additive: computes the magnitudes at the first 16 harmonics of the chosen reference frequency, averaged over three bounded Hann windows. Reference Hz is user-selected, not a scientifically inferred pitch. Unpitched material may be better suited to granular synthesis.
- Hybrid: three independent recording-derived sources in one graph with separate Evolution fields. Maximum 9 configured voices; no added external DSP dependency.
- Waveform is a thumbnail of prepared audio; audition is the resulting synth, not independent raw-file playback. No graphical trim handles, automatic pitch detection, multi-frame wavetable extraction, arbitrary module graph editor or raw-file preview in this first implementation.
- Graph schema v3 prevents legacy Obsidian Z2.1 from silently playing a procedural source in place of embedded audio. v1/v2 presets remain supported; existing factory documents unchanged. Cached immutable PCM prepared off audio callback; bounded exact-byte cache, resource lower bound accounts for resident PCM. Document parsing and file preparation run on the control/message thread (not callback), which may briefly pause UI. Very large numbers of distinct loaded instruments can still increase memory and project size. No aggregate budget beyond per instrument in this iteration.

## Verification

Regression test generates a PCM WAV fixture, imports each mode, renders stereo, checks trim/crossfade, rejects malformed data, saves a portable preset, deletes the original recording, reloads the preset, saves/reopens project and bounces. Existing 22 factory tests unchanged. Full Intel/Linux CI and creative acceptance required. No actual NASA recordings are bundled or claimed to have been acquired. No merge without approval.
