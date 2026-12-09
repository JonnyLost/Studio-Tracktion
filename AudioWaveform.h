// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace studio::audio
{
using Frame = std::int64_t;

struct FrameRange
{
    Frame start = 0, end = 0;
    Frame length() const { return end - start; }
    bool operator== (const FrameRange&) const = default;
};

struct SourceMapping
{
    double timelineStart = 0, duration = 0, offset = 0, speed = 1, sampleRate = 0;
    bool operator== (const SourceMapping&) const = default;
    double frameAt (double localTime) const { return (localTime + offset) * speed * sampleRate; }
    double timeAt (double frame) const { return frame / (speed * sampleRate) - offset; }

    double snap (double localTime) const
    {
        if (localTime <= 0 || localTime >= duration || sampleRate <= 0)
            return std::clamp (localTime, 0.0, duration);
        return std::clamp (timeAt (std::round (frameAt (localTime))), 0.0, duration);
    }
};

inline constexpr Frame maxBins = 8192;

struct Peak
{
    float low = std::numeric_limits<float>::infinity();
    float high = -std::numeric_limits<float>::infinity();

    void add (float value)
    {
        if (! std::isfinite (value)) value = 0;
        low = std::min (low, value);
        high = std::max (high, value);
    }

    void merge (Peak other)
    {
        low = std::min (low, other.low);
        high = std::max (high, other.high);
    }
};

class Envelope
{
public:
    Envelope (FrameRange range, int channels)
        : frames (range), channelCount (channels),
          stride (std::max<Frame> (1, (range.length() - 1) / maxBins + 1)),
          bins (range.length() > 0 ? (range.length() - 1) / stride + 1 : 0),
          peaks (static_cast<std::size_t> (bins) * static_cast<std::size_t> (channels)) {}

    void append (Frame start, int count, const float* const* channels)
    {
        for (int ch = 0; ch < channelCount; ++ch)
        {
            auto* lane = peaks.data() + static_cast<std::size_t> (ch * bins);
            for (int offset = 0; offset < count;)
            {
                const auto position = start + offset - frames.start;
                const auto bin = position / stride;
                const auto end = offset + static_cast<int> (std::min<Frame> (count - offset, stride - position % stride));
                auto& peak = lane[bin];
                for (; offset < end; ++offset)
                    peak.add (channels[ch][offset]);
            }
        }
    }

    Peak query (int channel, FrameRange range) const
    {
        range.start = std::max (frames.start, range.start);
        range.end = std::min (frames.end, range.end);
        Peak value;
        if (range.length() <= 0 || channel < 0 || channel >= channelCount) return value;

        const auto* lane = peaks.data() + static_cast<std::size_t> (channel * bins);
        const auto last = (range.end - 1 - frames.start) / stride;
        for (auto bin = (range.start - frames.start) / stride; bin <= last; ++bin)
            value.merge (lane[bin]);
        return value;
    }

    const FrameRange frames;
    const int channelCount;
    const Frame stride;
    const Frame bins;

private:
    std::vector<Peak> peaks;
};
}
