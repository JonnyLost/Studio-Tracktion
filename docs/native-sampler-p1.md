# Studio P1 native sampler reliability

P1 starts from Unified U2.7 commit `c3225541b2ba3055369da511c47a0b2870778890`, which already includes the NL7.3.5 restrike change and NL7.6.1 library browser preservation. Subsequent GOS and notation development was on separate branches. Use a separate installation of the P1 application when comparing with U2.7.

## Streaming and memory

A compact recording has an 8,192-frame immutable preload and four 4,096-frame regular cache pages. A synthetic regression with three voices reading different offsets of one recording produced 15 render-segment misses on U2.7. Its unconditional read-ahead displaced active pages. The corrected scheduler requests pages within a time horizon based on voice position, playback rate, render block size, and loop/crossfade position. Demand goes first, queued lookahead can be promoted, and the worker services one request per recording in each pass. The regression passed with zero misses before adding cache headroom.

Overlapping release samples can need more than four pages of a single recording. The worker can lend a compact recording up to four additional pages when the least-recently-used resident page is still recent or the regular slots are pinned. It reclaims extra pages after a recording goes idle and suspends new reservations on macOS memory pressure. Existing page pins protect audio and offline readers during eviction and trimming. Import and offline synchronous decodes use regular cache pages. Per-recording and application-wide reservations are bounded.

| PCM allocation | Limit |
| --- | ---: |
| Existing per-instrument sample and cache budget | 256 MiB |
| Existing shared sampler PCM budget | 768 MiB |
| Additional cache shared by all compact recordings | 16 MiB |
| Worst-case per-instrument attribution with the entire shared reserve | 272 MiB |
| Worst-case shared sampler PCM with the entire reserve | 784 MiB |

The Resource Inspector includes allocated extra PCM in Cache RAM and RAM total. A shared recording can appear on more than one track. These totals describe decoded PCM allocations. The process footprint includes other allocations and runtime overhead.

The shared reader limit rises from 24 to 128. Readers validate the sample file identity and reuse seekable decoders. Offline source and read-failure checks still use lifetime integrity counters. Starting an Inspector measurement leaves those checks intact.

## Diagnostic and piano controls

Select a track’s instrument in **View → Resource Inspector**. **Start measurement** establishes a playback counter baseline and resets sampled voice and process peaks. **Streaming details** displays worker queue and request-to-ready lifetime peaks, cache evictions, pin deferrals, and process-wide reader activity. The voice count is current at the last callback report. A steal counts a forced replacement at the engine voice ceiling. Authored note quotas and natural envelope retirement are separate. The hardware overload field reads Unavailable when the audio device supplies no count.

**Play** in the Instrument Editor exposes the existing Pedal / layer behavior selector. Native piano still uses the authored pedal-gated attacks, release events and duration-dependent release gain. The U2.7 restrike damping, three-voice authored quotas, saved modes, and virtual piano control defaults are preserved. P1 adds no half-pedal, resonance, or virtual control implementation. Existing projects and prepared libraries can be opened directly.

Source decoding bounds normalized PCM to ±1 on input. The sampler applies its gain inside the floating-point voice calculation before summation and writes that sum into the plug-in destination. There is no sampler hard clip after voice summation. A synthetic peak above 0 dBFS at unity gain demonstrates the available float headroom. The authored defaults are retained while the actual recordings and downstream track, room and master gain are checked on the owner’s setup.

## Reproduce the benchmarks

Run from the repository root.

```bash
bash tools/benchmark-p1-streaming.sh /path/to/results
```

The same fixture source builds with U2.7 and P1. It contains 88 keys, nine velocities, 1,584 pedal-gated attack regions, 639 release regions and 1,143 unique generated stereo recordings. The assignments and audio distinguish the workloads without reproducing the proprietary mapping or PCM. Normal runs include a sustained note, 50 sustained restrikes, pedal lift with another key held, dense chords and arpeggios. The scale matrix adds independent piano engines sharing recording caches, chamber accompaniment and a heavier streaming arrangement with looped ensemble voices.

Both use 48 kHz and 128-frame blocks. A stepped worker runs between blocks and isolates cache behavior. A wall-clock-paced worker tests scheduling with an in-memory decoder. Cold passes start with the normal sample head and prime pages. Warm passes replay on the used cache. Statistics include sample allocation, measured render time, deadline overruns, decoder calls, voice counts, and available queue telemetry. The standard layout measurement is a memory comparison in the harness. Its fully allocated 1,143-recording map exceeds Studio’s instrument limit. The synthetic worker exercise does not measure SSD or Core Audio throughput. The repository streaming regression includes a separate disk-reader test.

## Physical Intel MacBook acceptance

1. Keep the U2.7 app and use a disposable project copy. Record the P1 commit, app ZIP SHA-256, macOS version, RAM, internal storage, device, rate and buffer. Use the built-in output and Oxygen 25 with no external SSD or interface.
2. Run at the existing default instrument gain first. For each of GPO4 Steinway, GPO5 Studio B, Concert D Grand, Intimate D and Resonant B, select the instrument in Resource Inspector and start a measurement. Capture the first sustained note, loud chords, at least 50 restrikes with CC64 down, extended arpeggios, pedal release under a held note, and cold and warm runs. Verify the expected pedal-cohort sound on Concert D. Record current/peak voices, steals, underruns, read errors, drops, queue/ready peaks, reader activity, and sample/cache RAM. Normal play requires zero underruns/read errors and no audible dropout or unexpected voice termination.
3. If distortion occurs, repeat at the same MIDI velocities and timings with the sampler at −12 dB, then change the downstream fader independently. Capture peak levels after the sampler, track processing, stage/room returns and master, plus the device overload field. Compare the recorded files and document audible artifacts even when the final output peak is below 0 dBFS.
4. Repeat with two independent pianos, piano with chamber ensemble, and a larger streaming arrangement. Measure both at the usual buffer and at 128 frames if different. Mark deliberate overload separately.
5. Compare Studio B and Steinway locally. Use verified converted preset and sample hashes, match zones by key, velocity, pedal/trigger semantics and envelope/loop programming, then compare decoded stereo PCM for the recordings mapped to equivalent zones. Compare the programming even for PCM matches. The Library Manager’s same-name GPO4/GPO5 audit alone does not establish a match between differently named presets.
6. Check sustained orchestral and keyswitch instruments, expression/modulation, articulation, and GOS when available. Save/reopen the copy, relocate a disposable library reference using the existing repair flow, and bounce and export. Confirm a deliberately unavailable streamed source is refused by the existing export checks. Keep the proprietary library files on the owner’s machine.
