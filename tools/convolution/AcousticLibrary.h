// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ConvolutionCore.h"
#include "RoomTransition.h"
#include <juce_cryptography/juce_cryptography.h>
#include <set>
#include <limits>
#include <vector>

namespace studio::acoustics::library
{
using juce::File;
using juce::String;
using juce::Result;
inline constexpr int maxEntries=10000;
inline constexpr juce::int64 maxManifest=16*1024*1024;
inline constexpr juce::int64 maxAudio=96*1024*1024;
inline constexpr juce::int64 maxArtwork=16*1024*1024;
inline File defaultRoot()
{
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio").getChildFile("Acoustic Spaces");
}
inline juce::StringArray categories()
{
    return {"Symphony Concert Halls","Chamber Music Spaces","Recital Halls","Film Scoring Stages",
            "Recording Studios","Churches and Cathedrals","Jazz Clubs","Theatres and Opera Houses",
            "Ballrooms","Plates and Classic Reverbs","Ambient Spaces","Creative and Experimental Spaces",
            "Outdoor Environments","User Acoustic Spaces"};
}
enum class Collection { factory, recovered, user };
enum class Origin { original, measured, recreated, imported };
inline String collectionName(Collection c)
{
    switch(c){case Collection::factory:return "factory";case Collection::recovered:return "recovered";case Collection::user:return "user";}
    return {};
}
inline String originName(Origin c)
{
    switch(c){case Origin::original:return "original";case Origin::measured:return "measured";case Origin::recreated:return "recreated";case Origin::imported:return "imported";}
    return {};
}
inline String layoutName(Layout l)
{
    switch(l){case Layout::dualMono:return "dual-mono";case Layout::monoToStereo:return "mono-to-stereo";case Layout::stereo:return "stereo";case Layout::trueStereo:return "true-stereo";}
    return {};
}
inline bool digestValid(const String& s)
{
    return s.length()==64 && s.containsOnly("0123456789abcdef");
}
inline bool idValid(const String& s)
{
    // JUCE Uuid::toString() uses 32 lowercase hexadecimal characters.
    return s.length()==32 && s.containsOnly("0123456789abcdef") && s.containsAnyOf("123456789abcdef");
}
inline Result digest(const File& f,juce::int64 cap,String& out)
{
    if(!f.existsAsFile() || f.isSymbolicLink() || f.getSize()<=0 || f.getSize()>cap)
        return Result::fail("Missing, linked or oversized resource");
    auto stream=f.createInputStream();
    if(!stream || !stream->openedOk())return Result::fail("Cannot read resource");
    const auto size=stream->getTotalLength();
    if(size<=0 || size>cap)return Result::fail("Resource size limit");
    const auto hash=juce::SHA256(*stream,size).toHexString();
    if(stream->getPosition()!=size || f.getSize()!=size || !digestValid(hash))
        return Result::fail("Resource changed or could not be read");
    out=hash;return Result::ok();
}
struct Preset
{
    String id,name,category="User Acoustic Spaces",description,applications;
    Collection collection=Collection::user;
    Origin origin=Origin::imported;
    String source,license="User-local; redistribution not established",sourceVersion;
    String audioHash,artworkHash;
    int channels=0,frames=0;
    double rate=0;
    RoomTransition::Settings room;
    Controls controls;
    bool favorite=false, preferHybrid=false;
    int revision=1;
};
struct Catalog
{
    String id,name;
    std::vector<Preset> presets;
};
struct Reference { String libraryId,presetId; };
inline bool textBound(const String& s,int cap){return s.length()<=cap;}
inline bool validMetadata(const Preset& p)
{
    const auto c=collectionName(p.collection),o=originName(p.origin),l=layoutName(p.room.layout);
    if(!idValid(p.id)||p.name.trim().isEmpty()||!textBound(p.name,160)||
       !categories().contains(p.category)||!textBound(p.description,4096)||!textBound(p.applications,1024)||
       c.isEmpty()||o.isEmpty()||l.isEmpty()||p.source.trim().isEmpty()||!textBound(p.source,1024)||
       p.license.trim().isEmpty()||!textBound(p.license,2048)||!textBound(p.sourceVersion,128)||
       !digestValid(p.audioHash)||(p.artworkHash.isNotEmpty()&&!digestValid(p.artworkHash))||
       !validRate(p.rate)||p.frames<=0||p.frames>p.rate*maxSeconds||p.revision<1||
       !std::isfinite(p.room.preSeconds)||p.room.preSeconds<0||p.room.preSeconds>.25f||
       !std::isfinite(p.controls.mix)||p.controls.mix<0||p.controls.mix>1||
       !std::isfinite(p.controls.wetGain)||p.controls.wetGain<0||p.controls.wetGain>4||
       !std::isfinite(p.controls.width)||p.controls.width<0||p.controls.width>2)return false;
    // Recovered is a provenance classification, not verification of proprietary decoding.
    // Factory catalog entries require a supplied rights statement rather than local-only default.
    if(p.collection==Collection::factory && p.license.containsIgnoreCase("redistribution not established"))return false;
    if(p.room.layout==Layout::trueStereo)return p.channels==4&&validMapping(p.room.mapping);
    if(p.room.mapping!=Mapping{-1,-1,-1,-1})return false;
    return p.room.layout==Layout::dualMono?p.channels==1:p.channels==2;
}
inline File manifest(const File& root){return root.getChildFile("Manifest.xml");}
inline File audioDir(const File& root){return root.getChildFile("Impulse Responses");}
inline File artDir(const File& root){return root.getChildFile("Artwork");}
inline File audioFile(const File& root,const Preset& p)
{
    return digestValid(p.audioHash)?audioDir(root).getChildFile(p.audioHash+".wav"):File();
}
inline File artworkFile(const File& root,const Preset& p)
{
    return digestValid(p.artworkHash)?artDir(root).getChildFile(p.artworkHash+".png"):File();
}
inline bool safeRoot(const File& root)
{
    return root!=File() && root!=root.getParentDirectory() &&
        root!=File::getSpecialLocation(File::userHomeDirectory) &&
        !root.isSymbolicLink()&&!manifest(root).isSymbolicLink()&&
        !audioDir(root).isSymbolicLink()&&!artDir(root).isSymbolicLink();
}
inline void encode(juce::XmlElement& x,const Preset& p)
{
    x.setAttribute("id",p.id);x.setAttribute("name",p.name);x.setAttribute("category",p.category);
    x.setAttribute("description",p.description);x.setAttribute("applications",p.applications);
    x.setAttribute("mode","convolution");x.setAttribute("collection",collectionName(p.collection));
    x.setAttribute("origin",originName(p.origin));x.setAttribute("source",p.source);
    x.setAttribute("license",p.license);x.setAttribute("sourceVersion",p.sourceVersion);
    x.setAttribute("audio",p.audioHash);x.setAttribute("artwork",p.artworkHash);
    x.setAttribute("channels",p.channels);x.setAttribute("frames",p.frames);x.setAttribute("rate",p.rate);
    x.setAttribute("layout",layoutName(p.room.layout));
    for(int i=0;i<4;++i)x.setAttribute("path"+String(i),p.room.mapping[size_t(i)]);
    x.setAttribute("preSeconds",double(p.room.preSeconds));x.setAttribute("mix",double(p.controls.mix));
    x.setAttribute("gain",double(p.controls.wetGain));x.setAttribute("width",double(p.controls.width));
    if(p.preferHybrid)x.setAttribute("preferredEngine","hybrid");
    x.setAttribute("bypass",p.controls.bypass);x.setAttribute("favorite",p.favorite);x.setAttribute("revision",p.revision);
}
inline bool decode(const juce::XmlElement& x,Preset& p)
{
    if(!x.hasTagName("SPACE")||x.getStringAttribute("mode")!="convolution")return false;
    p.id=x.getStringAttribute("id");p.name=x.getStringAttribute("name");p.category=x.getStringAttribute("category");
    p.description=x.getStringAttribute("description");p.applications=x.getStringAttribute("applications");
    const auto c=x.getStringAttribute("collection"),o=x.getStringAttribute("origin"),l=x.getStringAttribute("layout");
    if(c=="factory")p.collection=Collection::factory;else if(c=="recovered")p.collection=Collection::recovered;
    else if(c=="user")p.collection=Collection::user;else return false;
    if(o=="original")p.origin=Origin::original;else if(o=="measured")p.origin=Origin::measured;
    else if(o=="recreated")p.origin=Origin::recreated;else if(o=="imported")p.origin=Origin::imported;else return false;
    if(l=="dual-mono")p.room.layout=Layout::dualMono;else if(l=="mono-to-stereo")p.room.layout=Layout::monoToStereo;
    else if(l=="stereo")p.room.layout=Layout::stereo;else if(l=="true-stereo")p.room.layout=Layout::trueStereo;else return false;
    p.source=x.getStringAttribute("source");p.license=x.getStringAttribute("license");p.sourceVersion=x.getStringAttribute("sourceVersion");
    p.audioHash=x.getStringAttribute("audio");p.artworkHash=x.getStringAttribute("artwork");
    p.channels=x.getIntAttribute("channels");p.frames=x.getIntAttribute("frames");p.rate=x.getDoubleAttribute("rate");
    for(int i=0;i<4;++i)p.room.mapping[size_t(i)]=x.getIntAttribute("path"+String(i),-1);
    p.room.preSeconds=float(x.getDoubleAttribute("preSeconds",-1));
    p.controls.mix=float(x.getDoubleAttribute("mix",-1));p.controls.wetGain=float(x.getDoubleAttribute("gain",-1));
    p.controls.width=float(x.getDoubleAttribute("width",-1));p.controls.bypass=x.getBoolAttribute("bypass");
    auto preferred=x.getStringAttribute("preferredEngine","convolution");
    if(preferred!="convolution"&&preferred!="hybrid")return false;
    p.preferHybrid=preferred=="hybrid";
    p.favorite=x.getBoolAttribute("favorite");p.revision=x.getIntAttribute("revision",0);
    return validMetadata(p);
}
inline Result read(const File& root,Catalog& dest)
{
    const auto f=manifest(root);
    if(!safeRoot(root)||!f.existsAsFile()||f.getSize()<=0||f.getSize()>maxManifest)
        return Result::fail("Missing or invalid acoustic library manifest");
    // No DTD or external entities in the portable manifest format.
    auto content=f.loadFileAsString();
    if(content.containsIgnoreCase("<!DOCTYPE")||content.containsIgnoreCase("<!ENTITY"))return Result::fail("Unsupported XML declaration");
    auto xml=juce::XmlDocument::parse(content);
    if(!xml||!xml->hasTagName("STUDIO_ACOUSTIC_LIBRARY")||xml->getIntAttribute("version")!=1)
        return Result::fail("Unsupported acoustic library version");
    Catalog next;next.id=xml->getStringAttribute("id");next.name=xml->getStringAttribute("name");
    if(!idValid(next.id)||next.name.trim().isEmpty()||!textBound(next.name,160))return Result::fail("Invalid library identity");
    std::set<String> ids;
    for(auto* x=xml->getFirstChildElement();x;x=x->getNextElement())
    {
        Preset p;
        if(next.presets.size()>=maxEntries||!decode(*x,p)||!ids.insert(p.id).second)
            return Result::fail("Invalid or duplicate acoustic preset");
        next.presets.push_back(std::move(p));
    }
    dest=std::move(next);return Result::ok();
}
// One serialized writer per library; callers must not mutate the same library
// concurrently through another process or an aliased filesystem path.
inline Result save(const File& root,const Catalog& c)
{
    if(!safeRoot(root)||!root.isDirectory()||!idValid(c.id)||c.name.trim().isEmpty()||
       !textBound(c.name,160)||c.presets.size()>maxEntries)return Result::fail("Invalid library");
    juce::XmlElement xml("STUDIO_ACOUSTIC_LIBRARY");xml.setAttribute("version",1);xml.setAttribute("id",c.id);xml.setAttribute("name",c.name);
    std::set<String> ids;
    for(const auto& p:c.presets)
    {
        if(!validMetadata(p)||!ids.insert(p.id).second)return Result::fail("Invalid or duplicate preset");
        encode(*xml.createNewChildElement("SPACE"),p);
    }
    juce::TemporaryFile temp(manifest(root));
    if(!xml.writeTo(temp.getFile())||temp.getFile().getSize()>maxManifest||!temp.overwriteTargetFileWithTemporary())
        return Result::fail("Could not publish acoustic manifest");
    return Result::ok();
}
inline Result create(const File& root,const String& name,Catalog& dest)
{
    if(!safeRoot(root)||manifest(root).exists()||name.trim().isEmpty()||!textBound(name,160))
        return Result::fail("Invalid destination or library already exists");
    if(auto r=root.createDirectory();r.failed())return r;
    if(auto r=audioDir(root).createDirectory();r.failed())return r;
    if(auto r=artDir(root).createDirectory();r.failed())return r;
    Catalog next{juce::Uuid().toString(),name,{}};
    if(auto r=save(root,next);r.failed())return r;
    dest=std::move(next);return Result::ok();
}
inline const Preset* find(const Catalog& c,const String& id)
{
    for(const auto& p:c.presets)if(p.id==id)return &p;return nullptr;
}
inline bool matches(const Preset& p, const String& query, const String& category,
                    const String& collection, bool favorites)
{
    return (category.isEmpty()||category==p.category)&&(collection.isEmpty()||collection==collectionName(p.collection))&&
           (!favorites||p.favorite)&&(query.isEmpty()||(p.name+" "+p.description+" "+p.category+" "+p.applications+" "+p.source).containsIgnoreCase(query));
}
inline std::vector<Preset> search(const Catalog& c,const String& query={},const String& category={},
                                 const String& collection={},bool favorites=false)
{
    std::vector<Preset> result;
    for(const auto& p:c.presets)
        if(matches(p,query,category,collection,favorites))
            result.push_back(p);
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){
        const auto cmp=a.name.compareNatural(b.name);return cmp==0?a.id<b.id:cmp<0;
    });return result;
}
inline Result verifyAudio(const File& f,const Preset& p,Impulse& dest)
{
    String hash;
    if(auto r=digest(f,maxAudio,hash);r.failed())return r;
    if(hash!=p.audioHash)return Result::fail("Impulse checksum mismatch");
    Impulse next;
    if(auto r=readWave(f,next);r.failed())return r;
    if(next.rate!=p.rate||next.samples.getNumChannels()!=p.channels||next.samples.getNumSamples()!=p.frames)
        return Result::fail("Impulse metadata mismatch");
    // Detect changes between hashing and decoding under the normal single-writer contract.
    if(auto r=digest(f,maxAudio,hash);r.failed()||hash!=p.audioHash)return Result::fail("Impulse changed during validation");
    dest=std::move(next);return Result::ok();
}
inline Result load(const File& root,const Reference& ref,Preset& preset,Impulse& impulse)
{
    Catalog c;if(auto r=read(root,c);r.failed())return r;
    if(c.id!=ref.libraryId)return Result::fail("Incorrect acoustic library");
    const auto* p=find(c,ref.presetId);if(!p)return Result::fail("Acoustic preset not found");
    if(auto r=verifyAudio(audioFile(root,*p),*p,impulse);r.failed())return r;
    preset=*p;return Result::ok();
}
// Copy source to private staging before validating/hash/publishing. Never
// overwrite source audio. Existing pool objects are accepted only by checksum.
inline Result stageCopy(const File& source,const File& folder,juce::int64 cap,const File& stage)
{
    if(source==stage||!source.existsAsFile()||source.isSymbolicLink()||source.getSize()<=0||source.getSize()>cap)
        return Result::fail("Invalid source resource");
    if(folder.isSymbolicLink())return Result::fail("Linked resource folder");
    if(auto r=folder.createDirectory();r.failed())return r;
    auto in=source.createInputStream();
    auto out=stage.createOutputStream();
    if(!in||!in->openedOk()||!out||!out->openedOk())return Result::fail("Cannot stage resource");
    const auto size=in->getTotalLength();
    if(size<=0||size>cap||out->writeFromInputStream(*in,size)!=size)return Result::fail("Incomplete resource copy");
    out->flush();if(out->getStatus().failed()||in->getTotalLength()!=size)return Result::fail("Resource copy failed");
    return Result::ok();
}
inline Result publishBlob(const File& stage,const File& target,const String& hash,juce::int64 cap)
{
    if(target.isSymbolicLink())return Result::fail("Linked pool object");
    if(target.exists())
    {
        String existing;
        if(auto r=digest(target,cap,existing);r.failed()||existing!=hash)return Result::fail("Existing pool object is damaged");
        return Result::ok();
    }
    if(!stage.moveFileTo(target))return Result::fail("Cannot publish resource");
    return Result::ok();
}
inline Result importWave(const File& root,const File& source,Preset proposed,Catalog& dest,String& newId)
{
    Catalog c;if(auto r=read(root,c);r.failed())return r;
    if(c.presets.size()>=maxEntries)return Result::fail("Acoustic library entry limit");
    if(auto r=audioDir(root).createDirectory();r.failed())return r;
    juce::TemporaryFile temp(audioDir(root).getChildFile("import.wav"));
    const auto stage=temp.getFile();
    if(auto r=stageCopy(source,audioDir(root),maxAudio,stage);r.failed())return r;
    Impulse ir;if(auto r=readWave(stage,ir);r.failed())return r;
    if(auto r=digest(stage,maxAudio,proposed.audioHash);r.failed())return r;
    proposed.id=juce::Uuid().toString();proposed.revision=1;proposed.artworkHash=String();
    proposed.channels=ir.samples.getNumChannels();proposed.frames=ir.samples.getNumSamples();proposed.rate=ir.rate;
    if(proposed.source.trim().isEmpty())proposed.source=source.getFileName();
    if(!validMetadata(proposed))return Result::fail("Invalid metadata or explicit IR channel mapping required");
    if(auto r=publishBlob(stage,audioFile(root,proposed),proposed.audioHash,maxAudio);r.failed())return r;
    c.presets.push_back(proposed);
    // If commit fails, leave only an unreferenced safe blob; never delete a shared blob.
    if(auto r=save(root,c);r.failed())return r;
    newId=proposed.id;dest=std::move(c);return Result::ok();
}
inline Result update(const File& root,const Preset& proposed,Catalog& dest)
{
    Catalog c;if(auto r=read(root,c);r.failed())return r;
    for(auto& p:c.presets)if(p.id==proposed.id)
    {
        if(p.revision!=proposed.revision||p.revision==std::numeric_limits<int>::max())
            return Result::fail("Preset changed; refresh before editing");
        if(p.audioHash!=proposed.audioHash||p.artworkHash!=proposed.artworkHash||
           p.rate!=proposed.rate||p.channels!=proposed.channels||p.frames!=proposed.frames)
            return Result::fail("Resource identity cannot be changed through metadata editing");
        p=proposed;++p.revision;
        if(auto r=save(root,c);r.failed())return r;
        dest=std::move(c);return Result::ok();
    }
    return Result::fail("Preset not found");
}
inline Result repair(const File& root,const Reference& ref,const File& replacement)
{
    Catalog c;if(auto r=read(root,c);r.failed())return r;
    const auto* p=find(c,ref.presetId);
    if(c.id!=ref.libraryId||!p)return Result::fail("Incorrect library or preset");
    if(auto r=audioDir(root).createDirectory();r.failed())return r;
    juce::TemporaryFile temp(audioDir(root).getChildFile("repair.wav"));
    if(auto r=stageCopy(replacement,audioDir(root),maxAudio,temp.getFile());r.failed())return r;
    Impulse ir;if(auto r=verifyAudio(temp.getFile(),*p,ir);r.failed())return r;
    const auto target=audioFile(root,*p);
    if(target.isSymbolicLink())return Result::fail("Linked pool object");
    // Replacement verified byte-for-byte before atomic publication. Shared presets
    // referencing this hash are repaired together without modifying their IDs.
    juce::TemporaryFile swap(target);
    if(!temp.getFile().moveFileTo(swap.getFile())||!swap.overwriteTargetFileWithTemporary())
        return Result::fail("Cannot repair resource");
    return Result::ok();
}
enum class Availability { available, missing, damaged };
inline Availability availability(const File& root,const Preset& p,bool fullCheck=false)
{
    const auto f=audioFile(root,p);
    if(!safeRoot(root)||f==File()||f.isSymbolicLink())return Availability::damaged;
    if(!f.existsAsFile())return Availability::missing;
    if(fullCheck){Impulse ir;if(verifyAudio(f,p,ir).failed())return Availability::damaged;}
    return Availability::available;
}
// Artwork is stored as PNG and decoded in the UI only after validation.
inline Result validateArtworkHeader(const File& file)
{
    std::array<unsigned char,24> h{};
    {auto s=file.createInputStream();if(!s||s->read(h.data(),int(h.size()))!=int(h.size()))return Result::fail("Invalid PNG header");}
    constexpr std::array<unsigned char,8> sig{137,80,78,71,13,10,26,10};
    auto be=[&](int i){return (uint32_t(h[size_t(i)])<<24)|(uint32_t(h[size_t(i+1)])<<16)|(uint32_t(h[size_t(i+2)])<<8)|uint32_t(h[size_t(i+3)]);};
    if(!std::equal(sig.begin(),sig.end(),h.begin())||be(8)!=13||std::memcmp(h.data()+12,"IHDR",4)||
       be(16)==0||be(20)==0||be(16)>4096||be(20)>4096||uint64_t(be(16))*be(20)>16000000)
        return Result::fail("Unsupported PNG artwork header");
    return Result::ok();
}
inline Result attachArtwork(const File& root,const String& id,const File& source,Catalog& dest)
{
    Catalog c;if(auto r=read(root,c);r.failed())return r;
    auto it=std::find_if(c.presets.begin(),c.presets.end(),[&](const auto& p){return p.id==id;});
    if(it==c.presets.end()||it->revision==std::numeric_limits<int>::max())return Result::fail("Preset not found or revision limit");
    if(auto r=artDir(root).createDirectory();r.failed())return r;
    juce::TemporaryFile temp(artDir(root).getChildFile("import.png"));
    if(auto r=stageCopy(source,artDir(root),maxArtwork,temp.getFile());r.failed())return r;
    if(auto r=validateArtworkHeader(temp.getFile());r.failed())return r;
    if(auto r=digest(temp.getFile(),maxArtwork,it->artworkHash);r.failed())return r;
    if(auto r=publishBlob(temp.getFile(),artworkFile(root,*it),it->artworkHash,maxArtwork);r.failed())return r;
    ++it->revision;if(auto r=save(root,c);r.failed())return r;
    dest=std::move(c);return Result::ok();
}
// Non-render-thread offline audition. A caller-supplied stereo excitation
// (up to ten seconds) is rendered plus complete tail using the saved controls.
// Result is wet/dry insert audio; the caller owns playback and gain monitoring.
inline Result audition(const File& root,const Reference& ref,const juce::AudioBuffer<float>& input,
                       double rate,juce::AudioBuffer<float>& output)
{
    if(!validRate(rate)||rate>96000||input.getNumChannels()!=2||
       input.getNumSamples()<1||input.getNumSamples()>rate*10)return Result::fail("Invalid audition input");
    Preset p;Impulse ir;if(auto r=load(root,ref,p,ir);r.failed())return r;
    Core core;if(!core.prepare(ir,rate,256,p.room.layout,p.room.mapping,p.room.preSeconds,p.controls))
        return Result::fail("Cannot prepare audition");
    const int n=input.getNumSamples()+core.tailSamples();
    juce::AudioBuffer<float> next(2,n);next.clear();
    for(int ch=0;ch<2;++ch)next.copyFrom(ch,0,input,ch,0,input.getNumSamples());
    for(int offset=0;offset<n;offset+=256)
        if(!core.process(next.getWritePointer(0,offset),next.getWritePointer(1,offset),std::min(256,n-offset)))
            return Result::fail("Audition render failed");
    for(int ch=0;ch<2;++ch)for(int i=0;i<n;++i)
        if(!std::isfinite(next.getSample(ch,i)))return Result::fail("Invalid audition result");
    output=std::move(next);return Result::ok();
}
}
