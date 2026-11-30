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
    std::cout << "Studio project package checks passed\n";
}
