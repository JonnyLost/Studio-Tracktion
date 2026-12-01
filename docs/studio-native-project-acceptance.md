# C9V — Native Studio project acceptance

Target: Intel macOS 14+, pinned Tracktion/JUCE, feature/studio-native-project-format. Do not replace the accepted installation. Use new disposable projects and copies of legacy sessions, not irreplaceable originals. Check the exact tested commit and CI report before launching. Keep a separate backup of recordings and projects. Record pass/fail, observations and commit for each test.

## Build gate

- Linux Composer tests, Intel seating and full macOS build/test: all green for the same candidate SHA.
- Verify bundle identifier, x86_64, macOS 14 deployment, signature, exported document UTI, package flag and icon resource.
- Check interface screenshots at normal and largest scale; test Welcome sizing and actual Finder registration.
- Never merge from this department; report results to master integration.

## Native project acceptance (22 checks)

1. Create a new .studio project from Empty Studio and a factory template.
2. Finder shows the package as one document with Studio's document icon (check extension conflicts, Open With).
3. Record MIDI and audio using physical inputs; inspect playback.
4. Save three times; no extra user-facing documents appear.
5. Close/reopen project with the File menu and Command-W.
6. Verify MIDI notes, timing, audio recordings and playback after reopen.
7. Quit Studio; double-click the package; verify cold open and welcome bypass.
8. With Studio running, double-click another package; test duplicate and queued requests, cancel and drag/drop.
9. Verify ARIA/Garritan restore; confirm patch and sound before saving, never bypass verification.
10. Verify native sampler, SoundFont and synth state, sample resolution and playback.
11. Verify Obsidian and Ostinato patterns, modulation and playback.
12. Verify Stage seating, Rooms, virtual microphones and room-return audio.
13. Verify film scoring picture path, synchronization, hits and tempo map.
14. Save As to new native project; verify original XML/media unchanged, independent owned audio, and no overwrites.
15. Test automatic and manual recovery, retained versions, restore into memory, explicit save, Save/Don't Save/Cancel, Revert. Declined recovery must remain protected.
16. Open a copied legacy session; convert it; verify original files unchanged and all referenced arrangement audio plays.
17. Create portable audio copy; disconnect original external arrangement media after making safe backups; verify copy plays. External sample libraries/video are not yet collected.
18. Move a test source audio file; detect/relink it, undo, save and reopen. Check missing non-arrangement media separately (not fully supported).
19. Simulate interrupted snapshot/write using disposable project fixtures and failed writer tests; ensure prior saved file is intact. Do not unplug real storage during writing.
20. Measure CPU/RAM, load/save latency, snapshot size, storage growth and audible dropouts with representative small and large projects; external disk disconnected only after safe close.
21. Save a user template, add PNG/JPEG artwork, select My Templates, create new composition, verify template unchanged, factory cards and rotating backgrounds still work.
22. Repeat the previously accepted 13 unified Studio checks on the exact candidate; use the original master acceptance checklist rather than inventing replacement results.

## Known gates not closed by initial implementation

Full sample/video consolidation, historical media versions, preview-based non-destructive cleanup, outside-package recovery, recovery when primary session is corrupt, asynchronous copy/scan progress, general third-party plugin portability, storage interruption/power-loss durability, and actual Finder/ARIA/hardware performance testing. No claim of final acceptance until verified. The current package system is an experimental feature branch.

## Physical MacBook acceptance — initial C9V build

User reported successful tests on the prebuilt Intel application for commit `a6fd36155b7df285a39fb7475b04a2446c8c0c60`: create/save/close/reopen native projects, Finder double-click, direct document open bypassing Welcome, and arrangement-change persistence. Screenshot shows the Welcome screen launched and test4.studio presented as a single Finder document with a document preview. Specific MIDI versus audio recording coverage, hot-open/queue behavior, external media, recovery, custom templates and remaining checks are not yet individually confirmed. User requested a smaller one-row template shelf; follow-up is an isolated Welcome layout refinement on the same feature branch. It does not change the approved document workflow. Re-run cumulative CI and Welcome layout review before distributing the refinement.
