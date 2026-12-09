// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <mutex>
#include "AudioWaveform.h"

namespace studio::audio
{
struct WaveformResult
{
    enum class Status { loading, ready, missing, unreadable, unsupported };
    Status status = Status::loading;
    double sampleRate = 0;
    Frame frames = 0;
    int channels = 0, bits = 0, percent = 0;
    juce::String format;
    std::shared_ptr<const Envelope> envelope;
};

// Jobs own a read-only source descriptor and a result slot. They never access
// an Edit, transport, component or message-thread-owned AudioFormatReader.
class WaveformRequest
{
public:
    ~WaveformRequest() { clear(); }

    void clear();
    void start (juce::ThreadPool&, juce::File, FrameRange requested = {});
    WaveformResult result() const;

    static constexpr Frame maxDetailFrames = 262144;

private:
    struct State
    {
        std::atomic<bool> cancelled { false };
        std::mutex mutex;
        WaveformResult result;
        void decode (const juce::File&, FrameRange);
        void publish (WaveformResult);
    };
    std::shared_ptr<State> state;
};
}
