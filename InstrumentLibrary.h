// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>
#include <cstdint>
#include "StudioSampler.h"

namespace studio::recovery { struct Sources; }

namespace studio::instrumentimport
{
enum class Compatibility { supported, partial, originalPlayer, unsupported };
const char* statusName (Compatibility);

struct Definition
{
    juce::File source;
    juce::String variant;
    sampler::Instrument instrument;
    std::size_t decodedBytes = 0;
    int64_t recoveryBytes = 0;
    int recoveryRegions = 0, supportedRecordings = 0, unsupportedRecordings = 0;
    std::map<juce::File,std::uint64_t> pendingRaw;
    bool managedRecovery = false;
    Compatibility compatibility = Compatibility::unsupported;
    juce::StringArray issues;
    juce::Array<juce::var> regions;
};

struct Inventory
{
    juce::File root;
    juce::File selection;
    std::shared_ptr<recovery::Sources> recoverySources;
    int discoveredDefinitions=0, sharedFragments=0, uniqueVerified=0, unresolvedRecordings=0, unsupportedOpcodes=0, missingDependencyPatches=0, auditionSupported=0;
    int64_t uniqueRecordingBytes=0, estimatedSharedSavings=0;
    bool complete = false;
    int reused = 0;
    juce::String listingFingerprint;
    std::vector<Definition> definitions;
    juce::Array<juce::var> samples;
    juce::StringArray issues;
    juce::var manifest() const;
};

struct Progress
{
    std::atomic<bool> cancelled { false };
    std::atomic<int> completed { 0 }, instrumentPercent { 0 }, total { 0 };
};

// EXS6 uses the same verified translator as the sampler's single-file review.
struct ExsBatchResult
{
    int installed = 0, reused = 0, blocked = 0;
    juce::File report, directory;
};
juce::Result importExsLibrary (const juce::File& definitions, const juce::File& recordings,
                               const juce::File& catalog, Progress&, ExsBatchResult&);

bool canConvert (Compatibility, bool allowPartial);
Inventory scan (const juce::File& selection, Progress&, const juce::File& indexDirectory = {},
                const juce::File& sampleRoot = {}, const juce::File& recoveryDirectory = {},
                const juce::String& profileID = {});
Inventory proposeSampleFolder (const juce::File&, Progress&);
juce::Result relinkPreset (const juce::File& preset, const juce::File& originalRoot,
                         const juce::File& newRoot, const juce::File& catalog,
                         Progress&, juce::File& output);
void writeIndex (const Inventory&, const juce::File& directory);
juce::Result saveInventory (const Inventory&, const juce::File& directory, juce::File& output);
juce::Result convert (const Inventory&, const Definition&, const juce::File& directory,
                      bool allowPartial, Progress&, juce::File& output);
}
