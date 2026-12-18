// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace studio::sampler::pitch
{
struct Estimate
{
    double hz = 0, cents = 0, confidence = 0;
    int note = 0;
};

// YIN-style normalized difference. Require repeated, agreeing windows before
// offering a correction; a transient or the strongest harmonic is not enough.
inline std::optional<Estimate> analyze(std::span<const float> audio, double rate)
{
    if (!std::isfinite(rate) || rate < 8000 || rate > 96000) return {};
    const int minLag = std::max(3, int(rate / 3500)), maxLag = int(rate / 23);
    const int width = int(rate * .070);
    const int need = width + maxLag + 1;
    if (audio.size() < static_cast<std::size_t>(need)) return {};
    std::array<double, 5> notes {}, scores {};
    std::vector<double> curve(static_cast<std::size_t>(maxLag + 1));
    int valid = 0;
    for (int w = 0; w < 5; ++w)
    {
        const auto start = (audio.size() - static_cast<std::size_t>(need)) * w / 4;
        const float* x = audio.data() + start;
        double sum = 0, square = 0;
        for (int i = 0; i < width; ++i) { sum += x[i]; square += x[i] * x[i]; }
        if (square / width - (sum / width) * (sum / width) < 1.e-8) continue;
        double accumulated = 0;
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            double d = 0;
            for (int i = 0; i < width; ++i) { const double v = x[i] - x[i + lag]; d += v * v; }
            accumulated += d;
            curve[static_cast<std::size_t>(lag)] = accumulated > 0 ? d * lag / accumulated : 1;
        }
        int lag = minLag;
        for (; lag < maxLag - 1; ++lag)
            if (curve[lag] < .20 && curve[lag] <= curve[lag + 1] && curve[lag] < (lag > 1 ? curve[lag - 1] : 1))
                break;
        if (lag == maxLag - 1) continue;
        const double left = curve[lag - 1], middle = curve[lag], right = curve[lag + 1];
        const double curvature = left - 2 * middle + right;
        const double offset = curvature > 1.e-9 ? std::clamp(.5 * (left - right) / curvature, -.5, .5) : 0;
        const double midi = 69 + 12 * std::log2((rate / (lag + offset)) / 440.0);
        if (!std::isfinite(midi)) continue;
        notes[valid] = midi;
        scores[valid++] = 1 - middle;
    }
    if (valid < 3) return {};
    std::sort(notes.begin(), notes.begin() + valid);
    const double median = notes[valid / 2];
    int agreeing = 0;
    for (int i = 0; i < valid; ++i)
        if (std::abs(notes[i] - median) <= .40) ++agreeing;
    if (agreeing < 3 || agreeing + 1 < valid) return {};
    double confidence = 0;
    for (int i = 0; i < valid; ++i) confidence += scores[i];
    confidence = (confidence / valid) * (double(agreeing) / valid);
    const int note = static_cast<int>(std::lround(median));
    if (note < 0 || note > 127 || confidence < .68) return {};
    return Estimate { 440 * std::exp2((median - 69) / 12), 100 * (median - note), confidence, note };
}
}
