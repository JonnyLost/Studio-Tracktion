# G1.7 — Garritan bank interpretation and audition-supported Steinway recovery

Separate branch from G1.6 519c738cb1ccf5ec1166ded36a67fab090607cef. Owner supplied local GPO4 bank metadata, SFZ and three raw piano recordings, and confirmed audition of WAV-header conversions. No original audio, SFZ or XML is committed; only factual settings and SHA-256 fingerprints scope the inspected release.

## Workflow

For the exact inspected GPO4 Steinway select the same definition and recordings folders as G1.6. Analyze, choose Steinway Piano, review Compatibility Report, explicitly approve partial mappings if the report is acceptable, convert selected instrument. All three auditioned recordings must match their original hashes; the original SFZ must match its inspected fingerprint. Otherwise raw PCM remains blocked unless an independently verified manual/family recipe already exists.

For general banks, select the top-level original library directory containing Banks and Instruments as the definition root; select the actual recordings root separately. Only explicitly selected directories are read. Bank interpreter repairs legacy literal '<' in quoted attributes, refuses declarations/external entities, reads bank/program/element Define overrides, associates exact program paths, prefers Standard over Notation (Notation if only one exists), and rejects conflicting same-priority bindings. Multi-element programs are not flattened. GUI files are not executed. A manual Standard/Notation choice and additional dependency roots are future work. For the exact inspected Steinway narrow root, use documented Standard settings keyed by exact SFZ fingerprint. Other narrow-folder patches require original bank metadata or their own defined macros.

## Audio evidence

The three known original A0/A4/A7 recordings were previously analyzed as stereo signed 16-bit little-endian PCM, zero offset, 44.1 kHz. A0 and A4 end frame matches original SFZ loop; owner confirmed audition. This is not an independent reference-WAV proof. The new candidate rule is limited to GPO4, exact inspected Steinway SFZ, all three exact recording anchors, Piano_f/Piano_m note filenames with the observed suffix, bounded four-byte frame size and pitch/byte-order autocorrelation check on each recording. SFZ endpoints and offsets remain validated. It does not claim the suffix encodes a universal format or verify every recording by checksum alone. Failed candidates need further evidence. Manual independently verified recipes remain authoritative. Successful candidate recipes are explicitly tagged AUDITION_SUPPORTED_PCM, with source hash, evidence and decoded parameters; separate counts in analysis. Partial approval is mandatory. Original PCM bytes preserved; no resampling, retuning, normalization or access-protection bypass.

## Native translation

Neutral group zero/off-envelope fields are inert only when no region defines nonzero group, off_by or count. Sustain on uses existing native pedal behavior; other sustain modes remain unsupported. Uniform symmetric pitch bend, region/group amplitude (linear gain approximation), envelope hold, one-pole base cutoff and original polyphony use native playback. Hold and filter settings are persisted in sampler schema v5 only when used; older v1-v4 presets still readable. Proprietary MIDI processors, stage/EQ, envelope curve shapes and velocity-driven cutoff modulation are reported as unsupported and not silently substituted. This is an approximation, not exact ARIA playback. Actual pitch, tone, velocity layers and pedal require creative comparison.

Synthetic bank/override, signal rejection and native setting round-trip tests added to existing suite. Existing G1.6 tests remain. CI and real Steinway acceptance pending. No merge.
