# Studio Unified — Composer's Desk + Garritan G1.7

Integration candidate, not a replacement for the accepted Unified branch.

* Shared accepted baseline: afffc641fdae4c06bf0b4fbbdcaa369684bc2b58
* Composer's Desk / Listening Room / Journal / full screen / native project lifecycle baseline: 00f55706e19af6d0cb210fc931bd6d262af117c9
* Garritan G1.7 baseline: d223b7a8240e32c77ffb191d6c34e99a7b4a0aad

The Desk branch is the parent; all G1.7 changed files are brought over verbatim except the three common build files. CMake retains both native project and Garritan audio tests and JUCE cryptography; workflows retain both branch triggers, document bundle verification, project test build target, Garritan test target, and named Intel Release artifact Studio-Unified-Desk-G17-Intel-app. No original commercial library content committed. No changes to existing branch refs.

## Acceptance

Both source versions passed their own CI. Owner confirmed G1.7 Steinway analysis, 134 recordings, 335 mapped regions, no omissions, native playback via on-screen keys and save/quit/reopen. Owner's light-load inspector: 140.5 MB sampler memory, 288.2 MB Studio footprint, 1% sampled peak audio callback, all 134 streamed. These are light-load observations, not a sustained-polyphony benchmark. Remaining velocity, sustain and polyphonic load tests are pending. ARIA-specific modulation, EQ and envelope curves remain approximations/unsupported, and PCM is audition-supported rather than independently verified.

Combined acceptance: new project from Desk, full-screen startup, Desk/Journal dock navigation without closing project, Listening Room, native package lifecycle and Finder opening, load existing recovered Steinway preset (do not reconvert unnecessarily), on-screen playback, save/quit/reopen, keyboard dynamics and pedal when available, and light/loaded resource inspection. Existing accepted Unified regression scenarios should continue to pass. Do not merge into the accepted branch without owner authorization.
