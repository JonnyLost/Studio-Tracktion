// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "FactorySpaces.h"
static void factorySpacesTests()
{
    namespace f=studio::acoustics::factory;
    namespace l=studio::acoustics::library;
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-factory-spaces","");
    struct Cleanup{juce::File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{folder};
    auto root=folder.getChildFile("Factory"),registry=folder.getChildFile("Registry.xml");
    f::InstallReport result;
    require(f::install(root,registry,result).wasOk()&&result.added==int(f::designs.size()),"install original factory pack");
    l::Catalog c;require(l::read(root,c).wasOk()&&c.presets.size()==f::designs.size(),"factory manifest");
    std::set<juce::String> hashes,ids;
    for(const auto& p:c.presets)
    {
        require(hashes.insert(p.audioHash).second&&ids.insert(p.id).second,"unique actual IRs and IDs");
        require(p.collection==l::Collection::factory&&p.origin==l::Origin::original&&p.room.mapping==Mapping{0,1,2,3},"explicit original provenance and matrix");
        Impulse ir;
        require(l::verifyAudio(l::audioFile(root,p),p,ir).wasOk()&&ir.rate==44100&&ir.samples.getNumChannels()==4&&ir.samples.getNumSamples()<=176400,"factory audio validation");
        for(int ch=0;ch<4;++ch)
        {
            require(ir.samples.getSample(ch,0)==0&&ir.samples.getSample(ch,ir.samples.getNumSamples()-1)==0,"wet only and tapered end");
            require(ir.samples.getMagnitude(ch,0,ir.samples.getNumSamples())>.0001f,"non-silent matrix path");
        }
        Core processor;
        require(processor.prepare(ir,44100,256,p.room.layout,p.room.mapping,0,{},Output::wetReturn),"factory stage-ready matrix");
    }
    l::Registry roots;require(l::readRegistry(registry,roots).wasOk()&&l::browse(roots,{},{},"factory").size()==f::designs.size(),"factory registered");
    require(f::install(root,registry,result).wasOk()&&result.retained==int(f::designs.size())&&result.added==0,"idempotent pack install");
    const auto first=c.presets.front();
    require(l::audioFile(root,first).deleteFile(),"simulate lost factory resource");
    require(f::install(root,registry,result).wasOk()&&result.repaired==1&&result.added==0,"repair exact generated resource");
    l::Catalog after;require(l::read(root,after).wasOk()&&after.id==c.id&&after.presets.front().id==first.id&&after.presets.front().audioHash==first.audioHash,"stable project references");
    std::cout<<"PASS: 16 original factory environments, unique matrices, preview limits, registration, idempotent install and repair\n";
}
