// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <bitset>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include "SamplerStream.h"
#include "SamplerModulation.h"
#include "SamplerTimbre.h"
#include "StudioFxCore.h"
#include <limits>

namespace studio::sampler
{
constexpr int maxVoices = 128, maxZones = 16384, maxGroups = 512, maxSequences = 1024;
constexpr int previousSequenceCapacity = 128;
constexpr std::size_t maxSampleBytes = 64 * 1024 * 1024;
constexpr std::size_t maxBankBytes = 256 * 1024 * 1024;

struct Sample
{
    double rate = 0;
    std::int64_t sourceBytes = -1, sourceTime = 0;
    int rootNote = -1; // Verified file metadata, not acoustic pitch analysis.
    int embeddedLoopStart = -1, embeddedLoopEnd = -1; // exclusive end; forward WAV smpl loop
    std::vector<float> left, right;
    // For streamed recordings the vectors contain the immutable attack
    // preload, not the entire recording. Existing short/fixture samples
    // keep their original fully resident representation.
    int totalFrames = 0;
    std::shared_ptr<StreamCache> stream;
    int frameCount() const noexcept { return totalFrames > 0 ? totalFrames : static_cast<int> (left.size()); }
    bool stereo() const noexcept { return ! right.empty(); }
    std::size_t residentBytes() const noexcept { return (left.size() + right.size()) * sizeof (float); }
    std::size_t cacheBytes() const noexcept { return stream ? stream->bytes() : 0; }
    std::size_t bytes() const noexcept { return residentBytes() + cacheBytes(); }
    bool readFrame (int frame, StreamCache::Cursor& cursor, float& l, float& r, bool offline) const noexcept
    {
        if (frame < 0 || frame >= frameCount()) return false;
        if (static_cast<std::size_t> (frame) < left.size())
        {
            l = left[static_cast<std::size_t> (frame)];
            r = stereo() ? right[static_cast<std::size_t> (frame)] : l;
            return true;
        }
        return stream && cursor.read (*stream, frame, l, r, offline);
    }
    bool readPair (int first, int next, StreamCache::Cursor& primary, StreamCache::Cursor& secondary,
                   float& al, float& ar, float& bl, float& br, bool offline) const noexcept
    {
        if (stream && first >= 0 && next >= 0
            && static_cast<std::size_t>(first) >= left.size()
            && static_cast<std::size_t>(next) >= left.size())
            return primary.readPair (*stream, first, next, secondary, al, ar, bl, br, offline);
        // Includes the immutable preload and its boundary with streamed data.
        const bool firstOK = readFrame (first, primary, al, ar, offline);
        const bool nextOK = readFrame (next, secondary, bl, br, offline);
        return firstOK && nextOK;
    }
};

// Optional imported per-region parameters. Legacy Studio instruments keep
// their original global envelopes, linear velocity and native fade controls.
struct SfzRegion
{
    bool enabled = false, sustainLoop = false, powerFade = true;
    float attack = 0, decay = 0, sustain = 1, release = 0.001f;
    float velocityTrack = 100, pan = 0;
    struct EnvelopeShape
    {
        float attack = 0, decay = 0, release = 0;
        bool operator== (const EnvelopeShape&) const = default;
        bool active() const noexcept { return *this != EnvelopeShape {}; }
    } shape;
    bool pianoControls = false, pianoReleaseSample = false;
    float pianoCrossfadeDepth = 0;
    float hold = 0, lowpassHz = 0; // Optional G1.7 imported region fields.
    bool cc1GainEnabled = false;
    int cc1Default = 0;
    float cc1SmoothMs=5.f;
    bool cc21ReleaseEnabled=false;
    int cc21Default=0;
    std::array<float,128> cc21ReleaseSeconds{};
    std::array<float,128> cc1Gain {}; // G1.9: native linear amplitude lookup.
    int transpose = 0, keyTrack = 100;
    int fadeInLow = 0, fadeInHigh = 0, fadeOutLow = 127, fadeOutHigh = 127;
    bool sourceBend=false;
    int bendUpCents=200,bendDownCents=-200;
    float sourceGainDb=0; // Imported gain above legacy zone slider range.
    int sourcePolyGroup=0,sourcePolyphony=0,sourceNotePolyphony=0; // Source group, not articulation or RR.
    // NL7.4.8 release-trigger decay: three dB/second rates and two
    // successive segment durations (seconds). Default is inert.
    std::array<float,5> releaseDecay{};
    ModProgram mod;
    TimbreSpec timbre;
};

struct ControllerCrossfade
{
    int number = -1, low = 0, high = 127;
    bool falling = false;

