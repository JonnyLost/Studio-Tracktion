// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <vector>

namespace studio::live
{
struct Entry
{
    juce::String id, name, description;
    juce::File folder;
};

struct Layer
{
    juce::Image image;
    juce::Rectangle<float> bounds;
    int columns = 1, rows = 1, frames = 1, duration = 180;
    float opacity = 1, density = 0, speed = 0;
    uint32_t seed = 0;
    bool snow = false;
    juce::String videoResource; // relative to the published package, never a URL
};

struct Scene
{
    Entry entry;
    juce::Image base, thumbnail;
    std::vector<Layer> layers;
    juce::String error;
};

juce::File personalFolder();
std::vector<Entry> scan (const juce::File& root = personalFolder());
Scene load (const juce::File&);
Scene install (const juce::File&, bool package, const juce::File& root = personalFolder(),
               const std::function<bool()>& cancelled = {});
juce::Rectangle<int> animatedArea (const Scene&, juce::Rectangle<int> crop, juce::Rectangle<int> destination);
void draw (juce::Graphics&, const Scene&, juce::Rectangle<int> crop,
           juce::Rectangle<int> destination, double elapsedMs, int snowCap);
}
