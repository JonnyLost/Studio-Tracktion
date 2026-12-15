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

// A small synthetic WAV with an optional sampler loop. No commercial assets.
static std::string gosWave(unsigned encoding,unsigned bits,unsigned rate,unsigned channels,
                           const std::vector<std::uint32_t>& samples,bool withLoop=true,unsigned loopEnd=1)
{
    std::ostringstream body;
    body.write("WAVEfmt ",8);
    writeLittle(body,16,4);writeLittle(body,encoding,2);writeLittle(body,channels,2);
    writeLittle(body,rate,4);writeLittle(body,rate*channels*(bits/8),4);
    writeLittle(body,channels*(bits/8),2);writeLittle(body,bits,2);
    if(withLoop){
        body.write("smpl",4);writeLittle(body,60,4);
        for(auto v:{0u,0u,0u,60u,123u,0u,0u,1u,0u,5u,1u,0u,loopEnd,7u,2u})
            writeLittle(body,v,4);
    }
    body.write("data",4);const auto bytes=unsigned(samples.size())*(bits/8);
    writeLittle(body,bytes,4);
    for(auto value:samples)writeLittle(body,value,bits/8);
    if(bytes&1)body.put(0);
    std::ostringstream out;out.write("RIFF",4);writeLittle(out,unsigned(body.str().size()),4);
    out<<body.str();return out.str();
}
static void testGosWave()
{
    std::atomic<bool> cancel{false};
    const auto verify=[&](const std::string& bytes){
        std::istringstream in(bytes);
        return verifyGosWave(in,bytes.size(),cancel);
    };
    const auto wave=gosWave(3,32,44100,2,{0x3f000000u,0xbf800000u,0x80000000u,0x3fc00000u});
    const auto f=verify(wave);
    assert(f.pcm.floatingPoint&&f.pcm.bits==32&&f.pcm.channels==2&&f.pcm.frames==2&&f.pcm.rate==44100);
    assert(f.peak==1.5&&f.overUnity==1&&f.unityNote==60&&f.pitchFraction==123);
    assert(f.loops.size()==1&&f.loops[0].cueId==5&&f.loops[0].type==1&&f.loops[0].start==0
           &&f.loops[0].end==1&&f.loops[0].fraction==7&&f.loops[0].playCount==2);
    std::istringstream legacy(wave);
    assert(fails([&]{inspect(legacy,wave.size());}));
    std::istringstream raw(std::string(16,'a'));
    assert(fails([&]{inspect(raw,16,Pcm{32,2,44100,0,2,false,true},WavePolicy::gosNative);}));
    const auto mono=verify(gosWave(1,24,48000,1,{0x800000u,0x400000u},false));
    assert(!mono.pcm.floatingPoint&&mono.pcm.rate==48000&&mono.peak==1&&mono.overUnity==0&&mono.loops.empty());
    const auto small=verify(gosWave(3,32,22050,1,{0x3e800000u,0xbf000000u},false));
    assert(small.pcm.rate==22050&&small.peak==.5&&small.overUnity==0);
    for(auto v:{0x7f800000u,0xff800000u,0x7fc00000u})
        assert(fails([&]{verify(gosWave(3,32,44100,1,{v},false));}));
    assert(fails([&]{verify(gosWave(1,16,44100,1,{0,1},true,2));}));
    assert(fails([&]{verify(gosWave(3,16,44100,1,{0,1},false));}));
    assert(fails([&]{verify(wave.substr(0,wave.size()-1));}));
    auto bad=wave;bad[72]=char(2); // smpl loop count advertises a second missing loop.
    assert(fails([&]{verify(bad);}));
    cancel.store(true);
    assert(fails([&]{verify(wave);}));
}
int main()
{
    testGosWave();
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
