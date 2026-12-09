// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StageConvolution.h"
#include "SpatialStage.h"

namespace studio::spatial::acoustic
{
inline const juce::String modeledLibrary{"studio-modeled-spaces"};
enum class Mode { automatic = 1, algorithmic, convolution, hybrid };

inline Mode preferredMode(const acoustics::library::Preset& preset)
{
    return preset.preferHybrid ? Mode::hybrid : Mode::convolution;
}

// Bake only the modeled reflected paths into a transient matrix. The recorded
// tail has already been complementary-windowed by convolution::load. Both
// contributions share the convolver's pre-delay, wet gain, width and dry mix.
inline void addModeledEarly(acoustics::Impulse& impulse, acoustics::Layout& layout,
                            acoustics::Mapping& mapping, Room room, float split)
{
    const auto frames = impulse.samples.getNumSamples();
    juce::AudioBuffer<float> matrix(4, frames);
    matrix.clear();
    const auto copy = [&](int dst, int src, float gain)
    {
        matrix.addFrom(dst, 0, impulse.samples, src, 0, frames, gain * room.late);
    };
    switch (layout)
    {
        case acoustics::Layout::dualMono: copy(0, 0, 1); copy(3, 0, 1); break;
        case acoustics::Layout::stereo: copy(0, 0, 1); copy(3, 1, 1); break;
        case acoustics::Layout::monoToStereo:
            copy(0, 0, .5f); copy(1, 1, .5f); copy(2, 0, .5f); copy(3, 1, .5f); break;
        case acoustics::Layout::trueStereo:
            for (int i=0; i<4; ++i) copy(i, mapping[size_t(i)], 1);
            break;
    }
    stage::Settings settings;
    settings.room = room;
    const auto early = stage::makePlan(impulse.rate, settings).earlyField;
    if (early.enabled)
        for (const auto& tap : early.taps)
        {
            if (tap.delay < 1 || tap.pole <= 0) continue;
            const auto first = int(tap.delay);
            const auto fraction = tap.delay - first;
            float low = 0;
            for (int i = first; i < frames; ++i)
            {
                const auto excitation = i == first ? 1.f - fraction : i == first + 1 ? fraction : 0.f;
                low += tap.pole * (excitation - low);
                if (i > first + 1 && std::abs(low) < 1.e-7f) break;
                const auto gain = .5f * low * hybrid::earlyWeight(double(i) / impulse.rate, split);
                matrix.addSample(0, i, gain * tap.left);
                matrix.addSample(1, i, gain * tap.right);
                matrix.addSample(2, i, gain * tap.left);
                matrix.addSample(3, i, gain * tap.right);
            }
        }
    impulse.samples = std::move(matrix);
    layout = acoustics::Layout::trueStereo;
    mapping = {0,1,2,3};
}
}
