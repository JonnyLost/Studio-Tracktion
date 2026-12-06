// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MeasuredSpaces.h"
static void measuredSpacesTests()
{
    namespace m=studio::acoustics::measured;
    namespace l=studio::acoustics::library;
    auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-measured","");
    struct Cleanup{juce::File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{folder};
    require(folder.createDirectory().wasOk(),"measured workspace");
    auto original=impulse(2,48000*5);
    original.samples.setSample(0,480,1.f);original.samples.setSample(1,490,.8f);
    original.samples.setSample(0,1440,.25f);original.samples.setSample(1,1450,-.125f);
    original.samples.setSample(0,48000,.05f);
    m::Preparation p;p.originMs=10;p.directEndMs=13;
    Impulse wet;
    require(m::prepare(original,p,wet).wasOk()&&wet.samples.getNumSamples()==192000,"bounded measured derivative");
    for(int i=0;i<144;++i){close(wet.samples.getSample(0,i),0);close(wet.samples.getSample(1,i),0);}
    close(wet.samples.getSample(0,960),.25f);close(wet.samples.getSample(1,970),-.125f);
    close(wet.samples.getSample(0,191999),0);
    auto invalid=p;invalid.directEndMs=10;
    require(m::prepare(original,invalid,wet).failed(),"must remove actual direct interval");
    auto four=impulse(4,500);require(m::prepare(four,p,wet).failed(),"no implicit B-format matrix");
    auto source=folder.getChildFile("original.wav");
    require(m::writeFloatWave(original,source).wasOk(),"original float fixture");
    juce::String hash;require(l::digest(source,l::maxAudio,hash).wasOk(),"original checksum");
    m::Credit credit{"Test measured fixture","Symphony Concert Halls","Fixture author","https://example.org/fixture","CC BY 4.0","Synthetic test fixture only",false};
    l::Catalog c;juce::String id;
    auto root=folder.getChildFile("Measured"),reg=folder.getChildFile("Registry.xml");
    require(m::import(root,reg,source,credit,p,c,id).failed(),"reject unconfirmed rights");
    credit.verified=true;
    require(m::import(root,reg,source,credit,p,c,id).wasOk(),"measured workflow fixture import");
    require(c.presets.size()==1&&c.presets.front().origin==l::Origin::measured&&c.presets.front().collection==l::Collection::user,"accurate collection and provenance");
    require(c.presets.front().source.contains(hash)&&c.presets.front().license.contains("Modified:"),"modification and hash provenance");
    auto saved=id;auto archived=m::originals(root).getChildFile(hash+".wav");
    juce::String archivedHash;require(l::digest(archived,l::maxAudio,archivedHash).wasOk()&&archivedHash==hash,"original exact bytes");
    require(m::import(root,reg,source,credit,p,c,id).wasOk()&&id==saved&&c.presets.size()==1,"repeat measured import stable ID");
    require(l::audioFile(root,c.presets.front()).deleteFile(),"missing derivative");
    require(m::import(root,reg,source,credit,p,c,id).wasOk()&&id==saved,"exact derivative repair");
    require(source.deleteFile(),"remove external source");
    require(l::verifyAudio(l::audioFile(root,c.presets.front()),c.presets.front(),wet).wasOk(),"portable derivative");
    Core core;require(core.prepare(wet,48000,256,Layout::monoToStereo,{},0,{},Output::wetReturn),"measured derivative stage-ready");
    std::cout<<"PASS: measured IR preparation, common timing, rights gate, provenance, archive, deduplication and repair (synthetic fixture)\n";
}
