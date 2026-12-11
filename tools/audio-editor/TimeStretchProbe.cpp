// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone characterization of the libraries bundled in Tracktion c629312.
// This is not an AE5 implementation or a musical/perceptual quality test.
#include <cmath>
#include <cstring>
#include <vector>
#include <iostream>
#include <chrono>
#include <algorithm>
#include <stdexcept>
#include "signalsmith-stretch.h"
#include "SoundTouch.h"

using Audio = std::vector<std::vector<float>>;
constexpr int rate = 48000, frames = 3 * rate, block = 256;
bool duplicateToleranceMet = true;

Audio fixture (int channels)
{
    Audio audio (channels, std::vector<float> (frames));
    for (int frame = 0; frame < frames; ++frame)
    {
        auto sample = float (0.2 * std::sin (2 * std::acos (-1.0) * 440 * frame / rate));
        if (frame == rate / 2) sample += 0.5f;
        for (auto& channel : audio) channel[frame] = sample;
    }
    return audio;
}

void report (const char* name, const Audio& output, int delay, double ratio, int pitch, double ms)
{
    double mismatch = 0, interiorMismatch = 0, lateToneMismatch = 0;
    std::size_t worstFrame = 0;
    for (std::size_t ch = 0; ch < output.size(); ++ch)
        for (std::size_t frame = 0; frame < output[ch].size(); ++frame)
        {
            if (! std::isfinite (output[ch][frame])) throw std::runtime_error ("non-finite output");
            const auto error = std::abs (double (output[ch][frame]) - output[0][frame]);
            if (error > mismatch) { mismatch = error; worstFrame = frame; }
            if (frame >= std::size_t (delay + rate / 4)
                && frame < std::size_t (delay + int (frames * ratio) - rate / 4))
                interiorMismatch = std::max (interiorMismatch, error);
            if (frame >= std::size_t (delay + int (frames * ratio / 2))
                && frame < std::size_t (delay + int (frames * ratio) - rate / 4))
                lateToneMismatch = std::max (lateToneMismatch, error);
        }
    const auto begin = delay + int (frames * ratio / 2);
    const auto end = std::min (int (output[0].size()), delay + int (frames * ratio) - rate / 4);
    int crossings = 0;
    for (int i = begin + 1; i < end; ++i)
        if (output[0][i - 1] <= 0 && output[0][i] > 0) ++crossings;
    const auto hz = end > begin ? double (crossings) * rate / (end - begin) : 0;
    std::cout << name << '\t' << output.size() << '\t' << ratio << '\t' << pitch << '\t'
              << output[0].size() << '\t' << delay << '\t' << ms << '\t' << mismatch << '\t'
              << interiorMismatch << '\t' << lateToneMismatch << '\t' << worstFrame << '\t' << hz << std::endl;
    if (mismatch > 1e-6)
    {
        duplicateToleranceMet = false;
        std::cerr << "DUPLICATE_CHANNEL_TOLERANCE_EXCEEDED: " << name << ", channels " << output.size()
                  << ", ratio " << ratio << ", pitch " << pitch << ", error " << mismatch << '\n';
    }
}

void signalsmithProbe (int channels, double ratio, int pitch)
{
    const auto input = fixture (channels);
    signalsmith::stretch::SignalsmithStretch<float> stretch (1234);
    stretch.presetDefault (channels, rate, false);
    stretch.setTransposeSemitones (float (pitch));
    const int delay = int (std::round (stretch.inputLatency() * ratio)) + stretch.outputLatency();
    const int length = int (std::round (frames * ratio));
    Audio output (channels, std::vector<float> (length + delay));
    std::vector<const float*> read (channels);
    std::vector<float*> write (channels);
    int produced = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < frames;)
    {
        const int count = std::min (block, frames - frame);
        const int next = int (std::round ((frame + count) * ratio));
        for (int ch = 0; ch < channels; ++ch)
        {
            read[ch] = input[ch].data() + frame;
            write[ch] = output[ch].data() + produced;
        }
        stretch.process (read.data(), count, write.data(), next - produced);
        frame += count;
        produced = next;
    }
    for (int ch = 0; ch < channels; ++ch) write[ch] = output[ch].data() + produced;
    stretch.flush (write.data(), delay);
    report ("signalsmith-default", output, delay, ratio, pitch,
            std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
}

void soundtouchProbe (int channels, double ratio, int pitch)
{
    const auto input = fixture (channels);
    soundtouch::SoundTouch stretch;
    stretch.setChannels (channels);
    stretch.setSampleRate (rate);
    // Tracktion's better-quality wrapper settings.
    stretch.setSetting (SETTING_USE_AA_FILTER, 1);
    stretch.setSetting (SETTING_AA_FILTER_LENGTH, 64);
    stretch.setSetting (SETTING_USE_QUICKSEEK, 0);
    stretch.setSetting (SETTING_SEQUENCE_MS, 60);
    stretch.setSetting (SETTING_SEEKWINDOW_MS, 25);
    stretch.setTempo (1.0 / ratio);
    stretch.setPitchSemiTones (pitch);
    const auto latency = stretch.getSetting (SETTING_INITIAL_LATENCY);
    Audio output (channels);
    std::vector<float> interleaved (block * channels), rendered (block * channels);
    const auto drain = [&]
    {
        while (const auto count = stretch.receiveSamples (rendered.data(), block))
            for (unsigned frame = 0; frame < count; ++frame)
                for (int ch = 0; ch < channels; ++ch) output[ch].push_back (rendered[frame * channels + ch]);
    };
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < frames;)
    {
        const int count = std::min (block, frames - frame);
        for (int i = 0; i < count; ++i)
            for (int ch = 0; ch < channels; ++ch) interleaved[i * channels + ch] = input[ch][frame + i];
        stretch.putSamples (interleaved.data(), count);
        drain();
        frame += count;
    }
    stretch.flush();
    drain();
    // SoundTouch buffers internally; its returned stream doesn't include a
    // prefix of latency zeros. Report its input-buffering latency separately.
    report ("soundtouch-better", output, 0, ratio, pitch,
            std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
    std::cerr << "SoundTouch initial buffering: " << channels << " channels, ratio " << ratio
              << ", pitch " << pitch << ": " << latency << " input frames\n";
}

int main()
{
    std::cout << "backend\tchannels\tduration_ratio\tpitch_semitones\toutput_frames\toutput_delay\tprocessing_ms\tduplicate_channel_max_error\tinterior_duplicate_max_error\tlate_tone_duplicate_max_error\tworst_error_frame\tsteady_hz\n";
    for (int channels : { 2, 8 })
        for (const auto parameters : { std::pair { 1.0, 0 }, std::pair { 1.5, 0 }, std::pair { 1.0, 7 } })
        {
            signalsmithProbe (channels, parameters.first, parameters.second);
            soundtouchProbe (channels, parameters.first, parameters.second);
        }
    return duplicateToleranceMet ? 0 : 1;
}
