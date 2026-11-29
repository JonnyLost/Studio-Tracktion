// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioObsidian.h"
#include "../InstrumentWorkspace.h"
#include <cstdio>
#include <thread>
namespace studio::obsidian {
using namespace juce;
namespace te=tracktion;
using namespace tracktion::literals;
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
    auto& devices=engine.getDeviceManager();auto& hosted=devices.getHostedAudioDeviceInterface();
    hosted.initialise({.sampleRate=48000,.blockSize=256,.inputChannels=0,.outputChannels=2});hosted.prepareToPlay(48000,256);devices.dispatchPendingUpdates();
    const ScopeGuard cleanup{[&]{devices.deviceManager.closeAudioDevice();devices.removeHostedAudioDeviceInterface();}};
    auto edit=te::createEmptyEdit(engine,dir.getChildFile("Obsidian.tracktionedit"));
    if(!edit)return fail("Create edit");
    edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    auto instance=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});
    auto* plugin=dynamic_cast<Plugin*>(instance.get());if(!plugin)return fail("Obsidian registration failed");
    auto tracks=te::getAudioTracks(*edit);if(tracks.isEmpty())return fail("No track");
    tracks[0]->pluginList.insertPlugin(instance,0,nullptr);
    if(!isNativeInstrument(*plugin)||plugin->warning().isNotEmpty())return fail("Native workspace integration failed");
    if(plugin->selectFactory(1).failed())return fail("Select factory");
    plugin->initialise({0_tp,48000,256});
    AudioBuffer<float> timed(2,256);timed.clear();te::MidiMessageArray midi;
    midi.addMidiMessage(MidiMessage::noteOn(1,48,uint8(100)),32.0/48000,{});
    te::PluginRenderContext context(&timed,0,256,&midi,0,te::TimeRange(0_tp,1_tp),false,false,false,false);
    plugin->applyToBuffer(context);
    for(int i=0;i<32;++i)if(timed.getSample(0,i)!=0||timed.getSample(1,i)!=0)return fail("MIDI sounded before its sample offset");
    // Real audio consumer alongside message-thread graph preparation/publication.
    std::atomic<bool> running{true},finite{true};std::atomic<unsigned> blocks{0};
    std::thread audioThread([&]{
        AudioBuffer<float> audio(2,256);te::PluginRenderContext pc(&audio,0,256,nullptr,0,te::TimeRange(0_tp,1_tp),false,false,false,false);
        while(running.load()){audio.clear();plugin->applyToBuffer(pc);for(int c=0;c<2;++c)for(int i=0;i<256;++i)if(!std::isfinite(audio.getSample(c,i)))finite=false;++blocks;}
    });
    bool validEdits=true;
    for(int i=0;i<40;++i){
        if(i%10==0)validEdits &= plugin->selectFactory((i/10)%2).wasOk();
        auto changed=plugin->getPatch().clone();changed["nodes"][0].getDynamicObject()->setProperty("pan",double(i%10)/10-.5);
        validEdits &= plugin->editPatch(changed,false).wasOk();
        auto invalid=changed.clone();invalid["nodes"][2].getDynamicObject()->setProperty("inputs",Array<var>{99});
        validEdits &= plugin->editPatch(invalid,true).failed();
        plugin->preview(48,i%2?0:80);
    }
    running=false;audioThread.join();
    if(!finite||!validEdits||blocks==0)return fail("Concurrent graph publication failed");
    plugin->selectFactory(1);plugin->reset();
    const auto expected=JSON::toString(plugin->getPatch(),true);
    const auto preset=dir.getChildFile("Organic.obsidian");
    if(plugin->savePreset(preset).failed()||plugin->selectFactory(0).failed()||plugin->loadPreset(preset).failed()
        ||JSON::toString(plugin->getPatch(),true)!=expected)return fail("Preset round trip failed");
    auto clip=tracks[0]->insertMIDIClip("Obsidian notes",{0_tp,5_tp},nullptr);
    if(!clip)return fail("Create MIDI clip");
    clip->getSequence().addNote(48,0_bp,6_bd,96,0,nullptr);
    clip->getSequence().addNote(55,0_bp,6_bd,80,0,nullptr);
    auto trim=plugin->getAutomatableParameterByID("obsidianTrim");
    if(!trim)return fail("Missing automation");trim->getCurve().addPoint(te::EditPosition(0_tp),-3,0,nullptr);
    auto project=dir.getChildFile("Obsidian.tracktionedit");
    if(!te::EditFileOperations(*edit).writeToFile(project,false))return fail("Write project");
    auto state=edit->state.createCopy();
    auto reopened=te::Edit::createEdit({.engine=engine,.editState=state,.editProjectItemID={},.role=te::Edit::forEditing});
    bool restored=false;
    for(auto* inst:te::getAllPlugins(*reopened,true))if(auto* o=dynamic_cast<Plugin*>(inst))restored=JSON::toString(o->getPatch(),true)==expected;
    if(!restored)return fail("Project state did not restore");
    auto disk=te::loadEditFromFile(engine,project);if(!disk)return fail("Reopen saved project");
    bool diskRestored=false;for(auto* inst:te::getAllPlugins(*disk,true))if(auto* o=dynamic_cast<Plugin*>(inst))diskRestored=JSON::toString(o->getPatch(),true)==expected&&o->getAutomatableParameterByID("obsidianTrim")->hasAutomationPoints();
    if(!diskRestored)return fail("Disk project/automation restoration");
    const auto bounce=[&](te::Edit& e,const File& f){
        if(!te::Renderer::renderToFile(e,f,false))return std::vector<float>{};
        WavAudioFormat wav;auto stream=f.createInputStream();std::unique_ptr<AudioFormatReader> reader(wav.createReaderFor(stream.release(),true));
        if(!reader||reader->numChannels!=2)return std::vector<float>{};
        AudioBuffer<float> b(2,int(reader->lengthInSamples));if(!reader->read(&b,0,b.getNumSamples(),0,true,true))return std::vector<float>{};
        std::vector<float> samples;float peak=0;
        for(int c=0;c<2;++c)for(int i=0;i<b.getNumSamples();++i){float v=b.getSample(c,i);if(!std::isfinite(v))return std::vector<float>{};peak=jmax(peak,std::abs(v));samples.push_back(v);}
        return peak>1e-5f?samples:std::vector<float>{};
    };
    auto audio=bounce(*disk,dir.getChildFile("first.wav"));disk.reset();disk=te::loadEditFromFile(engine,project);
    if(audio.empty()||audio!=bounce(*disk,dir.getChildFile("second.wav")))return fail("Hosted offline render differs or is silent");
    auto old=edit->getPluginCache().createNewPlugin(synth::Plugin::xmlTypeName,{});
    if(!dynamic_cast<synth::Plugin*>(old.get()))return fail("Studio Synth identity regressed");
    auto editor=plugin->createEditor();
    const auto output=SystemStats::getEnvironmentVariable("STUDIO_OBSIDIAN_SCREENSHOTS",{});
    const auto originalAppearance=appearance;const int originalTheme=activeTheme;
    for(int theme:{themes::deepBlackIndex,themes::graphiteIndex}){installTheme(theme);
    for(int text:{100,130}) {appearance.set(100,text);
    if(auto* native=dynamic_cast<NativeInstrumentEditor*>(editor.get()))native->appearanceChanged();
    for(auto size: {Point<int>(1024,640),Point<int>(1280,800)}){
        editor->setSize(size.x,size.y);
        if(output.isNotEmpty()){
            File folder(output);folder.createDirectory();FileOutputStream stream(folder.getChildFile("obsidian-"+String(size.x)+"-text"+String(text)+"-theme"+String(theme)+".png"));
            if(!PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),stream))return fail("Screenshot failed");
        }
    }
    }}appearance=originalAppearance;installTheme(originalTheme);
    const auto savedText=preset.loadFileAsString();
    plugin->state.setProperty("studioObsidianState","{}",nullptr);
    if(plugin->savePreset(preset).wasOk()||preset.loadFileAsString()!=savedText)return fail("Invalid project state overwrote a valid preset");
    std::puts("Obsidian factory render, schema, native identity, preset/project restoration and editor construction passed.");
    return 0;
}
}
