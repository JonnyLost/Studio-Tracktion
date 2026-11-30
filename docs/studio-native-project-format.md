# C9P1 — Native Studio project package foundation

First isolated implementation phase, not an end-user-ready format. Baseline: afffc641fdae4c06bf0b4fbbdcaa369684bc2b58. No changes to live Studio save/open or application association.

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
