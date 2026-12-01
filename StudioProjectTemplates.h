// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "StudioProjectPackage.h"

namespace studio::templates
{
inline juce::File directory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Studio").getChildFile ("Project Templates");
}
inline juce::Array<juce::File> available()
{
    juce::Array<juce::File> result;
    for (const auto& file : directory().findChildFiles (juce::File::findDirectories, false, "*.studio"))
        if (project::inspect (std::filesystem::u8path (file.getFullPathName().toRawUTF8())))
            result.add (file);
    result.sort();
    return result;
}
inline juce::File thumbnail (const juce::File& package)
{
    return package.getChildFile ("Metadata").getChildFile ("Template.png");
}
inline project::Result instantiate (const juce::File& source, const juce::File& destination)
{
    const auto src = std::filesystem::u8path (source.getFullPathName().toRawUTF8());
    const auto dst = std::filesystem::u8path (destination.getFullPathName().toRawUTF8());
    if (destination == source || destination.isAChildOf (source) || destination.isAChildOf (directory()))
        return project::fail ("Choose a composition destination outside the template library.");
    if (auto checked = project::inspect (src); ! checked) return checked;
    return project::create (dst, [&] (const auto& edit)
    {
        project::copyOwnedAssets (src, edit.parent_path().parent_path());
        project::copyMediaFile (project::editFile (src), edit);
        return true;
    });
}
}
