// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioSoundFont.h"
#include "../StudioMixing.h"
#include "../InstrumentWorkspace.h"
#include "../SpatialRouting.h"
#include "../SpatialState.h"
#include "../ComposerBounce.h"
#include <cstdio>
namespace studio::soundfont
{
namespace
{
using namespace juce;namespace te=tracktion;using namespace tracktion::literals;
struct Props:te::PropertyStorage
{
    explicit Props(File f):PropertyStorage("SoundFont integration"),directory(f){}
    File directory;File getAppPrefsFolder() override{return directory;}
};
struct Behaviour:te::EngineBehaviour{bool autoInitialiseDeviceManager()override{return false;}};
Result run(const File& directory)
{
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
    p->open(bank);if(auto result=p->waitForLoad();result.failed())return result;
    if(p->presets().size()!=8)return Result::fail("Preset catalog");
    p->select(0,1);if(auto result=p->waitForLoad();result.failed())return result;
    if(!edit->getUndoManager().undo())return Result::fail("Preset undo unavailable");
    if(auto result=p->waitForLoad();result.failed())return result;
    if(int(p->settings().getProperty("program"))!=0)return Result::fail("Preset undo recall");
    if(!edit->getUndoManager().redo())return Result::fail("Preset redo unavailable");
    if(auto result=p->waitForLoad();result.failed())return result;
    if(int(p->settings().getProperty("program"))!=1)return Result::fail("Preset redo recall");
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
    transport.stop(false,false);transport.freePlaybackContext();
    auto editor=p->createEditor();if(!dynamic_cast<NativeInstrumentEditor*>(editor.get()))return Result::fail("Dockable editor");
    StudioLookAndFeel look;
    editor->setLookAndFeel(&look);
    for(int theme:{themes::deepBlackIndex,themes::graphiteIndex})
    for(int text:{100,130})
    for(auto size:{Point<int>(1024,640),Point<int>(1280,800)})
    {
        installTheme(theme);appearance.set(100,text);look.refreshTheme();
        dynamic_cast<NativeInstrumentEditor*>(editor.get())->appearanceChanged();
        editor->setSize(size.x,size.y);FileOutputStream output(directory.getChildFile("soundfont-"+String(theme)+"-"+String(text)+"-"+String(size.x)+".png"));
        if(!output.openedOk() || !output.setPosition(0) || output.truncate().failed())return Result::fail("Open screenshot output");
        if(!PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),output))return Result::fail("Editor capture");
    }
    editor->setLookAndFeel(nullptr);editor.reset();appearance.set(100,100);
    auto saved=p->state.createCopy();edit->createNewItemID().writeID(saved,nullptr);
    auto duplicate=edit->getPluginCache().createNewPlugin(saved);auto* copy=dynamic_cast<Plugin*>(duplicate.get());
    if(!copy)return Result::fail("Duplicate plugin state");if(auto result=copy->waitForLoad();result.failed())return result;
    if(copy->settings().getProperty("fingerprint")!=p->settings().getProperty("fingerprint"))return Result::fail("Duplicate identity");
    copy->open(bank.getSiblingFile("original.sf3"));if(auto result=copy->waitForLoad();result.failed())return result;
    copy->select(0,1);if(auto result=copy->waitForLoad();result.failed())return result;
    if(auto result=copy->prepareForRender(48000);result.failed())return result;
    copy->preview(60,100);buffer.clear();copy->applyToBuffer(context);
    if(buffer.getMagnitude(0,0,256)<1e-5f)return Result::fail("Native SF3 playback silent");copy->reset();
    if(!te::EditFileOperations(*edit).writeToFile(directory.getChildFile("test.tracktionedit"),false))return Result::fail("Save project");
    auto reopened=te::loadEditFromFile(host,directory.getChildFile("test.tracktionedit"));
    Plugin* restored=nullptr;for(auto* t:te::getAudioTracks(*reopened))if(auto* sf=dynamic_cast<Plugin*>(findInstrument(*t)))restored=sf;
    if(!restored)return Result::fail("Reopen plugin");if(auto result=restored->waitForLoad();result.failed())return result;
    if(int(restored->settings().getProperty("program"))!=1)return Result::fail("Restore exact preset");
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
        p->initialise({.sampleRate=sampleRate,.blockSizeSamples=256});MessageManager::getInstance()->runDispatchLoopUntil(100);
        if(auto result=p->waitForLoad();result.failed())return result;
        p->preview(60,100);buffer.clear();p->applyToBuffer(context);
        if(buffer.getMagnitude(0,0,256)<1e-5f)return Result::fail("Sample-rate reinitialization silent");p->reset();
    }
    p->open(bank.getSiblingFile("missing.sf2"));if(p->waitForLoad().wasOk())return Result::fail("Missing file accepted");
    if(p->presets().size()!=8)return Result::fail("Failed replacement lost working instrument");
    p->deinitialise();return Result::ok();
}
}
int runIntegrationTest()
{
    auto path=juce::SystemStats::getEnvironmentVariable("STUDIO_SOUNDFONT_SCREENSHOTS",{});
    auto directory=path.isEmpty()?juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-soundfont","",false):juce::File(path);
    directory.createDirectory();auto result=run(directory);std::printf("SoundFont integration: %s\n",result.wasOk()?"PASS":result.getErrorMessage().toRawUTF8());return result.wasOk()?0:1;
}
}
