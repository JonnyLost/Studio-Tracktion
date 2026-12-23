// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>

namespace studio::library
{
using namespace juce;

inline File directory()
{
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio").getChildFile("Instrument Library");
}

// Saved projects retain the edited mapping. Only an offline checksum-addressed
// sample may be resolved against a relocated registration for that program.
inline File registeredInstrumentRoot(const String& package, const String& instrument,
                                     const File& catalog = directory().getChildFile("Catalog.xml"))
{
    if (!package.startsWith("studio.") || instrument.isEmpty() || !catalog.existsAsFile()
        || catalog.getSize() > 64ll * 1024 * 1024) return {};
    const auto xml = XmlDocument::parse(catalog);
    if (!xml || !xml->hasTagName("STUDIO_LIBRARY") || xml->getIntAttribute("version") != 1) return {};
    for (auto* entry : xml->getChildIterator())
    {
        if (!entry->hasTagName("ENTRY") || entry->getStringAttribute("packageId") != package
            || entry->getStringAttribute("instrumentId") != package + ":" + instrument) continue;
        const auto path = entry->getStringAttribute("source");
        if (!File::isAbsolutePath(path)) continue;
        const File preset(path);
        const auto root = preset.getParentDirectory();
        const auto manifest = root.getChildFile("Library.xml");
        if (!preset.existsAsFile() || preset.isSymbolicLink() || root.isSymbolicLink()
            || !manifest.existsAsFile() || manifest.isSymbolicLink()) continue;
        for (auto* item : xml->getChildIterator())
            if (item->hasTagName("ROOT") && item->getStringAttribute("path") == root.getFullPathName()) return root;
    }
    return {};
}

inline bool isPoolRecording(const File& file)
{
    const auto hash = file.getFileNameWithoutExtension();
    return file.hasFileExtension("wav") && file.getParentDirectory().getFileName() == "Samples"
        && hash.length() == 64 && hash.containsOnly("0123456789abcdef");
}

inline File relocatedRecording(const File& root, const File& old)
{
    if (root == File() || !isPoolRecording(old)) return {};
    const auto pool = root.getChildFile("Samples");
    const auto candidate = pool.getChildFile(old.getFileName());
    return !pool.isSymbolicLink() && !candidate.isSymbolicLink() && candidate.existsAsFile() ? candidate : File();
}
}

