// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>

namespace studio::notation
{
struct Note
{
    double start, length;
    int pitch;
    bool operator== (const Note&) const = default;
};

// A written move is a delta to the performance, never a snapped replacement.
inline bool valid (Note n, double begin, double end)
{
    return n.pitch >= 0 && n.pitch <= 127 && n.start >= begin && n.start < end
        && n.length > 0 && std::isfinite (n.length) && n.start + n.length <= end + 1.e-8;
}

inline bool overlaps (Note a, Note b)
{
    return a.pitch == b.pitch && a.start < b.start + b.length && b.start < a.start + a.length;
}
}
