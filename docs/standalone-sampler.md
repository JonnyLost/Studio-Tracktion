# Standalone Studio Sampler preview

This app opens directly into the shared sampler editor. It does not start a
Studio project, record audio input, or require Studio to be running.

1. Import WAV or AIFF files into Mapping, preview the automatic assignment, and
   accept it. In **Mapping**, the sample list on the left supports Shift-click
   for ranges and Command-click (Mac) or Ctrl-click (Windows/Linux) to add
   individual zones. To edit every fortissimo sample, type its filename marker
   (for example `LGFF`) and click **Select matches**. Filtering alone leaves the
   current edit selection unchanged. The right inspector's velocity, gain and
   Controller Fades edits apply to the selected zones. The map lasso remains
   available, and articulation Groups are separate.
2. Audition from the on-screen keyboard or select a hardware MIDI input at the
   top. Notes, velocity, sustain and other incoming MIDI use the native sampler.
3. Choose **Save to Studio**. The suggested location is Studio's **Imported
   Instruments** folder, and the file is a standard `.studiosampler` preset.
   In Studio's instrument browser, open **Import Library** and close it again
   if the existing catalog needs a refresh; search for the instrument name
   in Native Studio. The standalone app can be closed before loading the preset.

Save does not copy the source recordings. Keep them in place on a mounted disk.
Choose a new name to preserve an existing instrument. No live connection,
sample upload, or audio plug-in is involved.

The Intel bundle uses the shared Studio executable with a separate executable
name, bundle ID, and settings. The project document type remains with Studio.
The round-trip regression authors a fixture in the standalone surface, then
loads the file after the surface closes and checks recordings, velocity,
loop points and gain with Studio's native preset reader. Physical audio/MIDI
device acceptance remains a Mac test.

## Set how hard a key strike changes the volume

In **Build → Advanced**, set **Velocity → Volume Amount** for the whole
instrument. **100%** keeps the original velocity-to-volume response, including
imported instruments. **0%** removes velocity-driven volume changes but does
not turn off velocity ranges, velocity crossfades, or MIDI controller fades.
Try holding a note while moving the mod wheel, then replay the same note softly
and firmly at a fixed wheel position. The amount is saved in the instrument;
100% also reads and saves with the original preset format.

## Blend two recordings with a MIDI controller

Map the non-vibrato and vibrato recordings over the same keys and velocity
range. Keep both in normal-playing groups, not a shared round robin or a
controller-gated group. In **Mapping**, select the non-vibrato zones and set
**Crossfade CC** by name and number (for the mod wheel, choose **CC1: Mod Wheel (Modulation)**). Set
**CC fade direction** to **Fade out**. Set the same CC on the vibrato zones
and choose **Fade in**. Set identical start and end values on both layers
(0–127 by default, or a narrower range to focus the blend). Mapping accepts
any controller number 0–127, including unassigned values; **Off** removes that fade slot.

Hold a note and sweep the control in both directions. Both layers play from
the strike at their own sample position, even when one is inaudible. Use
sustained recordings or loop both layers if the note needs to outlast the
recordings. Assigning CC7, CC11, CC64 or a MIDI channel-mode number (120–127)
gives the crossfade precedence over that controller's normal sampler function;
other instruments or MIDI devices may still treat those numbers specially.
The Studio transport panic remains available. CC1 or an unused assignable
knob is a good starting point. If any sample zone uses CC1 for a controller
fade, the whole instrument uses the wheel for its authored fade without
adding Studio's default vibrato. Channel pressure remains independent; the
natural vibrato in a recording or modulation authored by an imported
instrument is not removed.

### Stack fades on the same recording

Use **Controller fade slot** to choose one of eight slots per zone. Set a CC
number to enable the slot. Type the precise beginning and ending values, and
choose a direction. Each active fade scales the zone's level, so two active
slots at half gain each produce one quarter gain for that zone. For pairs of
complementary fades across four otherwise-matched samples, this makes each
corner or blend respond independently to its own control.

- **Two knobs, four recordings:** Use CC74 from 80–110 for dynamics and CC1
  from 100–127 for vibrato. Give each recording both slots. Soft straight =
  Out/Out; soft vibrato = Out/In; loud straight = In/Out; loud vibrato = In/In.
