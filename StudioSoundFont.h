// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "SoundFontEngine.h"
#include "StudioResources.h"
#include <thread>
#include <condition_variable>
#include <optional>
namespace studio::soundfont
{
class Plugin final : public tracktion::Plugin, public InstrumentDiagnostics, private juce::Timer
{
public:
    static constexpr auto xmlTypeName = "studioSoundFont";
    explicit Plugin(const tracktion::PluginCreationInfo&);
    ~Plugin() override;
    juce::String getName() const override { return "Studio SoundFont"; }
    juce::String getVendor() override { return "Studio"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getName(); }
    bool isSynth() override { return true; }
    bool takesMidiInput() override { return true; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    bool noTail() override { return false; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    int getNumOutputChannelsGivenInputs(int n) override { return juce::jmax(2,n); }
    BusLayout getBusses() const override;
    void initialise(const tracktion::PluginInitialisationInfo&) override;
    void deinitialise() override { reset(); }
    void reset() override { resetPending.store(true); }
    void applyToBuffer(const tracktion::PluginRenderContext&) override;
    std::unique_ptr<EditorComponent> createEditor() override;
    void open(const juce::File&);
    void openPreset(const juce::File&,int bank,int program,const juce::String& fingerprint); // Asynchronous, latest request wins.
    void select(int bank,int program);
    void configure(const juce::Identifier&,juce::var);
    void preview(int key,int velocity);
    int memoryPreference();
    void setMemoryPreference(int);
    void retryFailedLoad();
    bool canRetry() const { return failedDoc.isValid(); }
    juce::Result prepareForRender(double);
    juce::Result waitForLoad();
    juce::String status() const { return problem; }
    juce::ValueTree settings() const { return document; }
    const std::vector<Preset>& presets() const { return catalog; }
    float peak() const { return meter.load(); }
    int voiceCount() const { return voices.load(); }
    int soundingBank() const { return activeBank.load(); }
    int soundingProgram() const { return activeProgram.load(); }
    // Message-thread diagnostic: the published engine can lag device preparation.
    double preparedSampleRate() const { return current ? current->options.rate : 0; }
    unsigned revision() const { return changes; }
    InstrumentDiagnosticSnapshot resourceSnapshot() const override;
    std::array<tracktion::AutomatableParameter::Ptr,6> controls;
private:
    struct Prepared { std::unique_ptr<Engine> engine; std::vector<Preset> availablePresets; juce::ValueTree doc; juce::String error; uint64_t serial=0; bool commit=false; };
    struct Request { juce::ValueTree doc; double rate; uint64_t serial; bool commit; int memoryMiB; };
    void request(juce::ValueTree,bool);
    void work();
    void timerCallback() override;
    void restore();
    void valueTreePropertyChanged(juce::ValueTree&,const juce::Identifier&) override;
    void publish(std::unique_ptr<Engine>);
    juce::ValueTree document { "SoundFont" }, desired { "SoundFont" };
    juce::String problem;
    juce::ValueTree failedDoc;
    bool failedCommit=false;
    std::vector<Preset> catalog;
    std::array<juce::CachedValue<float>,6> values;
    std::array<float,6> lastControls {};
    std::mutex mutex;
    std::condition_variable wake, ready;
    std::optional<Request> queued;
    std::optional<Prepared> completed;
    bool quitting=false,writing=false;
    std::thread worker;
    uint64_t serial=0;
    unsigned changes=0;
    double requestedRate=44100;
    std::unique_ptr<Engine> current;
    std::vector<std::unique_ptr<Engine>> retired;
    std::atomic<Engine*> published {nullptr},borrowed {nullptr};
    std::atomic<double> rate {44100};
    std::atomic<bool> resetPending {true},overflow {false};
    std::atomic<int> voices {0}, activeBank {-1}, activeProgram {-1};
    int displayBank=-1,displayProgram=-1;
    std::atomic<float> meter {0};
    std::array<int,256> queue {};
    std::atomic<unsigned> sent {0},received {0};
    std::array<float,512> left {},right {};
    std::uint64_t renderedToken=0;
    bool wasPlaying=false;
};
juce::ValueTree recentLibrary();
juce::ChangeBroadcaster& libraryChanges();
int runIntegrationTest();
void registerPlugin(tracktion::Engine&);
}
