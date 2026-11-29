// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioObsidian.h"
#include "../InstrumentWorkspace.h"
#include <cstdio>
namespace studio::obsidian {
using namespace juce;
namespace te=tracktion;
struct ObsidianProps final:te::PropertyStorage {
    explicit ObsidianProps(File f):PropertyStorage("Obsidian validation"),folder(f){}
    File folder;File getAppPrefsFolder() override{return folder;}
};
struct ObsidianBehaviour final:te::EngineBehaviour {bool autoInitialiseDeviceManager()override{return false;}};
int runObsidianIntegrationTest(){
    const auto fail=[](String s){std::fprintf(stderr,"%s\n",s.toRawUTF8());return 1;};
    for(int preset=0;preset<2;++preset){
        Plan p;String warning;
        auto root=factoryPreset(preset);
        auto r=parsePatch(JSON::parse(JSON::toString(root))["preset"]["patch"],p,warning);
        if(r.failed())return fail(r.getErrorMessage());
        Runtime engine(p,48000);if(!engine.valid())return fail("DSP rejected factory recipe");
        engine.midi(0x90,48,96);float peak=0;
        for(int i=0;i<1200;++i){float l[256]{},rr[256]{};engine.render(l,rr,256);
            for(float x:l){if(!std::isfinite(x)||std::abs(x)>1)return fail("Invalid factory audio");peak=jmax(peak,std::abs(x));}}
        if(peak<1e-5f)return fail("Silent factory sound");
        auto invalid=root["preset"]["patch"].clone();invalid.getDynamicObject()->setProperty("version",99);
        if(parsePatch(invalid,p,warning).wasOk())return fail("Accepted future schema");
    }
    auto dir=File::getSpecialLocation(File::tempDirectory).getNonexistentChildFile("obsidian-test",{},false);
    if(dir.createDirectory().failed())return fail("Cannot create temporary directory");
    te::Engine engine(std::make_unique<ObsidianProps>(dir),{},std::make_unique<ObsidianBehaviour>());
    registerPlugin(engine);synth::registerPlugin(engine);
    auto edit=te::createEmptyEdit(engine,dir.getChildFile("Obsidian.tracktionedit"));
    if(!edit)return fail("Create edit");
    edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    auto instance=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});
    auto* plugin=dynamic_cast<Plugin*>(instance.get());if(!plugin)return fail("Obsidian registration failed");
    auto tracks=te::getAudioTracks(*edit);if(tracks.isEmpty())return fail("No track");
    tracks[0]->pluginList.insertPlugin(instance,0,nullptr);
    if(!isNativeInstrument(*plugin)||plugin->warning().isNotEmpty())return fail("Native workspace integration failed");
    if(plugin->selectFactory(1).failed())return fail("Select factory");
    const auto expected=JSON::toString(plugin->getPatch(),true);
    const auto preset=dir.getChildFile("Organic.obsidian");
    if(plugin->savePreset(preset).failed()||plugin->selectFactory(0).failed()||plugin->loadPreset(preset).failed()
        ||JSON::toString(plugin->getPatch(),true)!=expected)return fail("Preset round trip failed");
    auto state=edit->state.createCopy();
    auto reopened=te::Edit::createEdit({.engine=engine,.editState=state,.editProjectItemID={},.role=te::Edit::forEditing});
    bool restored=false;
    for(auto* inst:te::getAllPlugins(*reopened,true))if(auto* o=dynamic_cast<Plugin*>(inst))restored=JSON::toString(o->getPatch(),true)==expected;
    if(!restored)return fail("Project state did not restore");
    auto old=edit->getPluginCache().createNewPlugin(synth::Plugin::xmlTypeName,{});
    if(!dynamic_cast<synth::Plugin*>(old.get()))return fail("Studio Synth identity regressed");
    auto editor=plugin->createEditor();
    const auto output=SystemStats::getEnvironmentVariable("STUDIO_OBSIDIAN_SCREENSHOTS",{});
    for(auto size: {Point<int>(1024,640),Point<int>(1280,800)}){
        editor->setSize(size.x,size.y);
        if(output.isNotEmpty()){
            File folder(output);folder.createDirectory();FileOutputStream stream(folder.getChildFile("obsidian-"+String(size.x)+".png"));
            if(!PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),stream))return fail("Screenshot failed");
        }
    }
    std::puts("Obsidian factory render, schema, native identity, preset/project restoration and editor construction passed.");
    return 0;
}
}
