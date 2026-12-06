// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include <algorithm>
#include <cstdint>

namespace studio::acoustics
{
inline constexpr double maxSeconds = 30.0;
inline constexpr int maxBlockSize = 4096;
inline bool validRate(double r) noexcept { return std::isfinite(r) && r >= 8000 && r <= 192000; }
struct Impulse
{
    juce::AudioBuffer<float> samples;
    double rate = 0;
};
inline bool valid(const Impulse& ir) noexcept
{
    const auto n = ir.samples.getNumSamples(), c = ir.samples.getNumChannels();
    if (!validRate(ir.rate) || (c != 1 && c != 2 && c != 4) || n <= 0 || n > ir.rate * maxSeconds)
        return false;
    for (int ch = 0; ch < c; ++ch)
        for (int i = 0; i < n; ++i)
        {
            const auto x = ir.samples.getSample(ch, i);
            if (!std::isfinite(x) || std::abs(x) > 64.0f) return false;
        }
    return true;
}
// Off-render-thread only. Strict initial subset: little-endian RIFF/WAVE,
// PCM 16/24/32 or IEEE float32. No RF64, extensible WAVE, PWAV or guessing.
inline juce::Result readWave(const juce::File& file, Impulse& destination)
{
    auto stream = file.createInputStream();
    if (!stream || !stream->openedOk()) return juce::Result::fail("Cannot open impulse");
    const auto length = stream->getTotalLength();
    if (length < 44 || length > 96 * 1024 * 1024) return juce::Result::fail("Impulse size outside supported bounds");
    auto u16 = [](const unsigned char* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); };
    auto u32 = [](const unsigned char* p) {
        return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
            (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
    };
    std::array<unsigned char, 16> b {};
    if (stream->read(b.data(), 12) != 12 || std::memcmp(b.data(), "RIFF", 4) ||
        std::memcmp(b.data()+8, "WAVE", 4) || std::uint64_t(u32(b.data()+4))+8 != std::uint64_t(length))
        return juce::Result::fail("Not a bounded standard RIFF/WAVE file");
    unsigned channels = 0, rate = 0, align = 0, bits = 0;
    std::uint32_t dataBytes = 0;
    bool fmt = false, data = false;
    for (juce::int64 pos = 12; pos < length;)
    {
        if (length-pos < 8 || !stream->setPosition(pos) || stream->read(b.data(), 8) != 8)
            return juce::Result::fail("Truncated chunk");
        const auto size = u32(b.data()+4);
        const auto end = pos + 8 + juce::int64(size) + (size & 1u);
        if (end > length) return juce::Result::fail("Invalid chunk size");
        if (!std::memcmp(b.data(), "fmt ", 4))
        {
            if (fmt || size < 16 || stream->read(b.data(), 16) != 16)
                return juce::Result::fail("Invalid format chunk");
            fmt = true;
            const auto code = u16(b.data());
            channels = u16(b.data()+2); rate = u32(b.data()+4);
            const auto byteRate = u32(b.data()+8);
            align = u16(b.data()+12); bits = u16(b.data()+14);
            if ((channels != 1 && channels != 2 && channels != 4) || !validRate(rate) ||
                !((code == 1 && (bits == 16 || bits == 24 || bits == 32)) || (code == 3 && bits == 32)) ||
                align != channels*(bits/8) || byteRate != rate*align)
                return juce::Result::fail("Unsupported impulse format");
        }
        else if (!std::memcmp(b.data(), "data", 4))
        {
            if (data) return juce::Result::fail("Duplicate data chunk");
            data = true; dataBytes = size;
        }
        else if (!std::memcmp(b.data(), "pcry", 4))
            return juce::Result::fail("Unsupported protected or nonstandard chunk");
        pos = end;
    }
    if (!fmt || !data || !align || dataBytes % align || dataBytes == 0 ||
        double(dataBytes / align) > rate * maxSeconds)
        return juce::Result::fail("Invalid or excessive impulse length");
    if (!stream->setPosition(0)) return juce::Result::fail("Cannot rewind impulse");
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    const int frames = int(dataBytes / align);
    if (!reader || reader->numChannels != channels || reader->sampleRate != rate ||
        reader->bitsPerSample != bits || reader->lengthInSamples != frames)
        return juce::Result::fail("WAV reader disagrees with validated header");
    Impulse candidate;
    candidate.rate = rate;
    candidate.samples.setSize(int(channels), frames);
    if (!reader->read(candidate.samples.getArrayOfWritePointers(), int(channels), 0, frames) || !valid(candidate))
        return juce::Result::fail("Invalid impulse samples");
    destination = std::move(candidate);
    return juce::Result::ok();
}
enum class Layout { dualMono, monoToStereo, stereo, trueStereo };
enum class Output { insert, wetReturn };
// Channel order is LL, LR, RL, RR (input first). The default is intentionally invalid.
using Mapping = std::array<int,4>;
inline bool validMapping(Mapping m) noexcept
{
    std::sort(m.begin(), m.end());
    return m == Mapping{0,1,2,3};
}
struct Path { const Impulse* ir = nullptr; int channel = -1; };
// Explicit LL/LR/RL/RR from four mono files or two stereo files. Same-rate
// sources only; pad unequal tails, never trim or normalize individual paths.
inline juce::Result assemblePaths(const std::array<Path,4>& paths, Impulse& destination)
{
    double rate = 0; int n = 0;
    for (const auto& p : paths)
    {
        if (!p.ir || !valid(*p.ir) || p.channel < 0 || p.channel >= p.ir->samples.getNumChannels())
            return juce::Result::fail("Invalid matrix path");
        if (rate && rate != p.ir->rate) return juce::Result::fail("Matrix paths must share a sample rate");
        rate = p.ir->rate; n = std::max(n,p.ir->samples.getNumSamples());
    }
    Impulse next; next.rate = rate; next.samples.setSize(4,n); next.samples.clear();
    for (int i=0;i<4;++i)
        next.samples.copyFrom(i,0,paths[size_t(i)].ir->samples,paths[size_t(i)].channel,0,
                              paths[size_t(i)].ir->samples.getNumSamples());
    destination = std::move(next);
    return juce::Result::ok();
}
struct Controls { float mix = 1, wetGain = 1, width = 1; bool bypass = false; };
inline Controls bounded(Controls c) noexcept
{
    auto clamp = [](float x, float low, float high, float fallback) {
        return std::isfinite(x) ? std::clamp(x,low,high) : fallback;
    };
    c.mix=clamp(c.mix,0,1,1); c.wetGain=clamp(c.wetGain,0,4,1); c.width=clamp(c.width,0,2,1);
    return c;
}
class Core
{
    struct State
    {
        // Queue must outlive both processors.
        juce::dsp::ConvolutionMessageQueue queue;
        juce::dsp::Convolution first {juce::dsp::Convolution::NonUniform{512},queue};
        std::unique_ptr<juce::dsp::Convolution> second;
        juce::AudioBuffer<float> a,b;
        std::array<std::vector<float>,2> delay;
        size_t cursor = 0;
        int maximum = 0, tail = 0, pre = 0;
        Layout layout = Layout::stereo;
        Output output = Output::insert;
        juce::SmoothedValue<float> mix, gain, width;
        Controls target;
        void controls(Controls c, bool immediate) noexcept
        {
            target = bounded(c);
            auto set = [immediate](auto& v,float x) {
                if (immediate) v.setCurrentAndTargetValue(x); else v.setTargetValue(x);
            };
            set(mix,target.bypass ? 0.f : target.mix);
            set(gain,target.wetGain); set(width,target.width);
        }
    };
    std::unique_ptr<State> s;
public:
    // Lifecycle owner only, with processing stopped. Initial IR construction,
    // resampling, preparation, and old-state destruction never run in process.
    // No concurrent prepare, reset, control or process calls.
    bool prepare(const Impulse& ir, double deviceRate, int maximum, Layout layout,
                 Mapping map = {-1,-1,-1,-1}, float preSeconds = 0,
                 Controls controls = {}, Output output = Output::insert)
    {
        if (!valid(ir) || !validRate(deviceRate) || maximum < 1 || maximum > maxBlockSize ||
            !std::isfinite(preSeconds) || preSeconds < 0 || preSeconds > .25f ||
            (output != Output::insert && output != Output::wetReturn)) return false;
        const auto channels = ir.samples.getNumChannels();
        if (layout == Layout::trueStereo ? (channels != 4 || !validMapping(map)) :
            layout == Layout::dualMono ? channels != 1 :
            (layout != Layout::stereo && layout != Layout::monoToStereo) || channels != 2) return false;
        auto next = std::make_unique<State>();
        next->maximum=maximum; next->layout=layout; next->output=output;
        next->a.setSize(2,maximum); next->b.setSize(2,maximum);
        next->pre=int(std::llround(preSeconds*deviceRate));
        for(auto& d:next->delay) d.assign(size_t(next->pre),0.f);
        juce::dsp::ProcessSpec spec{deviceRate,juce::uint32(maximum),2};
        auto load = [&](juce::dsp::Convolution& conv,int l,int r) {
            juce::AudioBuffer<float> impulse(2,ir.samples.getNumSamples());
            impulse.copyFrom(0,0,ir.samples,l,0,ir.samples.getNumSamples());
            impulse.copyFrom(1,0,ir.samples,r,0,ir.samples.getNumSamples());
            // Preserve per-path gains and relative timing; JUCE handles rate conversion.
            conv.loadImpulseResponse(std::move(impulse),ir.rate,
                juce::dsp::Convolution::Stereo::yes,juce::dsp::Convolution::Trim::no,
                juce::dsp::Convolution::Normalise::no);
            conv.prepare(spec);
        };
        if(layout==Layout::trueStereo)
        {
            next->second=std::make_unique<juce::dsp::Convolution>(
                juce::dsp::Convolution::NonUniform{512},next->queue);
            load(next->first,map[0],map[1]); load(*next->second,map[2],map[3]);
        }
        else load(next->first,0,channels==1 ? 0 : 1);
        if(next->first.getLatency()!=0 || (next->second && next->second->getLatency()!=0)) return false;
        const auto frames=std::max(next->first.getCurrentIRSize(),
                                  next->second ? next->second->getCurrentIRSize() : 0);
        if(frames<=0) return false;
        next->tail=frames-1+next->pre;
        for(auto* v:{&next->mix,&next->gain,&next->width}) v->reset(deviceRate,.02);
        next->controls(controls,true);
        s=std::move(next); return true;
    }
    bool prepared() const noexcept { return bool(s); }
    int latencySamples() const noexcept { return 0; } // non-uniform zero-latency configuration
    int tailSamples() const noexcept { return s ? s->tail : 0; }
    // Exact logical wrapper sample payload, excluding JUCE FFT/queue internals and allocator overhead.
    std::size_t wrapperSampleBytes() const noexcept
    { return s ? sizeof(float)*(std::size_t(4)*s->maximum+s->delay[0].capacity()+s->delay[1].capacity()) : 0; }
    void setControls(Controls c) noexcept { if(s) s->controls(c,false); }
    void reset() noexcept
    {
        if(!s) return;
        s->first.reset(); if(s->second) s->second->reset();
        for(auto& d:s->delay) std::fill(d.begin(),d.end(),0.f);
        s->cursor=0; s->controls(s->target,true);
    }
    // Distinct stereo arrays; in-place, no file operations or wrapper allocation.
    // The owner serializes controls and processing at block boundaries.
    bool process(float* l,float* r,int n) noexcept
    {
        if(!s || !l || !r || l==r || n<0 || n>s->maximum) return false;
        if(n==0) return true;
        juce::ScopedNoDenormals noDenormals;
        auto& v=*s;
        auto* al=v.a.getWritePointer(0); auto* ar=v.a.getWritePointer(1);
        auto* bl=v.b.getWritePointer(0); auto* br=v.b.getWritePointer(1);
        for(int i=0;i<n;++i)
        {
            const auto x=std::isfinite(l[i])?l[i]:0.f, y=std::isfinite(r[i])?r[i]:0.f;
            l[i]=x; r[i]=y;
            if(v.layout==Layout::trueStereo) { al[i]=ar[i]=x; bl[i]=br[i]=y; }
            else if(v.layout==Layout::monoToStereo) al[i]=ar[i]=.5f*x+.5f*y;
            else { al[i]=x; ar[i]=y; }
        }
        auto run=[n](juce::dsp::Convolution& conv,juce::AudioBuffer<float>& buffer) {
            auto block=juce::dsp::AudioBlock<float>(buffer).getSubBlock(0,size_t(n));
            conv.process(juce::dsp::ProcessContextReplacing<float>(block));
        };
        run(v.first,v.a); if(v.second) run(*v.second,v.b);
        for(int i=0;i<n;++i)
        {
            float wl=al[i]+(v.second?bl[i]:0.f), wr=ar[i]+(v.second?br[i]:0.f);
            if(v.pre)
            {
                auto& a=v.delay[0][v.cursor]; auto& b=v.delay[1][v.cursor];
                std::swap(a,wl); std::swap(b,wr);
                if(++v.cursor==size_t(v.pre)) v.cursor=0;
            }
            const float w=v.width.getNextValue(), g=v.gain.getNextValue(), m=v.mix.getNextValue();
            const float mid=.5f*wl+.5f*wr, side=(.5f*wl-.5f*wr)*w;
            const float dry=v.output==Output::wetReturn ? 0.f : 1.f-m;
            l[i]=dry*l[i]+m*g*(mid+side); r[i]=dry*r[i]+m*g*(mid-side);
        }
        return true;
    }
};
}
