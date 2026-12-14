# Offline time-stretch characterization

`TimeStretchProbe.cpp` characterizes the exact SoundTouch and Signalsmith headers/sources bundled in Tracktion Engine `c6293127cdc0a8488aea2ae0907f4709ee89c228`. It does not enable either backend in Studio or implement AE5. Studio currently enables SoundTouch only.

On Linux with GCC 14.2, after fetching the pinned engine, run:

```sh
STUDIO_TE_ROOT=/path/to/pinned/tracktion-engine
c++ -std=c++20 -O3 \
  -I"$STUDIO_TE_ROOT/modules/tracktion_engine/3rd_party/signalsmith-stretch" \
  -I"$STUDIO_TE_ROOT/modules/tracktion_engine/3rd_party/soundtouch/include" \
  -I"$STUDIO_TE_ROOT/modules/tracktion_engine/3rd_party/soundtouch/source/SoundTouch" \
  tools/audio-editor/TimeStretchProbe.cpp \
  "$STUDIO_TE_ROOT"/modules/tracktion_engine/3rd_party/soundtouch/source/SoundTouch/*.cpp \
  -o /tmp/studio-time-stretch-probe
/tmp/studio-time-stretch-probe > /tmp/time-stretch-probe.tsv 2> /tmp/time-stretch-buffering.txt
```

The fixture is three seconds of 48 kHz, 440 Hz tone at amplitude 0.2 with one +0.5 impulse at 0.5 s, duplicated across two or eight channels. Cases are unity, 1.5× duration, and +7 semitones at unchanged duration. Calls use 256 input frames, deterministic Signalsmith seed 1234, default offline Signalsmith preset and Tracktion's better-quality SoundTouch settings. No representative musical listening test is performed. The fixed fixture buffers are benchmark storage, not a proposed managed-media streaming design.

The probe reports finite-output checks, returned frame counts, approximate steady-tone frequency from zero crossings, wall processing time, and duplicate-channel null errors. It exits **1** if any full-output duplicate-channel difference exceeds the chosen engineering tolerance of `1e-6`; this threshold is not a formal perceptual or industry conformance standard. Preserve failures rather than integrating this candidate test as a passing application regression. SoundTouch's internal input-buffering latency is printed separately; its returned stream has no artificial zero prefix. Signalsmith's explicit output prefix/tail and latency are included in its frame count. These latency quantities and frame counts must not be compared without their different alignment policies.

The [December 11 results](../../docs/audio-editor-verification-2026-12-11/time-stretch-probe.tsv) exceeded the strict null tolerance for Signalsmith, including interior/late-tone differences in the changed-duration/pitch cases. SoundTouch returned identical duplicate channels on these limited fixtures. Both produced approximate expected steady-tone frequency. This is not proof of general phase coherence, reconstruction transparency, transient/formant quality or Intel performance. The full Tracktion wrapper and its latency/flush policies still require qualification; standalone library results do not settle wrapper correctness. SoundTouch declares a maximum of 16 channels, while the waveform reader accepts up to 64: any future AE5 workflow must validate backend layout support.

No new dependency is introduced. Signalsmith's bundled MIT notices and SoundTouch's bundled LGPL notices remain in the pinned engine. Any future activation/distribution changes must retain their notices and separately qualify Intel CPU, memory, real-time allocations, quality, channel phase, ratios, latency and tails.
