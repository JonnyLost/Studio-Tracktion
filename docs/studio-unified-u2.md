# U2 — Studio Unified consolidation candidate

December 6, 2026. Product owner requested one complete Intel macOS application. This is an isolated acceptance candidate, not the accepted Unified branch.

## Pinned inputs

- Acoustic Unified (PR #137): eb584de02bade4cbdc84ef85d2330f5b00a30780. Preserves all C3.2 convolution, factory spaces, acoustic library infrastructure, and existing O11, UIS and film-scoring systems.
- Desk + G1.7 integration (PR #136): 28e84d21d78a91dab4a9a203ff499afa5999a1ad. Includes native documents, Finder association, Composer's Desk, Journal, Listening Room, microphone permission, full screen, recovered instrument browser, keyboard fixes and project package safety. Source CI: Intel 47591493297 / Linux 47591493310.
- G1.12: 88f95d8e7237f07fd7e0f2d7a3c356410adcf171. Source CI: Intel 47613302354 / Linux 47613302348. Includes source-derived flute CC1/CC21, CC64-gated legato, envelope/release changes and G1.8–G1.11 importer improvements. Retains Desk candidate's narrow Steinway/Celesta fingerprint-scoped checks in addition to the newer local audition approval mechanism. No original library audio or proprietary definitions bundled.
- Obsidian Z2.2: a92cd6288dda32d95c747386286a21e5fb72bfa4. Source CI: Intel 47415480294 / Linux 47415480281. Z2.1 and Z2.2 recording-derived synthesis are included for combined acceptance, not certified as individually owner-accepted.
- Original accepted baseline: afffc641fdae4c06bf0b4fbbdcaa369684bc2b58.

## Reconciliation

Acoustic source tree was used as the base. Nonoverlapping changes were retained via original Git blobs. CMake retains directional sends, JUCE DSP and cryptography, native document resources, Listening Room/Journal sources, Garritan tests and ObsidianAudio.cpp. Workflows retain existing test targets, verify the native document bundle, build Release on this candidate branch, package with Launch Services smoke test and x86_64/minimum OS checks, and publish Studio-Unified-U2-Intel.zip with a SHA-256 sidecar inside the Studio-Unified-U2-Intel Actions artifact. Isolated convolution core CI also covers the candidate. G1.12 importer supersedes earlier scientific-number parsing while preserving both sets of regression cases and existing narrow recording evidence.

## Exclusions and limitations

The separate L1 browser-classification branch cb56d6243cecd0dda68e7df9e631da54a1779843 passed its own CI but conflicts with the Desk/G1.7 recovery browser and has no recorded owner acceptance. Retain its branch and do not silently replace recovered instrument registration, provenance filters or audition controls. Candidate keeps the Desk/G1.7 reorganized browser. Native GPO4 NL0–NL4.2 conversion/translation experiments are not incorporated; NL4.2 (0af3b9efb475ecc63fa8b90f089e6c8e7e72467b) is still in qualification, not accepted factory content. Native recovery does not assert exact ARIA parity. No notation N0 production dependency. No measured or recovered acoustic IR assets bundled; current four-second Stage IR preview limit and stopped-transport mode changes remain. No new acoustic expansion, destructive media cleanup, automatic sample/video consolidation or unrelated feature work. Original branches are unchanged.

## Acceptance and release gate

Source-branch CI is not cumulative CI. Require successful Intel macOS Release, Linux complete regression, orchestral seating and convolution core checks on the exact candidate. Inspect package archive and checksum; do not publish or promote as accepted until owner testing passes.

1. Cold launch full screen and updated Composer's Desk.
2. Confirm artwork/templates/recent projects, Daily Prelude, Listening Room and JWC Radio.
3. Journal drafts/entries persist; Desk and Journal buttons retain unsaved active project.
4. New/Open/Continue, native package create/save/reopen, legacy compatibility, Finder opening, template independence, backup/recovery.
5. MIDI controller, ARIA and existing external libraries, native sampler/SoundFont, existing recovered Steinway and Celesta presets, importer analysis and local approval; reconvert a disposable flute preset for G1.12 CC1/CC21/CC64 checks and listen for release clicks.
6. Obsidian factory/user presets, Evolution, audio-derived preset portability; no lost original preset identities.
7. Ostinato printing, articulation state, film video/cue sync, audio recording and explicit permission, playback/export.
8. Physical Stage, microphones, Algorithmic/Convolution/Hybrid, sixteen original spaces, live same-mode IR switching and tails, save/recall.
9. CPU/RAM on light and loaded orchestral projects, safe quit/relaunch; preserve prior installation and project originals.

Do not merge until the product owner confirms cumulative acceptance. Record final SHA, CI and artifact links and outstanding limitations in Master Development.
