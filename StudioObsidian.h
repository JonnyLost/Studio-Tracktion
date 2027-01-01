// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSynth.h"
#include "ObsidianEngine.h"
#include "ObsidianAudio.h"
#include "StudioResources.h"
namespace studio::obsidian {
juce::var factoryPreset(int index);
int factoryPresetCount();
int factoryPresetIndex(const juce::String& id);
juce::Result parsePatch(const juce::var&, Plan&, juce::String&);
class Plugin final : public tracktion::Plugin, public InstrumentDiagnostics, private juce::Timer
{
public:
    static constexpr auto xmlTypeName = "studioObsidian";
    explicit Plugin (const tracktion::PluginCreationInfo&);
    ~Plugin() override;
    juce::String getName() const override { return "Studio Obsidian"; }
    juce::String getVendor() override { return "Studio"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getName(); }
    bool isSynth() override { return true; }
    bool takesMidiInput() override { return true; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    bool noTail() override { return false; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    int getNumOutputChannelsGivenInputs (int n) override { return juce::jmax (2, n); }
    BusLayout getBusses() const override;
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer (const tracktion::PluginRenderContext&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    juce::Result selectFactory (const int index);
    juce::Result importAudio(const juce::File&,const AudioImportOptions&);
    juce::Result loadPreset (const juce::File&);
    juce::Result prepareAlchemy(const juce::File&,juce::var&,juce::String&) const;
    juce::Result importAlchemy(juce::var);
    juce::Result savePreset (const juce::File&);
    juce::Result editPatch (juce::var changed, bool rebuild);
    const juce::var& getPatch() const;
    juce::String presetName() const;
    juce::String factoryID() const;
    juce::String warning() const { return problem; }
    unsigned changeCount() const { return revision; }
    bool dirty() const;
    bool isUserPreset() const;
    void preview (int key, int velocity);
    bool noteActive (int note) const noexcept;
    InstrumentDiagnosticSnapshot resourceSnapshot() const override;
    static constexpr int sceneCount=8, sceneParameterCount=9;
    bool hasScene(int index) const;
    juce::Result captureScene(int index);
    juce::Result clearScene(int index);
    bool morphScenes(float x,float y);
    static constexpr int scopeSize=128;
    bool readScope(std::array<float,scopeSize>& left,std::array<float,scopeSize>& right,unsigned& version) const noexcept;

private:
    struct Fade {
        std::shared_ptr<Runtime> engine;
        Plan plan;
        int position=0; // Audio-owner only. Continuous snapshots share this object, never copy its cursor.
    };
    struct Bank
    {
        Plan plan;
        std::shared_ptr<Runtime> engine;
        double rate = 0;
        std::shared_ptr<Fade> fade;
        std::uint64_t serial=0;
    };
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void restore();
    juce::Result commit (juce::var, bool rebuild, const juce::File& base);
    juce::Result build (const juce::var&, bool rebuild, const juce::File&, std::unique_ptr<Bank>&, juce::String& warning);
    void publish (std::unique_ptr<Bank>);
    void timerCallback() override;
    juce::File projectDirectory() const;

    juce::var document;
    juce::String problem;
    unsigned revision = 0;
    bool writing = false;
    mutable std::mutex publicationMutex; // Only graph preparation and the message thread take this lock.
    std::unique_ptr<const Bank> current;
    std::vector<std::unique_ptr<const Bank>> retired;
    std::atomic<const Bank*> published { nullptr }, borrowed { nullptr };
    std::atomic<double> rate { 44100 };
    std::atomic<bool> resetPending { false };
    bool wasPlaying = false;
    double expectedPosition=std::numeric_limits<double>::quiet_NaN();
    tracktion::AutomatableParameter::Ptr outputTrim;
    tracktion::AutomatableParameter::Ptr macroOffset;
    std::array<std::atomic<std::uint64_t>, 2> noteBits {};
    std::array<int, 128> previewQueue {};
    std::atomic<unsigned> sent { 0 }, received { 0 };
    std::atomic<bool> overflow { false };
    juce::CachedValue<float> trimValue, macroValue;
    std::array<tracktion::AutomatableParameter::Ptr,5> evolutionParameters;
    std::array<juce::CachedValue<float>,5> evolutionValues;
    std::uint64_t nextSerial=0, audioSerial=0;
    std::array<std::array<int,128>,16> down{}, held{}, cc{}; // Audio-owner MIDI chase for live patch replacement.
    std::array<int,16> bends{}, pressures{};
    void clearPerformance() noexcept;
    void rememberMidi(int,int,int) noexcept;
    std::array<std::array<std::uint64_t,128>,16> ages{};
    std::uint64_t noteSequence=0;
    void replayPerformance(Runtime&,const Plan&) noexcept;
    std::array<tracktion::AutomatableParameter::Ptr,3> blendParameters;
    std::array<juce::CachedValue<float>,3> blendValues;
    std::array<std::array<float,scopeSize>,2> scopeCapture{};
    std::array<std::array<std::atomic<float>,scopeSize>,2> scopePublished{};
    std::atomic<unsigned> scopeVersion{0};
    int scopeCursor=0,scopeDecimation=0; // Audio-owner only.
    std::atomic<unsigned> reportedVoices{0}, peakVoices{0}, reportedSources{0};
};

void registerPlugin(tracktion::Engine&);
int runObsidianIntegrationTest();
#if STUDIO_SPATIAL_TESTS
bool verifyObsidianEditor(tracktion::Plugin::EditorComponent&,const juce::File&);
#endif
}


