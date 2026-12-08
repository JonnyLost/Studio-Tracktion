# NL7.3.4 — Sampler acceptance and performance comparison

Development baseline: NL7.3.3 dedf906f18a4fa592677f3488d2aad50a893d086.
Comparison baseline: NL7.3 6bb2854f2b2ce1b7a25bc1dcfff9963d9e6e270d.

This milestone introduces an optimized standalone comparison and a local
acceptance protocol, not new vendor translation. All changes from NL7.3.1,
NL7.3.2 and NL7.3.3 are included by ancestry. The Intel application is
built in Release configuration for this branch. Old schemas are not
migrated by this benchmark.

## Repeatable synthetic benchmark

Run from the repository root:

    bash tools/benchmark-nl734.sh /tmp/studio-nl734-results

Requires Git history containing the comparison commit, a C++20 compiler,
and Python 3. No JUCE, Tracktion or private samples. The script creates and
removes a temporary detached worktree. It does not switch the user's
checkout. The independent CI workflow uses Linux and Intel macOS runners.

The same source compiles against both revisions using -O3 and the same
compiler on each runner. Common workloads: 6,916-region, 432-group,
1,302-recording stereo compact-streaming Console-shaped fixture (128
initial voices) and a 2,223-region resident piano-shaped fixture with
repeated notes, pedal transitions and synthetic release layers.
Additional candidate-only workloads exercise live stop switching and the
native piano policy. These are constructed synthetic mappings, not the
authored instruments or their original playback semantics.

Each row measures 384 blocks after 32 warmup blocks at 44.1 and 48 kHz
with 64, 128 and 256 frames. Callback timing includes bank binding,
scheduled MIDI events, render and meter publication. Decoder servicing
occurs deterministically outside that interval, without wall-clock
pacing; separately report service p99. This does NOT simulate an actual
SSD, disk worker scheduling, full DAW graph or Core Audio callback.

Outputs: baseline.tsv, candidate.tsv, comparison.tsv, environment.txt.
Compare same-host common workloads only; report the raw median/p99/max,
block budget, deadline counts, stream miss events, request drops (NA on
baseline), decode errors, PCM/cache capacity and peak voices. Fixture
setup time is synthetic creation/indexing, not cold library load. Energy
is a coarse non-silence check, not an audio parity proof. Existing
regression suites cover audio correctness. Timing is diagnostic, not an
automatic success threshold on shared CI runners. Repeat on the same
machine if measurements are noisy; do not compare to the prior Xeon
benchmark as if workloads were identical.

## Owner acceptance — Intel MacBook

Use the NL7.3.4 Intel Release artifact and keep the previous working
Studio application. Do not overwrite an original project or migrate
library media. Save a disposable copy and note the build SHA, interface,
sample rate and buffer size.

1. Open Studio and an existing GPO4 project. Confirm a native piano,
   a woodwind/brass instrument and keyswitch strings play normally.
2. Check dynamics/expression, articulation changes, sustain and release.
   Save As a test copy, close and reopen. Original preset playback should
   be unchanged. Check for prolonged beachballs and note load/close times.
3. On a duplicate simple native piano preset, choose Build > Advanced >
   Pedal / layer behavior > Native piano. Repeated notes with CC64 down
   should overlap; pedal lift should damp released notes while a held key
   continues. Test duplicate note-off and save/reopen. Existing samples
   need not contain soft-pedal or release layers; absence of such layers
   does not test those functions. Leave original accepted presets alone.
4. On a disposable custom sustained instrument with independently
   controller-gated groups, choose Live controller layers. While holding
   a chord, toggle mapped CC gates; verify other groups persist, note-off
   ends the chord and unchanged CC does not retrigger. If no suitable
   test preset/controller is available, mark not tested; do not claim
   GPO5 Console acceptance. Check at least one legacy instrument in
   Standard sustain for note-on-only gating. Save/reopen the test copy.
5. At 48 kHz try 256 and 128 frames, then 64 if stable. Record the visible
   resource/diagnostic panel before playing and during a dense passage.
   Note callback load, RAM, active/peak voices if available, stream
   underrun/error counter changes and audible crackles/dropouts. If the
   panel lacks percentiles, mark them unavailable. Do not infer p99 from
   peak CPU display. Record device and buffer settings and screenshot.
6. Stop playback and confirm no stuck notes or unexpected sample
   resurrection. Close/reopen the test copy. Verify instrument and
   articulation state. Leave GPO4/GPO5 sample folders untouched.

Suggested report: launch pass/fail; GPO4 piano/strings/winds pass/fail;
save/reopen pass/fail; native piano mode pass/fail/not tested; live
controller layers pass/fail/not tested; rate/buffer; CPU/RAM/voice and
stream counter readings; audio glitches and reproducible steps.

## Acceptance boundaries

Passing CI confirms only tested source behavior. The new policies are
opt-in; original-player equivalence is not established. Full Organ 2's
macro, six choir attack records, virtual CC135/256–260 behavior, adaptive
envelopes, resonance and four PWAV body responses remain open.
Actual Concert D native import and 507-program translation/assembly are
not yet accepted. Keep Department 03 body processing gated. Complete
private source reconciliation and musical comparison before declaring
NL7.3 complete or publishing a GPO5 library. No regular recording
recovery needs to be repeated. Do not merge into Studio Unified without
explicit authorization.
