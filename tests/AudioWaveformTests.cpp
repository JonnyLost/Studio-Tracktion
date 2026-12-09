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

    constexpr Frame duration = 2 * 60 * 60 * Frame { 96000 };
    Envelope overview ({ 0, duration }, 8);
    require (overview.bins <= maxBins && overview.stride > 1, "two-hour eight-channel cache budget");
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
}
