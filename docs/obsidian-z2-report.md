# Obsidian Z2 — Evolution Engine (development candidate)

## Scope
- Retains the two original factory documents/IDs and graph v1 signal path.
- Graph v2 adds an opt-in deterministic modulation field, seconds (8–120) or project beats (4–256), depth and phase.
- Five new project-persistent automatable performance controls complement Z1.1 Motion: Evolution (field strength), Tension (native source harmonic/brightness routes), Texture (alternating source balance), Space (stereo position and drift), Intensity (output energy and brightness).
- Factory bank: 20 new original layered recipes plus 2 legacy presets. All source assets are procedural native synthesis. The two legacy golden DSP fixtures remain unchanged.
- UI: performance-first scrollable two/four-column control layout, enable/sync toggles, cycle length; no separate graph editor.
- No new third-party dependencies; fixed-size runtime arrays and 64-sample control clock. Free preview uses 120 BPM in beat mode; playback uses the host's internal tempo map and short-block interpolation. Automation persists with the project. Z2 standalone presets additionally snapshot the six macro base values; timeline automation curves remain project-specific. Factory switching retains current macro values, as in Z1.1.

## Validation gates
1. Existing Obsidian DSP, Motion and hosted integration tests.
2. New deterministic free-running/sync partition tests, tempo differentiation, macro differentiation, malformed settings rejection, 22-recipe parse/render coverage, standalone macro snapshots, project automation and editor workflow.
3. Intel macOS app build and all existing Studio regression suites.
4. Human listening: sustain a chord for 60–120 s; compare macro extremes, tempo ramps, save/reopen/bounce, legacy patches; monitor peak, callback load and memory. Check compact dock and largest text.
5. Department 00 approval before any merge.

No local MacBook build or creative acceptance is implied by this change. The first candidate uses shared source macro routes for Tension, not a pitch/chord reharmonizer; Space is stereo motion, not Stage reverb or physical room simulation.
