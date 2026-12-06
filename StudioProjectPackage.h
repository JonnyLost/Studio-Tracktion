// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <system_error>
#include <utility>
#if defined(__APPLE__)
 #include <stdio.h>
#elif defined(__linux__)
 #include <fcntl.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace studio::project
{
namespace fs = std::filesystem;
inline constexpr std::string_view manifestV1 =
    "format=org.studioproject.project\nversion=1\nedit=Project/Session.tracktionedit\n";
inline constexpr std::array<const char*, 9> directories {
    "Project", "Audio", "Samples", "Instruments", "Acoustics",
    "Video", "Bounces", "Backups", "Metadata"
};
// Strip only known project suffixes, including legacy+native double
// extensions produced by earlier save dialogs. Preserve meaningful dots.
inline std::string projectName (std::string name)
{
    for (;;)
    {
        auto lower = name;
        for (auto& c : lower)
            if (c >= 'A' && c <= 'Z') c = static_cast<char> (c - 'A' + 'a');
        const auto suffix = lower.ends_with (".tracktionedit") ? std::string_view (".tracktionedit")
                          : lower.ends_with (".studio") ? std::string_view (".studio") : std::string_view {};
        if (suffix.empty()) return name;
        name.resize (name.size() - suffix.size());
    }
}
inline fs::path editFile (const fs::path& root) { return root / "Project" / "Session.tracktionedit"; }
inline fs::path manifestFile (const fs::path& root) { return root / "Metadata" / "manifest.txt"; }

struct Result
{
    fs::path edit;
    std::string error;
    explicit operator bool() const noexcept { return error.empty() && ! edit.empty(); }
};
inline Result fail (std::string error) { return { {}, std::move (error) }; }

inline bool ordinaryDirectory (const fs::path& path)
{
    std::error_code ec;
    return fs::is_directory (fs::symlink_status (path, ec)) && ! ec;
}
inline bool ordinaryFile (const fs::path& path)
{
    std::error_code ec;
    return fs::is_regular_file (fs::symlink_status (path, ec)) && ! ec;
}
inline bool nonemptyFile (const fs::path& path)
{
    std::error_code ec;
    return ordinaryFile (path) && fs::file_size (path, ec) > 0 && ! ec;
}
inline bool hasExtension (const fs::path& path)
{
    auto ext = path.extension().string();
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char> (c - 'A' + 'a');
    return ext == ".studio";
}

// Validate fixed paths without following package-internal symlinks.
// Not a security sandbox against concurrent hostile filesystem changes.
inline Result inspect (const fs::path& root)
{
    try
    {
        if (! root.is_absolute() || ! hasExtension (root) || ! ordinaryDirectory (root))
            return fail ("Choose an existing Studio project package.");
        for (auto dir : directories)
            if (! ordinaryDirectory (root / dir))
                return fail ("Studio project is incomplete or has redirected internal directories: " + std::string (dir));
        const auto manifest = manifestFile (root);
        if (! ordinaryFile (manifest))
            return fail ("Studio project manifest is missing or is not a regular file.");
        std::error_code ec;
        const auto size = fs::file_size (manifest, ec);
        if (ec || size != manifestV1.size())
            return fail ("Unknown, unsupported or damaged Studio project manifest.");
        std::ifstream input (manifest, std::ios::binary);
        std::string bytes (manifestV1.size(), '\0');
        if (! input.read (bytes.data(), static_cast<std::streamsize> (bytes.size()))
            || input.peek() != std::char_traits<char>::eof() || bytes != manifestV1)
            return fail ("Unknown, unsupported or damaged Studio project manifest.");
        const auto edit = editFile (root);
        if (! nonemptyFile (edit))
            return fail ("Studio project edit is missing, empty or redirected.");
        return { edit, {} };
    }
    catch (const std::exception& e) { return fail (e.what()); }
}

// Standard filesystem::rename can replace an empty directory. Never use
// it as fallback when exclusive publication is unavailable.
inline std::error_code publishExclusive (const fs::path& from, const fs::path& to)
{
#if defined(__APPLE__)
    if (::renamex_np (from.c_str(), to.c_str(), RENAME_EXCL) == 0) return {};
    return { errno, std::generic_category() };
#elif defined(__linux__) && defined(SYS_renameat2)
    constexpr unsigned noReplace = 1; // Linux RENAME_NOREPLACE
    if (::syscall (SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), noReplace) == 0) return {};
    return { errno, std::generic_category() };
#else
    (void) from; (void) to;
    return std::make_error_code (std::errc::operation_not_supported);
#endif
}
struct Staging
{
    fs::path root;
    ~Staging()
    {
        if (! root.empty())
        {
            std::error_code ignored;
            fs::remove_all (root, ignored);
        }
    }
};

