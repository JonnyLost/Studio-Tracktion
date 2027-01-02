// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "SamplerEngine.h"
#include "ObsidianEngine.h"
#include "SamplerEffectsDsp.h"
#include "SamplerInstrumentDesign.h"
#include <mutex>
#include "SampleSources.h"
#include "StudioResources.h"
#include "ArticulationMappings.h"
#include <map>
#include <string>

namespace studio::sfz { struct Document; struct SourceSyntax; }

namespace studio::sampler
{
// Shared document limits: assembly, registration and playback must agree.
inline constexpr int legacyPresetBytes = 40 * 1024 * 1024;
inline constexpr int maxPresetBytes = 128 * 1024 * 1024; // Schema 14: 8,192 modulation-heavy regions.
inline int presetByteLimit(const juce::XmlElement& xml)
{
    return xml.getIntAttribute("version") >= 14 ? maxPresetBytes : legacyPresetBytes;
}
struct SampleZone
{
    juce::File file;
    Zone mapping;
    juce::String problem;
    int folder = 0; // Organizational group, independent of legacy round-robin IDs.
    std::optional<SoundFontSample> soundFont;
    juce::String alchemyPath;
};

struct InstrumentGroup
{
    int id = 0; juce::String name { "Main" };
    Group playback;
};

// Extracted WAV files are staged in a unique directory. The import review
// owns this object; cancellation removes only its own uncommitted files.
// Accepted media stays on disk for undo, presets and project reopen.
struct BankImportMedia
{
    juce::File directory, parent; // optional caller-selected library root
    bool keep = false;
    ~BankImportMedia() { if (! keep && directory.isDirectory()) directory.deleteRecursively(); }
};
struct BankProgram
{
    juce::String name;
    int bank = 0, number = 0;
    bool drums = false;
};

struct HybridLayer
{
    juce::String factoryId; // Empty disables the synth layer.
    float levelDb = -18.f;
    int low = 0, high = 127, cc = -1, keyswitch = -1;
};

struct LayerMix
{
    float samplesLevelDb = 0.f;
    float samplesPan = 0.f, synthPan = 0.f, masterPan = 0.f;
    bool operator== (const LayerMix&) const = default;
};

struct Instrument
{
    juce::String name { "Studio Sampler" }, preset;
    bool dirty = false;
    bool compactStreaming = false; // Explicit native preset layout preference.
    juce::String sourceLibrary, sourceInstrument;
    std::optional<std::array<float,2>> sourceStageHint; // normalized native x/depth; user opt-in placement
    Settings settings;
    HybridLayer hybrid;
    LayerMix mix;
    FxRack fxRack;
    InstrumentDesign design;
    std::vector<SampleZone> zones;
    std::vector<InstrumentGroup> groups { {} };
};

// Pure project sample preparation. Worker owns entries until it publishes
// completion; only the message thread consumes them after joining.
class ProjectSamplePreparation
{
public:
    struct Entry
    {
        juce::String raw, error;
        Instrument instrument;
    };
    struct Progress
    {
        int total=0, completed=0, regions=0, regionsCompleted=0;
        juce::String name;
    };
    juce::Result prepare(const juce::File& project, const juce::File& catalog,
                         std::atomic<bool>& cancelled);
    Progress progress() const;
    bool matchesProject(const juce::File&) const;
    const juce::XmlElement* projectDocument() const noexcept { return document.get(); }
    int reusedCount() const noexcept { return reused; }
    int directoryMissCount() const noexcept {return directoryMisses;}
    int stateMissCount() const noexcept {return stateMisses;}
    struct Timings { double xmlMs=0, discoveryMs=0, definitionMs=0, samplesMs=0; };
    Timings timings() const noexcept { return measured; } // read only after worker join
    bool consume(const juce::String& raw, const juce::File& base,
                 Instrument&, juce::String& error);
private:
    juce::File source;
    juce::int64 size=0, modified=0;
    std::vector<Entry> entries;
    std::unique_ptr<juce::XmlElement> document;
    int reused=0,directoryMisses=0,stateMisses=0;
    Timings measured;
    mutable juce::CriticalSection progressLock;
    juce::String currentName;
    std::atomic<int> total{0}, completed{0}, regions{0}, regionsCompleted{0};
};

// Only active during synchronous message-thread Edit construction. The
// worker never creates or edits Tracktion objects.
class ScopedProjectSamplePreparation
{
public:
    explicit ScopedProjectSamplePreparation(ProjectSamplePreparation*);
    ~ScopedProjectSamplePreparation();
    ScopedProjectSamplePreparation(const ScopedProjectSamplePreparation&)=delete;
    ScopedProjectSamplePreparation& operator=(const ScopedProjectSamplePreparation&)=delete;
private:
    ProjectSamplePreparation* previous;
};

struct GuidedBuild
{
    enum class Layout { pitched, percussion };
    enum class Playback { held, oneShot, embeddedLoop };
    juce::String name;
    Layout layout = Layout::pitched;
    Playback playback = Playback::held;
    int firstNote = 60; // explicit root for a single unknown recording, or first drum key
    bool spread = true, roundRobin = false;
};

class Plugin final : public tracktion::Plugin, public InstrumentDiagnostics, private juce::Timer
{
public:
    static constexpr auto xmlTypeName = "studioNativeSampler";
    explicit Plugin (const tracktion::PluginCreationInfo&);
    ~Plugin() override;

