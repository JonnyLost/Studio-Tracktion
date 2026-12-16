# Studio P1.1 piano fidelity

P1.1 starts from verified P1 commit `12a4767b02e62f1e7d69d421da0b858a94f5dc25` on Unified U2.7. The P1 and U2.7 builds remain recovery points.

## Piano source programming

The source comparison below uses the checksum-scoped NL7.4.7 and NL7.4.8 conversion audit. Exact original SFZ includes, private converted recordings and an ARIA render require a local Garritan installation.

| Instrument | Verified programming from the existing audit | P1 translation | P1.1 review |
| --- | --- | --- | --- |
| GPO5 Intimate D and Resonant B | 88 keys, nine velocity layers, authored 2 ms attack, hold, decay to an authored sustain point and per-region shaped release | Linear envelope, decay capped at 100 seconds | Keeps authored stage times up to the reviewed 150-second decay bound and signed shape values. Preserves the same source velocity, sample, loop and trigger mapping |
| GPO5 Concert D attacks | Separate pedal-up and pedal-down cohorts, 1,584 regions, same authored five-point envelope family | Pedal cohorts present. Legacy linear envelope | Both cohorts retain their own time and shape values |
| GPO5 Concert D release recordings | 639 regions, three timed attenuation slopes, separate attack and shaped decay at authored defaults | Timing and three attenuation slopes present. Release samples use linear decay | Release recordings retain the authored decay shape and the same independent trigger and gain path |
| GPO5 Studio B and GPO4 Steinway | Their relationship requires a decoded PCM and programming comparison | Existing native presets and engine behavior | Shaped envelopes require explicit source data. Existing legacy envelope behavior is retained |

The P1 linear approximation drops a documented source parameter that directly changes audible damping. In a 48 kHz unit fixture with a 1.75-second segment, the legacy linear path reaches −20 and −40 dB at 1,574 and 1,732 ms. The authored `-25` shape reaches those levels at 148 and 284 ms with the same endpoint. The fixture holds the source signal constant to isolate envelope gain. Studio evaluates signed shapes with its native power interpolation. Compare that transfer against ARIA with the same MIDI and the actual recordings.

The strike and tail are separate voices. Note-off under pedal defers ordinary damping. Pedal lift starts the shaped release from the voice's current level using the applicable event-latched release controls. The regression includes a physically held key and repeated pedal-up messages. Original one-shot flags, authored velocity routing and the existing restrike and polyphony policy are preserved. In the Play view, Release Volume governs the recorded Concert D tail, Release Crossfade controls the original attack/release time routes, and Dynamic Range scales the authored velocity-volume relationship. Release Decay is available when the verified local Concert D definition supplies the entire seconds curve. Settings start at the authored values. ARIA's exact self-masking, half-pedal and resonance behavior remain open.

## Review and targeted repair

Use **GPO4 / GPO5 Native Translator → Concert piano envelope review**. Select the local GPO5 original Banks/Instruments tree, the recovered WAV tree, its existing verified conversion JSON, and a separate output folder. This verifies only Concert D, Intimate D and Resonant B against the audited bank and definition hashes. It emits separate presets and a translation report with dependency checksums, leaving the registered library and existing media intact. No sample reconversion is required.

Open a reviewed preset in a disposable project for audition. To carry an existing preset's edits forward, run the repair command with the installed or saved preset and the new review's report.

```bash
python3 tools/piano-preset-fidelity.py repair "Original.studiosampler" "Translation Report.xml" "Piano P1.1.studiosampler"
python3 tools/piano-preset-fidelity.py audit "Piano P1.1.studiosampler"
python3 tools/piano-preset-fidelity.py compare "Studio B.studiosampler" "Steinway.studiosampler"
```

Repair verifies the source program, group/zone mapping, review preset checksum and recording content, then writes a new schema-21 preset. It keeps custom parameters and takes the original duration above 100 seconds only when the existing decay still matches the old cap. It refuses ambiguous mappings or different recordings. Load the new preset on a copy of the track and use the existing preset for recovery. Older projects and sampler presets remain readable. Moving to P1.1 does not rewrite a registered preset or a project.

## Disk streaming checks

The portable paced harness writes and reads approximately 1.6 GB of stereo PCM16 WAVs. Its 1,143-recording piano decodes to about 3.2 GB of float PCM. It exercises the P1 and P1.1 engines at 48 kHz/128 frames with short, sustained, restruck, pedal-gated and release events and a varied velocity/register phase. Cold means freshly prepared sampler caches with preload and prime pages. Warm passes replay on the used sampler and reader caches. OS cache state and the portable WAV decoder differ from the physical MacBook and Studio's JUCE decoder.

```bash
bash tools/benchmark-p11-disk.sh /path/to/results
```

The default matrix adds two pianos with ensemble parts, a 24-reader comparison, an extra page of immutable preload and the standard 16,384-frame layout on the same WAVs. TSV output shows decoder and reader-pool activity, latency, deadline overruns, voices and memory. Paced runs report late thread wakes separately and resume at normal block spacing after a host stall. The standard layout comparison can exceed Studio's per-instrument allowance in this harness.

P1.1 favors keeping pages currently scheduled for playback, retries a missing page at most once within a render segment and skips a page boundary lookup when its interpolation weight is zero. Compact recordings can temporarily request earlier when the worker measures a sustained-delay outlier. Preload limits and the 16 MiB shared reserve remain intact. Resource Inspector reports pending lookups, recently evicted pages, misses with no request observed, and pin contention. These are bounded observations and may count more than once per render-segment underrun.

## Physical comparison and gain

1. In a disposable project import the supplied **Piano Fidelity Acceptance.mid**. Use the same file and tempo in ARIA and Studio. Keep Studio P1 available and note the precise build, sample rate, buffer size, device, built-in storage and Oxygen 25 pedal polarity.
2. Use the matching original instrument and corresponding reviewed Studio preset. Disable Studio Stage, Studio Reverb, track effects and external processing for the dry comparison. Keep the MIDI beginning and at least the full tail in each WAV. Export PCM at the same sample rate and effective gain. If recorded capture has latency, record the offset against the first attack and use the corresponding `--offset-ms` for each export.
3. Measure the isolated notes with `python3 tools/piano-reference.py measure "Render.wav" notes.json`. Keep the generated JSON. The final phrases cover 50 sustained restrikes, held-key pedal release, rapid pedal movement and loud chords.
4. Repeat the matrix with both original gain and −12 dB, with track and master processing bypassed first. Then measure the received sampler/track signal, Stage or room returns if reenabled, and master separately. Compare full-scale samples, peak and residual RMS. A low master peak can coexist with an earlier discontinuity, source clipping or pre-fader overload.
5. Start a Resource Inspector measurement per workload. Capture underruns, error and drop counts, miss observations, worker latency, reader churn, voice counts and cache/RAM. Compare cold and warm Concert D and later a small ensemble under equivalent MIDI.
6. Repeat the damping comparison in Intimate D and Resonant B, and verify Studio B and GPO4 Steinway remain playable. Use the optional decoded PCM comparison to establish whether the two comparison instruments share recordings. Verify GPO4/GOS, expression, keyswitches, save/reopen, relink and offline export against known-good project copies.

The dry synthetic float test isolates envelope and gain behavior. Physical recording peaks, exact ARIA transfer, and unattended MacBook acceptance require the owner's hardware and libraries.
