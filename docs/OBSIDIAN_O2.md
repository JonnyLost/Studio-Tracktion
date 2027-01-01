# Obsidian O2 — performance scenes and native source editing

Baseline: accepted O1.1 (d25a869a5ce9ff19d6f80d6b8365379bca6f3cd7).
No changes to legacy engine identities or the factory graph recipes.

## User workflow

* Perform: live stereo signal, four-source blend, eight-position scene field,
  larger performance macros, and keyboard. Drag source blend for mixing,
  choose a numbered scene and Capture current settings, then drag Scene Morph
  to interpolate. Recall jumps to a captured slot; Clear removes the selected
  snapshot. Capture again to replace an existing slot.
* Sources: source mixer gain/pan/enable, first filter, trim, audio preparation
  and granular details; select a native source and its parameter, adjust the
  value and Apply. The edit uses the original engine's parameter metadata.
* Modulation: existing Evolution controls and per-source field depths and
  timing. A source without an Evolution field shows that fact rather than
  presenting inactive controls. This is not yet a general modulation router.

Scene snapshots store Motion, five Evolution macros and three blend controls.
Eight optional arrays are validated in the existing document envelope and
persist to project state and standalone presets. Inverse-distance weighting
interpolates captured points continuously, ignoring empty positions; exact
captured coordinates recall their values. Source mix and Evolution retain
their existing signal smoothing. The scenes do not duplicate samples, change
oscillators, interpolate graph topology, or include filter cutoff or output
trim. Morphing changes existing parameter base values via the message thread;
scene capture slots and scene cursor are not dedicated automation parameters.
Existing parameter automation remains available. No changes to the real-time
audio callback or native factory sound data.

## Qualification

Intel and Linux CI must pass before acceptance. Regression tests cover old
preset playback, scene endpoints/midpoint, empty slots, save/load, project
state restoration, invalid scene rejection and held-note morphing. Native
source edit and page switching are exercised in the existing editor workflow.
The user should verify feel and sound on the Intel Mac in both floating and
docked views. No integration merge until explicitly authorized.
