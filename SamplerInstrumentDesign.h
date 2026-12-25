// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "SamplerFxRack.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

namespace studio::sampler
{
enum class DesignControlType { Button, Knob, Fader };
enum class DesignBinding { Keyswitch, MidiCC, Effect };
enum class DesignSurface { full, dock, transport };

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

// Colours are optional: without an explicit ink colour the existing skin/theme
// decides the text colour. RGB honours opaque user-defined text on any wallpaper.
struct ControlTypography
{
    bool showLabel = true, showValue = true;
    std::optional<std::uint32_t> labelColour, valueColour;
    bool operator==(const ControlTypography&) const = default;
};
struct DesignTitle
{
    juce::String text, font; // Empty text uses the instrument name; empty font = default.
    int size = 24;
    std::optional<std::uint32_t> colour;
    bool visible = true;
    juce::Rectangle<int> bounds{8, 4, 944, 120}; // Normalised 960 × 540 placement.
    int alignment = 0; // Left, centre, right.
    bool operator==(const DesignTitle&) const = default;
};

inline bool validDesignTextColour(std::optional<std::uint32_t> colour)
{
    return !colour || ((*colour & 0xff000000u)==0xff000000u);
}

inline juce::String designTextColourString(std::optional<std::uint32_t> colour)
{
    return colour ? juce::Colour(*colour).toDisplayString(false) : juce::String{};
}

inline bool parseDesignTextColour(juce::String text, std::optional<std::uint32_t>& colour)
{
    text=text.trim();
    if(text.isEmpty()) { colour.reset(); return true; }
    if(text.startsWithChar('#')) text=text.substring(1);
    if(text.length()!=6 || !text.containsOnly("0123456789abcdefABCDEF")) return false;
    colour=0xff000000u | static_cast<std::uint32_t>(text.getHexValue32());
    return true;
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
    ControlTypography typography;
    std::optional<juce::Rectangle<int>> dockBounds, transportBounds;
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
    // A missing dock image inherits the original Play wallpaper for old presets.
    // An explicitly empty image clears that surface independently.
    std::optional<juce::MemoryBlock> dockWallpaper, transportWallpaper;
    static constexpr int width(DesignSurface s) noexcept { return s==DesignSurface::dock?240:960; }
    static constexpr int height(DesignSurface s) noexcept { return s==DesignSurface::dock?640:s==DesignSurface::transport?72:540; }
    bool hasSurfaceLayouts() const noexcept
    {
        return dockWallpaper.has_value() || transportWallpaper.has_value() || dockTitle!=DesignTitle{} || transportTitle!=DesignTitle{}
            || std::any_of(controls.begin(),controls.end(),[](const auto& c){return c.dockBounds.has_value() || c.transportBounds.has_value();});
    }

    const juce::MemoryBlock& wallpaperFor(DesignSurface s) const noexcept
    {
        static const juce::MemoryBlock none;
        if(s==DesignSurface::full) return wallpaper;
        if(s==DesignSurface::dock) return dockWallpaper?*dockWallpaper:wallpaper;
        return transportWallpaper?*transportWallpaper:none;
    }
    void setWallpaper(DesignSurface s,juce::MemoryBlock bytes)
    {
        if(s==DesignSurface::full) wallpaper=std::move(bytes);
        else if(s==DesignSurface::dock) dockWallpaper=std::move(bytes);
        else transportWallpaper=std::move(bytes);
    }
    DesignTitle title, dockTitle, transportTitle;
    const DesignTitle& titleFor(DesignSurface s) const noexcept
    {return s==DesignSurface::full?title:s==DesignSurface::dock?dockTitle:transportTitle;}
    DesignTitle& titleFor(DesignSurface s) noexcept
    {return s==DesignSurface::full?title:s==DesignSurface::dock?dockTitle:transportTitle;}
    bool empty() const noexcept { return controls.empty() && wallpaper.getSize() == 0 && !hasSurfaceLayouts() && title==DesignTitle{}; }
    bool hasTypography() const noexcept { return title!=DesignTitle{} || std::any_of(controls.begin(),controls.end(),[](const auto& c){return c.typography!=ControlTypography{};}); }
    bool operator== (const InstrumentDesign&) const = default;
};

inline bool shownOn(const InstrumentDesignControl& c, DesignSurface surface)
{
    switch(surface) {
        case DesignSurface::full: return c.showFull;
        case DesignSurface::dock: return c.showDock;
        case DesignSurface::transport: return c.showTransport;
    }
    return false;
}

// Legacy pin-only presets get a deterministic default layout. As soon as a
// surface is edited its authored coordinates are stored independently.
inline juce::Rectangle<int> surfaceControlBounds(const InstrumentDesign& d, std::size_t i,DesignSurface s)
{
    const auto& c=d.controls.at(i);
    if(s==DesignSurface::full) return c.bounds;
    const auto& authored=s==DesignSurface::dock?c.dockBounds:c.transportBounds;
    if(authored) return *authored;
    int ordinal=0,total=0;
    for(std::size_t j=0;j<d.controls.size();++j)
        if(shownOn(d.controls[j],s)) { ++total; if(j<i) ++ordinal; }
    total=juce::jmax(1,total);
    if(s==DesignSurface::dock)
    {
        const int cols=total>5?2:1, rows=(total+cols-1)/cols;
        const int h=juce::jmin(108,560/rows), w=240/cols;
        return {ordinal%cols*w+4,72+ordinal/cols*h,w-8,juce::jmax(1,h-5)};
    }
    const int w=juce::jmin(180,960/total);
    return {ordinal*w+2,4,juce::jmax(1,w-4),64};
}
inline void setSurfaceControlBounds(InstrumentDesignControl& c,DesignSurface s,juce::Rectangle<int> b)
{
    if(s==DesignSurface::full) c.bounds=b;
    else if(s==DesignSurface::dock) c.dockBounds=b;
    else c.transportBounds=b;
}
inline bool validSurfaceBounds(const juce::Rectangle<int>& b, DesignSurface s)
{
    return b.getX()>=0 && b.getY()>=0 && b.getWidth()>0 && b.getHeight()>0
        && b.getX()<=InstrumentDesign::width(s) && b.getY()<=InstrumentDesign::height(s)
        && b.getWidth()<=InstrumentDesign::width(s)-b.getX()
        && b.getHeight()<=InstrumentDesign::height(s)-b.getY();
}

inline juce::Result validateInstrumentDesign(const InstrumentDesign& design)
{
    if (design.controls.size() > InstrumentDesign::maxControls)
        return juce::Result::fail("Too many instrument design controls.");
    for(const auto* t:{&design.title,&design.dockTitle,&design.transportTitle})
    {
    const auto& title=*t;
    const auto& tb=title.bounds;
    if(title.text.length()>120 || title.font.length()>120 || title.size<8 || title.size>96
        || !validDesignTextColour(title.colour) || title.alignment<0 || title.alignment>2
        || tb.getX()<0 || tb.getY()<0 || tb.getWidth()<1 || tb.getHeight()<1
        || tb.getX()>InstrumentDesign::canvasWidth || tb.getY()>InstrumentDesign::canvasHeight
        || tb.getWidth()>InstrumentDesign::canvasWidth-tb.getX()
        || tb.getHeight()>InstrumentDesign::canvasHeight-tb.getY())
        return juce::Result::fail("Invalid instrument title appearance or placement.");
    }
    juce::StringArray ids;
    for (const auto& control : design.controls)
    {
        const auto& b = control.bounds;
        if(!validDesignTextColour(control.typography.labelColour) || !validDesignTextColour(control.typography.valueColour))
            return juce::Result::fail("Invalid instrument control text colour.");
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
        if ((control.dockBounds && !validSurfaceBounds(*control.dockBounds,DesignSurface::dock))
            || (control.transportBounds && !validSurfaceBounds(*control.transportBounds,DesignSurface::transport)))
            return juce::Result::fail("Instrument control is outside its surface canvas.");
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

    for (const auto* image : {&design.wallpaper, &design.wallpaperFor(DesignSurface::dock), &design.wallpaperFor(DesignSurface::transport)})
    {
        const auto bytes=image->getSize();
        if(bytes==0) continue;
        const auto* p = static_cast<const std::uint8_t*>(image->getData());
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
