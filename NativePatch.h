// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include "ObsidianEngine.h"
namespace studio::synth {
struct Parameter
{
    juce::String name;
    float minimum, maximum, initial;
    bool logarithmic;
};
struct FactorySound
{
    juce::String id, name, category, summary;
    Family family;
    juce::var patch;
};
struct Catalog
{
    std::array<std::vector<Parameter>, 6> parameters;
    std::vector<FactorySound> sounds;
};
const Catalog& catalog();
juce::String familyKey (Family);
juce::String familyName (Family);
juce::Identifier patchKey (Family);
Family parseFamily (const juce::String&);
juce::Result makePlan (const juce::var& patch, const juce::File& base, Patch&, juce::String& warning);

}
namespace studio::obsidian {
juce::File localSampleRoot();
juce::Result parsePatchWithSamples(const juce::var&, Plan&, juce::String&, const juce::File&);
juce::Result parsePatch(const juce::var&, Plan&, juce::String&);
}
