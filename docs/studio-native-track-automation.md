# A1.0 / A1.1 — Native track automation foundation

Baseline: Unified U2.7. Tracktion pinned at c6293127cdc0a8488aea2ae0907f4709ee89c228.

Studio mixer already uses VolumeAndPanPlugin. Its volParam and panParam have stable native IDs (volume/pan) and independent native AutomationCurve objects. Volume is slider position, not dB; use parameter range conversion. Tracktion owns the curve state, undo, playback stream and volume smoothing (15 ms). No extra audio callback, timer-driven playback, or duplicate serialization is introduced.

StudioTrackAutomation.h provides message-thread point insertion/replacement with range checks, recording/frozen guards and undo. Resolve parameters from the current track, never cache across edit replacement. Native curves at this pinned revision use seconds, not beats; tempo-following musical automation requires an explicit later design and test, not a claim of existing support.

StudioTrackAutomation regression exercises real Edit track parameters, independent linear curves, invalid input, replacement, undo/redo and XML save/reopen. This is a foundation, not a complete A1.1 acceptance: audible playback, seek/loop/render, tempo changes, smooth/stepped transitions, stable cross-track targeting and physical tests remain outstanding. A1.2 timeline UI, recording modes, effects, MIDI and AU adapters remain outstanding. Do not merge into Unified.
