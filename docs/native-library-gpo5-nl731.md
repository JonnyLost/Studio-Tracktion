# NL7.3.1 — Streaming reliability and callback housekeeping

Source baseline: 6bb2854f2b2ce1b7a25bc1dcfff9963d9e6e270d (NL7.3). This
follow-up is independent of private Garritan media. It does not change
schema 14, playback semantics, sample budgets, or the accepted NL7.2
recording inventory.

## Streaming

- Replace direct-mapped request exchange with bounded fixed-queue probing.
  Previously pages separated by 32 could overwrite pending work. On
  saturation retain accepted requests, count new drops, and allow subsequent
  render requests to retry. No allocation, decoder, mutex or wait on the
  producer path. The queue remains finite and does not guarantee against
  underruns or eviction under pressure.
- Interpolate two streamed frames in one pinned slot when they occupy the
  same page. Keep independent cursors for page/loop boundaries and release
  stale secondary pins on returning to a same-page pair. Preserve existing
  preload, offline decoding, interpolation and miss-fade behavior.
- Regression fixtures cover colliding pages, duplicate requests, queue
  saturation/retry, mono/stereo resident equivalence, preload and page
  boundaries, non-adjacent loop reads, pin release and failure behavior.

## Callback housekeeping

- Do not clear already-inactive voice slots above the current polyphony
  limit each block. Still clear occupied slots when the limit is lowered.
- Calculate the full legato compensation note-weight table only for legato
  banks; preserve the same return-to-unity smoothing for other pedal modes.
- Reuse one neutral preview channel per render call.
- Regression fixture lowers and raises active polyphony and checks that
  cleared voices do not reappear and that their slots remain reusable.

## Acceptance and limitations

This work targets avoidable cache contention and callback overhead; no
measured speedup or eliminated dropouts is claimed. Run the full Linux and
Intel suites, including streaming sanitizers. Repeat the NL7.3 Console
stress probe using identical hardware, settings and fixtures, and compare
cache misses, request drops, median/p99/worst callback time and resident
memory. On the owner's Intel MacBook compare actual audible playback,
cold load, save/reopen and existing GPO4 articulation behavior at 64, 128
and 256 frames. Keep the existing 128 active voice cap and memory budgets.

Concert D virtual CC256 release behavior, other virtual controller routes,
Full Organ 2's undefined effect macro, the six sampleless choir attack
regions, live organ stop changes, body response recovery and musical
comparison remain separate source-evidence gates. Do not guess their
semantics from opcode numbers. No proprietary data was added. Do not merge
this branch without product-owner authorization.
