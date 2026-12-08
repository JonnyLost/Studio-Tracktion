# GPO5 body response investigation and NL7.3 assignment

## NL7.2 closeout

Regular recording recovery is accepted at 15,858 of 15,858. The provisional
Standard dependency set has 14,341 verified paths over 507 programs with zero
missing or ambiguous regular paths. All 1,517 additional verified paths should
be preserved. The count reflects the provisional NL7.0 parser scope, including
audit-only include handling, authored piano filename prefix expansion and the
unresolved Full Organ 2 effect macro. Six choir attack regions lack an effective
sample under that interpretation.

## Four body response assets

Each supplied file has a correctly sized RIFF container with form type
`PWAV`, a 16-byte `fmt ` chunk, a 16-byte `pcry` chunk and a single
`data` chunk. The format fields declare tag 3, mono, 44,100 Hz, 176,400
bytes/second, four-byte frame alignment and 32 bits/sample. These are declared
metadata and nominal frame lengths. They do not establish the payload codec.

| Body | File bytes | Data bytes | Nominal frames | Nominal ms | Values above unit magnitude under direct float interpretation |
|---|---:|---:|---:|---:|---:|
| Violin | 1,832 | 1,764 | 441 | 10.00 | 380 |
| Viola | 2,328 | 2,260 | 565 | 12.81 | 506 |
| Cello | 2,488 | 2,420 | 605 | 13.72 | 555 |
| Bass | 3,100 | 3,032 | 758 | 17.19 | 708 |

A read-only numeric inspection found finite values with peaks around
3.5 × 10¹⁹ in all four payloads. The RIFF form and extra chunk differ from
ordinary WAVE. Renaming files, rewriting headers or normalizing these
interpreted values would not establish valid impulse responses. The 52 SFZ
files reference the ARIA simple convolver with a body asset path and two
numeric parameters. Their exact treatment of routing, level and latency
requires a documented definition or an original-player comparison.

