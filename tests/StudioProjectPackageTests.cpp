// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioProjectPackage.h"
#include <cstdlib>
#include <iostream>
namespace p = studio::project;
namespace fs = std::filesystem;
static void require (bool condition, const char* message)
{
    if (! condition) { std::cerr << message << '\n'; std::exit (1); }
}
int main()
{
    std::random_device random;
    const auto root = fs::temp_directory_path() / ("studio-package-test-" + std::to_string (random()));
    require (fs::create_directory (root), "reserve fixture");
    p::Staging cleanup { root };
    require (p::projectName ("G1 Test3.tracktionedit.studio") == "G1 Test3", "strip double project extension");
    require (p::projectName ("Composition.STUDIO.STUDIO") == "Composition", "strip repeated case-insensitive suffixes");
    require (p::projectName ("Cue 1.2") == "Cue 1.2", "preserve meaningful name dots");
    require (p::projectName ("Cue 1.2.tracktionedit") == "Cue 1.2", "legacy name conversion");
    require (p::projectName (".studio").empty(), "empty name rejected by caller");
    const auto target = root / "Composition.studio";
    auto writer = [] (const fs::path& path)
    {
        std::ofstream stream (path, std::ios::binary);
        stream << "<EDIT/>";
        stream.close();
        return static_cast<bool> (stream);
    };
    auto created = p::create (target, writer);
    require (static_cast<bool> (created), created.error.c_str());
    require (created.edit == p::editFile (target), "published edit path");
    require (static_cast<bool> (p::inspect (target)), "valid package");
    for (auto dir : p::directories) require (fs::is_directory (target / dir), "package directory");
    require (! p::create (target, writer), "existing package must not be overwritten");
    const auto nested = target / "Audio" / "Nested.studio";
    require (! p::create (nested, writer) && ! fs::exists (nested), "reject nested package");
    const auto alias = root / "redirected-parent";
    fs::create_directory_symlink (target / "Audio", alias);
    require (! p::create (alias / "Nested.studio", writer), "reject nested package via directory alias");
    const auto occupied = root / "Occupied.studio";
    fs::create_directory (occupied);
    require (! p::create (occupied, writer), "existing empty directory must not be overwritten");
    const auto racing = root / "Race.studio";
    require (! p::create (racing, [&] (const fs::path& edit)
    {
        fs::create_directory (racing);
        return writer (edit);
    }), "destination appearing during write must not be replaced");
    require (fs::is_empty (racing), "racing destination preserved");
    const auto partial = root / "Failed.studio";
    require (! p::create (partial, [] (const fs::path& path)
    {
        std::ofstream (path) << "partial";
        return false;
    }), "writer failure");
    require (! fs::exists (partial), "failed creation must not publish a package");
    for (const auto& entry : fs::directory_iterator (root))
        require (entry.path().filename().string().find (".studio-creating-") != 0, "staging cleanup");
    fs::rename (target, root / "Moved.studio");
    const auto moved = root / "Moved.studio";
    require (static_cast<bool> (p::inspect (moved)), "relative edit survives package rename");
    require (! p::inspect (root / "Absent.studio"), "missing package");
    require (! p::inspect (occupied), "incomplete package");
    std::ofstream (p::manifestFile (moved), std::ios::trunc)
        << "format=org.studioproject.project\nversion=2\nedit=Project/Session.tracktionedit\n";
    require (! p::inspect (moved), "unknown version rejected");
    std::ofstream (p::manifestFile (moved), std::ios::trunc) << p::manifestV1;
    fs::remove (p::editFile (moved));
    require (! p::inspect (moved), "missing edit rejected");
    const auto external = root / "external.tracktionedit";
    require (writer (external), "external fixture");
    fs::create_symlink (external, p::editFile (moved));
    require (! p::inspect (moved), "redirected edit rejected");
    require (p::nonemptyFile (external), "external source untouched");
    fs::remove (p::editFile (moved));
    require (writer (p::editFile (moved)), "restore fixture");
    fs::create_directory_symlink (moved, root / "Alias.studio");
    require (! p::inspect (root / "Alias.studio"), "redirected package rejected");
    const auto owned = moved / "Audio" / "take.wav";
    std::ofstream (owned, std::ios::binary) << "original recording";
    const auto copied = root / "Copy.studio";
    auto copy = p::create (copied, [&] (const fs::path& destination)
    {
        p::copyOwnedAssets (moved, destination.parent_path().parent_path());
        return writer (destination);
    });
    require (static_cast<bool> (copy), copy.error.c_str());
    require (fs::file_size (copied / "Audio" / "take.wav") == fs::file_size (owned), "copy recording");
    std::ofstream (copied / "Audio" / "take.wav", std::ios::trunc) << "changed copy";
    require (fs::file_size (owned) == 18, "independent media bytes");
    require (p::identicalFiles (p::editFile (moved), p::editFile (copied)), "identical edit snapshot");
    require (! p::identicalFiles (owned, copied / "Audio" / "take.wav"), "detect different copied bytes");
    require (! p::identicalFiles (owned, root / "missing.wav"), "missing file is not identical");
    fs::create_symlink (external, moved / "Audio" / "link.wav");
    const auto rejected = root / "Rejected.studio";
    require (! p::create (rejected, [&] (const fs::path& destination)
    {
        p::copyOwnedAssets (moved, destination.parent_path().parent_path());
        return writer (destination);
    }), "refuse linked asset");
    require (! fs::exists (rejected), "failed asset copy not published");
    const auto recovery = p::recoveryFile (copied);
    require (static_cast<bool> (p::writeSnapshot (copied, recovery, writer, true)), "initial recovery");
    require (! p::writeSnapshot (copied, recovery, [] (const fs::path& path)
    {
        std::ofstream (path) << "interrupted";
        return false;
    }, true), "failed recovery");
    require (fs::file_size (recovery) == 7, "previous recovery unchanged");
    for (int i = 0; i < 15; ++i)
    {
        const auto path = copied / "Backups" / ("Version-20261130-1200" + std::to_string (10 + i) + "-00000000000000000000000000000000.tracktionedit");
        require (static_cast<bool> (p::writeSnapshot (copied, path, writer, false)), "create version");
        require (! p::writeSnapshot (copied, path, writer, false), "never overwrite version");
    }
    const auto protectedAria = copied / "Backups" / "Session.pre-aria-restore.tracktionedit";
    require (writer (protectedAria), "ARIA fixture");
    const auto userFile = copied / "Backups" / "Version-personal.tracktionedit";
    require (writer (userFile), "user backup fixture");
    p::pruneVersions (copied);
    require (fs::exists (userFile), "retention excludes unrecognized filenames");
    require (p::versions (copied).size() == p::retainedVersions, "bounded version retention");
    p::pruneVersions (copied, 5);
    require (p::versions (copied).size() == 5, "configurable retention");
    require (fs::exists (recovery) && fs::exists (protectedAria), "retention excludes recovery and ARIA");
    std::cout << "Studio project package checks passed\n";
}
