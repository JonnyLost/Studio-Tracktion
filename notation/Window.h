// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PianoRoll.h"
#include "Bridge.h"
#include "Publication.h"
#include "StepInput.h"
#include "Composition.h"
#include <thread>
#include <set>
#include <juce_gui_extra/juce_gui_extra.h>

namespace studio::notation
{
class Window final : public juce::Component, private juce::Timer, private juce::ValueTree::Listener
{
public:
    using CurrentEdit = std::function<te::Edit*()>;
    explicit Window (StudioPianoRoll&, CurrentEdit, std::function<void(bool)>, bool openEnsemble = false);
    ~Window() override;
    void resized() override;
    std::function<void(te::MidiClip&)> onSelectRegion;
   #if STUDIO_SPATIAL_TESTS
    static int runTest();
    void inspectDockedScore (std::function<void(juce::String)>);
   #endif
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
    struct Source
    {
        te::EditItemID id;
        juce::String staff;
        juce::ValueTree state;
        double begin, end, offset;
    };
    struct Row
    {
        te::EditItemID clip;
        juce::ValueTree state;
        Note note;
        juce::String id, writtenId, staff;
        te::MidiNote* instance = nullptr;
        int writtenAt = 0, writtenLength = 0, voice = -1;
    };
    struct PendingScore
    {
        juce::var request;
        juce::ValueTree project;
        ScoreInstruments instruments;
        juce::String error;
        std::atomic<bool> ready { false }, cancelled { false };
        std::thread worker;
        ~PendingScore()
        {
            cancelled.store (true);
            if (worker.joinable()) worker.join();
        }
    };
    std::map<juce::String, std::map<int, juce::File>> scorePresets;
    std::map<juce::String, ScoreInstruments> scoreLibraryPatches;
    juce::Component::SafePointer<juce::DialogWindow> scoreLibraryWindow;
    std::unique_ptr<PendingScore> pendingScore;
    StudioPianoRoll& piano;
    CurrentEdit currentEdit;
    std::function<void(bool)> transport;
    Browser browser;
    StepInput stepInput;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<Publication> publication;
    juce::File publisherTools;
    juce::String lastProgress;
    juce::ValueTree watched, selected;
    std::vector<Source> sources;
    std::vector<Row> rows;
    std::map<juce::String, std::vector<size_t>> rowsByWrittenId;
    juce::String revision, scoreScope;
    double origin = 0, length = 0;
    std::optional<double> lastBeat;
    int scale = -1, textScale = -1, theme = -1;
    bool ensemble = false, linked = false, changed = false;
    bool startedNavigation = false, pendingInitialScore = false, midiWasHidden = false;
    std::optional<size_t> tempoHash;
    bool viewportWasHidden = false;
    struct NativeDynamicsInfo
    {
        juce::ValueTree state;
        unsigned revision = 0;
        bool authored = false;
    };
    std::map<juce::String, NativeDynamicsInfo> nativeDynamics;

    void scoreSetup (const juce::var&);
    void sendScoreParts (const juce::String&);
    void startScore (const juce::var&);
    void finishScore (te::Edit&, const juce::var&, ScoreInstruments = {});
    void receive (const juce::var&);
    const Row* spanEndpoint (const Row&, const juce::String& reference, const juce::String& home = {}) const;
    void removeInboundSpans (const std::set<juce::String>&, juce::UndoManager&);
    void editSelection (te::Edit&, const juce::var&);
    void pasteSelection (te::Edit&, const juce::var&);
    void send (const char*, const juce::var&);
    void snapshot();
    void timerCallback() override;
    void xmlFile (bool save, juce::String content);
    void projectScore (bool save, const juce::var&);
    void publishScore (const juce::var&);
    void choosePublicationFolder (juce::String, juce::StringArray);
    void watch (juce::ValueTree);
    bool current (const Source&, te::MidiClip&) const;
    void clipChanged (juce::ValueTree);
    void selectNote (te::MidiClip&, juce::ValueTree);
    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override
    {
        if (tree.hasType ("PLUGIN") && property == juce::Identifier ("studioSamplerState"))
            changed = true;
        else clipChanged (tree);
    }
    void valueTreeChildAdded (juce::ValueTree& tree, juce::ValueTree& child) override { clipChanged (tree); clipChanged (child); }
    void valueTreeChildRemoved (juce::ValueTree& tree, juce::ValueTree& child, int) override { clipChanged (tree); clipChanged (child); }
};
}
