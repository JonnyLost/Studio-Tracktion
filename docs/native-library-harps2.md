# HARPS2 native translation review

Build on HARPS1 and the existing sampler, without deduplication, resampling, or channel conversion. The reviewed receipt inventory has 1,124 recordings (914 24-bit and 210 16-bit; stereo, 44.1 kHz, little endian). The selected full conversion receipt and separate matching complete verification receipt must be beside one another. The translator verifies actual WAVs on use.

Open the Native Translator, choose the non-GOS route, select the installed Garritan Harps root (Banks and Instruments), the converted WAV folder, the full conversion JSON, and a separate review output parent; approve review candidates. The Standard bank contains 37 authored programs. HARPS2 emits a separate review XML and does not register a factory library.

Local definition audit: 26 programs parsed and passed modulation translation; 5 reported malformed source syntax, 6 reported missing/ambiguous curve 7. All observed sample paths in the parser output matched exact relative paths in the verified receipt (including partial parses). This does not constitute a complete runtime conversion or acoustic test. Vendor effects and pedal/gliss behavior require compatibility review; no original player code is executed. Do not publish blocked programs or invent missing data. Final assembly is a later review step.
