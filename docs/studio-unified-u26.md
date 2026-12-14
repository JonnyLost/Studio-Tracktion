# Studio Unified U2.6 — Audio Editor and Live Environments

Integration candidate, 2026-12-14. Product-owner authorized scope: verified AE1 and partial AE2/AE3. No main/production promotion.

- First parent U2.5: `b7244d6b3f67bd56d51c44326aef8be10254581e` (Live Environments source `476dc0597cbe0dc72ab9afcacac2b7a756696703`). Second parent AE: `bc4d36ce68e21d66e1d094340c018376396862d4` (application verified at `40f71912f53b3b80bd959d9378fdaf7bb3b34ab1`; final commit docs and standalone probe only).
- Common baseline `da81e3cfecdadbd290a7755e03182be3f1207b02`. Only CMakeLists and Intel/Linux workflows overlap. All other AE changed paths reuse exact source blobs and modes; all other U2.5 files retained. Both CMake test targets and native video frameworks retained. Intel builds fresh pinned libsndfile 1.2.2 / FluidSynth closure with Xiph support, early SF2/SF3 smoke and notice checks, x86_64/macOS 14 verifier unchanged. No expiring U2.4.1 runtime artifact required by U2.6.
- Six cumulative workflows registered; expected package `Studio-Unified-U2.6-Intel`. Candidate CI and physical acceptance pending. Departmental Intel 65/65 and Linux 63/63 reported at 40f7191; not new Unified results.
- Source-media protections, bounded decode/analysis, native clip gain/fade and clipboard safeguards retained. Zero crossing is cached-detail/first-visible-channel only; source peak/RMS is not LUFS or true peak. No AE4–AE7 or new stretch/pitch functionality; standalone Signalsmith duplicate-channel failure remains unresolved. No unaccepted NL7.5 or Artisan work.
- Acceptance: test Desk video/snow/visibility/battery, audio and MIDI double click, all dock modes, sample zoom/range audition/cut/paste/slip/fades/analysis/undo, long and multichannel media, relink, source integrity, project switching and persistence, SF2/SF3, existing instruments, FX, Stage, scoring, interface scale and comparable lifecycle/CPU/RAM measurements. No personal media in repository.

See [Audio Editor handoff](audio-editor-handoff-2026-12-11.md) for detailed scope, limits and test evidence.
