// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PianoRoll.h"
#include "Bridge.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace studio::notation
{
class Window final : public juce::DocumentWindow, private juce::Timer
{
public:
    explicit Window (StudioPianoRoll&, std::function<void(bool)>);
    ~Window() override;
   #if STUDIO_SPATIAL_TESTS
    static int runTest();
   #endif
    void closeButtonPressed() override;
private:
    class Browser final : public juce::WebBrowserComponent
    {
    public:
        using WebBrowserComponent::WebBrowserComponent;
        bool pageAboutToLoad (const juce::String& url) override
        {
            return url == getResourceProviderRoot() || url == "about:blank";
        }
        void newWindowAttemptingToLoad (const juce::String&) override {}
    };
    struct Row
    {
        juce::ValueTree state;
        Note note;
        juce::String id;
    };
    StudioPianoRoll& piano;
    std::function<void(bool)> transport;
    Browser browser;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ValueTree source, selected;
    std::vector<Row> rows;
    juce::String revision;
    double begin = 0, end = 0;
    std::optional<double> lastBeat;
    int scale = 0;
    void receive (const juce::var&);
    void send (const char*, const juce::var&);
    void snapshot();
    void timerCallback() override;
    void xmlFile (bool save, juce::String content);
};
}
