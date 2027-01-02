// SPDX-License-Identifier: GPL-3.0-or-later
#include "AlchemyLibrary.h"
#include <filesystem>
#include <array>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace studio::alchemy
{
using namespace juce;
namespace fs = std::filesystem;
namespace
{
constexpr auto maxIndex = 32 * 1024 * 1024;
constexpr auto maxFiles = 100000;
fs::path pathOf(const File& f) { return f.getFullPathName().toStdString(); }

File canonical(const File& f)
{
    if (f == File() || f.isSymbolicLink()) return {};
    std::error_code ec;
    const auto path = fs::weakly_canonical(pathOf(f), ec);
    return ec || !path.is_absolute() ? File() : File(String::fromUTF8(path.c_str()));
}

bool regular(const File& f)
{
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(pathOf(f),ec));
}

bool safeChild(const File& root, const File& child)
{
    if (!child.isAChildOf(root) || canonical(root) != root) return false;
    for (auto f = child; f != root; f = f.getParentDirectory())
        if (f.isSymbolicLink() || f == f.getParentDirectory()) return false;
    return true;
}

bool transfer(const File& source, const File& dest, int64 bytes, bool compare, Progress& progress)
{
    FileInputStream input(source);
    if (!input.openedOk() || input.getTotalLength() != bytes) return false;
    std::unique_ptr<FileInputStream> other;
    const auto closeFile=[](std::FILE* f){ std::fclose(f); };
    std::unique_ptr<std::FILE, decltype(closeFile)> output(nullptr,closeFile);
    if (compare)
    {
        if (!regular(dest) || dest.getSize() != bytes) return false;
        other = std::make_unique<FileInputStream>(dest);
        if (!other->openedOk()) return false;
    }
    else
    {
        // A single exclusive creation. Never truncate or replace a raced-in file.
        const int fd=::open(dest.getFullPathName().toRawUTF8(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
        if (fd < 0) return false;
        output.reset(::fdopen(fd, "wb"));
        if (!output) { ::close(fd); dest.deleteFile(); return false; }
    }
    std::array<char, 65536> a, b;
    bool ok = true;
    while (ok && bytes > 0 && !progress.stop)
    {
        const auto n = int(jmin<int64>(bytes, a.size()));
        ok = input.read(a.data(), n) == n && (compare
            ? other->read(b.data(), n) == n && std::memcmp(a.data(), b.data(), size_t(n)) == 0
            : std::fwrite(a.data(), 1, size_t(n), output.get()) == size_t(n));
        progress.processed += n;
        bytes -= n;
    }
    ok = ok && bytes == 0 && input.isExhausted() && !progress.stop;
    if (compare) return ok && other->isExhausted();
    if (std::fclose(output.release()) != 0) ok = false;
    if (!ok) dest.deleteFile();
    return ok;
}
}

File defaultDestination()
{
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio/Alchemy");
}

File registrationFile()
{
    auto path = SystemStats::getEnvironmentVariable("STUDIO_ALCHEMY_REGISTRY", {});
    if (File::isAbsolutePath(path)) return File(path);
    return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("Studio/Alchemy-v1.json");
}

String relativeRecording(String path)
{
    const auto prefix = String(appleRoot) + "/";
    if (path.startsWith(prefix)) path = path.substring(prefix.length());
    if (path.isEmpty() || path.length() > 2048 || path.startsWithChar('/') || path.contains("//")
        || path.containsAnyOf("\\:\r\n\t") || !(path.endsWithIgnoreCase(".wav")
        || path.endsWithIgnoreCase(".aif") || path.endsWithIgnoreCase(".aiff"))) return {};
    for (const auto& part : StringArray::fromTokens(path, "/", ""))
        if (part.isEmpty() || part.startsWithChar('.') || part.startsWithChar('~') || part.length() > 255) return {};
    return path;
}

Library Library::read()
{
    const auto index = registrationFile();
    if (!regular(index) || index.getSize() > maxIndex) return {};
    const auto doc = JSON::parse(index);
    const auto path = doc["root"].toString();
    if (int(doc["version"]) != 1 || !File::isAbsolutePath(path) || !doc["files"].isArray()
        || doc["files"].size() > maxFiles) return {};
    Library result;
    result.root = File(path);
    for (const auto& item : *doc["files"].getArray())
    {
        if (!item.isArray() || item.size() != 3 || !item[0].isString()) return {};
        result.files.emplace(item[0].toString(), Stamp{int64(item[1]), int64(item[2])});
    }
    return result;
}

Result Library::resolve(const String& relative, File& result) const
{
    result = File();
    if (relative.isEmpty() || relativeRecording(relative) != relative) return Result::fail("Invalid Alchemy recording path");
    const auto entry = files.find(relative);
    if (root == File() || entry == files.end()) return Result::fail("Unregistered or conflicting Alchemy recording: " + relative);
    const auto f = root.getChildFile(relative);
    if (!safeChild(root, f) || !regular(f) || f.getSize() != entry->second.bytes
        || f.getLastModificationTime().toMilliseconds() != entry->second.modified)
        return Result::fail("Missing or changed Alchemy recording: " + relative);
    result = f;
    return Result::ok();
}

Result Import::scan(File from, File to, Progress& progress)
{
    *this = {};
    progress.processed=0; progress.scanned=0;
    source = canonical(from);
    destination = canonical(to);
    if (source == File() || !source.isDirectory() || destination == File() || destination == source
        || source.isAChildOf(destination) || destination.isAChildOf(source))
        return Result::fail("Choose separate, non-overlapping folders without symbolic links.");
    auto volume = destination;
    while (!volume.exists() && volume != volume.getParentDirectory()) volume = volume.getParentDirectory();
    if (!volume.isDirectory()) return Result::fail("Destination is not a directory.");
    for (const auto& entry : RangedDirectoryIterator(source, true, "*", File::findFiles | File::ignoreHiddenFiles, File::FollowSymlinks::no))
    {
        if (progress.stop) return Result::fail("Scan cancelled.");
        const auto f = entry.getFile();
        ++progress.scanned;
        auto path = f.getRelativePathFrom(source);
        if (relativeRecording(path) != path || !regular(f) || !safeChild(source, f)) { ++skipped; continue; }
        const auto bytes = f.getSize();
        if (bytes <= 0 || bytes > (1LL << 40)) { ++skipped; continue; }
        const auto dest = destination.getChildFile(path);
        const bool exists = !safeChild(destination,dest) || dest.exists();
        if (items.size() >= maxFiles) return Result::fail("Library exceeds 100,000 recordings.");
        items.push_back({path, bytes, exists});
        total += bytes;
        if (!exists) required += bytes;
    }
    free = volume.getBytesFreeOnVolume();
    if (items.empty()) return Result::fail("No eligible WAV or AIFF recordings found.");
    if (free >= 0 && required > free) return Result::fail("Insufficient space at destination.");
    return Result::ok();
}

Result Import::run(Progress& progress)
{
    if (items.empty() || (free >= 0 && required > free)) return Result::fail("Scan the library first.");
    if (auto r = destination.createDirectory(); r.failed()) return r;
    Array<var> files;
    for (const auto& item : items)
    {
        if (progress.stop) return Result::fail("Cancelled. Completed copies remain. Registration unchanged.");
        auto from = source.getChildFile(item.path), to = destination.getChildFile(item.path);
        auto time = from.getLastModificationTime();
        if (!safeChild(source,from) || !regular(from) || !safeChild(destination,to)
            || to.getParentDirectory().createDirectory().failed() || !safeChild(destination,to)
            || !transfer(from, to, item.bytes, item.exists, progress) || time != from.getLastModificationTime()
            || !regular(to) || to.getSize() != item.bytes)
        {
            if (progress.stop) return Result::fail("Cancelled. Completed copies remain. Registration unchanged.");
            ++conflicts;
            issues.add((item.exists ? "Conflict or unsafe path: " : "Copy failed: ") + item.path);
            continue;
        }
        if (item.exists) ++reused; else ++copied;
        files.add(var(Array<var>{item.path, item.bytes, to.getLastModificationTime().toMilliseconds()}));
    }
    if (progress.stop) return Result::fail("Cancelled. Registration unchanged.");
    const auto index = registrationFile();
    if (index.isAChildOf(source) || index.isAChildOf(destination) || index.isSymbolicLink()
        || index.getParentDirectory().createDirectory().failed())
        return Result::fail("Cannot write local registration.");
    if (files.isEmpty() && Library::read().root != destination)
        return Result::fail("No recordings registered. Previous library unchanged.");
    var doc(new DynamicObject());
    doc.getDynamicObject()->setProperty("version",1);
    doc.getDynamicObject()->setProperty("root",destination.getFullPathName());
    doc.getDynamicObject()->setProperty("files",var(files));
    const auto json = JSON::toString(doc,true);
    if (json.getNumBytesAsUTF8() > maxIndex || !index.replaceWithText(json))
        return Result::fail("Copies retained. Could not save the local registration.");
    return Result::ok();
}

String Import::summary() const
{
    return String(int(items.size())) + " recordings   /   " + File::descriptionOfSizeInBytes(total)
        + "\nAdditional storage needed  " + File::descriptionOfSizeInBytes(required)
        + "    Available  " + (free < 0 ? String("unknown") : File::descriptionOfSizeInBytes(free))
        + "\nCopied  " + String(copied) + "    Reused  " + String(reused) + "    Skipped  " + String(skipped)
        + "    Conflicts or errors  " + String(conflicts) + "\n" + issues.joinIntoString("\n");
}

Loop forwardLoop(const StringPairArray& m, int frames)
{
    int64 first = -1, last = -1;
    if (m["Loop0Type"] == "0" && m["Loop0Start"].isNotEmpty() && m["Loop0End"].isNotEmpty())
    {
        first = m["Loop0Start"].getLargeIntValue();
        last = m["Loop0End"].getLargeIntValue();
    }
    else if (m["Loop0Type"] == "1" && m["Loop0StartIdentifier"].isNotEmpty())
    {
        for (int i=0; i<m["NumCuePoints"].getIntValue(); ++i)
        {
            const auto key = "Cue" + String(i);
            if (m[key+"Identifier"] == m["Loop0StartIdentifier"]) first = m[key+"Offset"].getLargeIntValue();
            if (m[key+"Identifier"] == m["Loop0EndIdentifier"]) last = m[key+"Offset"].getLargeIntValue();
        }
    }
    return first >= 0 && last > first && last < frames ? Loop{int(first), int(last)+1} : Loop{};
}
}
