// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace studio::environments
{
constexpr int sceneCount = 5;
constexpr int allScenesMask = (1 << sceneCount) - 1;

enum class Rotation { random, sequential, fixed };

// An empty favourite list means that all supplied scenes are eligible.
constexpr int eligibleMask (int favourites)
{
    const auto valid = favourites & allScenesMask;
    return valid != 0 ? valid : allScenesMask;
}

// Eligible indices follow catalog order. A missing selection uses the first
// eligible scene in fixed mode and participates normally in rotation.
constexpr int nextEligibleScene (int previous, int count, std::span<const int> eligible,
                                 Rotation rotation, std::uint32_t draw)
{
    if (count <= 0) return -1;
    const bool all = eligible.empty();
    const int size = all ? count : int (eligible.size());
    const auto at = [&] (int index) { return all ? index : eligible[std::size_t (index)]; };
    if (rotation == Rotation::fixed)
        return previous >= 0 && previous < count ? previous : at (0);

    if (rotation == Rotation::sequential)
    {
        for (int i = 0; i < size; ++i)
            if (at (i) > previous)
                return at (i);
        return at (0);
    }

    // Do not repeat the currently visible scene while another eligible scene
    // is available. Every remaining scene has equal selection probability.
    int options = 0;
    for (int i = 0; i < size; ++i)
        if (at (i) != previous || size == 1)
            ++options;
    int choice = (int) (draw % (std::uint32_t) options);
    for (int i = 0; i < size; ++i)
        if (at (i) != previous || size == 1)
            if (choice-- == 0)
                return at (i);
    return at (0);
}

// Keep historical factory-only selection available to old callers.
constexpr int nextScene (int previous, int favourites, Rotation rotation, std::uint32_t draw)
{
    std::array<int, sceneCount> eligible {};
    std::size_t size = 0;
    const auto mask = eligibleMask (favourites);
    for (int scene = 0; scene < sceneCount; ++scene)
        if ((mask & (1 << scene)) != 0)
            eligible[size++] = scene;
    return nextEligibleScene (previous, sceneCount, { eligible.data(), size }, rotation, draw);
}
}
