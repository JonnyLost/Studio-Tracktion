// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>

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

// The linked layout represents entered values exactly and displays other notes
// on a sixteenth-note grid. Native span validation uses that written grid.
inline std::pair<int, int> writtenTiming (double start, double duration, bool entry, bool specified)
{
    constexpr int divisions = 128;
    const bool exact = entry || specified;
    const double nearBeat = std::round (duration);
    const auto display = [] (double beat) { return (int) std::round (beat * 4) * 32; };
    const int length = exact ? (int) std::round (duration * divisions)
        : nearBeat >= 1 && duration < nearBeat && nearBeat - duration <= .16 ? (int) nearBeat * divisions : display (duration);
    return { std::max (0, entry ? (int) std::round (start * divisions) : display (start)),
             std::max (exact ? 1 : 32, length) };
}

inline bool validWrittenDuration (double beats)
{
    if (! std::isfinite (beats) || beats < 0 || beats > 7) return false;
    if (beats == 0) return true;
    for (double value = 4; value >= 1.0 / 32.0; value /= 2)
        if (beats == value || beats == value * 1.5 || beats == value * 1.75)
            return true;
    return false;
}

inline bool overlaps (Note a, Note b)
{
    return a.pitch == b.pitch && a.start < b.start + b.length && b.start < a.start + a.length;
}
}