    bool operator==(const ControllerCrossfade&) const = default;
    bool valid() const noexcept { return number >= -1 && number <= 127 && low >= 0 && low < high && high <= 127; }
    float gain(int value) const noexcept
    {
        const float mix = value <= low ? 0.f : value >= high ? 1.f : float(value - low) / float(high - low);
        return falling ? 1.f - mix : mix;
    }
};

inline constexpr int maxControllerFades = 8;
using ControllerFades = std::array<ControllerCrossfade, maxControllerFades>;

struct Zone
{
    int root = 60, low = 0, high = 127, soft = 1, hard = 127;
    float gainDb = 0, cents = 0;
    bool oneShot = false, loop = false;
    bool reverse = false, pingPong = false;
    int start = 0, end = 0; // Zero end means the complete sample (legacy presets).
    int loopStart = 0, loopEnd = 0, group = 0; // End is exclusive, group zero layers.
    int sequenceLength=0,sequencePosition=0; // Explicit positions can contain multiple simultaneous layers.
    int folder = 0, loopCrossfade = -1; // -1 preserves legacy 64-frame smoothing.
    int splitStart=0, splitEnd=0; // optional physical continuation after exclusive attack end
    int fadeIn = 0, fadeOut = 0; // Velocity steps inside the zone range.
    ControllerFades controllerFades;
    int offsetController = -1, offsetDepth = 0, offsetDefault = 0; // Trigger-time linear MIDI CC or velocity 131, in frames.
    int randomOffsetDepth = 0; // SFZ extended source 135: signed unipolar random offset at trigger.
    int sourceOffsetDepth = 0, sourceOffsetDefault = 64; // GPO5 GUI Offset (260); not an external MIDI CC.
    int chokeGroup=0, offBy=0; // Independent of articulation folder and sequence.
    float chokeSeconds=.01f; // Native timed linear fade; zero uses a one-frame cutoff.
    bool silentTrigger=false; // Source zero-amplitude choke: event only, no allocated voice.
    double randomLow=0,randomHigh=1; // Shared event random gate; defaults are inert.
    std::shared_ptr<const Sample> sample;
    SfzRegion sfz;
};

enum class GroupTrigger { normal, keyswitch, controller };
constexpr int maxAdditionalConditions = 8;
struct CcCondition
{
    int controller = 0, low = 0, high = 127;
    int initial = -1; // Authored set_cc default before first received MIDI; -1 retains legacy state.
    bool operator== (const CcCondition&) const = default;
};
using GroupMask = std::bitset<maxGroups>;
struct Group
{
    int id = 0;
    GroupTrigger trigger = GroupTrigger::normal;
    int key = 24, controller = 20, ccLow = 0, ccHigh = 127;
    int channel = 0; // Zero accepts any MIDI channel; otherwise 1-16.
    bool mute = false, solo = false, releaseTrigger = false;
    int switchDefault = -2; // -2 legacy first switch; -1 no initial switch.
    int keyHigh = -1; // -1 keeps the legacy single-note condition.
    int switchLow = -1, switchHigh = -1; // Optional consumed switch-note domain.
    bool releaseKey = false; // Physical key-up, independent of sustain.
    std::array<CcCondition,maxAdditionalConditions> extraCc {};
    int extraCcCount = 0;
    int ccInitial = -1;
    int noteOverlap = -1; // -1 any, 0 detached, 1 another physical note held.
};
bool validGroup (const Group&) noexcept;
float velocityWeight (const Zone&, int velocity) noexcept;

// Piano is an explicit native policy, not an ARIA virtual-controller mapping.
enum class PedalMode { sustain=0, disabled=1, legato=2, piano=3, liveLayers=4 };
struct Settings
{
    float attack = 0.005f, decay = 0.12f, sustain = 1.0f, release = 0.12f;
    float gainDb = -9, semitones = 0, bendRange = 2;
    int polyphony = 32;
    PedalMode pedalMode = PedalMode::sustain;
    float pianoReleaseVolume = 127, pianoReleaseDecay = 44, pianoCrossfade = 63.5f, pianoDynamicRange = 63.5f;
    bool pianoDecayAvailable = false;
    std::array<float, 128> pianoDecayTimes {};
    float eqHz = 1000.f, eqDb = 0.f, eqQ = 1.f; // Instrument output bell; 0 dB is transparent bypass.
    float velocityVolumeAmount = 100.f; // Percent of the original strike-velocity gain response.
    static constexpr float maxModWheelDepthDb = 48.f;
    float modWheelDepthDb = 0.f; // CC1 attenuation at zero; 127 always leaves gain unchanged.
    int sourceOffsetOverride = -1; // -1 restores each zone's authored default, 0..127 overrides.
};

enum class ZoneEvent { attack, release, keyRelease };

struct Bank
{
    Settings settings;
    std::vector<Zone> zones;
    std::vector<Group> groups;
    std::uint64_t sampleRevision = 0, switchRevision = 0;
    using NoteIndex = std::array<std::vector<std::uint16_t>,128>;
    std::array<NoteIndex,3> eventZones;
    std::array<int,maxGroups> groupPositions {};
    std::array<std::uint16_t,128> switchChannels {};
    // Studio C-1 aliases (MIDI 0..11). Authoring pitches remain intact.
    std::array<std::array<int,12>,16> switchAliases {};
    bool shareOmniLiveSwitches = false;
    std::vector<std::size_t> releaseGroupPositions;
    // Prepared off-thread. Only simple controller-gated sustained groups
    // are eligible for the explicit native live-layer policy.
    GroupMask liveLayerGroups;
    std::array<GroupMask,120> liveLayerControllers {};
    std::bitset<128> crossfadeControllers;
    bool hasSoloGroup = false;
    bool indexed = false;
    void buildIndex(); // Writer thread only; immutable after publication.
};

bool validMapping (const Zone&) noexcept;
bool validStartRange (const Zone&) noexcept;
std::int64_t minimumOffsetStart (const Zone&) noexcept;
std::int64_t maximumOffsetStart (const Zone&) noexcept;
bool validLoop (const Zone&, int frames) noexcept;

class Engine
{
public:
    void prepare (double rate) noexcept;
    void use (const Bank&) noexcept;
    void panic() noexcept;
    void midi (int status, int data1, int data2, bool sharedLive=false) noexcept;
    void preview (int source, int channel, int note, int velocity, int zone = -1, int first = -1, int end = -1) noexcept;
    void render (float* left, float* right, int frames, bool offline = false) noexcept;
    void publishMeters() noexcept;
    bool hybridSwitchMatches(int note, int channel) const noexcept;
    unsigned activeVoices() const noexcept { return active.load (std::memory_order_relaxed); }
    unsigned peakVoices() const noexcept { return peak.load (std::memory_order_relaxed); }
    std::uint64_t streamingMisses() const noexcept { return liveMisses.load (std::memory_order_relaxed); }
    std::uint64_t voiceSteals() const noexcept { return stolenVoices.load (std::memory_order_relaxed); }
    void resetPeakVoices() noexcept { resetPeak.store (true, std::memory_order_relaxed); }
    bool noteActive (int note) const noexcept;
    double meterSampleRate() const noexcept { return publishedRate.load(std::memory_order_relaxed); }
    int controllerValue(int cc) const noexcept { return cc >= 0 && cc < 128 ? controllerMeters[size_t(cc)].load(std::memory_order_relaxed) : 0; }
    int activeKeyswitch (int channel) const noexcept { return channel >= 1 && channel <= 16 ? keyMeters[static_cast<std::size_t> (channel - 1)].load (std::memory_order_relaxed) : -1; }

private:
    struct Channel
    {
        float volume = 1, expression = 1, bend = 0, modulation = 0, pressure = 0;
        bool pedal = false, modulationReceived = false, releaseReceived=false;
        float modWheelGain = 1.f;
        float overlapGain=1.f; // G1.11: smooth channel-level legato overlap compensation.
        int selectedKey = -1;
        std::array<unsigned char, 128> cc {}, polyPressure {};
        std::bitset<128> received {};
        int lastMusicalNote=-1, keyDelta=0;
    };

