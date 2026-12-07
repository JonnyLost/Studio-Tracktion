// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <vector>
#include <numeric>
#include <istream>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace studio::recovery
{
struct Pcm
{
    unsigned bits = 0, channels = 0, rate = 0;
    std::uint64_t offset = 0, frames = 0;
    bool bigEndian = false;
};

inline std::uint32_t little (const char* bytes, unsigned count)
{
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= std::uint32_t (static_cast<unsigned char> (bytes[i])) << (8 * i);
    return value;
}

inline void read (std::istream& input, char* bytes, std::streamsize count)
{
    if (! input.read (bytes, count)) throw std::runtime_error ("Truncated recording or read failure.");
}

inline Pcm inspect (std::istream& input, std::uint64_t size, std::optional<Pcm> verified = {})
{
    input.seekg (0);
    char header[12]{};
    read (input, header, static_cast<std::streamsize> (std::min<std::uint64_t> (size, sizeof header)));
    const std::string_view magic (header, 4);
    if (magic != "RIFF")
    {
        if (magic == "RIFX" || magic == "RF64" || magic == "FORM" || magic == "OggS" || magic == "fLaC")
            throw std::runtime_error ("Unsupported recording container.");
        if (! verified) throw std::runtime_error ("Unidentified recording. Raw PCM requires verified format evidence.");
        const auto p = *verified;
        if ((p.bits != 16 && p.bits != 24) || (p.channels != 1 && p.channels != 2)
            || p.rate < 8000 || p.rate > 384000 || p.frames == 0 || p.offset >= size)
            throw std::runtime_error ("Invalid verified PCM parameters.");
        const auto width = p.channels * (p.bits / 8);
        if ((size - p.offset) % width || (size - p.offset) / width != p.frames)
            throw std::runtime_error ("Raw recording size differs from the verified frame count.");
        return p;
    }
    if (std::string_view (header + 8, 4) != "WAVE" || std::uint64_t (little (header + 4, 4)) + 8 != size)
        throw std::runtime_error ("Invalid or truncated RIFF/WAVE container.");
    Pcm p;
    unsigned width = 0;
    std::uint64_t dataSize = 0;
    for (std::uint64_t pos = 12; pos < size;)
    {
        if (size - pos < 8) throw std::runtime_error ("Truncated WAV chunk header.");
        input.seekg (static_cast<std::streamoff> (pos));
        char chunk[8];
        read (input, chunk, sizeof chunk);
        const std::string_view tag (chunk, 4);
        const std::uint64_t bytes = little (chunk + 4, 4);
        pos += 8;
        if (bytes + (bytes & 1) > size - pos) throw std::runtime_error ("Truncated WAV chunk.");
        if (tag == "fmt ")
        {
            char fmt[16];
            if (width || bytes < sizeof fmt) throw std::runtime_error ("Invalid WAV format chunk.");
            read (input, fmt, sizeof fmt);
            p.channels = little (fmt + 2, 2);
            p.rate = little (fmt + 4, 4);
            p.bits = little (fmt + 14, 2);
            width = p.channels * (p.bits / 8);
            if (little (fmt, 2) != 1 || (p.bits != 16 && p.bits != 24)
                || (p.channels != 1 && p.channels != 2) || p.rate < 8000 || p.rate > 384000)
                throw std::runtime_error ("Unsupported WAV encoding. Expected 16- or 24-bit mono/stereo PCM.");
            if (little (fmt + 12, 2) != width || little (fmt + 8, 4) != width * p.rate)
                throw std::runtime_error ("Inconsistent WAV frame layout.");
        }
        if (tag == "data")
        {
            if (p.offset) throw std::runtime_error ("Ambiguous WAV with multiple data chunks.");
            p.offset = pos;
            dataSize = bytes;
        }
        pos += bytes + (bytes & 1);
    }
    if (! width || ! dataSize || dataSize % width) throw std::runtime_error ("Missing or incomplete WAV frames.");
    p.frames = dataSize / width;
    return p;
}

// A bounded signal sanity check, not a general-purpose format detector.
// A pitched raw candidate must have a clear period near the supplied note
// under little endian stereo interpretation, substantially stronger than
// the alternative big endian interpretation. This is additional evidence,
// not proof of a codec. Caller must establish the source-specific scope.
inline bool pianoPcmSignal(std::istream& input,std::uint64_t frames,int midi,const std::atomic<bool>& cancelled)
{
    if(midi<21||midi>108||frames<12000||cancelled.load())return false;
    const auto start=std::min<std::uint64_t>(4410,frames/8);
    const int n=int(std::min<std::uint64_t>(22050,frames-start));
    std::vector<char> data(size_t(n)*4);
    input.clear();input.seekg(std::streamoff(start*4));read(input,data.data(),std::streamsize(data.size()));
    const double period=44100.0/(440.0*std::pow(2.0,(midi-69)/12.0));
    const int lo=std::max(2,int(std::floor(period*.95))),hi=int(std::ceil(period*1.05));
    auto score=[&](bool big,int channel){
        std::vector<double> x(size_t(n),0.0);double sum=0;
        for(int i=0;i<n;++i){const auto* p=data.data()+size_t(i)*4+channel*2;
            const int u=big?int(static_cast<unsigned char>(p[1]))+256*int(static_cast<unsigned char>(p[0])):int(little(p,2));
            x[size_t(i)]=u>=32768?u-65536:u;sum+=x[size_t(i)];}
        const double mean=sum/n;double energy=0;
        for(auto& v:x){v-=mean;energy+=v*v;}
        if(energy/n<16.0)return 0.0;
        double best=0;
        for(int lag=lo;lag<=hi&&lag<n/2;++lag){
            if(cancelled.load())return 0.0;
            double xy=0,xx=0,yy=0;
            for(int i=0;i<n-lag;++i){auto a=x[size_t(i)],b=x[size_t(i+lag)];xy+=a*b;xx+=a*a;yy+=b*b;}
            if(xx>0&&yy>0)best=std::max(best,xy/std::sqrt(xx*yy));
        }
        return best;
    };
    const double le=std::max(score(false,0),score(false,1));
    const double be=std::max(score(true,0),score(true,1));
    return !cancelled.load()&&le>=.35&&le-be>=.20;
}


// G1.8: conservative, bounded screening for ordinary headerless PCM.
// A score is evidence of signal continuity, NOT proof of codec, rate or
// channel layout. No encrypted/opaque format is decrypted or guessed.
inline double auditionSample(const char* bytes,unsigned bits,bool big)
{
    const auto width=bits/8;
    std::uint32_t u=0;
    for(unsigned j=0;j<width;++j)
        u|=std::uint32_t(static_cast<unsigned char>(bytes[big?width-1-j:j]))<<(8*j);
    const auto full=std::int64_t(1)<<bits;
    const auto value=(u&(std::uint32_t(1)<<(bits-1)))?std::int64_t(u)-full:std::int64_t(u);
    return double(value)/double(full/2);
}
inline std::optional<Pcm> auditionLayout(std::istream& input,std::uint64_t size,Pcm layout)
{
    if((layout.bits!=16&&layout.bits!=24)||(layout.channels!=1&&layout.channels!=2)
       ||layout.rate<8000||layout.rate>96000||size<512||size>64*1024*1024||layout.offset!=0)return {};
    const auto width=layout.channels*(layout.bits/8);
    if(size%width)return {};
    input.clear();input.seekg(0);
    char magic[4]{};read(input,magic,4);
    const std::string_view tag(magic,4);
    if(tag=="RIFF"||tag=="RIFX"||tag=="RF64"||tag=="FORM"||tag=="OggS"||tag=="fLaC"
       ||tag.substr(0,2)=="PK"||tag.substr(0,3)=="ID3"||tag=="MThd")return {};
    layout.frames=size/width;
    input.clear();
    try{return inspect(input,size,layout);}catch(const std::exception&){return {};}
}
inline double auditionSignalScore(std::istream& input,const Pcm& p,const std::atomic<bool>& cancelled)
{
    if(p.frames<128||p.offset!=0||(p.bits!=16&&p.bits!=24)||(p.channels!=1&&p.channels!=2))return -1;
    const unsigned bytes=p.bits/8, width=bytes*p.channels;
    // Multiple windows keep a short silence or decay from dominating.
    const std::array<std::uint64_t,3> starts{{0,p.frames/8,p.frames/2}};
    double best=-1;
    for(auto start:starts){
        if(cancelled.load())throw std::runtime_error("Audition cancelled.");
        const auto n=std::size_t(std::min<std::uint64_t>(8192,p.frames-start));
        if(n<128)continue;
        std::vector<char> data(n*width);
        input.clear();input.seekg(std::streamoff(start*width));read(input,data.data(),std::streamsize(data.size()));
        double combined=0;bool plausible=true;
        for(unsigned ch=0;ch<p.channels;++ch){
            double sum=0,energy=0,diff=0,previous=0;std::size_t clipped=0;
            for(std::size_t i=0;i<n;++i){
                const auto v=auditionSample(data.data()+i*width+ch*bytes,p.bits,p.bigEndian);
                sum+=v;energy+=v*v;
                if(i){const auto d=v-previous;diff+=d*d;}
                previous=v;if(std::abs(v)>0.995)++clipped;
            }
            const auto variance=energy-sum*sum/double(n);
            // Refuse constant/DC, near-silent, clipped or noise-like windows.
            if(variance/double(n)<1e-10||clipped>n/20){plausible=false;break;}
            const auto continuity=1.0-diff/(2.0*variance);
            if(continuity<0.15){plausible=false;break;}
            combined+=std::min(1.0,continuity);
        }
        if(plausible)best=std::max(best,combined/p.channels);
    }
    return best;
}

inline void writeLittle (std::ostream& output, std::uint32_t value, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        output.put (static_cast<char> (value >> (8 * i)));
}

inline void convert (std::istream& input, std::ostream& output, std::uint64_t size,
                     std::optional<Pcm> verified, const std::atomic<bool>& cancelled)
{
    const auto p = inspect (input, size, verified);
    input.seekg (0);
    char magic[4]{};
    if (size >= 4) read (input, magic, sizeof magic);
    const bool wav = std::string_view (magic, 4) == "RIFF";
    const auto width = p.bits / 8;
    const auto bytes = wav ? size : size - p.offset;
    if (! wav)
    {
        if (bytes + (bytes & 1) + 36 > UINT32_MAX) throw std::runtime_error ("Recording exceeds RIFF size limit.");
        output.write ("RIFF", 4);
        writeLittle (output, static_cast<std::uint32_t> (bytes + (bytes & 1) + 36), 4);
        output.write ("WAVEfmt ", 8);
        writeLittle (output, 16, 4);
        writeLittle (output, 1, 2);
        writeLittle (output, p.channels, 2);
        writeLittle (output, p.rate, 4);
        writeLittle (output, p.rate * width * p.channels, 4);
        writeLittle (output, width * p.channels, 2);
        writeLittle (output, p.bits, 2);
        output.write ("data", 4);
        writeLittle (output, static_cast<std::uint32_t> (bytes), 4);
    }
    input.seekg (static_cast<std::streamoff> (wav ? 0 : p.offset));
    std::array<char, 65520> buffer;
    for (std::uint64_t left = bytes; left > 0;)
    {
        if (cancelled.load()) throw std::runtime_error ("Import cancelled.");
        const auto count = static_cast<std::size_t> (std::min<std::uint64_t> (left, buffer.size()));
        read (input, buffer.data(), static_cast<std::streamsize> (count));
        if (! wav && p.bigEndian)
            for (std::size_t i = 0; i < count; i += width)
                std::reverse (buffer.data() + i, buffer.data() + i + width);
        if (! output.write (buffer.data(), static_cast<std::streamsize> (count)))
            throw std::runtime_error ("Could not write destination recording.");
        left -= count;
    }
    if (! wav && (bytes & 1)) output.put (0);
    if (! output.flush()) throw std::runtime_error ("Could not finish destination recording.");
}
}
