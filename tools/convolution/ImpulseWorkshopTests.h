// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ImpulseWorkshop.h"
static void impulseWorkshopTests()
{
    namespace w=studio::acoustics::workshop;
    namespace l=studio::acoustics::library;
    auto ir=impulse(4,48000);
    ir.samples.setSample(0,480,1);ir.samples.setSample(1,481,.6f);
    ir.samples.setSample(0,1440,.2f);ir.samples.setSample(1,1450,-.3f);
    ir.samples.setSample(2,1460,.4f);ir.samples.setSample(3,1470,.5f);
    const auto stats=w::inspect(ir);require(stats.size()==4&&stats[0].peak==1&&stats[0].peakMs==10,"workshop real statistics");
    auto bins=w::envelope(ir,0,0,960,10);require(bins.size()==10&&bins[5].hi==1,"waveform peak bins");
    w::Recipe r;r.originMs=10;r.directEndMs=15;r.endMs=900;r.removeDirect=true;r.wetConfirmed=true;r.fadeInMs=0;r.fadeOutMs=20;
    w::Prepared out;
    require(w::prepare(ir,r,out).failed(),"ambiguous four channels rejected");
    r.format=w::Format::matrix;r.map={0,1,2,3};
    require(w::prepare(ir,r,out).wasOk()&&out.layout==Layout::trueStereo&&out.ir.samples.getNumSamples()==42720,"common edit and explicit matrix");
    close(out.ir.samples.getSample(0,0),0);close(out.ir.samples.getSample(1,1),0);
    close(out.ir.samples.getSample(0,960),.2f);close(out.ir.samples.getSample(1,970),-.3f);
    close(out.ir.samples.getSample(0,42719),0);
    r.map={0,1,1,3};require(w::prepare(ir,r,out).failed(),"duplicate mapping rejected");
    r.map={-1,-1,-1,-1};r.format=w::Format::acnSn3d;
    require(w::prepare(ir,r,out).wasOk()&&out.ir.samples.getNumChannels()==2&&out.layout==Layout::monoToStereo,"ACN explicit stereo decode");
    close(out.ir.samples.getSample(0,960),.1f);close(out.ir.samples.getSample(1,960),.1f);
    close(out.ir.samples.getSample(0,970),-.075f);close(out.ir.samples.getSample(1,970),.075f);
    close(out.ir.samples.getSample(0,980),0);
    r.format=w::Format::fuma;
    require(w::prepare(ir,r,out).wasOk(),"FuMa explicit stereo decode");
    close(out.ir.samples.getSample(0,960),float(.1*std::sqrt(2.)));
    close(out.ir.samples.getSample(0,980),.1f);close(out.ir.samples.getSample(1,980),-.1f);
    juce::AudioBuffer<float> a,b;
    require(w::audition(out,44100,false,a).wasOk()&&w::audition(out,44100,true,b).wasOk()&&a.getNumSamples()==b.getNumSamples(),"offline A/B audition");
    require(a.getMagnitude(0,0,a.getNumSamples())<=.2501f&&a.getMagnitude(0,0,a.getNumSamples())>0,"preview level cap");
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-workshop","");
    struct Cleanup{juce::File f;~Cleanup(){f.deleteRecursively();}} cleanup{folder};
    require(folder.createDirectory().wasOk(),"workshop folder");
    auto source=folder.getChildFile("source.wav");
    require(studio::acoustics::measured::writeFloatWave(ir,source).wasOk(),"workshop source");
    juce::String hash;require(l::digest(source,l::maxAudio,hash).wasOk(),"workshop hash");
    l::Preset p;p.name="Workshop fixture";p.source="Synthetic test only";l::Catalog catalog;juce::String id;
    const auto root=folder.getChildFile("Library"),registry=folder.getChildFile("Registry.xml");
    require(w::save(root,registry,source,juce::String::repeatedString("f",64),r,p,catalog,id).failed(),"changed original reject");
    require(w::save(root,registry,source,hash,r,p,catalog,id).wasOk(),"archive and register derivative");
    const auto originalId=id;
    require(w::save(root,registry,source,hash,r,p,catalog,id).wasOk()&&id==originalId&&catalog.presets.size()==1,"workshop repeat stable ID");
    require(catalog.presets.front().room.layout==Layout::monoToStereo&&catalog.presets.front().description.contains("FuMa"),"provenance and layout");
    juce::String archived;require(l::digest(studio::acoustics::measured::originals(root).getChildFile(hash+".wav"),l::maxAudio,archived).wasOk()&&archived==hash,"unchanged original retained");
    require(source.deleteFile(),"remove source");
    Impulse restored;require(l::verifyAudio(l::audioFile(root,catalog.presets.front()),catalog.presets.front(),restored).wasOk(),"portable derivative");
    std::cout<<"PASS: C9 Workshop waveform, common editing, explicit matrix and FOA stereo decode, audition, original archive and stable derivative IDs\n";
}
