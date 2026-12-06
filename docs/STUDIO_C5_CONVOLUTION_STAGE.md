# C5 initial Stage convolution preview
Baseline: C3 894af289f0443bf6033e9da6bee6780e3015f5c2.
Preserve the existing shared room return and source routing; the room return
selects the native algorithmic FDN or a single wet-only convolution engine.
Source direct geometry, seating, directivity, distance, air and microphone
paths remain unchanged. Full-response convolution suppresses physical source
early reflections. Shared IR is a fixed stereo field: the existing pre-source
aux sends carry depth-dependent gain and original instrument stereo, not
new position-dependent true-stereo excitation. No individual mic IRs.
Use only a wet-only IR without direct impulse to avoid duplicate direct sound.
The generated 2-second demo is a deterministic synthetic response, not a
recorded venue or recovered Garritan IR.

Rooms > Acoustic Spaces: register a library, import a standard WAV with
explicit mapping, create the demo, search registered rooms, apply selection
with a pre-delay, or return to Algorithmic. Stage audio and Physical Stage
must already be enabled. Initial preview selection limit 4 seconds.
Stop transport for selection. Tracktion playback graph is released and
recreated; graph initialisation loads verified audio and prepares Core
synchronously off the render callback. No live transition integration yet.
Undo or external selection changes without graph rebuild mute mismatched
wet processing; reapply room stopped to rebuild. Missing/invalid/mismatched
resources produce silent wet return, not dry bleed or substitute reverb.
Project stores a versioned selection snapshot with stable IDs, checksum,
channel map and preset controls. Reopen resolves local registered root and
exact recording; editing library metadata does not silently change projects.
Existing algorithmic room controls retain geometry; late amount and room
return gain control convolution wet level, preset pre-delay is in Acoustic
Spaces; algorithmic decay/quality controls do not change IR duration.
Mic diffuse gains, stage makeup and bypass applied to shared return.
No convolution FFT memory reporting yet (existing FDN allocation only).
No Garritan material is bundled. Full Stage build and hosted regression
tests required before user acceptance. MacBook listening/CPU pending.
