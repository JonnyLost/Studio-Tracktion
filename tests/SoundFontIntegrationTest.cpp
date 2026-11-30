// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioSoundFont.h"
#include "../StudioMixing.h"
#include "../InstrumentWorkspace.h"
#include "../SpatialRouting.h"
#include "../SpatialState.h"
#include "../ComposerBounce.h"
#include "../ComposerTracks.h"
#include <cstdio>
#include <chrono>
#include <fstream>
#include <sys/resource.h>
namespace studio::soundfont
{
juce::File& testLibraryLocation();
bool testRecentRetention();
namespace
{
using namespace juce;namespace te=tracktion;using namespace tracktion::literals;
struct Props:te::PropertyStorage
{
    explicit Props(File f):PropertyStorage("SoundFont integration"),directory(f){}
    File directory;File getAppPrefsFolder() override{return directory;}
};
struct Behaviour:te::EngineBehaviour{bool autoInitialiseDeviceManager()override{return false;}};
Result benchmark(const File& directory,const File& destination)
{
    te::Engine host(std::make_unique<Props>(directory),{},std::make_unique<Behaviour>());registerPlugin(host);
    auto& devices=host.getDeviceManager();devices.setCpuLimitBeforeMuting(1000);
    auto& audio=devices.getHostedAudioDeviceInterface();audio.initialise({.sampleRate=48000,.blockSize=256,.inputChannels=0,.outputChannels=2});audio.prepareToPlay(48000,256);devices.dispatchPendingUpdates();
    const ScopeGuard cleanup{[&]{devices.deviceManager.closeAudioDevice();devices.removeHostedAudioDeviceInterface();}};
    std::ofstream csv(destination.getFullPathName().toStdString());
    if(!csv)return Result::fail("Cannot open application benchmark CSV");
    csv<<"rate,frames,instances,voices,p95_us,p99_us,peak_us,deadline_misses,peak_load_fraction,process_maxrss_kib,output_peak\n";
    for(int count:{1,4,8,16,32})
    {
        auto edit=te::createEmptyEdit(host,directory.getChildFile("benchmark.tracktionedit"));edit->playInStopEnabled=true;
        std::vector<Plugin*> parts;
        for(int instance=0;instance<count;++instance)
        {
            auto track=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);track->getOutput().setOutputToDefaultDevice(false);
            auto plugin=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});auto* sf=dynamic_cast<Plugin*>(plugin.get());if(!sf)return Result::fail("Benchmark native factory");
            track->pluginList.insertPlugin(plugin,0,nullptr);sf->openPreset(File(STUDIO_SOUNDFONT_FIXTURE),0,1,{});
            if(auto result=sf->waitForLoad();result.failed())return result;parts.push_back(sf);
            auto clip=track->insertMIDIClip("Benchmark held chord",{0_tp,8_tp},nullptr);
            for(int key=48;key<56;++key)clip->getSequence().addNote(key,0_bp,16_bd,100,0,nullptr);
        }
        edit->dispatchPendingUpdatesSynchronously();auto& transport=edit->getTransport();
        for(double rate:{44100.,48000.,96000.})for(int blockSize:{64,128,256,512,1024})
        {
            audio.prepareToPlay(rate,blockSize);devices.dispatchPendingUpdates();
            for(auto* sf:parts)if(auto result=sf->prepareForRender(rate);result.failed())return result;
            transport.ensureContextAllocated(true);transport.setPosition(0_tp);transport.play(false);
            AudioBuffer<float> buffer(2,blockSize);MidiBuffer midi;std::vector<double> times;times.reserve(256);float peak=0;int misses=0;
            for(int block=0;block<288;++block)
            {
                buffer.clear();midi.clear();const auto start=std::chrono::steady_clock::now();audio.processBlock(buffer,midi);
                const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
                if(block>=32){times.push_back(us);if(us>1e6*blockSize/rate)++misses;}
                for(int channel=0;channel<2;++channel)for(int frame=0;frame<blockSize;++frame)
                {const auto value=buffer.getSample(channel,frame);if(!std::isfinite(value))return Result::fail("Non-finite benchmark graph output");peak=jmax(peak,std::abs(value));}
            }
            int voices=0;for(auto* sf:parts)voices+=sf->voiceCount();std::sort(times.begin(),times.end());rusage usage{};getrusage(RUSAGE_SELF,&usage);long rss=usage.ru_maxrss;
           #if JUCE_MAC
            rss/=1024;
           #endif
            csv<<rate<<','<<blockSize<<','<<count<<','<<voices<<','<<times[243]<<','<<times[253]<<','<<times.back()<<','<<misses<<','<<times.back()/(1e6*blockSize/rate)<<','<<rss<<','<<peak<<'\n';csv.flush();
            transport.stop(false,false);for(int block=0;block<4;++block){buffer.clear();midi.clear();audio.processBlock(buffer,midi);}transport.freePlaybackContext();
            if(peak<1e-5f || voices==0)return Result::fail("Application benchmark graph silent");
        }
    }
    return csv?Result::ok():Result::fail("Write application benchmark CSV");
}
Result run(const File& directory)
{
    if(!testRecentRetention())return Result::fail("Favorite preset expired with recent bank eviction");
    te::Engine host(std::make_unique<Props>(directory),{},std::make_unique<Behaviour>());registerPlugin(host);
    spatial::registerPlugins(host);
    auto& devices=host.getDeviceManager();devices.setCpuLimitBeforeMuting(1000);
    auto& audio=devices.getHostedAudioDeviceInterface();
    audio.initialise({.sampleRate=48000,.blockSize=256,.inputChannels=0,.outputChannels=2});audio.prepareToPlay(48000,256);devices.dispatchPendingUpdates();
    const ScopeGuard cleanup{[&]{devices.deviceManager.closeAudioDevice();devices.removeHostedAudioDeviceInterface();}};
    auto edit=te::createEmptyEdit(host,directory.getChildFile("test.tracktionedit"));
    auto track=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    edit->playInStopEnabled=true;track->getOutput().setOutputToDefaultDevice(false);
    auto ptr=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});auto* p=dynamic_cast<Plugin*>(ptr.get());
    if(!p)return Result::fail("Native factory registration");track->pluginList.insertPlugin(ptr,0,nullptr);
    if(findInstrument(*track)!=p || !isNativeInstrument(*p))return Result::fail("Native instrument discovery");
    const File bank(STUDIO_SOUNDFONT_FIXTURE);
    track->setName("Studio SoundFont");p->setMemoryPreference(1024);
    if(p->memoryPreference()!=1024)return Result::fail("Memory preference recall");
    p->open(bank);if(auto result=p->waitForLoad();result.failed())return result;
    if(p->presets().size()!=8)return Result::fail("Preset catalog");
    if(track->getName()!=String(p->presets().front().name))return Result::fail("Initial preset track name");
    p->select(0,1);if(auto result=p->waitForLoad();result.failed())return result;
    if(track->getName()!=String(p->presets()[1].name))return Result::fail("Updated preset track name");
    if(!edit->getUndoManager().undo())return Result::fail("Preset undo unavailable");
    if(auto result=p->waitForLoad();result.failed())return result;
    if(int(p->settings().getProperty("program"))!=0)return Result::fail("Preset undo recall");
    if(!edit->getUndoManager().redo())return Result::fail("Preset redo unavailable");
    if(auto result=p->waitForLoad();result.failed())return result;
    if(int(p->settings().getProperty("program"))!=1)return Result::fail("Preset redo recall");
    track->setName("My custom track");p->select(0,0);if(auto result=p->waitForLoad();result.failed())return result;
    if(track->getName()!="My custom track")return Result::fail("Custom name overwritten");
    p->select(0,1);if(auto result=p->waitForLoad();result.failed())return result;
    p->setMemoryPreference(0);
    if(auto result=p->prepareForRender(48000);result.failed())return result;
    p->initialise({.sampleRate=48000,.blockSizeSamples=256});
    AudioBuffer<float> buffer(2,256);buffer.clear();p->preview(60,100);
    te::PluginRenderContext context(&buffer,0,256,nullptr,0,{},false,false,false,false);
    p->applyToBuffer(context);
    float peak=buffer.getMagnitude(0,0,256);
    if(peak<1e-5f)return Result::fail("Plugin audio callback silent");
    p->reset();buffer.clear();p->applyToBuffer(context);if(buffer.getMagnitude(0,0,256)>1e-6f)return Result::fail("Plugin panic");
    te::MidiMessageArray events;
    events.addMidiMessage(MidiMessage::noteOn(1,60,static_cast<uint8>(100)),64.0/48000,{});
    te::PluginRenderContext timed(&buffer,0,256,&events,64.0/48000,{},true,false,false,false);
    buffer.clear();p->applyToBuffer(timed);
    if(buffer.getMagnitude(0,0,128)>1e-8f || buffer.getMagnitude(0,128,128)<1e-5f)return Result::fail("Within-block MIDI offset");
    buffer.clear();p->applyToBuffer(context);
    if(buffer.getMagnitude(0,0,256)>1e-6f)return Result::fail("Transport stop");
    auto clip=track->insertMIDIClip("SoundFont notes",{0_tp,2_tp},nullptr);
    if(!clip)return Result::fail("Create MIDI clip");clip->getSequence().addNote(60,0_bp,2_bd,100,0,nullptr);
    if(auto result=spatial::setRoomSend(*track,true,{0,0},spatial::Seat().sendTrim,spatial::Room());result.failed())return result;
    edit->dispatchPendingUpdatesSynchronously();auto& transport=edit->getTransport();transport.ensureContextAllocated(true);transport.setPosition(0_tp);transport.play(false);
    MidiBuffer hostMidi;float graphPeak=0;
    for(int block=0;block<128;++block){buffer.clear();hostMidi.clear();audio.processBlock(buffer,hostMidi);graphPeak=jmax(graphPeak,buffer.getMagnitude(0,0,256));}
    if(graphPeak<1e-5f)return Result::fail("Hosted track graph silent");
    if(auto room=spatial::roomSignal(*edit);!room || !room->reachesMaster || room->wetPeak==0)return Result::fail("SoundFont Stage Room Return");
    transport.stop(false,false);for(int stopBlock=0;stopBlock<4;++stopBlock){buffer.clear();hostMidi.clear();audio.processBlock(buffer,hostMidi);}
    if(p->voiceCount()!=0)return Result::fail("Transport stop retained SoundFont voices");transport.freePlaybackContext();
    {
        Component dockHeader;InstrumentWorkspace workspace(host.getPropertyStorage().getPropertiesFile());
        workspace.setProject(directory.getChildFile("test.tracktionedit"));workspace.setBounds(0,0,700,360);
        if(!workspace.open(*p,*track))return Result::fail("Docked SoundFont workspace");
        workspace.layoutDockedHeader(&dockHeader,{0,0,650,30});workspace.setFloating(true);
        if(!workspace.isFloating())return Result::fail("Floating SoundFont workspace");
        workspace.setFloating(false);if(workspace.isFloating())return Result::fail("Redock SoundFont workspace");
        workspace.getEditor()->restoreView("midi");workspace.saveSession(true,workspace.rememberedLayout());
        workspace.setProject(directory.getChildFile("test.tracktionedit"));
        if(workspace.rememberedInstrument()!=p->itemID || !workspace.open(*p,*track) || workspace.getEditor()->viewState()!="midi")return Result::fail("Editor view persistence");
    }
    p->configure("attackOffset",1200);p->configure("releaseOffset",-1200);p->configure("filterOffset",-2400);
    if(auto result=p->waitForLoad();result.failed())return result;
    auto editor=p->createEditor();if(!dynamic_cast<NativeInstrumentEditor*>(editor.get()))return Result::fail("Dockable editor");
    for(const auto& expected:std::array<std::pair<const char*,double>,3>{{{"Attack offset",1200},{"Release offset",-1200},{"Filter offset",-2400}}})
    {
        Slider* control=nullptr;
        for(auto* child:editor->getChildren())if(auto* slider=dynamic_cast<Slider*>(child);slider && slider->getName()==expected.first)control=slider;
        if(!control || control->getValue()!=expected.second)return Result::fail("Advanced editor did not restore "+String(expected.first));
    }
    p->configure("attackOffset",0);p->configure("releaseOffset",0);p->configure("filterOffset",0);
    if(auto result=p->waitForLoad();result.failed())return result;
    MessageManager::getInstance()->runDispatchLoopUntil(100);
    StudioLookAndFeel look;
    editor->setLookAndFeel(&look);
    for(int theme:{themes::deepBlackIndex,themes::graphiteIndex})
    for(int text:{100,130})
    for(auto size:{Point<int>(1024,640),Point<int>(1280,800)})
    {
        installTheme(theme);appearance.set(100,text);look.refreshTheme();
        dynamic_cast<NativeInstrumentEditor*>(editor.get())->appearanceChanged();
        editor->setSize(size.x,size.y);
        for(const char* mode:{"perform","advanced","midi"})
        {
            dynamic_cast<NativeInstrumentEditor*>(editor.get())->restoreView(mode);
            const String suffix=String(mode)=="perform"?String():"-"+String(mode);
            FileOutputStream output(directory.getChildFile("soundfont-"+String(theme)+"-"+String(text)+"-"+String(size.x)+suffix+".png"));
            if(!output.openedOk() || !output.setPosition(0) || output.truncate().failed())return Result::fail("Open screenshot output");
            if(!PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),output))return Result::fail("Editor capture");
        }
    }
    editor->setLookAndFeel(nullptr);editor.reset();appearance.set(100,100);
    auto saved=p->state.createCopy();edit->createNewItemID().writeID(saved,nullptr);
    auto duplicate=edit->getPluginCache().createNewPlugin(saved);auto* copy=dynamic_cast<Plugin*>(duplicate.get());
    if(!copy)return Result::fail("Duplicate plugin state");if(auto result=copy->waitForLoad();result.failed())return result;
    if(copy->settings().getProperty("fingerprint")!=p->settings().getProperty("fingerprint"))return Result::fail("Duplicate identity");
    {
        const auto originalState=copy->state.getProperty("studioSoundFontState");auto staleEditor=copy->createEditor();
        copy->state.setProperty("studioSoundFontState",ValueTree("SoundFont").createXml()->toString(),nullptr);
        staleEditor->createComponentSnapshot(staleEditor->getLocalBounds());
        for(auto* child:staleEditor->getChildren())if(auto* browser=dynamic_cast<ListBox*>(child))browser->getModel()->returnKeyPressed(7);
        if(copy->soundingBank()!=-1 || copy->settings().getProperty("path").toString().isNotEmpty())return Result::fail("Stale editor row selected a different instrument");
        staleEditor.reset();copy->state.setProperty("studioSoundFontState",originalState,nullptr);
        if(auto result=copy->waitForLoad();result.failed())return result;
    }
    {
        auto duplicatedTrack=tracks::duplicate(*track);
        auto* duplicatedAudio=dynamic_cast<te::AudioTrack*>(duplicatedTrack.get());
        auto* duplicatedSF=duplicatedAudio?dynamic_cast<Plugin*>(findInstrument(*duplicatedAudio)):nullptr;
        if(!duplicatedSF || duplicatedSF->itemID==p->itemID)return Result::fail("Studio track duplication lost native instrument");
        if(auto result=duplicatedSF->waitForLoad();result.failed())return result;
        if(duplicatedSF->settings().getProperty("fingerprint")!=p->settings().getProperty("fingerprint") || int(duplicatedSF->settings().getProperty("program"))!=1)return Result::fail("Duplicated track changed SoundFont preset");
        edit->deleteTrack(duplicatedTrack.get());
    }
    {
        const auto original=directory.getChildFile("relocation-original.sf2"),moved=directory.getChildFile("relocation-renamed.sf2");
        original.deleteFile();moved.deleteFile();if(!bank.copyFileTo(original))return Result::fail("Prepare moved-bank fixture");
        const auto identity=p->settings().getProperty("fingerprint").toString();
        copy->openPreset(original,0,1,identity);if(auto result=copy->waitForLoad();result.failed())return result;
        auto missingState=copy->state.createCopy();edit->createNewItemID().writeID(missingState,nullptr);
        if(!original.moveFileTo(moved))return Result::fail("Move SoundFont fixture");
        auto missingPlugin=edit->getPluginCache().createNewPlugin(missingState);auto* missing=dynamic_cast<Plugin*>(missingPlugin.get());
        if(!missing || missing->waitForLoad().wasOk() || missing->soundingBank()!=-1)return Result::fail("Missing moved bank silently substituted");
        missing->openPreset(moved,0,1,identity);if(auto result=missing->waitForLoad();result.failed())return result;
        if(missing->soundingBank()!=0 || missing->soundingProgram()!=1)return Result::fail("Relink changed requested preset");
        missing->openPreset(bank.getSiblingFile("original.sf3"),0,1,identity);
        if(missing->waitForLoad().wasOk() || missing->soundingProgram()!=1)return Result::fail("Relink accepted a different bank identity");
    }
    copy->open(bank.getSiblingFile("original.sf3"));if(auto result=copy->waitForLoad();result.failed())return result;
    copy->select(0,1);if(auto result=copy->waitForLoad();result.failed())return result;
    if(auto result=copy->prepareForRender(48000);result.failed())return result;
    copy->preview(60,100);buffer.clear();copy->applyToBuffer(context);
    if(buffer.getMagnitude(0,0,256)<1e-5f)return Result::fail("Native SF3 playback silent");copy->reset();
    p->controls[0]->setParameter(83,sendNotificationSync);p->configure("ccExpression",2);
    if(auto result=p->waitForLoad();result.failed())return result;
    if(!te::EditFileOperations(*edit).writeToFile(directory.getChildFile("test.tracktionedit"),false))return Result::fail("Save project");
    {
        const auto copiedProject=directory.getChildFile("duplicated.tracktionedit");
        copiedProject.deleteFile();if(!directory.getChildFile("test.tracktionedit").copyFileTo(copiedProject))return Result::fail("Copy project");
        auto duplicatedProject=te::loadEditFromFile(host,copiedProject);Plugin* duplicatedSF=nullptr;
        for(auto* t:te::getAudioTracks(*duplicatedProject))if(auto* sf=dynamic_cast<Plugin*>(findInstrument(*t)))duplicatedSF=sf;
        if(!duplicatedSF)return Result::fail("Duplicated project lost SoundFont instrument");
        if(auto result=duplicatedSF->waitForLoad();result.failed())return result;
        if(duplicatedSF->settings().getProperty("fingerprint")!=p->settings().getProperty("fingerprint"))return Result::fail("Duplicated project changed SoundFont identity");
    }
    auto reopened=te::loadEditFromFile(host,directory.getChildFile("test.tracktionedit"));
    Plugin* restored=nullptr;for(auto* t:te::getAudioTracks(*reopened))if(auto* sf=dynamic_cast<Plugin*>(findInstrument(*t)))restored=sf;
    if(!restored)return Result::fail("Reopen plugin");if(auto result=restored->waitForLoad();result.failed())return result;
    if(int(restored->settings().getProperty("program"))!=1)return Result::fail("Restore exact preset");
    if(int(restored->settings().getProperty("ccExpression"))!=2 || std::abs(restored->controls[0]->getCurrentValue()-83)>0.1f)return Result::fail("Controller settings did not restore");
    {
        auto corruptedState=p->state.createCopy();edit->createNewItemID().writeID(corruptedState,nullptr);
        auto xml=XmlDocument::parse(corruptedState.getProperty("studioSoundFontState").toString());auto doc=ValueTree::fromXml(*xml);doc.setProperty("program","invalid",nullptr);
        corruptedState.setProperty("studioSoundFontState",doc.createXml()->toString(),nullptr);
        auto invalid=edit->getPluginCache().createNewPlugin(corruptedState);auto* invalidSF=dynamic_cast<Plugin*>(invalid.get());
        if(!invalidSF || invalidSF->waitForLoad().wasOk() || invalidSF->soundingBank()!=-1)return Result::fail("Invalid project preset silently substituted");
    }
    spatial::prepareRoomPlayback(*reopened);
    if(auto result=bounce::prepareSoundFonts(*reopened,48000);result.failed())return result;
    const auto rendered=directory.getChildFile("SoundFont Native Bounce.wav");
    rendered.deleteFile();
    if(!te::Renderer::renderToFile(*reopened,rendered,false))return Result::fail("Offline SoundFont bounce");
    WavAudioFormat wav;auto input=rendered.createInputStream();std::unique_ptr<AudioFormatReader> reader(wav.createReaderFor(input.release(),true));
    AudioBuffer<float> bounced(2,4000);
    if(!reader || reader->lengthInSamples<4000 || !reader->read(&bounced,0,4000,0,true,true) || bounced.getMagnitude(0,0,4000)<1e-5f)return Result::fail("Offline bounce silent");
    for(int switchIndex=0;switchIndex<32;++switchIndex)p->select(0,switchIndex%2);
    if(auto result=p->waitForLoad();result.failed())return result;
    if(int(p->settings().getProperty("program"))!=1)return Result::fail("Latest preset request lost");
    for(double sampleRate:{44100.,48000.,96000.})
    {
        audio.prepareToPlay(sampleRate,256);devices.dispatchPendingUpdates();transport.ensureContextAllocated(true);
        // Graph preparation can be deferred until the first hosted callback.
        // Keep the message loop alive, as the running application does, until
        // the non-RT loader publishes the new rate. A fixed sleep can observe
        // the old engine before initialise() has even requested the new rate.
        const auto deadline=Time::getMillisecondCounter()+5000;
        do
        {
            buffer.clear();hostMidi.clear();audio.processBlock(buffer,hostMidi);
            devices.dispatchPendingUpdates();MessageManager::getInstance()->runDispatchLoopUntil(20);
        }while(p->preparedSampleRate()!=sampleRate && Time::getMillisecondCounter()<deadline);
        if(p->preparedSampleRate()!=sampleRate)return Result::fail("Hosted device engine preparation timed out: "+String(sampleRate)+"; "+p->status());
        transport.setPosition(0_tp);transport.play(false);float ratePeak=0;
        for(int block=0;block<32;++block){buffer.clear();hostMidi.clear();audio.processBlock(buffer,hostMidi);ratePeak=jmax(ratePeak,buffer.getMagnitude(0,0,256));}
        transport.stop(false,false);transport.freePlaybackContext();
        if(ratePeak<1e-5f)return Result::fail("Hosted device sample-rate reinitialization silent: "+String(sampleRate));
    }
    if(auto result=p->prepareForRender(48000);result.failed())return result;
    p->controls[0]->setParameter(37,sendNotificationSync);p->reset();buffer.clear();p->applyToBuffer(context);
    p->preview(60,100);buffer.clear();p->applyToBuffer(context);p->reset();buffer.clear();p->applyToBuffer(context);
    p->select(0,0);if(auto result=p->waitForLoad();result.failed())return result;
    p->select(0,1);if(auto result=p->waitForLoad();result.failed())return result;
    p->preview(60,100);buffer.clear();p->applyToBuffer(context);
    Options referenceOptions;referenceOptions.rate=48000;Engine reference(bank.getFullPathName().toStdString(),referenceOptions);reference.select(0,1);reference.controller(7,37);reference.midi(0x90,60,100);
    std::array<float,256> referenceLeft{},referenceRight{};reference.render(referenceLeft.data(),referenceRight.data(),256);float expectedPeak=0;
    for(size_t i=0;i<256;++i)expectedPeak=jmax(expectedPeak,std::abs(referenceLeft[i]),std::abs(referenceRight[i]));
    if(std::abs(jmax(buffer.getMagnitude(0,0,256),buffer.getMagnitude(1,0,256))-expectedPeak)>expectedPeak*.05f)return Result::fail("Preset handoff lost controller state");
    p->reset();
    {
        std::atomic<bool> running{true},finite{true};
        std::thread renderThread([&]
        {
            AudioBuffer<float> audioBlock(2,256);te::MidiMessageArray note;
            note.addMidiMessage(MidiMessage::noteOn(1,60,static_cast<uint8>(100)),0.0,{});
            te::PluginRenderContext live(&audioBlock,0,256,&note,0,{},true,false,false,false);
            while(running.load())
            {
                audioBlock.clear();p->applyToBuffer(live);
                for(int c=0;c<2;++c)for(int frame=0;frame<256;++frame)if(!std::isfinite(audioBlock.getSample(c,frame)))finite.store(false);
            }
        });
        const ScopeGuard stopRender{[&]{running.store(false);if(renderThread.joinable())renderThread.join();}};
        for(int i=0;i<32;++i)p->select(0,i%2);
        if(auto result=p->waitForLoad();result.failed())return result;
        running.store(false);renderThread.join();
        if(!finite.load())return Result::fail("Concurrent load/render produced non-finite audio");
    }
    p->reset();
    p->open(bank.getSiblingFile("missing.sf2"));if(p->waitForLoad().wasOk())return Result::fail("Missing file accepted");
    if(p->presets().size()!=8)return Result::fail("Failed replacement lost working instrument");
    p->deinitialise();return Result::ok();
}
}
int runIntegrationTest()
{
    auto path=juce::SystemStats::getEnvironmentVariable("STUDIO_SOUNDFONT_SCREENSHOTS",{});
    auto directory=path.isEmpty()?juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-soundfont","",false):juce::File(path);
    directory.createDirectory();const juce::ScopedValueSetter<juce::File> isolateLibrary(testLibraryLocation(),directory.getChildFile("SoundFontRecent.xml"));auto result=run(directory);
    const auto benchmarkPath=juce::SystemStats::getEnvironmentVariable("STUDIO_SOUNDFONT_BENCHMARK",{});
    if(result.wasOk() && benchmarkPath.isNotEmpty())result=benchmark(directory,juce::File(benchmarkPath));
    std::printf("SoundFont integration: %s\n",result.wasOk()?"PASS":result.getErrorMessage().toRawUTF8());return result.wasOk()?0:1;
}
}