    struct Voice
    {
        const Sample* sample = nullptr;
        int channel = 0, note = 0, source = 0;
        float velocityGain = 0, level = 0, releaseStep = 0;
        float streamGain = 1, lastLeft = 0, lastRight = 0;
        float controllerGain = 1;
        ControllerFades controllerFades;
        float controllerFadeGain = 1;
        bool controllerFadesActive = false;
        // Native piano only: independent retrike damping, not the
        // programmed envelope or the track volume.
        float pianoGain = 1, pianoTarget = 1, pianoStep = 0;
        int strikeVelocity=0, keyDelta=0;
        std::array<float,modParamCount> modValues{};
        std::array<float,modRoutes> modCurrent{};
        std::array<ModLfoState,modLfos> modLfoState{};
        std::array<ModEgState,modEnvelopes> modEgState{};
        TimbreState timbreState;
        SfzRegion sfz;
        double position = 0, baseStep = 0;
        std::uint64_t age = 0;
        bool down = false, oneShot = false, loop = false, muted = false;
        bool reverse=false, pingPong=false, pingBackward=false;
        int reverseStart=0;
        int end = 0, loopStart = 0, loopEnd = 0, blend = 0, folder = 0, previewFrames = 0;
        int splitStart=0, splitEnd=0; // pending splice; cleared after transition
        double holdFrames = 0;
        double envelopeFrame = 0, shapedReleaseFrames = 0;
        float releaseStart = 0, pianoTailGain = 1;
        float filterL = 0, filterR = 0;
        float lastOutputL=0, lastOutputR=0, exitL=0, exitR=0;
        int exitFrames=0, exitTotal=0;
        bool orchestral=false, authoredLegato=false, sourceReleaseTrigger=false;
        int chokeGroup=0, offBy=0;
        float chokeSeconds=.01f;
        enum Stage { attack, hold, decay, sustain, release } stage = attack;
    };

