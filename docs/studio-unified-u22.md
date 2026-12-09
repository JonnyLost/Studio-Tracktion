# U2.2 — C10.1 adaptive interface integration candidate

December 9, 2026. Department 01 handoff authorizes inclusion of accepted C10.1 in the next Unified candidate.

## Pinned sources
- U2.1 historical baseline: eca648fe92942333d35a11c1def1c50cef369d1f
- C10.1 accepted source: 645b0a31e1de03b8ec2a02f7bf7147c897da26a5
- C10.1 Intel Release workflow: 48100953815 (success); Linux rerun 48100953629 (in progress when checked).

C10.1 is a direct descendant of U2.1, three commits ahead with no divergence. Candidate retains its exact application source and tests. Only CI branch selection, Release packaging name and this handoff are changed. Preserve original U2.1 and permanent Unified refs.

## Scope
Automatic workspace profiles, manual scales 50/75/100/110/125/150/175%, independent text sizing, adaptive transport, shared panel allocation, resizable keyboard, persisted preferred dimensions, expanded tests. Includes all existing U2.1 functionality (NL5, G1.12, Obsidian Z2.2, C3.2, Desk, project management and composition/scoring). Product owner accepted physical interface review, not cumulative hardware acceptance.

## Deferred
Track header width adjustment, miniature control readability, per-display preference storage, additional editor optimization. NL7.3.8 and FX1 remain separate candidates pending confirmed final owner acceptance/authorization. No notation production dependency or vendor sample assets bundled.

## Release gate
Run full Intel macOS Release, Linux regression and convolution core checks on exact candidate SHA. Package Studio-Unified-U2.2-Intel with checksum and existing Intel bundle checks. Confirm artifact availability before claiming downloadable release. Physical combined review: 720p/1366x768/1080p, Auto and 50/75/100% scales, largest text, simultaneous panels and keyboard, preference recall, save/reopen NL5 project, ARIA/Obsidian, Stage and C3.2, MIDI/audio and film scoring. No promotion into permanent Unified before cumulative verification and owner authorization.
