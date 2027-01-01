# Obsidian O1 — native synth consolidation and performance surface

Base: B1.1. No project plug-in type or existing preset identifiers change. The seven existing synth launchers remain under Obsidian Simple Modes (and search/favorites); Studio Engines presents Obsidian, Sampler and SoundFont. Existing Studio Synth patches remain on their original runtime. The Obsidian graph engine uses the same synthesis DSP but a different document schema; conversion between the two is not implemented in O1.

The original graphite/ice visual surface displays actual stereo synth output, using bounded atomic snapshots and a UI timer. It is not a spectrum analyzer or a recording waveform (the existing audio-origin preview remains separate). The source field multiplies the existing source gains by square-root amplitude weights, using X for two sources, a triangular weighting for three and bilinear weighting for four. Amount zero preserves the original mix; X, Y and Amount are host automatable and saved as an optional validated standalone preset snapshot. Disabled sources remain silent. No audio thread graph rebuilding or allocation is added. Factory selection and audio import start with Blend Amount zero.

Later: per-source synthesis editing within Obsidian, eight performance snapshots and interpolation, explicit legacy patch translation and compatibility audit before Logic synth patch investigation. O1 does not claim those capabilities.

Verification: existing native synth and Obsidian tests, added browser engine grouping checks, scope signal and blend bypass/corner/preset round-trip tests, dock/float screenshot matrix. Verify audio/CPU and readability on the Intel MacBook before merging.
