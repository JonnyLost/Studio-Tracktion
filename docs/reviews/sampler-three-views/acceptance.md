# Studio Sampler coordinated views

Base: `e95259c5ffb053bbcb1df51d98a72ebd71c2cfa8`, on the controller-crossfade branch.
Work branch: `feature/studio-sampler-three-views`. No merge into Unified or P1.2.
The editor remains shared by standalone and Studio. Original recordings and preset serialization are unchanged.

## Mapping Desk checkpoint

`b43f25c`: grouped key range, note-on velocity/gain, and held-note controller fades;
resizable filtered list; named fade direction; stacked native fade curves;
render-thread channel-one controller meters and readable audition values.
Follow-up commits tighten field spacing and exercise mixed selections.

Local portable checks passed: mapping, engine (including CC1 fade/vibrato regression),
articulation, and performance/allocation checks. Full GUI checks run on Intel macOS and Linux CI.
These are automated synthetic-audio results, not physical-device listening results.

Baseline capture artifact (verified base commit):
https://github.com/JonnyLost/Studio-Tracktion/actions/runs/50320641905/artifacts/17239385985

## Acceptance checklist

Use synthetic violin filenames with PP/MF/FF markers and at least two different fade endpoints.

1. At 1366×768, filter FF, Select matches, edit only fade start, and verify the other endpoint,
   key/velocity ranges and gain retain their individual values. Hold a note and sweep its assigned CC.
2. Switch between Mapping Desk and Split Workbench. Verify the same zones remain selected.
3. Select one zone, adjust trim and loop frames/crossfade, analyze pitch, save a scratch preset.
4. Reopen the scratch preset in standalone and Studio; verify references and parameters.
5. Repeat loaded and empty views at 1920×1080 and a smaller window with 130% text.

Oxygen 25 listening test: OPEN. This cloud machine has no physical Oxygen 25 connection.
Check held-note fade continuity and confirm no added synthetic vibrato on CC1.
Do not confuse a successful offline rendered-audio comparison with hardware listening acceptance.

## Complete three-view functional checkpoint

`f680ad3c1887f90fb14a1fc97031322fb0ae458f`: Linux built successfully and all
65 tests passed, including loaded and empty views, 1366×768 first in the
layout sweep, 1920×1080, and 1024×640 with 130% text. The regression suite
checks layout switches without model revision/selection changes, editable
trim/loop/pitch controls beside the waveform, mixed values (including typing
the lead zone's existing value), CC fade-slot identity after caption updates,
and standalone/Studio preset readers.

https://github.com/JonnyLost/Studio-Tracktion/actions/runs/50375883594/artifacts/17264040073

Native UI checks on the preceding combined build used six generated violin
fixtures. Filtering FF and Select matches selected three FF zones; editing
fade start to 80 preserved PP fades, endpoints, root notes and gains in the
saved XML. In Split, one sample was trimmed to 120–118000 frames and looped
at 16000–90000 with a 768-frame crossfade. All six WAV SHA-256 checksums were
unchanged. Analyze Pitch measured the synthetic C4 as MIDI 60, 0.4 cents sharp.
The scratch preset reopened in a real Studio sampler track with all six
recordings and exact trim/loop values intact; the scratch project was saved.
These are hands-on UI observations, not hardware MIDI/audio listening results.

The final readability follow-up gives the four CC assignment boxes compact
arrows and full readable numeric labels in Studio's smaller floating editor.
Empty Play/Split drop captions refer only to actions available in those views.
Oxygen 25 listening remains OPEN. Very small docked panels retain scrolling;
use Studio's Expanded or Float action for the complete editor surface.