No documented or authorized PWAV export or decoder was established from the
supplied source, Studio's PCM reader, or the public product and support
materials inspected. The original container semantics and meaning of
`pcry` are unresolved. No decoding or WAV recovery was performed. Keep the
four originals and their local hashes intact. Seek vendor documentation,
permission or a supported export path before attempting recovery. A
vendor-approved export must preserve the original time origin, gain, sample
rate and channel order and pass an independent transfer comparison.
[Garritan support](https://www.garritan.com/support/)

If licensing or tooling prevents recovery, offer separately named body responses
from appropriately licensed measured instruments, newly captured excitation
responses, or a calibrated modal resonator model. Document their provenance and
measure spectral envelope, decay, onset and gain. These are independent
acoustic models. Use no room or Stage preset as a substitute for body filtering.

## Department 03 design review

Place a body insert on a sampler instrument bus before Stage, room sends and
virtual microphone processing. Combine compatible voices before filtering so
a single body kernel need not run per voice. Start with the ability to route
multiple body buses for different kernels only when the source demands it.
For a mono kernel applied to stereo, keep independent channel histories and
filter both channels without summing. Enable the insert only when a verified
or deliberately selected body model is available. Use the existing off-thread
bank preparation and publication pattern for immutable kernels. Allocate
histories at prepare time, preserve the impulse onset, and retain tails
through normal voice release. Resampling a runtime kernel, when required by
the output sample rate, must preserve time and calibrated gain while the
stored asset remains untouched. Handle bypass and kernel swaps without clicks,
report algorithmic delay, and benchmark per-block worst case.

A direct FIR experiment with synthetic 441, 565, 605 and 758-tap kernels
reproduced each impulse from a unit input within 1e-7. A two-second, 48 kHz
single-thread run on a Xeon Platinum 8573C, compiled at O3 with baseline SSE2
SIMD, used about 163, 207, 221 and 282 ms of CPU per second of audio,
respectively, across 16 mono paths. A 758-tap direct kernel requires about
36.4 million multiply-accumulates per second per channel at 48 kHz. The
duplicated-ring prototype stores about 5.9 KiB of history per channel and
3.0 KiB of coefficients per shared kernel at that length. This is a throughput
measurement of isolated synthetic processing. It provides no Intel MacBook
callback, actual routing, or ARIA equivalence measurement.

Compare SIMD direct FIR with a short direct head plus partitioned FFT tail.
Benchmark 1, 4 and 16 active body buses, mono and stereo, at 44.1, 48 and
96 kHz and callback sizes 64, 128 and 256. Measure median, p99 and peak
callback time in dense sampler projects, allocations, latency, memory and
tail correctness. Use direct FIR when the measured budget supports it, or
choose the hybrid path where it materially reduces cost. Give Department 03
the fixture and reference methodology for review before committing the render
topology. No interdepartmental approval is implied by this handoff.

## Proposed NL7.3 work packages

1. **Freeze the recovery inputs.** Consume the accepted verification receipts
   and validate full relative paths. Add a scoped GPO5 source profile with
   stable program identities from the verified bank and full program path.
   Model ordered bank defaults and element overrides. Resolve case uniquely.
   Validate nested versus entry-relative include rules against producer
   evidence. Give filename macro concatenation explicit grammar and keep
   include cycles, byte limits, traversal, ambiguity and missing macros
   fail-closed. Treat the Full Organ 2 effect and the choir sampleless regions
   as unresolved until their source behavior is understood.
2. **Build scalable immutable mappings.** The current note index preserves
   sequence order, but fixed `maxZones` selection scratch scales with the
   whole preset. Size and allocate note/trigger candidate storage off-thread
   from measured maxima, reuse the existing immutable publication path,
   and bound the audio-thread work by relevant candidates. Use separate
   attack, key-release and pedal-release indexes. Preserve controller
   gates, round robin, choke, keyswitches and source group quotas. Size
   mapping, group and voice limits independently. Validate Concert D
   (2,223 regions) and Custom Organ Console (6,916) in synthetic and
   private integration fixtures. Add saturation, coexistence, offline render
   and preset reopen tests. Never publish a truncated bank.
3. **Specify event semantics before mapping.** In Concert D, measure
   pedal-up, pedal-down, repeated notes, pedal transitions, key versus pedal
   releases, release gain/timing, soft pedal, resonance and per-note envelopes.
   Model controller-dependent offsets as explicitly defined trigger-time or
   live modulation with sample-bound checks and prepared streaming starts.
   For organ, test stop combinations, pedal ranges and changes while held.
   Preserve independent key/CC gating and report unsupported virtual events.
   For strings, cover bows, alternation, legato offsets and adaptive envelopes.
   For choir, trace vowel switches, attack and release dependencies and the
   six sampleless regions in ARIA. Document every deliberate approximation.
4. **Measure and gate performance.** Reuse shared sample caching and disk
   streaming, including existing per-bank and global budgets. Deduplicate
   immutable sample metadata and cache pages by verified content plus decode
   format. Bound pinned data and limit fallback prefetch when controllers
   select multiple possible starts. Benchmark cold load, first-note timing,
   resident memory, disk misses, voice steals and p99/worst callback times
   on Intel MacBook with dense piano, organ, strings and a representative
   mixed session. Verify no render-thread allocations or file I/O. Retain
   both full regression suites and existing GPO4 mappings and project
   behavior before enabling the GPO5 profile.
5. **Separate structural and musical acceptance.** Complete the parser and
   native mapping inventory, then local translation, controller/ARIA A/B
   comparisons and only then packaging. Body processing and all source
   behaviors with incomplete evidence remain explicit gates. Production
   implementation requires product-owner authorization.

## Future cross-library content pool

All 3,282 accepted GPO4 Standard paths match GPO5 WAV SHA-256, representing
3,254 distinct shared contents. A future opt-in store should key immutable
file bytes by SHA-256 and verify byte length, container and PCM dimensions
before publishing. Library manifests retain independent library and
instrument IDs, original provenance, articulations, mapping parameters and
recording references. Resolve immutable asset IDs through a local store while
preserving existing portable packages and path-based project fallback.
Export portable libraries with the full referenced closure. Publish staged
objects atomically, register ownership transactionally and defer deletion
until no verified manifest or project pin needs the object. Design for
offline volumes, relocation, concurrent installs, interrupted migration,
repair and backup. Do not modify or migrate the accepted GPO4 installation in
this milestone.
