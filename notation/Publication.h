// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>

namespace studio::notation
{
class Publication
{
public:
    ~Publication();
    juce::Result start (const juce::File& tools, const juce::File& folder, const juce::File& script,
                        const juce::String& xml, const juce::StringArray& settings);
    // The process and staging directory belong to this object. Poll on the
    // message thread. Conversion and engraving take place in local processes.
    std::optional<juce::String> poll (juce::String& progress);
private:
    juce::File staging, log, output;
    int pid = -1;
};
}
