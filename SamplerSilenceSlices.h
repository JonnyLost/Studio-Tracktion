// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace studio::sampler::slices
{
struct Range { int start, end; };

// A streaming, gap-based detector. All output positions refer to the original
// file, and end positions are exclusive. A quiet passage shorter than gap
// stays inside the note; peaks from either channel can keep the note open.
class Detector
{
public:
    Detector(int minimumGap, int minimumSound, int padding, float threshold)
        : gap(minimumGap), sound(minimumSound), pad(padding), gate(threshold) {}

    void feed(int begin, int end, float peak)
    {
        if (tooMany) return;
        if (peak >= gate)
        {
            if (active >= 0 && begin - last >= gap) close();
            if (active < 0) active = begin;
            last = end;
        }
        else if (active >= 0 && end - last >= gap)
            close();
    }

    void finish(int begin, int end)
    {
        close();
        int previousEnd = begin;
        for (std::size_t i = 0; i < found.size(); ++i)
        {
            const int startLimit = i == 0 ? begin : midpoint(previousEnd, found[i].start);
            const int endLimit = i + 1 == found.size() ? end : midpoint(found[i].end, found[i + 1].start);
            previousEnd = found[i].end;
            found[i].start -= std::min(pad, found[i].start - startLimit);
            found[i].end += std::min(pad, endLimit - found[i].end);
        }
    }

    std::vector<Range> found;
    bool tooMany = false;
private:
    static int midpoint(int a, int b) { return a + (b - a) / 2; }
    void close()
    {
        if (active >= 0 && last - active >= sound)
        {
            if (found.size() < 128) found.push_back({ active, last });
            else tooMany = true;
        }
        active = -1;
    }
    const int gap, sound, pad;
    const float gate;
    int active = -1, last = 0;
};
}
