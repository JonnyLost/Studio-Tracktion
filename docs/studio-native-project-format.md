# C9P1 — Native Studio project package foundation

Baseline: afffc641fdae4c06bf0b4fbbdcaa369684bc2b58. C9P1 established the package format; C9P2 connects the live Studio save/open workflow (see below). Native Finder registration remains future work.

## Existing behavior

Studio.cpp save() calls Tracktion EditFileOperations::save. At pinned Tracktion c6293127cdc0a8488aea2ae0907f4709ee89c228, save writes a sibling .tmp_<edit-name> and moves it over the edit. Studio also creates a separate <name>.pre-aria-restore.tracktionedit before opening a project with ARIA. Both are safety mechanisms. Imported audio references its source; recording targets and path resolution must be audited before moving media. Save As does not establish media independence. Preserve ARIA verification and recording finalization.

## Version 1

A .studio directory contains Project, Audio, Samples, Instruments, Acoustics, Video, Bounces, Backups, Metadata. Metadata/manifest.txt is an exact bounded UTF-8/ASCII manifest with LF endings:

    format=org.studioproject.project
    version=1
    edit=Project/Session.tracktionedit

The edit preserves the existing engine serialization and Studio state. Fixed relative edit path does not imply relative media references. Unknown versions and damaged manifests fail closed. Creation stages a sibling directory, validates it, publishes with exclusive rename on macOS/Linux, and never replaces an existing destination. Filesystems without exclusive rename fail closed. The writer accepts a standalone edit snapshot, not a live Edit. Atomic name publication is not power-loss durability; no fsync yet. A crash may leave a hidden staging folder; recovery remains future work. Do not copy external libraries or large audio/video on routine saves.

## Implementation phases

1. C9P1: package layout, versioned manifest, validation, staged creation and tests (this commit).
2. C9P2: recording/media resolver audit, real new/open/save integration, legacy open, ARIA and actual project round trips.
3. C9P3: independent Save As, legacy conversion, optional media consolidation and missing media. Never migrate in place.
4. C9P4: exported UTI (proposed org.studioproject.project), macOS package document declaration, icon and queued document open events, duplicate prevention and welcome behavior. JUCE PLIST_TO_MERGE is available at the pinned revision. Check extension conflicts on the actual Mac; a reverse-DNS identifier does not prevent extension collisions. Retain app bundle ID.
5. C9P5: dirty tracking, close confirmation, autosave, retention, recovery UI, space checks and interruption testing; consider recovery outside package.
6. C9P6: recent projects, templates, media tools, menu integration, performance, external drives and full user acceptance (all 22 package and original 13 tests).

Do not silently delete media; protect alternate takes, backups and other projects.

## Tests

StudioProjectPackageTests exercises synthetic EDIT payloads only: creation, validation, relocation, no-clobber publication, failed write cleanup, unsupported version, missing edit and symlinks. No actual audio, Finder, migration or recovery results are claimed. Run:

    c++ -std=c++20 -Wall -Wextra -pedantic -I. tests/StudioProjectPackageTests.cpp -o /tmp/studio-package-tests
    /tmp/studio-package-tests

Full CTest includes the new test on Intel macOS and Linux. Do not install this phase expecting a user-visible change. Existing Studio app behavior remains unchanged. Subsequent phases must validate the package through the actual application and hardware before promotion.

## Additional welcome screen requirement (C9PW)

The welcome redesign is part of this branch, not a competing feature. It uses the six existing EnvironmentTemplates plans, engraved instrument artwork, independent background settings, five original cinematic scenes, a short two-image crossfade, a 3-item recent-project view and a normal-launch window sized to 88% of available display (restored on leaving the welcome screen). Existing legacy save/load paths update recents; open-recent goes through the existing protected save/load path. Original environment preference keys remain unchanged. Missing recent files are omitted, not deleted. The template cards are factory plans, not new presets or full project documents. User-created templates and custom thumbnails must use the real native project template/media lifecycle in C9P3/P6; Finder bypass remains C9P4. No fake template entries, no new artwork files, no package functionality implied. Verify screenshots at standard/largest scale, six selectable cards, background independence, settings, rotation, recent projects, and size restore on Intel macOS. Crossfade holds only the outgoing and incoming artwork and stops the high-rate timer when complete.

