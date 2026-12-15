// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace studio
{
enum class DockMode { compact, split, expanded };
// Logical component dimensions only; backing pixels belong to the OS peer.
enum class WorkspaceProfile { automatic, compact, standard, expanded, highResolution };
inline constexpr WorkspaceProfile workspaceProfile(int width,int height)
{
    if(width<1320||height<740)return WorkspaceProfile::compact;
    if(width>=2300&&height>=1250)return WorkspaceProfile::highResolution;
    if(width>=1700&&height>=900)return WorkspaceProfile::expanded;
    return WorkspaceProfile::standard;
}
inline constexpr int recommendedInterfaceScale(int width,int height)
{
    switch(workspaceProfile(width,height))
    {
        case WorkspaceProfile::highResolution: return width>=3200&&height>=1800?125:110;
        case WorkspaceProfile::expanded: return 110;
        default:return 100;
    }
}
struct SideAllocation { int library, inspector, arrangement; };
struct KeyboardAllocation { int height, divider; };

struct DockRoom { int panelHeight, splitLimit; };
enum class Workspace { closed, instruments, channel, stage, articulations, piano, mix, midi, rooms, microphones, resources, instrumentEditor, orchestraSeating, filmScoring, audioEditor, notation, count };

class WorkspaceScroll
{
public:
    void store (Workspace workspace, int y) { offsets[(std::size_t) workspace] = std::max (0, y); }
    int position (Workspace workspace) const { return offsets[(std::size_t) workspace]; }

private:
    std::array<int, (std::size_t) Workspace::count> offsets {};
};

// Sizes are macOS logical points. The component peer still owns backing-pixel
// scaling, and neither setting participates in musical time or pitch zoom.
class AppearanceMetrics
{
public:
    static constexpr std::array interfaceOptions { 50, 75, 100, 110, 125, 150, 175 };
    static constexpr std::array textOptions { 100, 115, 130 };

    void set (int interfacePercent, int textPercent)
    {
        scale = validated (interfaceOptions, interfacePercent);
        text = validated (textOptions, textPercent);
    }

    int interfacePercent() const { return scale; }
    int textPercent() const { return text; }
    int px (int points) const { return (points * scale + 50) / 100; }
    // Compact geometry can shrink further than the text. At 50%,
    // retain the same readable text baseline as 75%; text choices still
    // apply independently, and all established 100%+ sizes are unchanged.
    int textBasePercent() const { return std::max(75, scale); }
    int span (int points) const { return (points * textBasePercent() * text + 5000) / 10000; }
    float fontSize (float points) const { return points * (float) (textBasePercent() * text) / 10000.0f; }

    int line (int fontPoints, int padding = 4) const
    {
        return (fontPoints * textBasePercent() * text * 12 + 99999) / 100000 + px (padding);
    }

    int control (int points = 26, int fontPoints = 13) const
    {
        return std::max (px (points), line (fontPoints, 6));
    }

    int scrollbar() const { return px (14); }
    int trackHeader() const { return std::min (span (150), px (164)); }
    int trackFooter() const { return px (106); }
    int trackHeight() const { return std::max (px (50), line (15) + control (20)); }
    int trackGap() const { return px (2); }
    int transportKey() const { return px (39); }
    int transportRowHeight() const { return line (9, 1) + line (15, 1) + 4 * px (1); }
    int transportPrimaryWidth() const { return 4 * transportKey() + span (92) + span (73) + span (60); }
    bool elapsedFits (int width) const { return width >= transportPrimaryWidth() + span (102); }
    // Compact console strips, scaled with accessibility preferences.
    // Side-by-side FX/Stage controls previously forced overly wide channels.
    int mixerStripWidth (int width) const { return span (width < span (950) ? 96 : 105); }

    bool compactBrowser (int width) const { return width < span (1000); }
    bool browserFilterRow (int width) const { return width < span (660); }
    bool stackedBrowserDetails (int width) const { return width < span (445); }

    static constexpr int resourceCPUWidth = 68, resourceRAMWidth = 105, resourceXRWidth = 55;
    static constexpr int viewWidth = 62, projectMenuWidth = 74;

    bool resourcesFitHeader (int width) const
    {
        return width >= span (resourceCPUWidth) + span (resourceRAMWidth)
            + span (viewWidth) + span (projectMenuWidth) + span (120);
    }

    bool dropoutsFitHeader (int width) const { return resourcesFitHeader (width - span (resourceXRWidth)); }

    // Preferences are logical points at 100%; allocation never overwrites them.
    SideAllocation sideAllocation(int available, bool libraryOpen, bool inspectorOpen,
                                  int libraryPreferred, int inspectorPreferred, bool hostedInspector,
                                  WorkspaceProfile profile) const
    {
        available=std::max(0,available);
        const int reserve=std::min(available,trackHeader()+scrollbar()+px(profile==WorkspaceProfile::compact?235:285));
        const int budget=available-reserve;
        int lib=libraryOpen?std::clamp(px(libraryPreferred),std::min(span(180),px(520)),px(520)):0;
        int ins=inspectorOpen?std::clamp(std::max(px(inspectorPreferred),span(hostedInspector?365:205)),px(205),std::max(px(205),span(510))):0;
        if(profile==WorkspaceProfile::compact&&libraryOpen&&inspectorOpen)
        {lib=std::min(lib,span(265));ins=std::min(ins,span(295));}
        const int libMin=libraryOpen?std::min(lib,span(180)):0;
        const int insMin=inspectorOpen?std::min(ins,span(205)):0;
        int excess=std::max(0,lib+ins-budget);
        const int reduceLib=std::min(excess,lib-libMin);lib-=reduceLib;excess-=reduceLib;
        const int reduceIns=std::min(excess,ins-insMin);ins-=reduceIns;excess-=reduceIns;
        // At extreme manual magnification there may not be room for both
        // minimum-width panels. Keep a nonnegative shared allocation.
        if(excess>0&&lib+ins>0)
        {const int total=lib+ins;lib=budget*lib/total;ins=budget-lib;}
        return {lib,ins,available-lib-ins};
    }
    KeyboardAllocation keyboardAllocation(int available,int preferred,WorkspaceProfile profile) const
    {
        const int divider=px(10);
        const int minimumArrangement=control(29)+control(26)+control(18)+px(65);
        const int maxHeight=std::max(0,available-minimumArrangement-divider);
        const int target=preferred==0?(profile==WorkspaceProfile::compact?150:185):preferred;
        // The keyboard's physical controls and captions need an absolute
        // logical-point minimum; don't squash playable keys at miniature scale.
        const int minimumHeight=std::max(110,px(100));
        const int height=maxHeight<minimumHeight?0:std::min(maxHeight,std::clamp(px(target),minimumHeight,std::max(minimumHeight,px(300))));
        return {height,height>0?divider:0};
    }
    int defaultWorkspaceHeight (int windowHeight) const { return std::max (0, windowHeight) * 37 / 100; }

    DockRoom dockRoom (int available, int preferred, DockMode mode) const
    {
        const int upperTools = control (32) + control (26) + px (9);
        const int room = std::max (0, available - upperTools);
        const int desiredDock = control (34) + control (26);
        const int expandedArrangement = px (28);
        const int splitArrangement = std::clamp (room - desiredDock, expandedArrangement, px (65));
        const int limit = std::max (0, room - splitArrangement);
        if (mode == DockMode::split)
            return { std::clamp (preferred, std::min (px (170), limit), limit), limit };
        return { mode == DockMode::expanded ? std::max (0, room - expandedArrangement)
                     : std::min (room, control (34) + line (13, 8)), limit };
    }

    int adjacentInterfacePercent (int delta) const
    {
        const auto index = (int) (std::find (interfaceOptions.begin(), interfaceOptions.end(), scale) - interfaceOptions.begin());
        return interfaceOptions[(std::size_t) std::clamp (index + delta, 0, (int) interfaceOptions.size() - 1)];
    }

private:
    template <std::size_t N>
    static int validated (const std::array<int, N>& options, int value)
    {
        return std::find (options.begin(), options.end(), value) != options.end() ? value : 100;
    }

    int scale = 100, text = 100;
};

// Studio's single message-thread appearance. Tracktion and native plug-in
// windows keep their own audio/rendering state.
inline AppearanceMetrics appearance;
}
