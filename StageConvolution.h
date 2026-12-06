// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tools/convolution/AcousticRegistry.h"
#include "SpatialHybrid.h"
#include <juce_data_structures/juce_data_structures.h>

namespace studio::spatial::convolution
{
namespace lib=studio::acoustics::library;
using namespace juce;
inline const Identifier selectionProperty{"studioConvolutionSelection"}, lastSelectionProperty{"studioLastConvolutionSelection"};
inline bool selected(const ValueTree& scene)
{
    return scene.getProperty(selectionProperty).toString().isNotEmpty();
}
struct Selection
{
    lib::Reference ref;
    lib::Preset preset;
    bool hybrid=false;
    float splitMs=studio::spatial::hybrid::defaultSplitMs;
};
inline String encode(const Selection& s)
{
    XmlElement xml("STUDIO_STAGE_CONVOLUTION");
    xml.setAttribute("version",2);xml.setAttribute("library",s.ref.libraryId);
    xml.setAttribute("mode",s.hybrid?"hybrid":"convolution");xml.setAttribute("splitMs",double(s.splitMs));
    lib::encode(*xml.createNewChildElement("SPACE"),s.preset);
    return xml.toString(XmlElement::TextFormat().singleLine());
}
inline bool decode(const String& raw,Selection& dest)
{
    if(raw.length()>24000||raw.containsIgnoreCase("<!DOCTYPE")||raw.containsIgnoreCase("<!ENTITY"))return false;
    auto xml=XmlDocument::parse(raw);
    if(!xml||!xml->hasTagName("STUDIO_STAGE_CONVOLUTION")||xml->getNumChildElements()!=1)return false;
    const auto version=xml->getIntAttribute("version");if(version!=1&&version!=2)return false;
    Selection s;s.ref.libraryId=xml->getStringAttribute("library");
    if(!lib::idValid(s.ref.libraryId)||!lib::decode(*xml->getFirstChildElement(),s.preset))return false;
    s.ref.presetId=s.preset.id;
    if(version==2)
    {
        const auto mode=xml->getStringAttribute("mode");
        if(mode!="hybrid"&&mode!="convolution")return false;
        s.hybrid=mode=="hybrid";s.splitMs=float(xml->getDoubleAttribute("splitMs",-1));
        if(!std::isfinite(s.splitMs)||s.splitMs<hybrid::minimumSplitMs||s.splitMs>hybrid::maximumSplitMs)return false;
    }
    // Conservative first real-time preview limit; longer IRs stay in library.
    if(double(s.preset.frames)/s.preset.rate>4.0)return false;
    dest=std::move(s);return true;
}
inline String displayName(const lib::Preset& p)
{
    // Correct previously saved mojibake for the authored demo only.
    return p.source=="Studio synthetic Stage demo v1"&&p.origin==lib::Origin::original
        ? String("Studio Synthetic Hall - Demo") : p.name;
}
inline bool hybridMode(const ValueTree& scene)
{
    Selection s;return decode(scene[selectionProperty].toString(),s)&&s.hybrid;
}
inline Result shapeTail(const Selection& s,acoustics::Impulse& ir)
{
    if(!s.hybrid)return Result::ok();
    if(!acoustics::valid(ir))return Result::fail("Invalid hybrid impulse");
    double energy=0;
    for(int ch=0;ch<ir.samples.getNumChannels();++ch)
    {
        auto* data=ir.samples.getWritePointer(ch);
        for(int i=0;i<ir.samples.getNumSamples();++i)
        {
            data[i]*=hybrid::tailWeight(double(i)/ir.rate,s.splitMs);
            energy+=double(data[i])*data[i];
        }
    }
    if(energy<1.e-12)return Result::fail("Impulse has no usable energy beyond hybrid handoff");
    return Result::ok();
}
inline Result load(const Selection&,acoustics::Impulse&,const File&);
#if STUDIO_SPATIAL_TESTS
inline File testRegistryOverride;
#endif
inline File registryLocation()
{
   #if STUDIO_SPATIAL_TESTS
    if(testRegistryOverride!=File())return testRegistryOverride;
   #endif
    return lib::defaultRegistry();
}
inline Result load(const Selection& s,acoustics::Impulse& ir,const File& registryFile=registryLocation())
{
    lib::Registry roots;if(auto r=lib::readRegistry(registryFile,roots);r.failed())return r;
    for(const auto& entry:roots)if(entry.id==s.ref.libraryId)
    {
        lib::Catalog c;if(auto r=lib::read(entry.root,c);r.failed())return r;
        if(c.id!=s.ref.libraryId)return Result::fail("Registered acoustic library identity changed");
        // Use saved snapshot, not a subsequently edited preset. Original
        // content-addressed blob remains valid even if metadata has changed.
        auto r=lib::verifyAudio(lib::audioFile(entry.root,s.preset),s.preset,ir);
        return r.failed()?r:shapeTail(s,ir);
    }
    return Result::fail("Acoustic library is not registered");
}
inline Result ensureDefault(lib::Catalog& catalog)
{
    auto root=lib::defaultRoot();
    auto r=lib::manifest(root).exists()?lib::read(root,catalog):lib::create(root,"Studio Acoustic Spaces",catalog);
    if(r.failed())return r;
    lib::Registry roots;
    return lib::registerRoot(lib::defaultRegistry(),root,roots);
}
// Authored, deterministic demonstration response. Not a measured hall.
// No direct impulse at t=0; independent cross paths and a decaying late field.
inline Result makeDemo(const File& root,lib::Catalog& catalog,String& id)
{
    for(const auto& p:catalog.presets)
        if(p.source=="Studio synthetic Stage demo v1"&&p.origin==lib::Origin::original)
        {id=p.id;return Result::ok();}
    constexpr int rate=44100,frames=rate*2,channels=4;
    MemoryOutputStream m;
    m.write("RIFF",4);m.writeInt(36+frames*channels*2);m.write("WAVEfmt ",8);m.writeInt(16);
    m.writeShort(1);m.writeShort(channels);m.writeInt(rate);m.writeInt(rate*channels*2);
    m.writeShort(channels*2);m.writeShort(16);m.write("data",4);m.writeInt(frames*channels*2);
    uint32_t seed=0x87ac1312u;
    for(int i=0;i<frames;++i)for(int ch=0;ch<channels;++ch)
    {
        seed=1664525u*seed+1013904223u;
        const double t=double(i)/rate;
        const bool cross=ch==1||ch==2;
        double x=0;
        if(t>.035)
            x=(double(seed)/4294967296.0*2-1)*.009*std::exp(-4.4*(t-.035))*std::min(1.,(t-.035)*40.)*(cross?.7:1.);
        for(int tap=0;tap<5;++tap)
            if(i==int(rate*(.019+.011*tap+.0027*ch)))
                x+=(tap%2?-1:1)*.12/(tap+1)*(cross?.55:1.);
        m.writeShort(short(std::llround(std::clamp(x,-1.,1.)*32767)));
    }
    TemporaryFile temp(".wav");
    if(!temp.getFile().replaceWithData(m.getData(),m.getDataSize()))return Result::fail("Cannot create demo WAV");
    lib::Preset p;p.name="Studio Synthetic Hall - Demo";p.category="Symphony Concert Halls";
    p.description="Original synthetic true-stereo demonstration; not a recording of a real hall.";
    p.source="Studio synthetic Stage demo v1";p.sourceVersion="1";
    p.collection=lib::Collection::factory;p.origin=lib::Origin::original;
    p.license="Studio-generated synthetic fixture; no third-party recordings";
    p.room.layout=acoustics::Layout::trueStereo;p.room.mapping={0,1,2,3};
    return lib::importWave(root,temp.getFile(),p,catalog,id);
}
}