The existing interface review now exercises all six real card callbacks without creating projects and asserts that choosing a template does not change the selected background. The legacy recent-project list is limited to three visible existing paths; native package recents and macOS system Recent Items remain to be wired with the document lifecycle.

## C9P2 — Native project lifecycle

New Project now stages a real factory-template edit and publishes a .studio package before installing the edit. Open accepts .studio directories and legacy .tracktionedit files. The user-facing document path is separate from the internal edit path; titles, recents and export dialog defaults use document identity. Save uses Tracktion's existing serialization inside Project and retains recording finalization and ARIA gating. Native saves reject invalid/missing package paths and use the strict Tracktion failure callback. ARIA backup lives under Backups. The pinned EngineBehaviour recording-file hook directs new takes to Audio with unique names. The engine's source resolver supports edit-relative media; newly imported external audio is explicitly absolute. Existing external instrument/video assets are not copied. Tests exercise real template creation, repeat save, MIDI and generated WAV clip persistence, recording destination selection, legacy open, package relocation and invalid-package rejection. Synthetic audio does not constitute microphone recording verification.

Native Save As is intentionally blocked until C9P3 provides independent media ownership and safe conversion; legacy Save As remains unchanged. Finder registration is not included: select the .studio directory using Open Project until C9P4. Full recovery, media consolidation, disconnect races, custom templates, general plugin portability, save confirmation and performance measurements are still pending. Native path checking occurs before save and recording; it is not a filesystem lock or a guarantee against a drive disappearing during an operation. No automatic media deletion. Retain the package and external references on all errors.

Direct opening of the internal Session.tracktionedit is rejected; users select the package root. This prevents legacy operations accidentally treating a package's private edit as a standalone project.

## C9P3 — Save As and legacy migration (first implementation)

Save As now creates a new .studio document from a flushed detached ValueTree snapshot, never calls engine Save As on the original and never overwrites an existing destination. Legacy conversion collects referenced arrangement audio (including TAKE source nodes), leaving the original .tracktionedit and WAV files untouched. Native copies duplicate owned asset directories independently (not hard links) and offer an explicit option to collect external arrangement audio. Relative clip paths are rebased against the final internal edit; external references are resolved to absolute paths. Missing arrangement audio, missing/relative film picture, nested edit clips, redirected package assets and recognizable unsupported references back to the original package cause a clear error and no published copy. Original backups are retained in the original, not copied as active history. Project-specific metadata assets other than the manifest are copied. Disk space is checked per copied file and source size/time changes during copy are rejected.

Scope: normal audio clips and take nodes, not every opaque hosted plugin state or sample format. External sampler, synth, SoundFont, ARIA, video and other library data are retained as serialized references, not collected. The copy rejects recognizable absolute references to original-package assets outside the supported audio paths; arbitrary encoded or relative third-party references cannot be proven portable. Native sample/video consolidation and a general missing-media relink interface remain open. Copy runs after transport stop on the message thread; very large copies can temporarily block the UI. Worker-thread progress/cancel and broader portability auditing are required before claiming complete P7. No deletion or cleanup of source media. Physical ARIA restore, Save As and migration acceptance remain required.

The real lifecycle integration test additionally checks independent Save As, relative copied audio resolution, no-overwrite, missing-source rejection and legacy conversion without rewriting the original file. Paths are calculated from the final Project directory, never from a nonexistent edit filename or staging folder.

## C9P4 — macOS document integration

