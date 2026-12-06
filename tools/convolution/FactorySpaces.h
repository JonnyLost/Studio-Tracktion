// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AcousticRegistry.h"
#include <array>
#include <cstdint>
namespace studio::acoustics::factory
{
namespace lib=library;
// Fictional acoustic designs; decay values are synthesis targets, not measurements.
struct Design
{
    const char* key; const char* name; const char* category; const char* application;
    double seconds, lowT60, highT60, onsetMs, buildMs, reflectionMs, earlyLevel, cross, flutterMs;
    uint32_t seed;
};
inline constexpr std::array<Design,16> designs {{
    {"oak-symphony","Oak Symphony Hall","Symphony Concert Halls","Full orchestra; warm sustained strings",3.5,2.65,1.45,22,55,17,.32,.70,0,101},
    {"grand-symphony","Grand Symphony Hall","Symphony Concert Halls","Large romantic orchestra; broad tail",4,3.3,2.0,32,80,24,.28,.78,0,102},
    {"clear-symphony","Clear Symphony Hall","Symphony Concert Halls","Detailed orchestration; articulate woodwinds",2.8,1.95,1.65,18,38,13,.37,.62,0,103},
    {"chamber-wood","Wood Chamber Hall","Chamber Music Spaces","String quartet; small ensembles",2.1,1.45,.86,12,25,9,.41,.52,0,104},
    {"recital","Intimate Recital Hall","Recital Halls","Solo piano; acoustic recital",2.5,1.85,1.28,15,32,11,.35,.57,0,105},
    {"scoring-large","Cinematic Scoring Stage","Film Scoring Stages","Orchestral film score; controlled tail",2.9,2.15,1.25,17,42,16,.30,.68,0,106},
    {"scoring-tight","Tight Scoring Stage","Film Scoring Stages","Percussion; rhythmic action cues",1.8,1.15,.74,10,21,8,.42,.44,0,107},
    {"live-room","Warm Live Room","Recording Studios","Acoustic instruments; drums",1.4,.82,.53,6,18,6,.47,.48,0,108},
    {"studio-room","Dry Studio Room","Recording Studios","Close instruments; speech",.9,.48,.30,4,11,4,.51,.35,0,109},
    {"stone-church","Stone Church","Churches and Cathedrals","Choir; chamber organ",3.7,3.1,1.75,24,75,22,.28,.79,0,110},
    {"vaulted-cathedral","Vaulted Cathedral","Churches and Cathedrals","Sacred choral music; expansive organ",4,4.8,2.4,39,115,31,.22,.86,0,111},
    {"opera","Velvet Opera House","Theatres and Opera Houses","Operatic ensemble; voice",3,2.25,1.3,20,47,16,.40,.66,0,112},
    {"jazz","Intimate Jazz Club","Jazz Clubs","Small jazz ensemble; upright bass",1.3,.76,.44,5,15,6,.49,.45,0,113},
    {"ballroom","Polished Ballroom","Ballrooms","Dance orchestra; strings",3.1,2.45,1.82,18,48,19,.36,.73,0,114},
    {"plate","Luminous Plate","Plates and Classic Reverbs","Vocals; lead instruments; non-room effect",2.8,2.2,2.05,3,8,0,0,.69,0,115},
    {"stone-vault","Echoing Stone Vault","Creative and Experimental Spaces","Atmospheres; percussion; periodic echoes",3.6,3.0,1.35,26,70,23,.30,.73,87,116}
}};
inline lib::File root(){return lib::defaultRoot().getSiblingFile("Factory Acoustic Spaces");}
inline juce::String sourceKey(const Design& d){return "Studio Original Spaces v1 / "+juce::String(d.key);}
inline double noise(uint32_t& s) noexcept
{
    s=1664525u*s+1013904223u;return double(s)/2147483648.-1.;
}
inline juce::Result generate(const Design& d,const juce::File& target)
{
    constexpr int rate=44100,channels=4;
    const int frames=int(std::llround(d.seconds*rate));
    if(frames<=0||frames>4*rate)return juce::Result::fail("Invalid factory duration");
    juce::AudioBuffer<float> ir(channels,frames);ir.clear();
    std::array<uint32_t,6> seeds{};
    for(size_t i=0;i<seeds.size();++i)seeds[i]=d.seed*2654435761u+uint32_t(i+1)*2246822519u;
    std::array<double,6> low{};
    const int onset=int(d.onsetMs*.001*rate);
    const double build=std::max(.001,d.buildMs*.001);
    const double lp=1-std::exp(-2*3.141592653589793*850/rate);
    for(int i=onset;i<frames;++i)
    {
        const double t=double(i-onset)/rate;
        const double ramp=std::min(1.,t/build);
        const double bass=std::exp(-6.90775527898*t/d.lowT60);
        const double treble=std::exp(-6.90775527898*t/d.highT60);
        std::array<double,6> bands{};
        for(size_t k=0;k<bands.size();++k)
        {
            const auto x=noise(seeds[k]);low[k]+=lp*(x-low[k]);
            bands[k]=bass*low[k]*2.5+treble*(x-low[k]);
        }
        for(int ch=0;ch<channels;++ch)
        {
            const bool cross=ch==1||ch==2;
            const int output=ch==0||ch==2?0:1;
            const double sample=(.28*bands[size_t(output)]+.96*bands[size_t(ch+2)])*ramp*(cross?d.cross:1.);
            ir.setSample(ch,i,float(sample*.022));
        }
    }
    if(d.earlyLevel>0)
        for(int ch=0;ch<channels;++ch)
        {
            uint32_t random=d.seed*257u+uint32_t(ch+1)*7919u;
            const double pathGain=(ch==1||ch==2)?d.cross:1.;
            for(int k=0;k<9;++k)
            {
                const double ms=d.onsetMs+double(k)*d.reflectionMs*.56+(noise(random)+1)*d.reflectionMs*.18+ch*1.1;
                const int frame=int(ms*.001*rate);
                if(frame<1||frame+3>=frames)continue;
                const float level=float((noise(random)>0?1:-1)*d.earlyLevel*.23*pathGain/std::pow(double(k+1),.78));
                ir.addSample(ch,frame,level);
                ir.addSample(ch,frame+1,.42f*level);
                ir.addSample(ch,frame+2,.15f*level);
            }
            if(d.flutterMs>0)
                for(int k=1;k<=10;++k)
                {
                    const int frame=int((d.onsetMs+d.flutterMs*k+ch*1.1)*.001*rate);
                    if(frame<frames)ir.addSample(ch,frame,float(.09*pathGain*std::pow(.72,k-1)));
                }
        }
    const int taper=std::min(frames/4,int(.12*rate));
    double energy=0,peak=0;
    for(int ch=0;ch<channels;++ch)
        for(int i=0;i<frames;++i)
        {
            float x=ir.getSample(ch,i);
            if(i>=frames-taper){const double f=double(frames-1-i)/std::max(1,taper-1);x*=float(f*f*(3-2*f));}
            ir.setSample(ch,i,x);energy+=double(x)*x;peak=std::max(peak,double(std::abs(x)));
        }
    if(energy<=0||peak<=0)return juce::Result::fail("Silent factory design");
    const double gain=std::min(.38/peak,std::sqrt(.72/energy));
    juce::MemoryOutputStream out;
    out.write("RIFF",4);out.writeInt(36+frames*channels*2);out.write("WAVEfmt ",8);out.writeInt(16);
    out.writeShort(1);out.writeShort(channels);out.writeInt(rate);out.writeInt(rate*channels*2);
    out.writeShort(channels*2);out.writeShort(16);out.write("data",4);out.writeInt(frames*channels*2);
    for(int i=0;i<frames;++i)for(int ch=0;ch<channels;++ch)
        out.writeShort(short(std::llround(std::clamp(double(ir.getSample(ch,i))*gain,-1.,1.)*32767)));
    return target.replaceWithData(out.getData(),out.getDataSize())?juce::Result::ok():juce::Result::fail("Cannot write factory IR");
}
struct InstallReport{int added=0,retained=0,repaired=0;};
inline juce::Result install(const juce::File& destination,const juce::File& registry,InstallReport& report)
{
    report={};lib::Catalog catalog;
    auto r=lib::manifest(destination).exists()?lib::read(destination,catalog):lib::create(destination,"Studio Factory - Original Spaces",catalog);
    if(r.failed())return r;
    for(const auto& d:designs)
    {
        const auto source=sourceKey(d);
        const lib::Preset* existing=nullptr;
        for(const auto& p:catalog.presets)
            if(p.source==source&&p.collection==lib::Collection::factory&&p.origin==lib::Origin::original)
            {existing=&p;break;}
        if(existing&&lib::availability(destination,*existing,true)==lib::Availability::available){++report.retained;continue;}
        juce::TemporaryFile wav(".wav");
        if(auto status=generate(d,wav.getFile());status.failed())return status;
        if(existing)
        {
            if(auto status=lib::repair(destination,{catalog.id,existing->id},wav.getFile());status.failed())return status;
            ++report.repaired;continue;
        }
        lib::Preset p;p.name=d.name;p.category=d.category;p.applications=d.application;
        p.description="Original synthetic acoustic design; not a measured location. Low/high decay targets "+
            juce::String(d.lowT60,2)+"/"+juce::String(d.highT60,2)+" s; IR duration "+juce::String(d.seconds,2)+" s.";
        if(d.lowT60>d.seconds)p.description+=" Preview tail tapered to fit the current Stage limit.";
        p.collection=lib::Collection::factory;p.origin=lib::Origin::original;p.source=source;p.sourceVersion="1";
        p.license="Studio-authored synthetic impulse response; no external recordings.";
        p.room.layout=Layout::trueStereo;p.room.mapping={0,1,2,3};
        juce::String id;
        if(auto status=lib::importWave(destination,wav.getFile(),p,catalog,id);status.failed())return status;
        ++report.added;
    }
    lib::Registry roots;return lib::registerRoot(registry,destination,roots);
}
}
