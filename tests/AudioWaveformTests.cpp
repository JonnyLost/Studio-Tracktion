// SPDX-License-Identifier: GPL-3.0-or-later
#include "../AudioWaveform.h"

#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>

using namespace studio::audio;

void require (bool passed, const char* message)
{
    if (! passed)
    {
        std::cerr << message << '\n';
        std::exit (1);
    }
}

int main()
{
    // Calibrated unweighted RMS: a full-scale sine reads -3.0103 dBFS,
    // independent of block partition, with no channel summing or weighting.
    std::array<float, 4800> sine {}, silent {}, dc {};
    for (std::size_t i = 0; i < sine.size(); ++i)
    {
        sine[i] = static_cast<float> (std::sin (2.0 * std::acos (-1.0) * double (i) / 48.0));
        dc[i] = 0.25f;
    }
    LevelAnalysis measured (3), partitioned (3);
    const float* const signals[] { sine.data(), silent.data(), dc.data() };
    measured.append (int (sine.size()), signals);
    for (int i = 0; i < int (sine.size()); i += 37)
    {
        const float* const block[] { sine.data() + i, silent.data() + i, dc.data() + i };
        partitioned.append (std::min (37, int (sine.size()) - i), block);
    }
    require (std::abs (ChannelLevels::decibels (measured.channels[0].rms()) + 3.01029995664) < 1e-5,
             "full-scale sine RMS calibration (not LUFS)");
    require (measured.channels[0].peak == 1 && measured.channels[0].fullScaleSamples == 200,
             "sample peaks at positive and negative full scale");
    require (measured.channels[1].rms() == 0 && std::isinf (ChannelLevels::decibels (0))
             && ChannelLevels::decibels (0) < 0, "digital silence is negative infinity dBFS");
    require (measured.channels[2].rms() == 0.25 && measured.channels[2].peak == 0.25,
             "DC is included in unweighted RMS with channels preserved");
    for (int ch = 0; ch < 3; ++ch)
        require (measured.channels[ch].sumSquares == partitioned.channels[ch].sumSquares
                 && partitioned.channels[ch].samples == Frame (sine.size()), "streaming partition invariance");
    ChannelLevels invalid;
    invalid.add (1.25f); invalid.add (-1.5f);
    invalid.add (std::numeric_limits<float>::quiet_NaN());
    invalid.add (std::numeric_limits<float>::infinity());
    require (invalid.peak == 1.5 && invalid.fullScaleSamples == 2 && invalid.nonFinite == 2
             && invalid.samples == 2 && std::isfinite (invalid.rms()),
             "float headroom and non-finite samples remain explicit");

    const SourceMapping region { 14, 2, 0.25, 1.5, 48000 };
    require (region.frameAt (0) == 18000, "offset on a varispeed clip");
    require (std::abs (region.frameAt (region.snap (region.timeAt (18100.6))) - 18101) < 1e-8,
             "snap to the nearest source frame");
    require (region.snap (-1) == 0 && region.snap (3) == region.duration, "preserve clipped range edges");
    const SourceMapping fractional { 1, 0.001, 0.000001, 1, 44100 };
    require (fractional.snap (0) == 0 && fractional.snap (fractional.duration) == fractional.duration,
             "preserve non-integral region edges");

    constexpr std::array<float, 5> left { -0.1f, 0.2f, 0.5f, -0.9f, 0.6f };
    constexpr std::array<float, 5> right { 1.4f, -0.4f, -0.2f, 0.4f, 0.9f };
    constexpr std::array<float, 5> centre { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f };
    const float* const channels[] { left.data(), right.data(), centre.data() };
    Envelope detail ({ 80, 85 }, 3);
    detail.append (80, 5, channels);
    require (detail.stride == 1 && detail.query (0, { 81, 83 }).high == 0.5f, "exact detail extrema");
    require (detail.query (0, { 83, 84 }).low == -0.9f, "original sample polarity");
    require (detail.query (1, { 50, 81 }).high == 1.4f, "channel isolation and positive overrange");
    require (detail.query (2, { 80, 85 }).low == 0.1f, "no zero bias for positive blocks");
    require (detail.query (0, { 86, 87 }).low > detail.query (0, { 86, 87 }).high, "empty overlap");
    require (nearestZeroCrossing (detail, 0, 82, { 80, 85 }) == 81,
             "zero crossing tie selects the earlier source sample");
    require (nearestZeroCrossing (detail, 1, 84, { 80, 85 }) == 83
             && nearestZeroCrossing (detail, 0, 84, { 80, 85 }) == 84,
             "zero crossing reference channel remains explicit");
    require (! nearestZeroCrossing (detail, 2, 82, { 80, 85 }), "positive DC has no zero crossing");
    require (! nearestZeroCrossing (detail, 0, 82, { 82, 83 }), "search boundaries exclude nearby crossings");
    require (! nearestZeroCrossing (detail, 3, 82, { 80, 85 }), "invalid crossing channel rejected");

    constexpr Frame duration = 2 * 60 * 60 * Frame { 96000 };
    Envelope overview ({ 0, duration }, 8);
    require (overview.bins <= maxBins && overview.stride > 1, "two-hour eight-channel cache budget");
    require (! nearestZeroCrossing (overview, 0, 80, { 0, 100 }), "overview bins cannot masquerade as sample crossings");
    const auto last = duration - 5;
    const float* const stacked[] { left.data(), right.data(), centre.data(), left.data(),
                                    right.data(), centre.data(), left.data(), right.data() };
    overview.append (last, 5, stacked);
    require (overview.query (7, { last, duration }).high == 1.4f, "last partial bin and last channel");

    constexpr int blockSize = 4096;
    constexpr Frame frames = Frame { 48000 } * 300;
    std::array<float, blockSize> block {};
    block[16] = -0.75f;
    const float* const stereo[] { block.data(), block.data() };
    Envelope fiveMinutes ({ 0, frames }, 2);
    const auto started = std::chrono::steady_clock::now();
    for (Frame frame = 0; frame < frames;)
    {
        const auto count = static_cast<int> (std::min<Frame> (blockSize, frames - frame));
        fiveMinutes.append (frame, count, stereo);
        frame += count;
    }
    require (fiveMinutes.query (1, { 0, frames }).low == -0.75f, "block-spanning minima");
    std::cout << "Five-minute stereo envelope reduction: "
              << std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count()
              << " ms; " << fiveMinutes.bins * fiveMinutes.channelCount * sizeof (Peak) << " bytes of peaks\n";
    LevelAnalysis fiveMinuteLevels (2);
    const auto levelsStarted = std::chrono::steady_clock::now();
    for (Frame frame = 0; frame < frames;)
    {
        const auto count = static_cast<int> (std::min<Frame> (blockSize, frames - frame));
        fiveMinuteLevels.append (count, stereo);
        frame += count;
    }
    require (fiveMinuteLevels.channels[0].samples == frames
             && fiveMinuteLevels.channels[1].peak == 0.75, "long streaming analysis keeps counts and channel peaks");
    std::cout << "Five-minute stereo peak/RMS reduction: "
              << std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - levelsStarted).count()
              << " ms; " << fiveMinuteLevels.channels.size() * sizeof (ChannelLevels) << " bytes of statistics\n";
}