The approved application icon and bundle identifier org.studioproject.tracktion remain unchanged. The separate StudioDocument.icns is a cream score page with a red waveform and graphite edging. The exported UTI org.studioproject.project conforms to com.apple.package, with the .studio extension, Editor role, Owner rank and LSTypeIsPackage. Legacy Tracktion edits are declared Alternate, not claimed as Studio-owned. JUCE PLIST_TO_MERGE adds these declarations, and bundle verification checks them and the dedicated resource. The pinned JUCE macOS delegate already forwards openFile/openFiles through anotherInstanceStarted; no delegate replacement or private swizzling is needed.

Startup open requests are queued before the window exists. The normal window starts without the welcome overlay, with a 500 ms deferred welcome for ordinary launch; a requested document suppresses it and successful opening dismisses it. The same queue handles subsequent Finder open, Open With, Dock icon drops (through Launch Services), main-view drops and welcome recents. A single-edit app retains only the first outstanding request; later requests report that they must be retried, and a duplicate current/pending path is ignored. Opening waits for recording/finalization, existing busy operations, film render and modal dialogs. The target is validated before saving the current edit; save failure cancels opening. Existing ARIA review gating is preserved, and legacy save failures now also use the strict callback rather than the carry-on dialog. Accepted GUI opens register macOS system Recent Items via NSDocumentController. No forced Launch Services default-handler mutation. Check Finder registration, extension conflicts, alias paths, startup timing, system recent items, cold/warm opening and drag/drop on the actual installed Intel Mac; these are not verified by portable tests. The 500 ms launch grace period is a best-effort way to avoid a welcome flash with late OS delivery. The icon is new and requires visual approval. No current claim of full crash recovery or safe multi-document editing.

The native lifecycle regression now includes quoted paths containing spaces, duplicate argument filtering, non-document argument rejection, queued opening while busy, preservation of the first pending request, welcome dismissal after direct open, and no reload of an already active document. This exercises the JUCE request path, not Launch Services itself. An asynchronous completion also checks the project generation and recording/busy state before switching documents.

## C9P5 — Recovery and versioned backups (initial implementation)

Native projects keep the last deliberate Save as Project/Session.tracktionedit. A five-minute recovery attempt interval writes a separate Backups/Recovery.tracktionedit only for dirty edits when transport is stopped, recording has finalized, no modal/busy/render/performance write/save inhibitor is active, and ARIA verification is complete. File > Create Recovery Snapshot explicitly requests the same operation. Save protects the preceding edit in an immutable Version-<timestamp>-<UUID>.tracktionedit before changing the primary file, failing closed if it cannot make that version. Successful saves clear the recovery snapshot and retain the ten newest managed versions, never the ARIA backup or media. Snapshot staging and same-volume rename avoid replacing the prior recovery when writing fails. No sample/audio duplication for version history. File > Project Backups lists recoverable snapshots; confirmation restores into memory using the original editFileRetriever, marking the restored edit dirty. Restore protects unsaved current state in a separate version first. Opening a native project with newer recovery offers a recovery prompt; keeping the saved state does not immediately delete the snapshot. Normal New/Open/Finder/Quit transitions offer Save / Don't Save / Cancel for dirty edits, retain the existing ARIA quit protection, and refuse active recording/rendering. The dirty flag uses Tracktion hasChangedSinceSaved; title shows an asterisk. Apparently clean edits still follow the previous protected save path because opaque hosted state may not signal dirty reliably.

Scope limitations: snapshots are edit metadata only, not historical copies of audio/sample content. Recovery skips continuous playback, blocked ARIA states, legacy documents and unavailable storage. Restore into memory requires a valid current package; primary-edit corruption, orphaned recordings, OS-level autosave, alternate recovery storage and power-loss fsync are future work. Recovery XML serialization and file writes are on the message thread while stopped; no audio callback filesystem work. No claim of comprehensive dirty tracking for arbitrary plugin UIs. Time-based retention defaults (five minutes/ten versions) are chosen for the first implementation; configurable preferences and fuller close/revert/media UI in C9P6. Automatic recovery and backup UI need Intel Mac acceptance and fault injection. Portable tests cover failed snapshot writes, exclusive versions and retention, with ARIA exclusion.
