// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <map>
#include <vector>

namespace juce { class ChangeBroadcaster; }

namespace studio::alchemy
{
inline constexpr auto appleRoot = "/Library/Application Support/Logic/Alchemy Samples";
juce::File defaultDestination();
juce::File registrationFile();
// Only the known ACP prefix or a portable, exact relative path is accepted.
juce::String relativeRecording(juce::String);

struct Library
{
    juce::File root;
    struct Stamp { juce::int64 bytes, modified; };
    std::map<juce::String, Stamp> files;
    static Library read();
    juce::Result resolve(const juce::String& relative, juce::File&) const;
};

struct Progress
{
    std::atomic<bool> stop { false };
    std::atomic<int> scanned { 0 };
    std::atomic<juce::int64> processed { 0 };
};

struct Import
{
    struct Item { juce::String path; juce::int64 bytes; bool exists; };
    juce::File source, destination;
    std::vector<Item> items;
    juce::int64 total = 0, required = 0, free = 0;
    int copied = 0, reused = 0, skipped = 0, conflicts = 0;
    juce::StringArray issues;
    juce::Result scan(juce::File, juce::File, Progress&);
    juce::Result run(Progress&);
    juce::String summary() const;
};

struct Loop { int start = 0, end = 0; };
Loop forwardLoop(const juce::StringPairArray&, int frames);
void showImporter();
void showBatchImporter();
juce::ChangeBroadcaster& presetChanges();
}
