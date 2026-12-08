// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace studio::sampler::experimental
{
// The publisher owns immutable kernels until all users have released them.
// The experimental processor is exercised only by offline fixtures.
struct BodyKernel
{
    static constexpr unsigned maxTaps = 2048;
    const double sampleRate;
    const std::vector<float> taps;

    BodyKernel(double rate, std::vector<float> coefficients)
        : sampleRate(rate), taps(std::move(coefficients))
    {
        if (!std::isfinite(rate) || rate <= 0 || taps.empty() || taps.size() > maxTaps
            || !std::all_of(taps.begin(), taps.end(), [](float v){ return std::isfinite(v); }))
            throw std::invalid_argument("Invalid body response.");
    }
};

class BodyFilter
{
public:
    void prepare(double rate, unsigned maximumTaps)
    {
        if (!std::isfinite(rate) || rate <= 0 || maximumTaps == 0 || maximumTaps > BodyKernel::maxTaps)
            throw std::invalid_argument("Invalid body filter preparation.");
        sampleRate = rate;
        capacity = maximumTaps;
        position = 0;
        from = to = nullptr;
        remaining = 0;
        for (auto& channel : history) channel.assign(capacity * 2, 0);
    }

    // The caller serializes selection with rendering and keeps both kernels
    // alive through the transition. Null selects the dry input.
    bool select(const BodyKernel* kernel) noexcept
    {
        if (!capacity || remaining || (kernel && (kernel->sampleRate != sampleRate || kernel->taps.size() > capacity)))
            return false;
        if (kernel == to) return true;
        from = to;
        to = kernel;
        remaining = fadeFrames;
        return true;
    }

    static constexpr unsigned latencyFrames = 0;
    static constexpr unsigned fadeFrames = 64;

    void process(float* left, float* right, unsigned frames) noexcept
    {
        if (!capacity || !left) return;
        for (unsigned frame = 0; frame < frames; ++frame)
        {
            position = position ? position - 1 : capacity - 1;
            const auto weight = float(fadeFrames - remaining) / float(fadeFrames);
            left[frame] = processChannel(history[0], left[frame], weight);
            if (right) right[frame] = processChannel(history[1], right[frame], weight);
            else history[1][position] = history[1][position + capacity] = 0;
            if (remaining && --remaining == 0) from = nullptr;
        }
    }

private:
    float processChannel(std::vector<float>& ring, float input, float weight) const noexcept
    {
        ring[position] = ring[position + capacity] = input;
        const auto evaluate = [&](const BodyKernel* kernel)
        {
            if (!kernel) return input;
            float total = 0;
            for (std::size_t j = 0; j < kernel->taps.size(); ++j)
                total += ring[position + j] * kernel->taps[j];
            return total;
        };
        const auto next = evaluate(to);
        return remaining ? std::lerp(evaluate(from), next, weight) : next;
    }

    double sampleRate = 0;
    unsigned capacity = 0, position = 0, remaining = 0;
    const BodyKernel* from = nullptr;
    const BodyKernel* to = nullptr;
    std::array<std::vector<float>, 2> history;
};
}