    juce::String getName() const override { return "Studio Sampler"; }
    juce::String getVendor() override { return "Studio"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Studio Sampler"; }
    bool isSynth() override { return true; }
    bool takesMidiInput() override { return true; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    bool noTail() override { return false; }
    double getTailLength() const override { return rackTail.load(std::memory_order_relaxed); }
    double getLatencySeconds() override { return rackLatency.load(std::memory_order_relaxed); }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    int getNumOutputChannelsGivenInputs (int n) override { return juce::jmax (2, n); }
    BusLayout getBusses() const override;
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer (const tracktion::PluginRenderContext&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    const Instrument& instrument() const { return model; }
    unsigned changeCount() const { return modelRevision; }
    juce::String stateError() const { return restoreError; }
    bool sendArticulation (const studio::ArticulationMapping&);
    int activeKeyswitch (int channel) const { return renderer.activeKeyswitch (channel); }
    bool articulationActive(const studio::ArticulationMapping&,int previewChannel) const;
    std::array<juce::String,12> keyboardSwitchNames(int channel) const;
    std::vector<studio::ArticulationMapping> noteArticulations(int channel) const;
    int authoredSwitchForInput(int channel,int note) const noexcept;
    void clearNoteArticulationChase() noexcept;
    void queueNoteArticulationChase(int channel,int note);
    bool noteActive (int note) const { return renderer.noteActive (note); }
    double meterSampleRate() const noexcept { return renderer.meterSampleRate(); }
    int controllerValue(int cc) const noexcept { return renderer.controllerValue(cc); }
    void previewController (int channel, int cc, int value);
    void preview (int source, int channel, int note, int velocity, int zone = -1, int first = -1, int end = -1);
    void previewRange (int zone, int first, int end);
    juce::Result loadSample (const juce::File&, int replace = -1);
    void removeZone (int);
    void duplicateZone (int);
    void editGroups (std::vector<InstrumentGroup>);
    std::vector<studio::ArticulationMapping> articulations() const;
    static juce::Result prepareGuided(const GuidedBuild&, const juce::Array<juce::File>&, Instrument&, juce::String&,
                                      std::atomic<bool>* cancelled = nullptr, std::atomic<int>* progress = nullptr);
    static juce::Result prepareAlchemy(const juce::File&, Instrument&, juce::String&, std::atomic<bool>* cancelled = nullptr);
    static juce::Result prepareImport (Instrument initial, const juce::Array<juce::File>& paths, bool automatic, Instrument&, juce::String& summary, std::atomic<bool>* cancelled = nullptr, std::atomic<int>* progress = nullptr);
    struct SfzRecovery
    {
        bool allowPartial = false;
        std::function<bool(const juce::File&)> permits;
        std::function<juce::Result(const juce::File&, juce::File&)> installSample;
        std::function<juce::File(const juce::File&)> resolveDefinition;
        std::map<std::string, std::string> installationMacros;
        bool fluteDynamicsFallback = false; // Explicitly scoped GPO4 bank approximation.
        std::function<juce::Result(studio::sfz::Document&)> reviewSourceRepair; // Local evidence only; no source mutation.
        const studio::sfz::SourceSyntax* sourceSyntax = nullptr;
        bool controllerOffsets = false;
        bool extendedSourceVolume = false; // GPO5 review: retain authored gain using existing source headroom.
        bool gpo5OffsetControl = false; // Scoped vendor GUI parameter 260 mapping.
        bool compactStreaming = false; // Review-only dense sample collection.
        bool planOffsetPreloads = false; // One immutable maximum prefix per recording during import.
        bool mergeCompleteSequenceScopes = false; // Review-only fallback, still require complete equal coverage.
        bool worldReviewed = false; // Exact World Standard bank note-overlap review.
        bool combReviewed = false; // COMB audited EQ2 and percussion review.
        bool jabbReviewed = false; // JABB Standard review: audited choke, random gates and wider modulation bounds.
        bool ioReviewedCutoff = false; // Exact IO Standard bank, restore authored CC25 filter default.
        bool gosExpression = false; // Explicit standalone GOS profile; preserve authored gate defaults.
        bool reviewedPiano = false; // Exact local attack-only piano mapping, native damper policy.
    };
    static juce::Result prepareSfz (const juce::File&, const Instrument& cache, Instrument&, juce::String& report,
                                   std::atomic<bool>* cancelled = nullptr, std::atomic<int>* progress = nullptr,
                                   const SfzRecovery* recovery = nullptr);
    // Worker-local shared index for batches using one explicit recording root.
    struct ExsBatchIndex
    {
        juce::File root;
        std::map<juce::String, std::vector<juce::File>> files;
        bool indexed = false, truncated = false;
    };
    struct ExsImportSummary { int playable = 0, unavailable = 0, omitted = 0; };
    static juce::Result prepareExs (const juce::File&, const juce::File& sampleRoot, const Instrument& cache,
                                   Instrument&, juce::String& report, std::atomic<bool>* cancelled = nullptr,
                                   std::atomic<int>* progress = nullptr, ExsImportSummary* summary = nullptr,
                                   ExsBatchIndex* batchIndex = nullptr);
    static juce::Result prepareXmlInstrument (const juce::File&, const Instrument& cache, Instrument&,
        juce::String& report, BankImportMedia&, std::atomic<bool>* cancelled = nullptr, std::atomic<int>* progress = nullptr);
    static juce::Result catalogSoundBank (const juce::File&, std::vector<BankProgram>&,
                                          std::atomic<bool>* cancelled = nullptr);
    static juce::Result prepareSoundBank (const juce::File&, int programIndex, Instrument&, juce::String& report,
                                          BankImportMedia&, std::atomic<bool>* cancelled = nullptr,
                                          std::atomic<int>* progress = nullptr);
    void moveZone (int, int folder);
    juce::Result proposeImport (const juce::Array<juce::File>&, bool automatic, Instrument&, juce::String& summary);
    void commitImport (Instrument next, bool dirty = true) { change (std::move (next), dirty); }
    static juce::Result prepareSample (Instrument initial, const juce::File&, int replace, Instrument&, std::atomic<bool>* cancelled = nullptr);
    static juce::Result preparePreset (const juce::File&, const Instrument& cache, Instrument&, std::atomic<bool>* cancelled = nullptr);
    struct ArticulationChoice
    {
        int key = -1; // -1: a preset with no authored keyswitches
        juce::String name;
    };
    static std::vector<ArticulationChoice> articulationChoices (const Instrument&);
    static std::vector<int> articulationNotes (const Instrument& destination, const Instrument& source);
    static juce::Result readArticulationSource (const juce::File&, Instrument&);
    static juce::Result prepareArticulationImport (const Instrument& destination, const Instrument& source,
        int sourceKey, int targetKey, Instrument&, juce::String& summary,
        std::atomic<bool>* cancelled = nullptr, std::atomic<int>* progress = nullptr);
    juce::Result editHybrid(HybridLayer);
    juce::Result editLayerMix(LayerMix);
    juce::Result editFxRack(FxRack);
    const FxSlot* effectTarget(const DesignFxTarget&) const;
    juce::Result editEffectControl(const DesignFxTarget&,float value);
    juce::Result editInstrumentDesign(InstrumentDesign, std::optional<unsigned> expectedRevision = {});
    void undoMapping (bool redo);
    void editZone (int, const Zone&);
    juce::Result editZones (const std::vector<std::pair<int, Zone>>&);
    void editSettings (const Settings&);
    void rename (juce::String);
    static juce::Result writeConvertedPreset (const Instrument&, const juce::File&);
    juce::Result savePreset (const juce::File&);
    juce::Result loadPreset (const juce::File&);
    InstrumentDiagnosticSnapshot resourceSnapshot() const override;
    void resetResourceDiagnostics() override;
    juce::Result verifyStreamSources (bool checkOfflineErrors) const;

private:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void loadState();
    void change (Instrument, bool markDirty, bool designOnly = false);
    void publish (Instrument);
    void timerCallback() override;
    juce::File projectDirectory() const;
    InstrumentDiagnosticSnapshot resourceTotals() const;
    InstrumentDiagnosticSnapshot diagnosticBaseline;
    std::uint64_t diagnosticRevision = 0;

    Instrument model;
    juce::String restoreError;
    unsigned modelRevision = 0;
    std::uint64_t sampleRevision = 0, switchRevision = 0;
    bool writing = false;
    std::size_t loadedBytes = 0;
    unsigned loadedSamples = 0;

    struct RenderBank : Bank
    {
        HybridLayer hybrid;
        LayerMix mix;
        FxRack rack;
        FxRoomPlans rooms;
        std::shared_ptr<obsidian::Runtime> synth;
        std::shared_ptr<FxRackRuntime> effects;
        float outputDb=-9.f;
        bool useMixer=false;
    };
    void publishRenderBank(std::unique_ptr<RenderBank>);
    static std::shared_ptr<obsidian::Runtime> makeHybridRuntime(const HybridLayer&, double);
    std::mutex bankWriter;
    double hybridRate = 44100.0;
    std::atomic<double> rackLatency {0.0}, rackTail {0.0};
    std::unique_ptr<tracktion::tempo::Sequence> rackTempo;
    std::array<int,128> hybridControllers {}; // Render thread only.
    Engine renderer;
    double rate = 44100;
    bool wasPlaying = false;
    std::atomic<bool> needsReset { false };

    // One render reader, one message-thread writer. Retired banks are freed
    // only by the writer, after the reader has stopped borrowing them.
    std::unique_ptr<const RenderBank> current;
    std::unique_ptr<const RenderBank> retired;
    std::atomic<const RenderBank*> published { nullptr }, borrowed { nullptr };

    struct Preview { int source, channel, note, velocity, zone; std::uint64_t revision; int first = -1, end = -1, status = 0; std::uint64_t bindingRevision = 0; };
    static constexpr int controllerPreviewSource = 4;
    static constexpr unsigned queueSize = 128;
    std::array<Preview, queueSize> queue {};
    std::atomic<unsigned> writeIndex { 0 }, readIndex { 0 };
    std::atomic<bool> previewOverflow { false };
    // One pending, revision-bound switch per MIDI channel. Published by
    // the UI before Play and consumed after reset in a playing callback.
    std::array<std::atomic<std::uint64_t>,16> noteArticulationChase {};
};

juce::String instrumentDocument (const Instrument&, const juce::File& base);
juce::Result readInstrumentDocument (const juce::String&, const juce::File& base, Instrument&);
juce::Result readProjectInstrumentDocument (const juce::String&, const juce::File& base, Instrument&,
                                            const juce::File& registrationCatalog);
juce::Result writeImportedPreset (Instrument, const juce::File&, std::atomic<bool>& cancelled);
void registerPlugin (tracktion::Engine&);
}
