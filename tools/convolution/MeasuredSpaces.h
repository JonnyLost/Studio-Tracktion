// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AcousticRegistry.h"
namespace studio::acoustics::measured
{
namespace lib=library;
using namespace juce;
inline File root(){return lib::defaultRoot().getSiblingFile("Real World Acoustic Spaces");}
inline File originals(const File& dest){return dest.getChildFile("Original Recordings");}
struct Preparation
{
    // One common time origin and one common direct-removal boundary for all
    // channels: never align the ears independently or shift matrix paths.
    double originMs=0, directEndMs=0;
    bool alreadyWet=false;
    Layout layout=Layout::monoToStereo;
    Mapping mapping{-1,-1,-1,-1};
};
inline bool validLayout(int channels,const Preparation& p)
{
    if(channels==1)return p.layout==Layout::dualMono&&p.mapping==Mapping{-1,-1,-1,-1};
    if(channels==2)return (p.layout==Layout::monoToStereo||p.layout==Layout::stereo)&&p.mapping==Mapping{-1,-1,-1,-1};
    return channels==4&&p.layout==Layout::trueStereo&&validMapping(p.mapping);
}
struct Analysis {double seconds=0, strongestMs=0;float peak=0;};
inline Analysis analyse(const Impulse& ir)
{
    Analysis a;
    if(!valid(ir))return a;
    a.seconds=double(ir.samples.getNumSamples())/ir.rate;
    for(int ch=0;ch<ir.samples.getNumChannels();++ch)
        for(int i=0;i<ir.samples.getNumSamples();++i)
        {
            const float x=std::abs(ir.samples.getSample(ch,i));
            if(x>a.peak){a.peak=x;a.strongestMs=1000.*i/ir.rate;}
        }
    return a;
}
inline Result prepare(const Impulse& in,const Preparation& p,Impulse& out)
{
    if(!valid(in)||!validLayout(in.samples.getNumChannels(),p))
        return Result::fail("Confirm mono, stereo, or documented true-stereo matrix; Ambisonics is not a matrix.");
    if(!std::isfinite(p.originMs)||!std::isfinite(p.directEndMs)||p.originMs<0||p.originMs>30000||
       p.directEndMs<p.originMs||p.directEndMs>30000)
        return Result::fail("Invalid common origin or direct-sound end.");
    if(p.alreadyWet&&(p.originMs!=0||p.directEndMs!=0))
        return Result::fail("Wet-only mode requires zero origin and direct end.");
    const auto start=int(std::llround(p.originMs*in.rate*.001));
    const auto removed=int(std::llround((p.directEndMs-p.originMs)*in.rate*.001));
    const auto frames=std::min(in.samples.getNumSamples()-start,int(in.rate*4));
    if((!p.alreadyWet&&removed<1)||frames<2||removed>=frames-1)
        return Result::fail("Specify an actual direct-sound interval, leaving a usable reflection tail.");
    Impulse next;next.rate=in.rate;
    next.samples.setSize(in.samples.getNumChannels(),frames);
    const int fadeIn=std::max(1,int(in.rate*.005));
    // Only truncate when necessary, but always taper the final 100 ms
    // (or 10% of short captures) to avoid an abrupt endpoint.
    const int fadeOut=std::max(1,std::min(frames/10,int(in.rate*.1)));
    double energy=0;
    for(int ch=0;ch<next.samples.getNumChannels();++ch)
        for(int i=0;i<frames;++i)
        {
            double w=1;
            if(!p.alreadyWet)
            {
                const auto x=std::clamp(double(i-removed)/fadeIn,0.,1.);
                w*=x*x*(3-2*x);
            }
            if(i>=frames-fadeOut)
            {
                const auto x=std::clamp(double(frames-1-i)/std::max(1,fadeOut-1),0.,1.);
                w*=x*x*(3-2*x);
            }
            const float sample=float(in.samples.getSample(ch,start+i)*w);
            next.samples.setSample(ch,i,sample);energy+=double(sample)*sample;
        }
    if(energy<1.e-12)return Result::fail("No usable wet energy remains.");
    out=std::move(next);return Result::ok();
}
inline Result writeFloatWave(const Impulse& ir,const File& file)
{
    if(!valid(ir))return Result::fail("Invalid prepared IR");
    const int channels=ir.samples.getNumChannels(),frames=ir.samples.getNumSamples(),rate=int(ir.rate);
    const int data=frames*channels*4;
    MemoryOutputStream m;
    m.write("RIFF",4);m.writeInt(36+data);m.write("WAVEfmt ",8);m.writeInt(16);
    m.writeShort(3);m.writeShort(short(channels));m.writeInt(rate);m.writeInt(rate*channels*4);
    m.writeShort(short(channels*4));m.writeShort(32);m.write("data",4);m.writeInt(data);
    for(int i=0;i<frames;++i)for(int ch=0;ch<channels;++ch)
    {
        const float sample=ir.samples.getSample(ch,i);int32_t bits=0;
        std::memcpy(&bits,&sample,sizeof(bits));m.writeInt(bits);
    }
    return file.replaceWithData(m.getData(),m.getDataSize())?Result::ok():Result::fail("Cannot write wet derivative");
}
struct Credit
{
    String name,category,author,url,license,measurement;
    bool verified=false;
};
inline Result import(const File& destination,const File& registry,const File& source,
                     const Credit& credit,const Preparation& p,lib::Catalog& catalog,String& id)
{
    if(!credit.verified||credit.name.trim().isEmpty()||credit.author.trim().isEmpty()||
       credit.measurement.trim().isEmpty()||!credit.url.startsWith("https://")||
       (credit.license!="CC BY 4.0"&&credit.license!="CC0 1.0")||
       !lib::categories().contains(credit.category))
        return Result::fail("Confirm source, capture, author, HTTPS documentation and reusable license.");
    if(credit.name.length()>160||credit.author.length()>500||credit.url.length()>500||credit.measurement.length()>500)
        return Result::fail("Credit fields exceed limits.");
    if(!lib::safeRoot(destination)||originals(destination).isSymbolicLink())
        return Result::fail("Invalid original recording archive");
    // Stage original bytes before analysis, preserve exact hash without changing source.
    TemporaryFile staged(".wav");
    if(auto r=lib::stageCopy(source,staged.getFile().getParentDirectory(),lib::maxAudio,staged.getFile());r.failed())return r;
    String hash;
    if(auto r=lib::digest(staged.getFile(),lib::maxAudio,hash);r.failed())return r;
    Impulse raw,wet;
    if(auto r=readWave(staged.getFile(),raw);r.failed())return r;
    if(auto r=prepare(raw,p,wet);r.failed())return r;
    TemporaryFile rendered(".wav");
    if(auto r=writeFloatWave(wet,rendered.getFile());r.failed())return r;
    String wetHash;
    if(auto r=lib::digest(rendered.getFile(),lib::maxAudio,wetHash);r.failed())return r;
    auto r=lib::manifest(destination).exists()?lib::read(destination,catalog):lib::create(destination,"Studio Real World Acoustic Spaces",catalog);
    if(r.failed())return r;
    if(auto status=originals(destination).createDirectory();status.failed())return status;
    if(auto status=lib::publishBlob(staged.getFile(),originals(destination).getChildFile(hash+".wav"),hash,lib::maxAudio);status.failed())return status;
    const String provenance="Measured original SHA256 "+hash+" | "+credit.url;
    String recipe="Studio wet preparation v1; "+String(p.alreadyWet?"source declared wet-only":"common origin and direct removal")
        +"; origin ms "+String(p.originMs,6)+"; direct end ms "+String(p.directEndMs,6)
        +"; 5 ms raised fade after removal; final taper; max 4 s; original sample rate; no normalization.";
    const String rights=credit.license+" | "+credit.author+" | "+credit.url+" | "+(credit.license=="CC BY 4.0"
        ?String("https://creativecommons.org/licenses/by/4.0/"):String("https://creativecommons.org/publicdomain/zero/1.0/"))+" | Modified: "+recipe;
    const String description=credit.measurement+" | "+recipe+" | Original file: "+source.getFileName().substring(0,180);
    for(const auto& existing:catalog.presets)
        if(existing.origin==lib::Origin::measured&&existing.source==provenance&&existing.audioHash==wetHash
           &&existing.name==credit.name&&existing.category==credit.category&&existing.license==rights
           &&existing.description==description&&existing.room.layout==p.layout&&existing.room.mapping==p.mapping)
        {
            if(lib::availability(destination,existing,true)!=lib::Availability::available)
                if(auto status=lib::repair(destination,{catalog.id,existing.id},rendered.getFile());status.failed())return status;
            id=existing.id;lib::Registry roots;return lib::registerRoot(registry,destination,roots);
        }
    lib::Preset preset;preset.name=credit.name;preset.category=credit.category;preset.source=provenance;
    preset.sourceVersion="Studio measured preparation v1";preset.description=description;preset.license=rights;
    // This is an explicitly user-verified import, not a bundled factory claim.
    preset.collection=lib::Collection::user;preset.origin=lib::Origin::measured;
    preset.room.layout=p.layout;preset.room.mapping=p.mapping;
    if(auto status=lib::importWave(destination,rendered.getFile(),preset,catalog,id);status.failed())return status;
    lib::Registry roots;return lib::registerRoot(registry,destination,roots);
}
}