- **One knob, a staged sweep:** Use the same CC in both slots on a middle
  layer. For example, fade it in from 80–100, then fade it out from 100–127.
  The preceding layer fades out from 80–100 and the next fades in from 100–127.
  Add another stage earlier in the range for four layers.
- **Different behavior over the keyboard:** Set the relevant zones' key
  ranges and assign each range its own fade settings.

Save with a new name. The first fade slot uses the existing version 22 layout.
Using any additional slot writes version 23; load that preset in a
stack-enabled build of Studio. Existing presets and Garritan-authored
dynamics are not converted or replaced.

## Split a long recording into playable notes

In **Build → Mapping**, add a mono or stereo WAV/AIFF and select just its
zone. Click **Split by Silence**. Enter the first recorded MIDI note (55 is
G3), the spacing in semitones, and optionally the expected number of notes.
Scan and review the timestamps and proposed keys. The scanner detects gaps,
not pitch or dynamics: use the recording's documented note order, and scan
each dynamic or articulation separately. Increase the minimum gap or lower the
silence threshold if an internal pause or quiet tail is being mistaken for a
split. The optional expected count prevents applying a mismatched scan.

**Create zones** replaces the selected zone with the reviewed per-note zones,
which point at ranges in the same audio file. Other zones stay untouched. Undo
restores the source zone. The resulting ranges can be fine-tuned and looped in
**Waveform**. The feature is shared by the standalone sampler and Studio.

## Check a sample's tuning or shape an instrument

In **Build → Split Workbench**, select one zone and choose **Analyze Pitch**. Zoom
and position the waveform over a steady note if the recording has a noisy
attack, long silence, or more than one pitch. The detector analyzes the first
1.15 seconds at most of the visible, playable sample range. It reports a MIDI
note and cents relative to A4 = 440 Hz, or says the pitch is unreliable.
**Set Root** updates the zone's recorded root without moving its playable
range. **Correct Tuning** sets the zone's fine tune to cancel the measured
deviation. Both actions are optional, undoable, and leave the WAV unchanged.
Analyze one zone at a time.

Use **Sound → EQ** (frequency, gain, and Q) to shape the instrument's own output.
Zero gain bypasses the EQ. Save with a new preset name for comparisons.
Presets with non-default EQ settings require a build with instrument EQ;
untouched presets keep writing their prior format.

## Coordinated editor layouts

**Build → Mapping Desk** is the default Build layout. Drag the divider after the
sample list to resize it. The inspector separates key range, note-on velocity
and gain, and held-note controller fades. Mixed values stay mixed until that
field is edited. The graph sweeps the selected slot's CC through 0–127 while
holding the other controllers at their current channel-one values; stacked
slots using the same CC contribute to the plotted product. Lines mark the
actual rendered controller value, not note-on velocity.

**Build → Split Workbench** preserves the same filtered list and selection,
with a draggable map/waveform divider. Trim, loop, crossfade, pitch analysis
and fine tuning stay beside the waveform. Sample edits apply to the inspected
recording; select one row before trimming or analyzing. An empty waveform
uses only a shallow placeholder.

**Sound** groups Envelope, the instrument's one parametric EQ band, and Output.
The EQ graph uses the playback sample rate and the same coefficients as the
engine. Zero gain draws a flat response. The shallow waveform provides context.
In the Carbon / Ice palette, the keyboard shows playable ranges in slate,
selected ranges with an ice-blue edge, and keyswitches in lilac. The four CC faders show MIDI values
0–127 and are addressed to channel one.

## Combine converted articulations

Open the destination instrument, then choose **Build → Groups → Import Articulation**.
Choose another local `.studiosampler` file (for example a Garritan preset already
converted to Studio), then choose one source articulation and an unused MIDI
keyswitch. The review includes all source groups that can play on the selected
switch, including controller- and release-triggered companions. With no source
keyswitches, it takes the whole source instrument.

If the destination has no switches yet, its original sound gets a separate
default switch. Confirm the review, audition both sounds, and save under a new
name. Source recordings stay where they are. The destination's instrument-wide
settings remain in effect; incompatible pedal, tuning, or group-dependency
rules are rejected instead of silently discarded. This does not add a general
instrument merger or copy proprietary library files.

## Layer an Obsidian sound with your samples

