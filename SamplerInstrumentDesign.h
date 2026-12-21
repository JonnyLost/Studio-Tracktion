// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "SamplerFxRack.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

namespace studio::sampler
{
enum class DesignControlType { Button, Knob, Fader };
enum class DesignBinding { Keyswitch, MidiCC, Effect };

struct DesignFxTarget
{
    juce::String instance, parameter; // "enabled" is a button, all other IDs are rack parameters.
    bool operator==(const DesignFxTarget&) const = default;
};
enum class DesignSkin { Standard, IceConsole, MachinedCarbon, FrostGlass, SolidCrayon, CrayonGlass };
inline constexpr int designSkinCount=6;
inline constexpr int designColourCount(DesignSkin skin) noexcept
{
    switch(skin)
    {
        case DesignSkin::Standard: return 1;
        case DesignSkin::IceConsole:
        case DesignSkin::MachinedCarbon:
        case DesignSkin::FrostGlass: return 6;
        case DesignSkin::SolidCrayon:
        case DesignSkin::CrayonGlass: return 9;
    }
    return 0;
}

struct InstrumentDesignControl
{
    juce::String id, label;
    DesignControlType type = DesignControlType::Fader;
    juce::Rectangle<int> bounds {0, 0, 160, 48};
    DesignBinding binding = DesignBinding::MidiCC;
    int number = 1;
    bool showFull = true, showDock = false, showTransport = false;
    DesignSkin skin = DesignSkin::Standard;
    int colour = 0;
    bool vertical = false;
    DesignFxTarget effect;
    bool hasAppearance() const noexcept {return skin!=DesignSkin::Standard || colour!=0 || vertical;}
    bool operator== (const InstrumentDesignControl&) const = default;
};

struct InstrumentDesign
{
    static constexpr int canvasWidth = 960, canvasHeight = 540;
    static constexpr int maxControls = 64, maxWallpaperDimension = 2048;
    static constexpr std::size_t maxWallpaperBytes = 2 * 1024 * 1024;

    std::vector<InstrumentDesignControl> controls;
    juce::MemoryBlock wallpaper; // Embedded PNG, never a reference to a private path.
    bool empty() const noexcept { return controls.empty() && wallpaper.getSize() == 0; }
    bool operator== (const InstrumentDesign&) const = default;
};

inline juce::Result validateInstrumentDesign(const InstrumentDesign& design)
{
    if (design.controls.size() > InstrumentDesign::maxControls)
        return juce::Result::fail("Too many instrument design controls.");
    juce::StringArray ids;
    for (const auto& control : design.controls)
    {
        const auto& b = control.bounds;
        if(control.colour<0 || control.colour>=designColourCount(control.skin)
            || (control.vertical && control.type!=DesignControlType::Fader))
            return juce::Result::fail("Invalid instrument control appearance.");
        if (control.id.isEmpty() || control.id.length() > 80 || ids.contains(control.id)
            || control.label.trim().isEmpty() || control.label.length() > 80)
            return juce::Result::fail("Invalid or duplicate instrument control ID or label.");
        ids.add(control.id);
        if (b.getX() < 0 || b.getY() < 0 || b.getWidth() < 1 || b.getHeight() < 1
            || b.getX() > InstrumentDesign::canvasWidth || b.getY() > InstrumentDesign::canvasHeight
            || b.getWidth() > InstrumentDesign::canvasWidth - b.getX()
            || b.getHeight() > InstrumentDesign::canvasHeight - b.getY())
            return juce::Result::fail("Instrument control is outside the design canvas.");
        const bool button=control.type==DesignControlType::Button;
        if (control.type!=DesignControlType::Knob && control.type!=DesignControlType::Fader && !button)
            return juce::Result::fail("Invalid instrument control type.");
        if (control.binding==DesignBinding::Effect)
        {
            if (!validFxIdentity(control.effect.instance.toStdString())
                || !validFxIdentity(control.effect.parameter.toStdString())
                || button!=(control.effect.parameter=="enabled") || control.effect.parameter=="bypass")
                return juce::Result::fail("Invalid effect control binding.");
        }
        else if (control.number<0 || control.number>127 || control.effect!=DesignFxTarget{}
                 || control.binding!=(button?DesignBinding::Keyswitch:DesignBinding::MidiCC))
            return juce::Result::fail("Invalid instrument control binding.");
    }

    const auto bytes = design.wallpaper.getSize();
    if (bytes != 0)
    {
        const auto* p = static_cast<const std::uint8_t*>(design.wallpaper.getData());
        const std::uint8_t prefix[] {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
        if (bytes < 33 || bytes > InstrumentDesign::maxWallpaperBytes
            || ! std::equal(std::begin(prefix), std::end(prefix), p))
            return juce::Result::fail("Wallpaper must be an embedded PNG up to 2 MiB.");
        const auto read32 = [p](int i) { return (std::uint32_t(p[i]) << 24) | (std::uint32_t(p[i+1]) << 16)
                                               | (std::uint32_t(p[i+2]) << 8) | p[i+3]; };
        const auto w = read32(16), h = read32(20);
        if (w == 0 || h == 0 || w > InstrumentDesign::maxWallpaperDimension || h > InstrumentDesign::maxWallpaperDimension)
            return juce::Result::fail("Wallpaper dimensions must fit within 2048 × 2048.");
    }
    return juce::Result::ok();
}
}
