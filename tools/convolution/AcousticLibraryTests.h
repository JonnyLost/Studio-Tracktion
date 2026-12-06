// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AcousticRegistry.h"

static void acousticLibraryTests()
{
    using namespace studio::acoustics;
    namespace lib=studio::acoustics::library;
    const auto workspace=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("studio-acoustics-c3","");
    struct Cleanup{juce::File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{workspace};
    require(workspace.createDirectory().wasOk(),"create test workspace");
    auto root=workspace.getChildFile("Acoustic Spaces");
    lib::Catalog c;require(lib::create(root,"Test Spaces",c).wasOk(),"create acoustic library");
    const auto lid=c.id;
    require(lib::create(root,"Overwrite",c).failed()&&c.id==lid,"no overwrite library");
    auto source=workspace.getChildFile("fixture.wav");
    juce::MemoryOutputStream m;
    m.write("RIFF",4);m.writeInt(36+16);m.write("WAVEfmt ",8);m.writeInt(16);
    m.writeShort(1);m.writeShort(4);m.writeInt(48000);m.writeInt(384000);m.writeShort(8);m.writeShort(16);
    m.write("data",4);m.writeInt(16);
    for(short x:{short(8192),short(-8192),short(16384),short(-16384),short(0),short(0),short(0),short(0)})m.writeShort(x);
    require(source.replaceWithData(m.getData(),m.getDataSize()),"write acoustic fixture");
    lib::Preset p;p.name="Test Symphony Hall";p.category="Symphony Concert Halls";
    p.source="Original synthetic test fixture";p.origin=lib::Origin::original;p.room.layout=Layout::trueStereo;
    juce::String first,second;
    require(lib::importWave(root,source,p,c,first).failed()&&c.presets.empty(),"reject unmapped four-channel IR");
    p.room.mapping={0,1,2,3};
    require(lib::importWave(root,source,p,c,first).wasOk(),"import true stereo");
    p.name="Test Hall Alternate";p.favorite=true;p.room.mapping={3,2,1,0};
    require(lib::importWave(root,source,p,c,second).wasOk(),"import alternate mapping");
    require(first!=second&&c.presets.size()==2,"stable unique preset IDs");
    require(c.presets[0].audioHash==c.presets[1].audioHash,"deduplicated bytes");
    require(lib::audioDir(root).findChildFiles(juce::File::findFiles,false,"*.wav").size()==1,"one stored recording");
    require(lib::search(c,"symphony").size()==2&&lib::search(c,{},"Symphony Concert Halls","user",true).size()==1,"search/filter");
    require(lib::search(c,{},"Jazz Clubs").empty(),"category filter");
    const auto old=c.presets[0];auto changed=old;changed.name="Renamed Hall";changed.controls.width=.8f;
    require(lib::update(root,changed,c).wasOk()&&c.presets[0].id==first&&c.presets[0].revision==2,"preset edit stable identity");
    require(lib::update(root,old,c).failed(),"stale revision rejected");
    changed=c.presets[0];changed.audioHash=juce::String::repeatedString("a",64);
    require(lib::update(root,changed,c).failed(),"prevent resource identity mutation");
    // A genuine tiny PNG fixture, stored as opaque bytes in C3.
    const auto png=workspace.getChildFile("art.png");
    const unsigned char image[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,4,0,0,0,181,28,12,2,0,0,0,11,73,68,65,84,120,218,99,252,255,31,0,3,3,2,0,238,126,217,127,0,0,0,0,73,69,78,68,174,66,96,130};
    require(png.replaceWithData(image,sizeof(image)),"write PNG");
    require(lib::attachArtwork(root,first,png,c).wasOk(),"attach artwork");
    require(lib::attachArtwork(root,second,png,c).wasOk(),"deduplicate artwork");
    require(c.presets[0].artworkHash==c.presets[1].artworkHash&&lib::artworkFile(root,c.presets[0]).existsAsFile(),"artwork stored");
    require(lib::attachArtwork(root,first,source,c).failed(),"reject non-PNG artwork");
    auto bad=workspace.getChildFile("protected.pwav");
    juce::MemoryBlock bytes(m.getData(),m.getDataSize());
    std::memcpy(static_cast<char*>(bytes.getData())+8,"PWAV",4);
    require(bad.replaceWithData(bytes.getData(),bytes.getSize()),"PWAV fixture");
    juce::String rejected;
    require(lib::importWave(root,bad,p,c,rejected).failed()&&c.presets.size()==2,"reject PWAV");
    auto manifest=lib::manifest(root).loadFileAsString();
    require(!manifest.contains(workspace.getFullPathName()),"no absolute source path in manifest");
    lib::Catalog restored;require(lib::read(root,restored).wasOk()&&restored.id==lid&&restored.presets.size()==2,"reload");
    const auto registryFile=workspace.getChildFile("Registry.xml");
    lib::Registry roots;
    require(lib::registerRoot(registryFile,root,roots).wasOk()&&roots.size()==1,"register library");
    require(lib::browse(roots,"Hall").size()==2,"browse registered spaces");
    lib::Registry reread;require(lib::readRegistry(registryFile,reread).wasOk()&&reread[0].id==lid,"persist registered roots");
    auto moved=workspace.getChildFile("External SSD simulation");
    require(root.moveFileTo(moved),"relocate acoustic library");root=moved;
    juce::StringArray offline;
    require(lib::browse(roots,{}, {}, {},false,&offline).empty()&&offline.size()==1,"offline roots retained");
    require(lib::registerRoot(registryFile,root,roots).failed(),"relocation requires explicit approval");
    require(lib::registerRoot(registryFile,root,roots,true).wasOk(),"register relocated library");
    juce::File resolved;
    require(lib::resolve(roots,{lid,first},resolved).wasOk()&&resolved==root,"resolve relocated stable reference");
    require(lib::browse(roots,"Hall").size()==2,"browse relocated library");
    lib::Preset loaded;Impulse ir;
    require(lib::load(root,{lid,second},loaded,ir).wasOk()&&loaded.room.mapping==Mapping{3,2,1,0},"load moved library by stable IDs");
    require(lib::load(root,{juce::Uuid().toString(),second},loaded,ir).failed(),"wrong library rejected");
    require(lib::load(root,{lid,"../outside"},loaded,ir).failed(),"invalid reference rejected");
    juce::AudioBuffer<float> excitation(2,8),output;
    excitation.clear();excitation.setSample(0,0,1);
    require(lib::audition(root,{lid,second},excitation,48000,output).wasOk(),"offline true stereo audition");
    require(output.getNumSamples()==9,"audition preserves tail");
    close(output.getSample(0,0),-.5f);close(output.getSample(1,0),.5f);
    auto asset=lib::audioFile(root,restored.presets[0]);require(asset.deleteFile(),"simulate missing IR");
    require(lib::availability(root,restored.presets[0])==lib::Availability::missing,"missing detected");
    require(lib::load(root,{lid,first},loaded,ir).failed(),"missing load fails");
    require(lib::repair(root,{lid,first},bad).failed(),"reject wrong repair recording");
    require(lib::repair(root,{lid,first},source).wasOk(),"repair by exact checksum");
    require(lib::availability(root,restored.presets[1],true)==lib::Availability::available,"shared repair");
    require(asset.replaceWithText("corrupt"),"simulate damage");
    require(lib::availability(root,restored.presets[0],true)==lib::Availability::damaged,"corruption detected");
    require(lib::repair(root,{lid,second},source).wasOk(),"repair corrupted shared IR");
    require(source.deleteFile(),"remove original source");
    require(lib::load(root,{lid,first},loaded,ir).wasOk(),"source independent");
    // Manifest injection and malformed catalog fail transactionally.
    auto mf=lib::manifest(root);auto safe=mf.loadFileAsString();
    require(mf.replaceWithText(safe.replace(restored.presets[0].audioHash,"../../escape")),"write invalid manifest");
    require(lib::read(root,restored).failed()&&restored.id==lid,"reject path traversal");
    require(mf.replaceWithText(safe),"restore manifest");
    require(lib::read(root,restored).wasOk(),"manifest recovery");
    require(lib::unregisterRoot(registryFile,lid,roots).wasOk()&&roots.empty()&&lib::manifest(root).existsAsFile(),"unregister retains resources");
    std::cout<<"PASS: acoustic library import, deduplication, metadata, search, relocation, artwork, audition, missing/corrupt repair and manifest validation\n";
}
