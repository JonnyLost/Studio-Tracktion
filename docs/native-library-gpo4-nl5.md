# NL5 — GPO4 Standard portable library

NL5 starts from the accepted NL4.3 structural translation. It assembles the local Standard review presets and recovered WAVs without running a new translation. The GPO4 profile expects 27 banks, 295 programs, 25,568 regions and 3,282 verified recording paths.

## Assemble and register

1. Keep the existing NL4.3 review folder, recovered WAVs and actual NL1.2 conversion JSON available. In **Import Instruments**, choose **Assemble GPO4 Library**. Select the review folder containing Translation Report.xml, the recovered WAV folder, the conversion JSON and a separate existing installation parent. An external SSD works as an installation parent.
2. Studio checks the report, conversion JSON, preset and recording checksums, program identities, dependency records and region counts. It copies one WAV per unique verified file hash and keeps each source path in the manifest. The output appears as **GPO4 Standard** after staged validation and preset reopen. The completion view reports elapsed time, actual pool bytes and savings. Library.xml records stable identities, source provenance, original and installed pool bytes, and musical review status.
3. Open **Sample Library Manager → Manage library → Add folder** and choose the complete **GPO4 Standard** folder. Register only after verification completes. The **Native Studio** browser uses the manifest names, families and hierarchy with Studio's existing icons and favorites.
4. Verify that 295 entries are available. Load representative instruments and inspect keyswitches, controller response, releases, Stage hints and split round robin in Cello 2. Save a project with several selected instruments and reopen it.
5. Quit Studio and move the whole library folder, including Library.xml and Samples, to another volume. Leave the original registered folder offline, open Studio and add the new root. The manager associates it with the same stable program identities. Reopen the project and check playback with the review, recovery and original installation folders unavailable.
6. Back up the complete folder. Use **Rescan** to verify each registered package. For damaged files, restore their exact copies from a verified backup, or assemble into a new parent from the original verified input set. Add the restored folder after the old root is offline or removed. **Remove folder** removes the registration and keeps the package on disk.

## Boundaries

The package stores whole verified WAV bytes. Deduplication uses SHA-256 of the complete recovered WAV file so headers and any embedded metadata are preserved. Different WAV containers with identical decoded PCM remain distinct. Source definition dependencies and accepted repair details are retained as report provenance. Assembly does not need the original SFZ files to play or inspect the package.

Existing Studio Sampler playback, modulation, streaming, editor controls and articulation mapping continue to handle the presets. The relocated project resolver uses the registered instrument identity and content-addressed sample filename when an original sample path is offline. It preserves project mapping edits on load. Verification and backup restoration are explicit operations. Review folders must be assembled before registration, and an available second copy of the same package is rejected.

Real assembly duration, storage and savings come from the owner run. Structural checks and CI cannot certify ARIA musical fidelity. NL6 should compare representative dynamics, controller curves, articulation transitions, releases, voice allocation and dense-session playback on the target Intel Mac.
