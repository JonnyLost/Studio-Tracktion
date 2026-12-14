// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <mutex>
#include "AudioWaveform.h"

namespace studio::audio
{
struct SourceIdentity
{
    juce::int64 bytes = -1, modifiedMillis = 0;
    bool operator== (const SourceIdentity&) const = default;
};

struct WaveformResult
{
    enum class Status { loading, ready, missing, unreadable, unsupported };
    Status status = Status::loading;
    double sampleRate = 0;
    Frame frames = 0;
    int channels = 0, bits = 0, percent = 0;
    juce::String format;
    std::shared_ptr<const Envelope> envelope;
    std::shared_ptr<const LevelAnalysis> levels;
    FrameRange analysedRange;
    SourceIdentity sourceIdentity;
};

// Jobs own a read-only source descriptor and a result slot. They never access
// an Edit, transport, component or message-thread-owned AudioFormatReader.
class WaveformRequest
{
public:
    enum class Purpose { waveform, levels };
    ~WaveformRequest() { clear(); }

    void clear();
    void start (juce::ThreadPool&, juce::File, FrameRange requested = {}, Purpose = Purpose::waveform,
                std::optional<SourceIdentity> expectedSource = {});
    WaveformResult result() const;

    static constexpr Frame maxDetailFrames = 262144;

private:
    struct State
    {
        std::atomic<bool> cancelled { false };
        std::mutex mutex;
        WaveformResult result;
        void decode (const juce::File&, FrameRange, Purpose, std::optional<SourceIdentity>);
        void publish (WaveformResult);
    };
    std::shared_ptr<State> state;
};
}
