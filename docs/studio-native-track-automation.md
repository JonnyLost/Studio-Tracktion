# Studio native track automation

Development branch `feature/studio-native-track-automation` starts from Unified U2.7. The verified A1.0 reference is `b9ffe0f5f55481fa8e7d043ecdc9b0679958347d`. Keep this branch separate until Department 00 reviews the test results.

## Editing

Press **A** outside text entry or click **A** beside timeline zoom. The track menu also offers **Show Automation Lane**. A lane starts with mixer volume. Click its label for pan or both lanes. Choose **Switch to Advanced Mode** for recording, supported inserts and send gain. Returning to Simple Mode disarms writing. An insert replaces the display of that lane. Switching the display leaves the previous curve in its native plug-in.

- Click to insert, drag a point to move it, or select it and press Delete. Moving past another point is rejected. Shift-drag draws a stroke. Alt temporarily bypasses sixteenth-note snapping.
- Right-click a point to change its outgoing segment to Linear, Smooth or Step. Right-click empty space to choose the shape for new points.
- Copy one point and paste at the pointer using the menu or the platform copy and paste shortcuts. Values transfer as a fraction of the destination range. Use project undo and redo.
- The lane header and plot share Studio's scale and colours. Arrangement rows reserve space below clips. Time mapping uses EditViewState. Visible lanes and the point clipboard belong to the view.

## Recording

Opening a project disables writing. Use the lane menu while stopped to arm one parameter. Touch ends on mixer gesture release. Latch continues after release. Write starts on transport play, even for an empty curve. **Write can replace the armed interval on each play until disarmed.** Select Read to disarm. Hiding automation also disarms it. Save a copy before testing on valuable material.

The pinned engine uses track-wide Write and normally changes that track to Latch on release. The checked hooks in `cmake/StudioAutomation.cmake` install an optional policy on the Edit's native recorder. The policy verifies track, plug-in and parameter IDs. It leaves the Tracktion recorder responsible for flush, loop handling, glide, point simplification and undo. Use a dedicated Tracktion checkout as for the existing Studio CMake integrations. Pin `c6293127cdc0a8488aea2ae0907f4709ee89c228`.

## Adapter contract

- The editor sends normalized values. Resolve the live plug-in on the owning track, require a unique parameter ID and check the plug-in type. Apply the native range and legal steps. Mixer volume is a slider position. Pan spans −1 to +1. Tracktion owns point state, interpolation, playback and mixer smoothing.
- Studio uses elapsed-time curves. Tracktion's EditTimecodeRemapperSnapshot records beat positions for parameters with remapOnTempoChange enabled. Studio's tempo commands use the native remapper. Test tempo insertion and editing on existing projects as well as new ones before claiming general tempo-map coverage.
- FX1, aux send gain, Synth and Obsidian expose native parameters. Department 02 should register stable named parameters with explicit ranges, gesture boundaries and DSP smoothing. Changes to sampler internals, articulation logic and ostinato generation stay with their owners. The sampler type is eligible only when it actually publishes such parameters.
- MIDI CC1, CC7, CC11, CC64 and pitch bend remain real clip events in MidiControllerLanes. Sustain is a switch and pitch bend retains its 14-bit range. Do not translate these into mixer points.
- External plug-ins are excluded. The pinned ExternalPlugin can key AU automation by a numeric index. A later adapter must verify instance, component identity, version and stable native parameter ID across reopen before enabling writing or playback. Preserve unresolved curves and request explicit reassignment if identity cannot be proven. Do not migrate by ordinal or display name.

## Verification boundaries

Run the full Intel and Linux workflows. For a focused run use `ctest --test-dir build -R '^StudioTrackAutomation$' --output-on-failure -V` under a display server. The regression exercises real mixer curves, undo, saved projects, tempo change, offline stereo output, hosted transport, recording, FX replacement and MIDI independence. The stream probe measures 192 Tracktion iterators at 256 points each over 4096 simulated 256-sample blocks at 48 kHz. Peak resident memory is the process high-water mark before and after allocation. It can stay flat after earlier allocations. This does not measure a loaded orchestral project.

Outstanding work includes physical controller tests, audible smoothing and bypass evaluation, project-scale profiling, additional tempo maps, AU migration, master and group lanes, mute, acoustic controls, and advanced instrument adapters. Validate scaling and compact layouts on hardware. Review the latest CI logs before treating any milestone as verified.