    struct Held { GroupMask mask {}; unsigned char velocity = 0; bool pending = false, keyReleased = false; double started = 0; };
    using HeldNotes = std::array<std::array<std::array<Held, 128>, 16>, 4>;
    // Engine construction is off-thread. Large release masks stay off the callback stack.
    std::unique_ptr<HeldNotes> held = std::make_unique<HeldNotes>();
    std::array<Channel, 16> channels {};
    std::array<Voice, maxVoices> voices {};
    std::array<std::uint32_t, maxSequences + 1> roundRobin {};
    std::array<std::atomic<std::uint64_t>, 2> notes {};
    std::array<std::atomic<int>, 16> keyMeters {};
    std::array<std::atomic<int>, 128> controllerMeters {};
    std::atomic<double> publishedRate { 44100 };
    std::atomic<unsigned> active { 0 }, peak { 0 };
    std::atomic<bool> resetPeak { false };
    std::atomic<std::uint64_t> liveMisses { 0 }, stolenVoices { 0 };
    const Bank* bank = nullptr; // Borrowed only during the current render call.
    std::uint64_t age = 0, revision = 0;
    std::uint32_t offsetRng = 0x9e3779b9u, gateRng = 0x85ebca6bu;
    double outputRate = 44100, vibratoPhase = 0, renderedSeconds = 0;
    float instrumentGain = 0;
    std::array<float,128> modWheelAmplitude {};
    std::array<studio::fx::Biquad, 2> instrumentEq {};
    bool instrumentEqEnabled = false;
    float eqHz = 0, eqDb = 0, eqQ = 0;
    void renderDry(float*, float*, int, bool) noexcept;
    Settings settings;
    std::array<const Group*,maxGroups> groupLookup {};
    bool anySolo = false;
    bool cc1UsedForFade = false;

    const Group* groupFor (int id) const noexcept;
    bool audible (int id) const noexcept;
    bool groupMatches (const Group&, int channel, bool deferPianoPedals = false, bool noteOverlap = false) const noexcept;
    bool pianoReleasePedalsMatch (const Group&, int channel) const noexcept;
    GroupMask matchingLiveLayers (int channel, const GroupMask&) const noexcept;
    void updateLiveLayers (int channel, const GroupMask& before, const GroupMask& after) noexcept;
    bool controlNote (int channel, int note, bool on) noexcept;
    void releaseSamples (int source, int channel, int note, bool keyOnly = false) noexcept;
    void playZones (int source, int channel, int note, int velocity, bool releasing, const GroupMask& mask, bool legato = false, float inheritedReleaseGain = -1, bool keyOnly = false, double releaseAge = 0, bool noteOverlap = false) noexcept;
    void start (int source, int channel, int note, int velocity) noexcept;
    void stop (int source, int channel, int note) noexcept;
    float modulationValue(const ModRoute&,const Voice&,const Channel&) const noexcept;
    void release (Voice&) noexcept;
    void trigger (const Zone&, int source, int channel, int note, int velocity, bool releasing = false, int first = -1, int end = -1, bool direct = false, bool legato = false, float inheritedReleaseGain = -1, bool liveLayerStart = false, double releaseAge = 0) noexcept;
};
}
