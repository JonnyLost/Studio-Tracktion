// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ListeningRoom.h"
#include "StudioUI.h"

namespace studio
{
class ListeningRoomMini final : public juce::Component
{
public:
    explicit ListeningRoomMini (ListeningRoom& room) : player (room)
    {
        using namespace juce;
        setTitle ("The Listening Room mini-player");
        for (auto* button : { &previous, &toggle, &stop, &next, &browse }) addAndMakeVisible (*button);
        previous.onClick = [this] { player.miniStep (-1); };
        toggle.onClick = [this] { player.miniToggle(); };
        stop.onClick = [this] { player.miniStop(); };
        next.onClick = [this] { player.miniStep (1); };
        browse.onClick = [this] { if (onBrowse) onBrowse(); };
        for (auto& button : presets) addAndMakeVisible (button);
        addAndMakeVisible (volume);
        volume.setTitle ("Listening Room volume"); volume.setSliderStyle (Slider::LinearHorizontal);
        volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0); volume.setRange (0, 1, 0.01);
        volume.onValueChange = [this] { player.miniVolume (volume.getValue()); };
        addAndMakeVisible (progress);
        progress.setTitle ("Local audio position"); progress.setSliderStyle (Slider::LinearHorizontal);
        progress.setTextBoxStyle (Slider::NoTextBox, false, 0, 0); progress.setRange (0, 1, 0.001);
        progress.onValueChange = [this] { player.miniSeek (progress.getValue()); };
        refresh (true);
    }
    std::function<void()> onBrowse;
    void refresh (bool refreshPresets = false)
    {
        using namespace juce;
        const auto nextState = player.nowPlaying();
        const bool textChanged = state.title != nextState.title || state.artist != nextState.artist
            || state.album != nextState.album || state.source != nextState.source || state.status != nextState.status
            || state.elapsed != nextState.elapsed || state.active != nextState.active || state.paused != nextState.paused;
        const bool localChanged = state.local != nextState.local || state.active != nextState.active;
        state = nextState;
        toggle.setButtonText (state.active && ! state.paused ? "Pause" : "Play");
        stop.setEnabled (state.active);
        if (! volume.isMouseButtonDown()) volume.setValue (state.volume, dontSendNotification);
        if (! progress.isMouseButtonDown()) progress.setValue (state.progress, dontSendNotification);
        const auto choices = refreshPresets ? player.quickPresets() : std::vector<ListeningRoom::Preset>();
        bool presetsChanged = false;
        for (std::size_t i = 0; refreshPresets && i < presets.size(); ++i)
        {
            const auto id = i < choices.size() ? choices[i].id : String();
            const auto name = i < choices.size() ? choices[i].name : String();
            if (presetIds[i] != id || presets[i].getButtonText() != name)
            {
                presetIds[i] = id; presets[i].setButtonText (name);
                presets[i].setTooltip (name);
                presets[i].onClick = [this, i] { if (presetIds[i].isNotEmpty()) player.playPreset (presetIds[i]); };
                presetsChanged = true;
            }
        }
        if (localChanged || presetsChanged) resized();
        if (textChanged) repaint (info);
    }
    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto gold = Colour (0xffdfc28b), cream = Colour (0xfff5eee0), muted = Colour (0xffcfc4b1);
        g.setColour (Colour (0xc2191719)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8);
        g.setColour (Colour (0x706e563c)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8, 1);
        auto draw = [&] (const String& text, Rectangle<int> area, float font, Colour colour, bool serif = false, int lines = 1)
        {
            if (area.isEmpty()) return;
            g.setColour (colour);
            const auto size = jmin (appearance.fontSize (font), (float) area.getHeight() * 0.9f / (float) lines);
            g.setFont (serif ? FontOptions ("Georgia", jmax (1.0f, size), Font::plain) : FontOptions (jmax (1.0f, size)));
            g.drawFittedText (text, area, Justification::centred, lines, 0.82f);
        };
        draw ("THE LISTENING ROOM", heading, 16, gold, true);
        auto text = info;
        const bool compact = text.getHeight() < 76;
        const int row = jmax (1, text.getHeight() / (compact ? 3 : 4));
        draw (state.title, text.removeFromTop (row), 16, cream);
        const auto artist = state.artist.isNotEmpty() ? state.artist : (state.active ? state.source : "JWC Radio");
        if (compact)
        {
            draw (artist + (state.album.isNotEmpty() ? " / " + state.album : String()), text.removeFromTop (row), 12, gold);
            draw (state.active && state.local ? state.elapsed : state.status, text, 11, muted);
        }
        else
        {
            draw (artist, text.removeFromTop (row), 13, gold);
            draw (state.album.isNotEmpty() ? state.album : (state.active && state.artist.isNotEmpty() ? state.source : String()), text.removeFromTop (row), 12, muted);
            draw (state.active && state.local ? state.elapsed : state.status, text, 11, muted);
        }
        draw ("QUICK TUNE", presetHeading, 11, gold);
    }
    void resized() override
    {
        using namespace juce;
        auto area = getLocalBounds().reduced (8);
        const int h = area.getHeight();
        const int row = jmax (18, jmin (29, h / 10));
        heading = area.removeFromTop (row);
        auto actions = area.removeFromBottom (row);
        browse.setBounds (actions);
        area.removeFromBottom (3);
        for (int r = 1; r >= 0; --r)
        {
            auto line = area.removeFromBottom (row);
            for (int c = 0; c < 2; ++c)
            {
                auto& b = presets[(std::size_t) (r * 2 + c)];
                auto cell = c == 0 ? line.removeFromLeft (line.getWidth() / 2) : line;
                b.setBounds (cell.reduced (2, 1));
                b.setVisible (presetIds[(std::size_t) (r * 2 + c)].isNotEmpty());
            }
        }
        presetHeading = area.removeFromBottom (jmax (12, row / 2));
        auto v = area.removeFromBottom (jmax (15, row / 2));
        volume.setBounds (v);
        auto controls = area.removeFromBottom (row);
        for (auto* button : { &previous, &toggle, &stop, &next })
        {
            const int width = button == &next ? controls.getWidth() : getLocalBounds().reduced (8).getWidth() / 4;
            button->setBounds (controls.removeFromLeft (width).reduced (1, 1));
        }
        if (state.active && state.local && area.getHeight() > 50)
            progress.setBounds (area.removeFromBottom (12));
        else progress.setBounds (Rectangle<int>());
        progress.setVisible (! progress.getBounds().isEmpty());
        info = area;
    }
private:
    ListeningRoom& player;
    ListeningRoom::NowPlaying state;
    juce::Rectangle<int> heading, info, presetHeading;
    std::array<juce::String, 4> presetIds;
    std::array<juce::TextButton, 4> presets;
    juce::TextButton previous { "Prev" }, toggle { "Play" }, stop { "Stop" }, next { "Next" }, browse { "Open Listening Room..." };
    juce::Slider volume, progress;
};
}
