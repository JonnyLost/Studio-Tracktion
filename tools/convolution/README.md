# Studio C1/C2 isolated convolution foundation
Base: accepted integration/studio-unified afffc641fdae4c06bf0b4fbbdcaa369684bc2b58.
No production graph changes. No Garritan content, decoder, or proprietary binaries.
JUCE revision 7ff644f65d7daa1428c34b9738ebb5c449dc9172 matches Tracktion c6293127cdc0a8488aea2ae0907f4709ee89c228.

## Scope
Core uses JUCE zero-latency nonuniform partitioned convolution (512-sample head).
Explicit dual mono, stereo diagonal, mono-to-stereo (average stereo inputs),
and true-stereo LL/LR/RL/RR paths, with two stereo convolvers for the matrix.
Input-first mapping is required for four-channel IR; no automatic interpretation.
Explicit path assembly accepts mono or stereo sources at a common sample rate
and pads shorter tails. No independent path normalization or trimming.
JUCE performs sample-rate conversion and scales gain by original/target rate
when normalization is off. Validate resampling against known reference IRs before
production integration. Fixed pre-delay and tail length; smoothed mix, gain,
width and bypass; wet-return bypass is silent, not another dry path.
Prepare, reprepare, reset and destruction belong to a serialized lifecycle
owner; prepare while stopped, never on the render thread. Render uses
preallocated scratch and wet pre-delay rings. No wrapper file IO or allocations
in process. Verify JUCE internal allocation/deallocation and deadline behavior
in future real-time instrumentation; not a production RT certification.

Initial reader accepts RIFF/WAVE PCM16/24/32 and IEEE float32, 1/2/4 channels,
8–192 kHz, <=30 seconds, <=96 MiB; rejects nonstandard/protected chunks and
truncated files. WAVE extensible, RF64, AIFF, metadata, user normalization and
higher-quality offline resampling are deferred. Sample peaks above 64 or
nonfinite samples are rejected instead of silently normalized. Input PCM
fixtures are generated in tests. Missing/invalid input does not replace a
previous valid IR. No Garritan PWAV playback or recovery.

## Build/test
cmake -S tools/convolution -B build-convolution -DCMAKE_BUILD_TYPE=Release -DJUCE_ROOT=/path/to/studio/pinned/JUCE
cmake --build build-convolution --parallel 3
ctest --test-dir build-convolution --output-on-failure

## Not yet delivered
Production loading worker, live IR switching with atomic matrix publication
and complete tail crossfade, impulse filters/trim/normalization/decay editing,
quality modes and fixed-latency options, Tracktion adapter, Stage & Rooms UI,
persistence, latency compensation, IR workshop, measured long IR CPU/memory
and listening verification. This isolated target is not an installable Studio build.
