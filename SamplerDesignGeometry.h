// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

namespace studio::sampler::designGeometry
{
struct Rect { int x, y, w, h; };
struct MoveResult
{
    int dx = 0, dy = 0;
    std::optional<int> guideX, guideY;
};

namespace detail
{
inline std::array<int, 3> anchors(int origin, int size)
{
    return { origin, origin + size / 2, origin + size };
}

struct AxisResult { int delta = 0; std::optional<int> guide; };

inline AxisResult moveAxis(std::span<const Rect> picked, std::span<const Rect> siblings,
                           int delta, int extent, int grid, int tolerance, bool horizontal)
{
    if (picked.empty() || extent <= 0) return {};
    const auto position = [horizontal](Rect r) { return horizontal ? r.x : r.y; };
    const auto size = [horizontal](Rect r) { return horizontal ? r.w : r.h; };
    int start = extent, end = 0;
    for (auto r : picked)
    {
        // Invalid authored bounds are rejected rather than moved unpredictably.
        if (position(r) < 0 || size(r) <= 0 || position(r) > extent || size(r) > extent - position(r))
            return {};
        start = std::min(start, position(r));
        end = std::max(end, position(r) + size(r));
    }
    const int lo = -start, hi = extent - end;
    const int raw = std::clamp(delta, lo, hi);
    auto result = AxisResult { raw, std::nullopt };
    if (grid > 0)
    {
        // Snap the selection origin, never the individual controls.
        const auto target = (static_cast<long long>(start + raw) + grid / 2) / grid * grid;
        result.delta = static_cast<int>(std::clamp(target - start, static_cast<long long>(lo), static_cast<long long>(hi)));
    }
    if (tolerance < 0) return result;

    auto best = static_cast<long long>(tolerance) + 1;
    auto consider = [&](int from, int to)
    {
        const int candidate = to - from;
        const auto error = std::abs(static_cast<long long>(candidate) - raw);
        if (candidate >= lo && candidate <= hi && error < best)
        {
            result = { candidate, to };
            best = error;
        }
    };
    const auto group = anchors(start, end - start);
    consider(group[1], extent / 2);
    for (auto r : siblings)
    {
        // Ignore controls not fully on the logical canvas.
        const auto p = position(r), s = size(r);
        if (p < 0 || p > extent || s <= 0 || s > extent - p) continue;
        for (int target : anchors(p, s))
        {
            for (int source : group) consider(source, target);
            for (auto control : picked)
                for (int source : anchors(position(control), size(control))) consider(source, target);
        }
    }
    return result;
}
} // namespace detail

// Movement is relative to the drag-start selection, not the last rendered frame.
// A smart guide wins over grid snapping when within logical-pixel tolerance.
inline MoveResult move(std::span<const Rect> selected, std::span<const Rect> siblings,
                       int dx, int dy, int canvasW = 960, int canvasH = 540,
                       int grid = 8, int guideThreshold = 5)
{
    const auto x = detail::moveAxis(selected, siblings, dx, canvasW, grid, guideThreshold, true);
    const auto y = detail::moveAxis(selected, siblings, dy, canvasH, grid, guideThreshold, false);
    return { x.delta, y.delta, x.guide, y.guide };
}

inline bool alignLeft(std::span<Rect> rects)
{
    if (rects.size() < 2) return false;
    const auto left = std::min_element(rects.begin(), rects.end(), [](Rect a, Rect b) { return a.x < b.x; })->x;
    bool modified = false;
    for (auto& r : rects) { modified |= r.x != left; r.x = left; }
    return modified;
}

inline bool alignTop(std::span<Rect> rects)
{
    if (rects.size() < 2) return false;
    const auto top = std::min_element(rects.begin(), rects.end(), [](Rect a, Rect b) { return a.y < b.y; })->y;
    bool modified = false;
    for (auto& r : rects) { modified |= r.y != top; r.y = top; }
    return modified;
}

// Equalize gaps (not centers) while staying within the original outer bounds.
// Preserve array order, use left-to-right placement, and refuse negative gaps.
inline bool distributeHorizontally(std::span<Rect> rects)
{
    if (rects.size() < 3) return false;
    std::vector<std::size_t> order(rects.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return rects[a].x < rects[b].x; });
    const auto left = rects[order.front()].x;
    long long right = left, widths = 0;
    for (auto r : rects)
    {
        if (r.w <= 0) return false;
        widths += r.w;
        right = std::max(right, static_cast<long long>(r.x) + r.w);
    }
    const auto available = right - left - widths;
    if (available < 0) return false;
    long long position = left, gapUsed = 0;
    const auto gaps = static_cast<long long>(rects.size() - 1);
    bool modified = false;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        auto& r = rects[order[i]];
        modified |= r.x != position;
        r.x = static_cast<int>(position);
        const auto nextGap = available * static_cast<long long>(i + 1) / gaps;
        position += r.w + nextGap - gapUsed;
        gapUsed = nextGap;
    }
    return modified;
}
} // namespace studio::sampler::designGeometry