Open a sample preset and go to **Build → Advanced → Obsidian synth layer**.
Select a factory Obsidian sound. The layer starts at −18 dB; use its level and
MIDI key range to balance it against your samples. Choose **Fade-in CC 1** for
the mod wheel, or **−1** for no controller fade. Set **Keyswitch** to the
articulation's authored MIDI note to arm the synth for that articulation on
new strikes, or **−1** to leave it available across all articulations.

Save a new sampler preset. The Obsidian factory sound is referenced by ID,
not rendered into a WAV, and Studio and Standalone use the same preset.
This first version hosts one factory synth layer; it does not edit the
Obsidian graph or import user-made Obsidian patches.

In **Sound → Output**, balance **Samples** and **Obsidian** with independent
level and stereo pan controls, then use the instrument **Volume** and
**Output pan** for the combined signal. Pan at **0%** keeps the original stereo
balance; double-click to centre it. Per-zone gain still works in Mapping Desk.
The mixer settings are saved with the instrument, not the WAV files.

## Add effects inside an instrument

Open **Sound → Effects**. Choose the Samples, Obsidian, or Instrument Output
lane. Effects run in slot order; select a slot for parameters, then use its
bypass and move buttons to compare different combinations. Apply changes to
hear them and save the instrument to retain the three racks in the preset.

For a violin hybrid, try **Resonant Filter → Studio Modulation (Chorus)**
in Obsidian, leave Samples dry, then add a touch of **Studio Reverb** at
Instrument Output. Each lane holds up to six serial effects. The rack does
not render to or alter source recordings. Group-specific processing and
parallel sends are separate from this first shared rack.

## Design your own Play panel

Open **Play → Design**. Add buttons for authored keyswitch notes and knobs or
faders for CC messages (channel 1). Drag controls on the 960 × 540 design grid.
Shift-click to select several; align edges or distribute a row evenly.
Toggle the 8 px snap and smart guides independently. Arrow keys move by one
logical pixel; Shift + arrows move by eight. The inspector also accepts exact
positions, sizes, labels and MIDI numbers.

The wallpaper is an optional embedded PNG (up to 2048 × 2048 and 2 MiB).
Use the inspector to pin each control to Full Play, the Instrument Dock, or the
Transport. Full Play uses your placement; compact surfaces reflow the pinned
controls. Preview each surface, then **Apply design** and save your instrument.
**Standard controls** switches back to the original Play panel without
deleting the design. Pinned controls in Studio target the selected sampler,
not a global instrument; selecting a different track does not change its patch.

## Make the mod wheel change loudness and sample blend

In **Build → Advanced**, set **Mod Wheel → Volume Depth** to **18 dB** as a starting point for strings. Keep the PP/FF sample fades assigned to **CC1: Mod Wheel**. Depth controls how much quieter the sample layer is at CC1 = 0; it rises on a straight dB curve to the original level at 127. This never boosts the original full-wheel level. Set **Velocity → Volume Amount** to **0%** if you also want to remove strike-to-volume scaling. Velocity ranges remain in effect.

On a scratch violin preset, hold G3 and sweep the wheel up and back. At 0, 64 and 127 an 18 dB depth gives about −18, −9 and 0 dB of additional sample gain. Compare against 0 dB depth to hear the timbre crossfade alone. The gain follows held notes and release tails per MIDI channel; CC11 and authored modulation keep their existing behavior. It doesn’t add pitch vibrato, change the Obsidian layer, or alter the WAVs. Until a CC1 message arrives, no extra attenuation is applied.

Save as a new preset and reopen it. Nonzero depth uses schema 31; older builds can't open it. At 0 dB the feature is off and presets still use the prior format where applicable. Studio and Standalone share these settings.

### Put effects on a Play panel

In **Sound → Effects**, add the effect to the Samples, Obsidian or Instrument
Output lane and apply it. Go to **Play → Design**, add or select a knob or
fader, and choose its binding from the lane, numbered effect and parameter
menu (for example **Instrument Output → Studio Reverb → Wet mix (%)**).
A button can bind to **Effect On/Off** instead of a keyswitch. Name the
control, pin it to the desired surfaces, and apply the design. Use **Save As**
for a first test: effects bindings require preset schema 32.

These are controls for the existing rack, not extra inserts or MIDI messages.
Rack changes show up on the Play controls, and moving a rack slot preserves
its bindings. If you remove an effect, its controls are disabled until you
rebind them in Design. Adding a new effect of the same type doesn't replace an
old binding. Only presets with effect bindings need schema 32.