// Writer must finish a standalone edit snapshot, not modify a live Edit,
// copy libraries or embed staging-path media references. Off audio thread.
// Atomic name publication is not power-loss durability (no fsync yet).
inline Result create (const fs::path& target, const std::function<bool(const fs::path&)>& writer)
{
    try
    {
        if (! target.is_absolute() || ! hasExtension (target) || ! writer
            || ! fs::is_directory (target.parent_path()))
            return fail ("Choose a new .studio package in an existing folder.");
        // Resolve existing parent aliases, including a symlink into a
        // package. Never stage a new project inside an existing project.
        for (auto parent = fs::canonical (target.parent_path()); ; parent = parent.parent_path())
        {
            if (hasExtension (parent))
                return fail ("A Studio package cannot contain another project.");
            if (parent == parent.parent_path()) break;
        }
        std::error_code ec;
        auto existing = fs::symlink_status (target, ec);
        if (existing.type() != fs::file_type::not_found)
            return fail ("Destination already exists or cannot be inspected.");
        Staging staged;
        std::random_device random;
        for (int attempt = 0; attempt < 16; ++attempt)
        {
            const auto candidate = target.parent_path() /
                (".studio-creating-" + std::to_string (random()) + "-" + std::to_string (random()) + ".studio");
            ec.clear();
            if (fs::create_directory (candidate, ec))
            {
                staged.root = candidate;
                break;
            }
            if (ec && ec != std::errc::file_exists)
                return fail ("Cannot create project staging folder: " + ec.message());
        }
        if (staged.root.empty()) return fail ("Cannot reserve a unique project staging folder.");
        for (const auto* dir : directories)
        {
            ec.clear();
            if (! fs::create_directory (staged.root / dir, ec))
                return fail ("Cannot create project folder: " + std::string (dir) + " " + ec.message());
        }
        if (! writer (editFile (staged.root)) || ! nonemptyFile (editFile (staged.root)))
            return fail ("Project edit could not be written.");
        std::ofstream output (manifestFile (staged.root), std::ios::binary | std::ios::trunc);
        output.write (manifestV1.data(), static_cast<std::streamsize> (manifestV1.size()));
        output.close();
        if (! output) return fail ("Project manifest could not be written.");
        if (auto checked = inspect (staged.root); ! checked) return checked;
        if (auto error = publishExclusive (staged.root, target))
            return fail ("Project could not be published without overwriting: " + error.message());
        staged.root.clear();
        return { editFile (target), {} };
    }
    catch (const std::exception& e) { return fail (e.what()); }
}
// A project copy must own its bytes. Never use hard links for editable media.
inline void copyMediaFile (const fs::path& from, const fs::path& to)
{
    if (! ordinaryFile (from)) throw std::runtime_error ("Missing or redirected media: " + from.string());
    const auto size = fs::file_size (from);
    const auto stamp = fs::last_write_time (from);
    fs::create_directories (to.parent_path());
    if (fs::space (to.parent_path()).available < size)
        throw std::runtime_error ("Insufficient space for " + from.filename().string());
    if (! fs::copy_file (from, to, fs::copy_options::none))
        throw std::runtime_error ("Could not copy media: " + from.string());
    if (fs::file_size (to) != size || fs::file_size (from) != size || fs::last_write_time (from) != stamp)
        throw std::runtime_error ("Media changed during copy: " + from.string());
}

// Fixed package asset directories, excluding the original's save/recovery
// history. Reject nested links rather than copying arbitrary external trees.
inline void copyOwnedAssets (const fs::path& from, const fs::path& staged)
{
    if (auto checked = inspect (from); ! checked) throw std::runtime_error (checked.error);
    for (const auto* name : directories)
    {
        const std::string_view category (name);
        if (category == "Project" || category == "Backups") continue;
        const auto folder = from / name;
        for (const auto& entry : fs::recursive_directory_iterator (folder))
        {
            const auto path = entry.path();
            if (path == manifestFile (from)) continue;
            const auto target = staged / name / path.lexically_relative (folder);
            if (ordinaryDirectory (path)) fs::create_directories (target);
            else if (ordinaryFile (path)) copyMediaFile (path, target);
            else throw std::runtime_error ("Unsupported package asset: " + path.string());
        }
    }
}

