// SPDX-License-Identifier: GPL-3.0-or-later
#include "../GarritanAudio.h"
#include <cassert>
#include <sstream>
#include <string>

using namespace studio::recovery;

static bool fails (const auto& task)
{
    try { task(); }
    catch (const std::runtime_error&) { return true; }
    return false;
}

int main()
{
    std::atomic<bool> cancel { false };
    for (const auto bits : { 16u, 24u })
        for (const auto channels : { 1u, 2u })
            for (const auto big : { false, true })
            {
                constexpr unsigned frames = 11003, offset = 7;
                const auto width = bits / 8;
                const auto rate = bits == 24 ? 48000u : 44100u;
                std::string payload;
                for (unsigned i = 0; i < frames * channels * width; ++i)
                    payload.push_back (static_cast<char> (i % 253));
                std::string expected = payload;
                if (big)
                    for (std::size_t i = 0; i < expected.size(); i += width)
                        std::reverse (expected.begin() + i, expected.begin() + i + width);
                const std::string original = "padding" + payload;
                std::istringstream raw (original);
                const Pcm verified { bits, channels, rate, offset, frames, big };
                assert (fails ([&] { inspect (raw, original.size()); }));
                assert (fails ([&] { inspect (raw, original.size() - 1, verified); }));
                std::ostringstream output;
                convert (raw, output, original.size(), verified, cancel);
                const auto wave = output.str();
                assert (wave.size() == 44u + payload.size() + (payload.size() & 1));
                assert (wave.substr (44, payload.size()) == expected);
                std::istringstream wav (wave);
                const auto format = inspect (wav, wave.size());
                assert (format.frames == frames && format.channels == channels && format.bits == bits && format.rate == rate);
                assert (fails ([&] { inspect (wav, wave.size() - 1); }));
                std::ostringstream copied;
                convert (wav, copied, wave.size(), {}, cancel);
                assert (copied.str() == wave);
                cancel.store (true);
                assert (fails ([&] { convert (raw, copied, original.size(), verified, cancel); }));
                cancel.store (false);
                auto bad = wave;
                bad[20] = 3; // IEEE float format tag.
                std::istringstream unsupported (bad);
                assert (fails ([&] { inspect (unsupported, bad.size()); }));
            }
    std::istringstream opaque ("arbitrary data");
    assert (fails ([&] { inspect (opaque, 14); }));
}
