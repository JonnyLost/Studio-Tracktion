// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
namespace studio::spatial::hybrid
{
// Complementary amplitude windows in physical time, relative to direct arrival.
// The original recording remains immutable. No onset guessing or path trimming.
inline constexpr float defaultSplitMs=80.f, minimumSplitMs=40.f, maximumSplitMs=180.f;
inline constexpr float halfWindowMs=20.f;
inline float tailWeight(double seconds,float splitMs) noexcept
{
    if(!std::isfinite(seconds)||!std::isfinite(splitMs))return 0.f;
    const double t=std::clamp((seconds*1000.-(splitMs-halfWindowMs))/(2.*halfWindowMs),0.,1.);
    return float(t*t*(3.-2.*t));
}
inline float earlyWeight(double seconds,float splitMs) noexcept
{
    return splitMs>0 ? 1.f-tailWeight(seconds,splitMs) : 1.f;
}
}
