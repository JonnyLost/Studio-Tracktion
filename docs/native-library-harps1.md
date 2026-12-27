# HARPS1 — Native Garritan Harps sample conversion

Based on the owner's provided Harps Standard bank, definitions, GUI assets
and manual. The bank contains 37 programs across five playable harp variants
and glissando patches. The 657 SFZ files refer to 1398 unique raw recording
filename spellings, 1192 with suffix 0002182c and 206 with suffix 0002102c
(case-insensitive audit of all definitions, not a local sample inventory).

These are proposals pending local listening approval: 0002182c = 24-bit
stereo, 0002102c = 16-bit stereo; both 44.1 kHz little endian. The converter
does not automatically propose any mono or unknown family for Harps. It
preserves the original PCM payload, channels, bit depth and frame count,
with existing source/WAV hashes and SFZ bounds checks. No normalization,
downmix, reconversion or deduplication. Individual exceptions remain subject
to explicit owner review.

Select Garritan Harps in the converter, the owner's Harps sample directory
and a new separate Harps Converted directory. Enable headerless PCM and
automatic format selection, Analyze, audition and approve both families,
Convert All, and Verify Conversion Report. Return the conversion and
verification JSONs. Native instrument, glissando, pedal, resonance and
controller programming translation follow in HARPS2; not implemented here.
