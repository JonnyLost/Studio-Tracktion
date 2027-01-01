# Studio Unified U2.9 — EXS17 acceptance and integration

U2.9 is a forward-only integration candidate of the accepted EXS17 commit
`6750ca2f28a2e484e98bb2bee9b78574cfeb71d9`. Git ancestry checked:

- Unified U2.8: `a48cdbb33700bcfef23bf4113f8ba9ae7b4178b7` (ancestor, 51 commits behind EXS17).
- Garritan Unified GU1: `ab14768a5035dabd738933986b5ce5388f1df08e` (ancestor, 20 commits behind EXS17).

No source-level merge or cherry-pick is necessary. The new integration branch
inherits U2.8, GU1 (all eight Garritan library profiles), and EXS1–17 in the
same accepted code tree. Only CI registration and this handoff are added.
Prior branches remain intact. No unrelated departmental branches are merged.

## Acceptance evidence

EXS17 Intel build 53082233750 and Linux build 53082233748 completed
successfully. On the user's Intel Mac, the two final reports show:

| Local library | Installed | Reused | Blocked | Unprocessed | Playable zones |
| --- | ---: | ---: | ---: | ---: | ---: |
| Logic Pro | 11 | 534 | 0 | 0 | 115203 |
| GarageBand | 0 | 50 | 0 | 0 | 21360 |
| Total | 11 | 584 | 0 | 0 | 136563 |

The Yamaha Grand Piano installed with 688 streamed zones and no unavailable or
omitted zones. All 17 audited drum source corrections were applied. The user
confirmed the requested representative playback checks were good and explicitly
authorized integration. This is not an assertion of identical acoustic fidelity
for every patch; see the documented EXS synthesis/Flex/DSP approximations.

## Local content and verification

The application ZIP includes no commercial recordings, proprietary user
instruments, personal projects or converted libraries. Previously registered
libraries are reused by source; original recordings remain referenced read-only
and must remain accessible on the user's own Mac. Existing user content is not
reconverted solely to test the new application.

Full Intel Release and Linux regression builds are required for U2.9, together
with the existing GU1 convolution, FX1, NL7.3.4 sampler benchmark and sample
converter workflow eligibility. On the Mac open a copy of a project, confirm
the eight previously registered Garritan source filters, locate and play
representative native instruments, confirm the EXS sources and Yamaha playback,
and verify startup/session saving with the new build.
