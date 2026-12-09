# Studio C9.2 acoustics handoff

C9.2 starts from C9.1 commit `0ed337b0964abd7b1ef63c32c4a6c93454a6608c` and the preliminary audit in `e756749fe117cb98d3bdb41eefa91db9a5d637b1`.

| Purpose | Responsibility |
| --- | --- |
| Studio Reverb | The new insert or auxiliary reverb. The saved space selects algorithmic RoomReverb, full recorded convolution or a complementary Hybrid response. The insert owns wet/dry, pre-delay, width, gain and bypass. |
| Studio Spatial | Optional channel positioning, distance and air absorption, interaural effects, width, focus and local early reflections. |
| Studio Stage | Managed source directivity and position, acoustic sends, a shared room return and virtual microphones. Stage owns the listener direct sound and modeled early field; the shared return owns the late field or the complete wet recorded response as appropriate. |
| IR Workshop | Local inspection, preparation, audition and registration. |

An ordinary channel can run source → Spatial → Reverb → mixer. A Stage channel uses the managed source and shared return, with optional deliberate inserts. Stage warns about extra spatial or reverb processing and leaves the user's effects in the signal path.

Track, group and master add menus expose Studio Reverb. Existing `studioConvolutionV1`, `studioReverbV1`, and `studioSpatialSourceV1` instances keep their saved identities and order. There is no automatic migration. Existing convolution controls use project state and block-safe publication. C9.1 did not expose convolution automation lanes. This change does not assert migration of those lanes.

The common Acoustic Spaces browser reads the same registry and recorded blobs from Stage and Reverb. Its modeled factory entries use stable names and have no audio files. Stage's project-scoped custom geometry and Reverb's existing local user presets retain their respective stores. A recorded preset defaults to Convolution when engine metadata is absent. An explicitly authored Hybrid preference selects Hybrid in Automatic. Workshop can set the preference when registering a derivative. Model-only destinations use Algorithmic. No separate copy of the Originals pack is required.

The insert prepares one engine for the active selection. Hybrid builds a temporary four-path response using the existing Stage image-source reflection taps and the complementary early and late time windows. Original impulse files remain unmodified. The modeled paths and recorded tail pass through one convolution processor and share width, pre-delay and wet gain. Stage retains its existing direct, early, microphone and late paths. Partition state is instance-local. The render callback does no file I/O or allocation.

Recorded spaces retain the four-second limit. Switching a recorded insert space, its engine or its pre-delay still requires stopped transport. An invalid saved response passes dry while an invalid new selection leaves the current space in place. Cross-instance immutable decoded IR caching, longer impulses and insert live swapping are separate performance work. The Linux benchmark target exercises the C9.1 full convolution path, the identical C9.2 full convolution Core path, and C9.2 Hybrid preparation and processing. Expected parity is tested separately with actual plug-in renders in the hosted regression. Run:

```bash
cmake -S tools/convolution -B build-c92-dsp -DCMAKE_BUILD_TYPE=Release -DJUCE_ROOT=/path/to/juce
cmake --build build-c92-dsp --target StudioUnifiedReverbBenchmark
for mode in legacy unified hybrid; do
  build-c92-dsp/StudioUnifiedReverbBenchmark_artefacts/Release/StudioUnifiedReverbBenchmark "$mode"
done
```

The synthetic benchmark reports per-thread callback CPU, wall-clock preparation, process peak RSS and exact wrapper/impulse sample payloads. It does not measure the full Tracktion wrapper, user project load or Intel MacBook deadlines. Target-machine measurements and listening acceptance require a local session.

## Product-owner acceptance

1. Open a copy of a C9.1 session with a legacy Convolution insert. Verify the original room, pre-delay, wet mix, gain, width, bypass and effect order.
2. Open the Add Effect menus on a track, group and master. Add Studio Reverb, choose a modeled space and then a recorded space in Automatic, and verify the displayed mode and audible difference.
3. In Engineer, select Hybrid for a recorded response. Listen to the early field and tail, and compare against full Convolution and bypass at the same wet gain. Check that unsupported engine/space pairs show feedback.
4. Open Stage and enable Stage audio on one instrument. Position it, select a space in Acoustic Spaces Library and switch to Microphones. Add an extra effect deliberately and verify the Stage notice without losing the insert.
5. Open IR Workshop from Reverb. Import a permitted WAV, prepare, audition and register a derivative, then refresh both browsers and find the same space.
6. At 1280 × 720 and a larger text setting, check that Engineer and Workshop controls remain reachable. Save, close and reopen the project and confirm the acoustic settings.

The previous C9.1 screenshots show separate Reverb and Convolution surfaces. The updated Stage review captures the unified Reverb and the Studio Workspace at 1280 × 720, 1366 × 768, 1920 × 1080 and 2240 × 1260, including larger text. Review on the product-owner's machine before integrating into Unified. Keep legacy loading and the C9.1 reference renders in the integration gate.