// Immutable version files only; never prune the ARIA backup or user media.
// A failed write leaves the previous recovery snapshot intact. Atomic rename
// protects against interruption before publication, not loss of disk power.
inline constexpr std::size_t retainedVersions = 10;
inline fs::path recoveryFile (const fs::path& root) { return root / "Backups" / "Recovery.tracktionedit"; }
inline bool isVersion (const fs::path& path)
{
    const auto name = path.filename().string();
    // Only Studio-generated timestamp + UUID names participate in retention.
    constexpr std::string_view prefix = "Version-", suffix = ".tracktionedit";
    if (! name.starts_with (prefix) || ! name.ends_with (suffix)
        || name.size() != prefix.size() + 15 + 1 + 32 + suffix.size()) return false;
    for (std::size_t i = 8; i < 23; ++i)
        if (i == 16 ? name[i] != '-' : (name[i] < '0' || name[i] > '9')) return false;
    if (name[23] != '-') return false;
    for (std::size_t i = 24; i < 56; ++i)
        if (! ((name[i] >= '0' && name[i] <= '9') || (name[i] >= 'a' && name[i] <= 'f'))) return false;
    return true;
}
inline std::vector<fs::path> versions (const fs::path& root)
{
    std::vector<fs::path> files;
    if (! ordinaryDirectory (root / "Backups")) return files;
    for (const auto& entry : fs::directory_iterator (root / "Backups"))
        if (isVersion (entry.path()) && ordinaryFile (entry.path())) files.push_back (entry.path());
    std::sort (files.begin(), files.end(), std::greater<fs::path>());
    return files;
}
// Avoid consuming history slots for identical saved states. Stream comparison
// is bounded-memory and fails closed on read errors.
inline bool identicalFiles (const fs::path& a, const fs::path& b)
{
    if (! ordinaryFile (a) || ! ordinaryFile (b)) return false;
    std::error_code ec;
    const auto size = fs::file_size (a, ec);
    if (ec) return false;
    const auto otherSize = fs::file_size (b, ec);
    if (ec || size != otherSize) return false;
    std::ifstream left (a, std::ios::binary), right (b, std::ios::binary);
    if (! left || ! right) return false;
    std::array<char, 16384> x {}, y {};
    std::uintmax_t compared = 0;
    while (compared < size)
    {
        const auto count = static_cast<std::streamsize> (std::min<std::uintmax_t> (x.size(), size - compared));
        if (! left.read (x.data(), count) || ! right.read (y.data(), count)
            || ! std::equal (x.begin(), x.begin() + count, y.begin())) return false;
        compared += static_cast<std::uintmax_t> (count);
    }
    return left.peek() == std::char_traits<char>::eof() && right.peek() == std::char_traits<char>::eof()
        && ! left.bad() && ! right.bad();
}

inline void pruneVersions (const fs::path& root, std::size_t keep = retainedVersions)
{
    auto files = versions (root);
    for (std::size_t i = std::max (std::size_t (1), keep); i < files.size(); ++i)
    {
        std::error_code ignored;
        fs::remove (files[i], ignored);
    }
}
inline Result writeSnapshot (const fs::path& root, const fs::path& target,
                             const std::function<bool(const fs::path&)>& writer, bool replace)
{
    try
    {
        if (auto checked = inspect (root); ! checked) return checked;
        if (target.parent_path() != root / "Backups"
            || (replace ? target != recoveryFile (root) : ! isVersion (target)))
            return fail ("Invalid backup destination.");
        if (! writer) return fail ("No backup writer.");
        Staging staging;
        std::random_device random;
        for (int i = 0; i < 16; ++i)
        {
            auto candidate = root / "Backups" / (".snapshot-" + std::to_string (random()));
            if (fs::create_directory (candidate)) { staging.root = candidate; break; }
        }
        if (staging.root.empty()) return fail ("Could not reserve backup staging directory.");
        auto temporary = staging.root / "state.tracktionedit";
        if (! writer (temporary) || ! nonemptyFile (temporary)) return fail ("Backup write failed.");
        if (replace)
        {
            std::error_code ec;
            const auto status = fs::symlink_status (target, ec);
            if (status.type() != fs::file_type::not_found && ! ordinaryFile (target))
                return fail ("Recovery destination is redirected or invalid.");
            fs::rename (temporary, target); // POSIX atomic replacement, same filesystem.
        }
        else if (auto error = publishExclusive (temporary, target))
            return fail ("Backup could not be published: " + error.message());
        return { target, {} };
    }
    catch (const std::exception& e) { return fail (e.what()); }
}
} // namespace studio::project
