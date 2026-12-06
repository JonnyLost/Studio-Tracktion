# C6.1/C6.2 initial integration
Baseline C6 bdc2bd5f8cb7a5dfc7dc1e5db55699949c8bd593. Retain the C6 artifact.
Directional excitation: narrowly guarded local configure-time Tracktion hook
adds optional stereo balance to each aux GainNode's copied wet buffer,
not the SendNode's dry output. Existing sends default zero; managed Stage
sends apply up to 0.65 balance according to physical lateral bearing in IR
modes only. Existing depth trim, mute, solo and automation remain; balance
is interpolated over each block. No additional per-source convolution,
no measured positional IRs, no changes to direct path. The pinned dependency
checkout is locally patched idempotently; upstream repository untouched.
Live switching: within Convolution or within Hybrid with unchanged handoff,
prepare on worker, fade input over 50 ms, preserve old tail, max two engines.
Commit project selection on message-thread timer after render adoption.
Failure retains old selection and audio. Busy requests are refused. Recording,
algorithmic transitions and hybrid handoff changes still require stopped
transport. Graph teardown cancels uncommitted selection; undo of external
selection without graph rebuild still requires reapply. Pending changes not
yet persisted should not be considered saved. No claim of device-tested
live switching. UI status polling and hosted tests needed.
Use actual device block size instead of fixed 4096 for convolution
preparation and scratch, chunk larger calls, idle worker sleeps instead of
polling. Resource inspector counts known FDN allocation and convolution
wrapper sample payload (including pending/retiring engine and transition
scratch); JUCE internal FFT, queue, heap overhead and transient source decode
are excluded, not falsely attributed. Physical laptop benchmarking pending.

Hosted regression checks exercise directional balance sign, live adoption,
failed-load retention and old algorithmic signal restoration. Isolated tests
exercise initialized worker, loader controls, activation and wrapper payload.
Actual stereo wet image and click-free switching still require listening.
