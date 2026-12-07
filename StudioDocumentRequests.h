// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>

namespace studio::documents
{
inline bool supported (const juce::File& file)
{
    return file.hasFileExtension ("studio") || file.hasFileExtension ("tracktionedit");
}

// JUCE's pinned macOS delegate sends one quoted filename or a quoted list
// through anotherInstanceStarted. Do not interpret URLs or option switches.
inline juce::Array<juce::File> parse (const juce::String& arguments)
{
    using namespace juce;
    Array<File> result;
    auto add = [&] (const String& token)
    {
        const auto path = token.unquoted();
        if (File::isAbsolutePath (path) && supported (File (path)))
            result.addIfNotAlreadyThere (File (path));
    };
    const auto single = arguments.unquoted();
    if (File::isAbsolutePath (single) && File (single).exists() && supported (File (single)))
        add (single);
    else
    {
        StringArray tokens;
        tokens.addTokens (arguments, true);
        for (const auto& token : tokens) add (token);
    }
    return result;
}
}
