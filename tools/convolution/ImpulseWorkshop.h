// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MeasuredSpaces.h"
namespace studio::acoustics::workshop
{
namespace lib=library;
using namespace juce;
enum class Format { unconfirmed, mono, monoStereo, independentStereo, matrix, acnSn3d, fuma };
inline String formatName(Format f)
{
    switch(f)
    {
        case Format::mono:return "Mono";
        case Format::monoStereo:return "Single source / stereo receiver";
        case Format::independentStereo:return "Independent stereo";
        case Format::matrix:return "Explicit true-stereo matrix";
        case Format::acnSn3d:return "FOA ACN/SN3D W,Y,Z,X";
        case Format::fuma:return "FOA FuMa W,X,Y,Z";
        default:return "Unconfirmed";
    }
}
struct Recipe
{
    Format format=Format::unconfirmed;
    Mapping map{-1,-1,-1,-1};
    bool wetConfirmed=false,removeDirect=false;
    double originMs=0,directEndMs=0,endMs=4000,fadeInMs=5,fadeOutMs=100,gainDb=0;
};
struct Prepared {Impulse ir;Layout layout=Layout::dualMono;Mapping map{-1,-1,-1,-1};};
struct ChannelStats {float peak=0;double rms=0,peakMs=0,energy=0;};
inline std::vector<ChannelStats> inspect(const Impulse& ir)
{
    std::vector<ChannelStats> stats;
    if(!valid(ir))return stats;
    const int n=ir.samples.getNumSamples();
    for(int ch=0;ch<ir.samples.getNumChannels();++ch)
    {
        ChannelStats s;
        for(int i=0;i<n;++i)
        {
            const auto v=ir.samples.getSample(ch,i);s.energy+=double(v)*v;
            if(std::abs(v)>s.peak){s.peak=std::abs(v);s.peakMs=i*1000./ir.rate;}
        }
        s.rms=std::sqrt(s.energy/n);stats.push_back(s);
    }
    return stats;
}
struct Bin {float lo=0,hi=0;};
inline std::vector<Bin> envelope(const Impulse& ir,int channel,int begin,int end,int count)
{
    if(channel<0||channel>=ir.samples.getNumChannels()||begin<0||end>ir.samples.getNumSamples()||end<=begin||count<=0||count>4096)return {};
    std::vector<Bin> out(size_t(count),Bin{});
    for(int j=0;j<count;++j)
    {
        const int a=begin+int(int64_t(end-begin)*j/count);
        const int b=std::min(end,std::max(a+1,begin+int(int64_t(end-begin)*(j+1)/count)));
        auto& bin=out[size_t(j)];
        bin.lo=bin.hi=ir.samples.getSample(channel,a);
        for(int i=a+1;i<b;++i)
        {
            const auto v=ir.samples.getSample(channel,i);bin.lo=std::min(bin.lo,v);bin.hi=std::max(bin.hi,v);
        }
    }
    return out;
}
inline Result prepare(const Impulse& source,const Recipe& r,Prepared& output)
{
    if(!valid(source)||!r.wetConfirmed)return Result::fail("Confirm wet-only source or a documented direct-sound removal interval.");
    const int channels=source.samples.getNumChannels(),n=source.samples.getNumSamples();
    const auto finite=[](double x,double lo,double hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
    if(!finite(r.originMs,0,30000)||!finite(r.endMs,0,30000)||!finite(r.directEndMs,0,30000)||
       !finite(r.fadeInMs,0,250)||!finite(r.fadeOutMs,0,1000)||!finite(r.gainDb,-36,18))
        return Result::fail("Invalid edit values.");
    const auto frame=[&](double ms){return int(std::llround(ms*source.rate*.001));};
    const int start=frame(r.originMs),end=frame(r.endMs),cut=r.removeDirect?frame(r.directEndMs):start;
    if(start<0||end>n||end-start<2||end-start>int(source.rate*4)||cut<start||cut>=end-1||
       (r.removeDirect&&cut==start))
        return Result::fail("Choose valid common boundaries and a preview length of at most 4 seconds.");
    const bool decode=r.format==Format::acnSn3d||r.format==Format::fuma;
    Prepared next;
    switch(r.format)
    {
        case Format::mono:if(channels!=1)return Result::fail("Mono requires one channel");next.layout=Layout::dualMono;break;
        case Format::monoStereo:case Format::independentStereo:
            if(channels!=2)return Result::fail("Stereo requires two channels");
            next.layout=r.format==Format::monoStereo?Layout::monoToStereo:Layout::stereo;break;
        case Format::matrix:
            if(channels!=4||!validMapping(r.map))return Result::fail("Map LL, LR, RL, RR explicitly.");
            next.layout=Layout::trueStereo;next.map=r.map;break;
        case Format::acnSn3d:case Format::fuma:
            if(channels!=4)return Result::fail("First-order Ambisonics requires four channels");
            next.layout=Layout::monoToStereo;break;
        default:return Result::fail("Confirm the documented source format.");
    }
    if(r.format!=Format::matrix&&r.map!=Mapping{-1,-1,-1,-1})return Result::fail("Unexpected matrix map.");
    const int length=end-start,outputChannels=decode?2:channels;
    next.ir.rate=source.rate;next.ir.samples.setSize(outputChannels,length);
    const int fadeIn=frame(r.fadeInMs),fadeOut=frame(r.fadeOutMs);
    if(fadeIn>length-(cut-start)||fadeOut>length-(cut-start))
        return Result::fail("Fades must fit within retained wet interval.");
    const double gain=std::pow(10.,r.gainDb/20.);
    const auto smooth=[](double x){x=std::clamp(x,0.,1.);return x*x*(3.-2.*x);};
    double energy=0;
    for(int i=0;i<length;++i)
    {
        const int at=start+i;
        double w=at<cut?0.:1.;
        if(fadeIn>0)w*=smooth(double(at-cut)/fadeIn);
        if(fadeOut>0&&i>=length-fadeOut)w*=smooth(double(length-1-i)/std::max(1,fadeOut-1));
        for(int ch=0;ch<outputChannels;++ch)
        {
            double v=source.samples.getSample(ch,at);
            if(decode)
            {
                // Explicit first-order horizontal virtual cardioids at +/-30 degrees.
                // ACN/SN3D [W,Y,Z,X], FuMa [W,X,Y,Z], W convention correction only.
                // Z is intentionally unused. This is stereo, never a true-stereo matrix.
                const bool acn=r.format==Format::acnSn3d;
                const double W=source.samples.getSample(0,at)*(acn?1.:std::sqrt(2.));
                const double X=source.samples.getSample(acn?3:1,at);
                const double Y=source.samples.getSample(acn?1:2,at);
                v=.5*(W+.8660254037844386*X+(ch==0?.5:-.5)*Y);
            }
            v*=w*gain;
            if(!std::isfinite(v)||std::abs(v)>64.)return Result::fail("Edited response exceeds supported sample range.");
            next.ir.samples.setSample(ch,i,float(v));energy+=v*v;
        }
    }
    if(energy<1.e-12)return Result::fail("No retained wet energy.");
    output=std::move(next);return Result::ok();
}
inline String recipeText(const Recipe& r)
{
    String s="Workshop v1; "+formatName(r.format)+"; "+(r.removeDirect?"direct interval removed":"user-confirmed wet-only")
        +"; origin "+String(r.originMs,6)+" ms; end "+String(r.endMs,6)+" ms; direct end "+String(r.directEndMs,6)
        +" ms; fade in "+String(r.fadeInMs,6)+" ms; fade out "+String(r.fadeOutMs,6)+" ms; gain "+String(r.gainDb,3)+" dB; original rate.";
    if(r.format==Format::matrix)
        s+=" LL/LR/RL/RR source channels "+String(r.map[0]+1)+"/"+String(r.map[1]+1)+"/"+String(r.map[2]+1)+"/"+String(r.map[3]+1)+".";
    if(r.format==Format::acnSn3d||r.format==Format::fuma)s+=" Horizontal virtual cardioids +/-30 deg; height discarded; not binaural or true stereo.";
    return s;
}
inline File root(){return lib::defaultRoot().getSiblingFile("Workshop Acoustic Spaces");}
inline Result save(const File& dest,const File& registry,const File& original,const String& expectedHash,
                   const Recipe& recipe,lib::Preset proposed,lib::Catalog& catalog,String& id)
{
    if(!lib::safeRoot(dest)||measured::originals(dest).isSymbolicLink()||!lib::digestValid(expectedHash))
        return Result::fail("Invalid Workshop archive.");
    TemporaryFile staged(".wav");
    if(auto r=lib::stageCopy(original,staged.getFile().getParentDirectory(),lib::maxAudio,staged.getFile());r.failed())return r;
    String hash;if(auto r=lib::digest(staged.getFile(),lib::maxAudio,hash);r.failed())return r;
    if(hash!=expectedHash)return Result::fail("Original changed since inspection; reopen it.");
    Impulse raw;Prepared prepared;
    if(auto r=readWave(staged.getFile(),raw);r.failed())return r;
    if(auto r=prepare(raw,recipe,prepared);r.failed())return r;
    TemporaryFile wet(".wav");
    if(auto r=measured::writeFloatWave(prepared.ir,wet.getFile());r.failed())return r;
    String wetHash;if(auto r=lib::digest(wet.getFile(),lib::maxAudio,wetHash);r.failed())return r;
    auto r=lib::manifest(dest).exists()?lib::read(dest,catalog):lib::create(dest,"Studio Workshop Acoustic Spaces",catalog);
    if(r.failed())return r;
    if(auto status=measured::originals(dest).createDirectory();status.failed())return status;
    if(auto status=lib::publishBlob(staged.getFile(),measured::originals(dest).getChildFile(hash+".wav"),hash,lib::maxAudio);status.failed())return status;
    proposed.collection=lib::Collection::user;proposed.origin=lib::Origin::imported;
    proposed.source="Workshop original SHA256 "+hash+" | "+proposed.source;
    proposed.sourceVersion="Workshop v1";
    proposed.description+=String(" | ")+recipeText(recipe);
    proposed.license+=" | Local derivative; redistribution not independently verified.";
    proposed.room.layout=prepared.layout;proposed.room.mapping=prepared.map;
    for(const auto& p:catalog.presets)
        if(p.source==proposed.source&&p.audioHash==wetHash&&p.name==proposed.name&&p.category==proposed.category&&
           p.license==proposed.license&&p.description==proposed.description&&p.room.layout==proposed.room.layout&&p.room.mapping==proposed.room.mapping)
        {
            if(lib::availability(dest,p,true)!=lib::Availability::available)
                if(auto status=lib::repair(dest,{catalog.id,p.id},wet.getFile());status.failed())return status;
            id=p.id;lib::Registry roots;return lib::registerRoot(registry,dest,roots);
        }
    if(auto status=lib::importWave(dest,wet.getFile(),proposed,catalog,id);status.failed())return status;
    lib::Registry roots;return lib::registerRoot(registry,dest,roots);
}
// Offline preview excitation: short original impulse-like percussive chord.
// Same source and fixed monitor gain for A/B, with a safety cap on each render.
inline Result audition(const Prepared& prepared,double rate,bool dry,AudioBuffer<float>& output)
{
    if(!validRate(rate)||rate>192000||!valid(prepared.ir)||prepared.ir.samples.getNumSamples()>prepared.ir.rate*4)
        return Result::fail("Invalid audition configuration.");
    Core core;
    if(!core.prepare(prepared.ir,rate,256,prepared.layout,prepared.map,0,{1,1,1,false},Output::insert))
        return Result::fail("Cannot prepare audition.");
    const int sourceFrames=int(rate*.36),total=sourceFrames+core.tailSamples();
    AudioBuffer<float> next(2,total);next.clear();
    for(int i=0;i<sourceFrames;++i)
    {
        const double t=i/rate;
        const double env=std::min(1.,t*500.)*std::exp(-t*22.);
        const float x=float(.12*env*(std::sin(2*3.141592653589793*220*t)+.5*std::sin(2*3.141592653589793*329.628*t)
            +.4*std::sin(2*3.141592653589793*440*t)));
        next.setSample(0,i,x);next.setSample(1,i,x);
    }
    if(!dry)
        for(int i=0;i<total;i+=256)
            if(!core.process(next.getWritePointer(0,i),next.getWritePointer(1,i),std::min(256,total-i)))return Result::fail("Audition render failed.");
    float peak=0;
    for(int ch=0;ch<2;++ch)for(int i=0;i<total;++i)
    {
        const float v=next.getSample(ch,i);if(!std::isfinite(v))return Result::fail("Nonfinite audition.");
        peak=std::max(peak,std::abs(v));
    }
    next.applyGain(std::min(.5f,.25f/std::max(.00001f,peak)));
    output=std::move(next);return Result::ok();
}
}
