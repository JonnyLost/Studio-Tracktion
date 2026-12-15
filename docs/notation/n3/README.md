# Studio Notation N3 acceptance

Department 04 · Composition and Film Scoring

The research branch started at `1a41f8d57c62dc18996a5c5b0dd719d78a25115a` on the Unified U2.6 baseline. This checkpoint focuses on direct composition and native instrument assignment.

## What to test

| Area | Implemented | Current limits |
|---|---|---|
| Score entry | Click a staff or enter A–G with the score canvas focused. Shift+A–G adds a chord tone at the previous entry position. Option-click adds a chord tone at the clicked position. Whole through 128th durations. Linked entry supports dotted and double-dotted values | Linked rest entry advances the cursor through silence. Existing performed notes stay intact. Independent MusicXML accepts written rests and single dots. Courtesy accidentals and linked ties, slurs and tuplets are still open |
| MIDI step entry | Enabled physical Tracktion MIDI inputs can enter notes and chords while the transport is stopped. An attack keeps its original velocity. Normal recording still uses Studio's transport | Physical keyboard compatibility and chord timing need MacBook acceptance. The automated MIDI step test injects note-on and note-off messages |
| Score setup | New Score sets title, subtitle, composer, rights, key, meter, tempo and initial measure count. Templates create one MIDI region and one built-in Studio Synth instance per part | Solo flute, piano, string quartet, brass quintet, chamber orchestra and a 13-part orchestra. Universal Instrument catalog identities label parts. The built-in sounds are factory patches. Garritan assignment, arbitrary instrumentation, pickup measures and staff and measure structural edits remain open |
| Written and sounding data | Written staff pitch, written/concert switch, durable IDs for new notes, attack velocity, and distinct written enharmonic spelling. Existing timing, controllers and keyswitches stay with Tracktion | Piano uses two braced MIDI staves. Single-instrument grand staves and cross-staff notation are available through independent MusicXML interchange. Linked voices are inferred from overlap. Persistent voice identities and the full linked score model remain open |
| Workspace | Split and Expanded, cream paper, Studio appearance, staff and family filters, notation zoom, and shared transport. An independent-score palette exposes the engraver's hairpin, pedal, grace-note and clipboard operations | No configurable shortcut editor. The independent-score engine owns its object and range selection |
| Performance and publishing | The technique review prototype and local LilyPond workflow remain available. Publish the restored linked score as conductor and individual parts, PDF and SVG | The technique review has no automatic playback generation. Publishing requires local LilyPond and Python. Preview uses generated files |
| Candidate engine | MuseScore/WebKit remains the interactive engine. The native Engrave helper has independent test and recovery paths | Full score reloads still occur on linked edits. Native Engrave remains outside the app. Use equivalent end-to-end results before selecting an engine |

## MacBook acceptance

1. Expand the Actions ZIP and the nested `Studio-Notation-Intel.zip`. Verify the listed SHA-256 and run the experimental app from a separate folder. Leave the installed Unified app in place. Configure the audio device and enable the physical MIDI input in the experiment.
2. Open an empty Studio project and choose **Notation → New Score**. Create a four-bar string quartet. Enter a title and composer, select 108 BPM and confirm. Check the four named MIDI tracks and their Studio Synth instruments. Repeat in fresh projects for solo flute, piano, brass quintet, chamber orchestra and orchestra.
3. Click **Note**, choose a quarter note and click the first staff at the top line. Hear F5 and check that the entry cursor advances. Enter **C** then **Shift+E** to add a chord, and **D** for the next step. Select **Rest** and press **Enter** to move through a rest. Switch to viola and cello to check clef-dependent pitch. Try explicit accidentals and a double-dotted note, then make a fresh export and check the spelled pitch and duration.
4. Enable **MIDI step** in the inspector. Play a note and a chord with different velocities while stopped. Verify one step per gesture and confirm velocity in Piano Roll. Undo and redo the chord. Disable MIDI step, arm the track and record a phrase with the existing Studio record operation. Check that the recorded phrase appears when Studio stops.
5. Press Studio Play or **Space** with the score canvas focused. Check audible output, the cursor, Shift-click measure seeking and an arrangement loop. Watch for audio dropouts while shifting layouts or scrolling. In a brass score, compare a B♭ trumpet or F horn in Written and Concert views.
6. Save twice, close and reopen the project. Confirm notation, title, track instruments, recorded performance and edited notes. Open a copied project with existing music, try **New Score** and check that Studio rejects the operation. Use Piano Roll to edit one note and inspect the projection. Split and duplicate a region to check timing and identity.
7. In **Score file → Publish Score**, choose the local LilyPond binary directory, **Score and parts**, **PDF and SVG**, paper size and staff size. Choose a new output directory. Inspect the conductor score and parts. Cancel a second test while it is processing and check the output directory.
8. At 1280×720, 1366×768 and 1920×1080 compare Split and Expanded, Deep Black and Graphite Red, and interface and text scaling. Open a Film Scoring project with known cue and hit positions, then select both from Notation and confirm the picture frame. Use the [100-staff fixture](../100-staves.musicxml) to evaluate scrolling and zoom separately from real-time playback.

## Integration recommendation

Keep this checkpoint on the research branch for MacBook acceptance. Ask Department 00 to review the workflow after physical MIDI, audio coexistence, linked score persistence and corresponding-source requirements are verified. [Licensing and dependency record](../licenses.md) · [Verified baseline](../overnight/README.md)
