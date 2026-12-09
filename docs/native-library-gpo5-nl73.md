# NL7.3 native sampler infrastructure and GPO5 capability assessment

This branch uses the accepted NL7.2 regular recovery of 15,858 recordings and
preserves the finding of 3,254 distinct shared GPO4/GPO5 WAV contents.
Translation, registration and library assembly remain separately gated.

## A — Mapping capacity and event selection

Native schema 14 stores up to 8,192 regions. Articulation capacity is 512 to accommodate the
Console’s 432 authored group-condition signatures. Round robin and active
voice capacity remain 128 each. The 256 MiB per-instrument and 768 MiB shared
sample budgets remain. Older schemas retain their region limits and ordinary
presets continue to use their previous schema where possible.

Banks prepare immutable, source-order note indexes for attacks, physical
key releases and pedal-aware releases. Selection caches per-folder gate
eligibility for each event. Bounded passes count round robins, apply selected
chokes to pre-existing voices and trigger selected layers in source order.
There is no region-sized callback scratch array. Runtime work depends on
overlap within a note and event. Pathological overlap still needs profiling.

Synthetic native presets at 2,223 and 6,916 regions test save/reopen. Engine
fixtures cover 8,192-region indexed/unindexed parity, over-capacity rejection,
voice saturation and coexistence across 32 engines. The expanded release
mask storage is allocated when the engine is constructed off-thread.

## B — Scoped SFZ source syntax

The existing SFZ parser supports opt-in entry-relative fallback for nested
includes through a scoped resolver and rejects ambiguity. The include budget
is profile-controlled and capped at 512. Cycle and expanded-byte limits
remain. An explicit allowlist enables underscore macro concatenation, with
whole-name definitions taking precedence. The optional GPO5 bank reader
preserves ordered defaults and element overrides and uses the unique full
Standard program name as its source identity. The GPO4 reader and recovery
defaults retain their legacy behavior.

The [machine-readable assessment](nl73/gpo5-standard-capabilities.json) has
an entry for each of the **507** provisional Standard programs. It uses
hashed identities and count summaries, with no private sample paths. The
scoped production parser read **506 programs and 60,756 region records**.
Full Organ 2 remains blocked by an unbound effect macro. All 14,341 provisional
regular dependencies have verification evidence. Six choir attack records
across three programs lack an effective sample. The source parser and
coverage report do not certify native playback.

## C–E — Event and opcode coverage

| Capability | Native status |
| --- | --- |
| Key/velocity layers, choke, round robin, keyswitches and trigger-time controller conditions | Existing support retained. Independent stop gates can layer during note-on. |
| Attack, physical key-up, pedal-aware release, channel sustain and repeated pitches | Existing engine behavior retained under separate event indexes. Original-player repeated-note stacks and release gain remain to be compared. |
| offset_ccN and offset_onccN | One signed linear MIDI CC route per region at trigger time, with an optional set_ccN default. Schema 14 preserves it. The authored route takes precedence over the generic legato start shift. Invalid sample/loop bounds, out-of-preload streamed starts, multiple routes, virtual sources, curves, steps and smoothing are rejected in the enabled import path. |
| Concert D | **2,223 regions structurally parsed.** Virtual CC256 release gating and other proprietary release, dynamic-range, soft-pedal and resonance behavior remain open. |
| Custom Organ Console | **6,916 regions structurally parsed.** The synthetic native fixture tests independent stops, simultaneous layering and manual ranges. Existing voices retain their trigger-time selection. The next note sees changed CC values. Console envelope and held-note stop behavior need original-player comparison. |
| Strings and choir | Existing keyswitch, bow alternation, release and timbre paths are reusable. Virtual controller offsets 135/260, adaptive envelopes, body routing and the six sampleless choir records remain open. |

No proprietary native instrument was loaded or rendered for acceptance.

## F — Department 03 body processing handoff

The isolated direct-FIR experiment uses an immutable kernel, independent
channel histories and a bypass or kernel transition ramp. It allocates only
during preparation, preserves the taps and their time origin, and adds no
algorithmic delay. Kernel lifetimes are owned by the caller through the
transition. Synthetic impulse and stereo tests cover the filter and tails.
The module is gated from the production instrument signal path. The four
original PWAV assets remain unresolved and untouched.

For Department 03 review, place an approved body filter after compatible
voices are summed and before Stage, Rooms and microphone processing. Verify
portable licensed responses, calibrated gain, resampling, tail and swap
handling on-device. Compare direct FIR for short, light workloads against
a direct head with a partitioned FFT tail for dense loads. A separate
hybrid experiment passed impulse comparison to 1e-6. It has no runtime path.

## G — Synthetic measurements and owner acceptance

Expanded banks select a compact cache with 8,192 immutable preload frames
and up to four 4,096-frame pages per stream. The shared cache key distinguishes
the two layouts. Legacy banks retain the 32,768-frame preload and up to six
16,384-frame pages. Engine lookahead follows each cache's page size. The
Console's 1,302 stereo recordings fit within 244.125 MiB of PCM and cache
capacity in the synthetic probe. The earlier layout exceeded the 256 MiB
instrument budget. Compact pages trade memory for more frequent requests.
Local Intel testing must measure actual underruns before adoption.

[Linux callback benchmark](nl73/linux-synthetic-benchmarks.csv) covers 1, 4
and 16 body buses, mono and stereo, at 44.1, 48 and 96 kHz with 64, 128 and
256-frame blocks. Each configuration sampled 128 blocks on a Xeon host.
At 48 kHz/128 frames across 16 stereo buses the direct experiment measured
2.76/3.68/5.25 ms median/p99/max, compared with 0.55/0.89/0.98 ms for the
hybrid. The block budget is 2.67 ms before the rest of Studio. These
experiments guide the routing decision pending target-machine measurements.

A resident-audio 128-voice fixture measured 0.201/2.152/4.829 ms for 2,223
regions and 0.270/0.581/0.635 ms for 6,916 at the same rate and block size.
Index vector capacity used about 5.5 and 22 KiB respectively. This is a
synthetic stress workload outside the DAW. Existing streaming and shared
pool tests remain regression guards. No owner Intel MacBook cold-load,
first-note, underrun, memory or callback measurements were available.

On Intel, reopen representative GPO4 projects and check keyswitches,
controller dynamics, sustain and streaming. Exercise expanded schema-14
resident and streaming fixtures side by side. Record cold load, first
audible note, memory, disk misses, voices, steals, and median/p99/peak callback
time at 64, 128 and 256 frames. Save, close and reopen. Keep body routing
gated until Department 03 reviews a licensed response and the measured
target budget. Accepted NL7.2 recording recovery need not be repeated.

## Proposed NL7.4 assignment

After authorization, connect the scoped reader to private GPO5 translation
against the verified local audio. Resolve Full Organ 2 and trace the six
choir regions before candidate publication. Compare Concert D release,
soft-pedal and resonance and Console live stops with source evidence.
Implement virtual-controller routes only when their event semantics are
verified. Report remaining musical gaps per program. Keep native library
assembly and shared-store migration separate.
