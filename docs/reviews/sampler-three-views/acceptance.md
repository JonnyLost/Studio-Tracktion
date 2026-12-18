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

## Hands-on acceptance remaining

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
