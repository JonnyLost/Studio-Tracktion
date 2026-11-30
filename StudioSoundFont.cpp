// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioSoundFont.h"
#include "SoundFontMemory.h"
#include <fluidsynth.h>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <locale>
namespace studio::soundfont
{
using namespace juce;
namespace te=tracktion;
#if STUDIO_SPATIAL_TESTS
File& testLibraryLocation(){static File file;return file;}
#endif
namespace {
const Identifier stateKey("studioSoundFontState");
double setting(const ValueTree& doc,const char* key,double fallback,double low,double high,bool integral=false)
{
    if(!doc.hasProperty(key))return fallback;
    const auto raw=doc.getProperty(key);double value=0;
    if(raw.isInt() || raw.isInt64() || raw.isDouble())value=double(raw);
    else if(raw.isString())
    {
        std::istringstream input(raw.toString().trim().toStdString());input.imbue(std::locale::classic());
        if(!(input>>value) || input.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Invalid SoundFont setting: "+std::string(key));
    }
    else throw std::runtime_error("Invalid SoundFont setting: "+std::string(key));
    if(!std::isfinite(value) || value<low || value>high || (integral && std::floor(value)!=value))throw std::runtime_error("Out-of-range SoundFont setting: "+std::string(key));
    return value;
}
bool effectSetting(const ValueTree& doc,const char* key)
{
    const auto raw=doc.getProperty(key,false);if(raw.isBool())return bool(raw);
    if(raw.toString().equalsIgnoreCase("true"))return true;
    if(raw.toString().equalsIgnoreCase("false"))return false;
    return setting(doc,key,0,0,1,true)!=0;
}

File libraryFile()
{
   #if STUDIO_SPATIAL_TESTS
    if(testLibraryLocation()!=File())return testLibraryLocation();
   #endif
    return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("Studio/SoundFontRecent.xml");
}
void trimRecent(ValueTree library,const StringArray& favourites)
{
    // Keep complete catalogs for 16 recent banks, plus small bookmarks for
    // favorites in older banks. Favorite visibility must not depend on recency.
    for(int i=library.getNumChildren();--i>=16;)
    {
        auto bank=library.getChild(i);const auto prefix="sf:"+bank.getProperty("fingerprint").toString()+":";
        for(int p=bank.getNumChildren();--p>=0;)
        {
            const auto preset=bank.getChild(p);
            if(!favourites.contains(prefix+preset.getProperty("bank").toString()+":"+preset.getProperty("program").toString()))bank.removeChild(p,nullptr);
        }
        if(bank.getNumChildren()==0)library.removeChild(i,nullptr);
    }
}
void rememberBank(const ValueTree& doc,const std::vector<Preset>& presets,const PropertiesFile& preferences)
{
    auto library=recentLibrary();
    const auto identity=doc.getProperty("fingerprint").toString();
    for(int i=library.getNumChildren();--i>=0;)if(library.getChild(i).getProperty("fingerprint").toString()==identity)library.removeChild(i,nullptr);
    auto bank=doc.createCopy();
    for(const auto& p:presets){ValueTree preset("Preset");preset.setProperty("name",String(p.name),nullptr);preset.setProperty("bank",p.bank,nullptr);preset.setProperty("program",p.program,nullptr);bank.addChild(preset,-1,nullptr);}
    library.addChild(bank,0,nullptr);
    StringArray favourites;const auto saved=JSON::parse(preferences.getValue("studio.browserFavourites","[]"));
    if(const auto* keys=saved.getArray())for(const auto& key:*keys)if(key.isString())favourites.addIfNotAlreadyThere(key.toString());
    trimRecent(library,favourites);
    const auto file=libraryFile();file.getParentDirectory().createDirectory();TemporaryFile temp(file);
    if(temp.getFile().replaceWithText(library.createXml()->toString()))temp.overwriteTargetFileWithTemporary();
    libraryChanges().sendChangeMessage();
}
}
#if STUDIO_SPATIAL_TESTS
bool testRecentRetention()
{
    ValueTree library("SoundFontRecent");StringArray favourites;favourites.add("sf:first:0:1");
    for(int i=0;i<18;++i)
    {
        ValueTree bank("SoundFont");bank.setProperty("fingerprint",i==0?String("first"):String(i),nullptr);bank.setProperty("path","bank-"+String(i)+".sf2",nullptr);
        for(int program:{0,1}){ValueTree p("Preset");p.setProperty("bank",0,nullptr);p.setProperty("program",program,nullptr);p.setProperty("name","Shared name",nullptr);bank.addChild(p,-1,nullptr);}
        library.addChild(bank,0,nullptr);trimRecent(library,favourites);
    }
    auto xml=XmlDocument::parse(library.createXml()->toString());if(!xml)return false;
    library=ValueTree::fromXml(*xml);if(library.getNumChildren()!=17)return false;
    const auto bookmark=library.getChild(16);
    if(bookmark.getProperty("fingerprint").toString()!="first" || bookmark.getProperty("path").toString()!="bank-0.sf2" || bookmark.getNumChildren()!=1 || int(bookmark.getChild(0).getProperty("program"))!=1)return false;
    trimRecent(library,{});return library.getNumChildren()==16;
}
#endif
ChangeBroadcaster& libraryChanges(){static ChangeBroadcaster c;return c;}
ValueTree recentLibrary()
{
    const auto f=libraryFile();
    if(f.getSize()<16*1024*1024)if(auto xml=XmlDocument::parse(f)) {auto t=ValueTree::fromXml(*xml);if(t.hasType("SoundFontRecent"))return t;}
    return ValueTree("SoundFontRecent");
}
Plugin::Plugin(const te::PluginCreationInfo& info):te::Plugin(info)
{
    constexpr const char* ids[] {"sfVolume","sfPan","sfExpression","sfModulation","sfReverbSend","sfChorusSend"};
    constexpr const char* names[] {"Volume","Pan","Expression","Modulation","Reverb send","Chorus send"};
    constexpr float defaults[] {100,64,127,0,0,0};
    for (size_t i=0;i<controls.size();++i)
    {
        controls[i]=addParam(ids[i],names[i],{0.0f,127.0f,1.0f});
        values[i].referTo(state,Identifier(ids[i]),getUndoManager(),defaults[i]);
        controls[i]->attachToCurrentValue(values[i]);
    }
    worker=std::thread([this]{work();});
    restore(); startTimerHz(20);
}
Plugin::~Plugin()
{
    stopTimer(); windowState->hideWindowForShutdown(); notifyListenersOfDeletion();
    { std::lock_guard lock(mutex); quitting=true; } wake.notify_one(); worker.join();
    for(auto& p:controls) p->detachFromCurrentValue();
}
void registerPlugin(te::Engine& e)
{
    // FluidSynth logging is process-global. Configure Studio's owned backend
    // once at startup, before plugins/audio callbacks are created. A null sink
    // skips formatting and stdio even on voice-exhaustion error paths.
    static std::once_flag logging;
    std::call_once(logging,[]{for(int level:{FLUID_PANIC,FLUID_ERR,FLUID_WARN,FLUID_INFO,FLUID_DBG})fluid_set_log_function(level,nullptr,nullptr);});
    e.getPluginManager().createBuiltInType<Plugin>();
}
Plugin::BusLayout Plugin::getBusses() const { BusLayout b; b.outputs.push_back(te::ChannelConfiguration::stereo()); return b; }
void Plugin::restore()
{
    if (auto xml=XmlDocument::parse(state.getProperty(stateKey).toString())) document=ValueTree::fromXml(*xml);
    else document=ValueTree("SoundFont");
    if (document.getProperty("path").toString().isNotEmpty()) request(document.createCopy(),false);
    else { ++serial; desired=document.createCopy(); publish(nullptr); catalog.clear(); ++changes; }
}
void Plugin::valueTreePropertyChanged(ValueTree& t,const Identifier& k)
{
    te::Plugin::valueTreePropertyChanged(t,k);
    if(t==state && k==stateKey && !writing) restore();
}
int Plugin::memoryPreference()
{
    const auto n=engine.getPropertyStorage().getPropertiesFile().getIntValue("studio.soundFontBudgetMiB",0);
    return n>=128 && n<=4096?n:0;
}
void Plugin::setMemoryPreference(int n)
{
    if(n==0 || (n>=128 && n<=4096))
        engine.getPropertyStorage().getPropertiesFile().setValue("studio.soundFontBudgetMiB",n);
}
void Plugin::retryFailedLoad()
{
    if(failedDoc.isValid())request(failedDoc.createCopy(),failedCommit);
}
void Plugin::request(ValueTree doc,bool commit)
{
    const auto id=++serial; requestedRate=rate.load(); desired=doc.createCopy();
    failedDoc={};const auto memoryMiB=memoryPreference();
    { std::lock_guard lock(mutex); queued=Request{doc,rate.load(),id,commit,memoryMiB}; }
    problem="Loading SoundFont..."; ++changes; wake.notify_one();
}
void Plugin::open(const File& f)
{
    auto d=desired.hasType("SoundFont")?desired.createCopy():ValueTree("SoundFont"); d.setProperty("path",f.getFullPathName(),nullptr);
    d.removeProperty("fingerprint",nullptr); d.removeProperty("bank",nullptr); d.removeProperty("program",nullptr);
    request(d,true);
}
void Plugin::openPreset(const File& file,int bank,int program,const String& fingerprint)
{
    auto d=desired.createCopy();d.setProperty("path",file.getFullPathName(),nullptr);d.setProperty("bank",bank,nullptr);d.setProperty("program",program,nullptr);d.setProperty("fingerprint",fingerprint,nullptr);request(d,true);
}
void Plugin::select(int bank,int program)
{
    auto d=desired.createCopy(); d.setProperty("bank",bank,nullptr); d.setProperty("program",program,nullptr); request(d,true);
}
void Plugin::configure(const Identifier& key,var v) { auto d=desired.createCopy();d.setProperty(key,v,nullptr);request(d,true); }
void Plugin::work()
{
    for(;;)
    {
        Request r;
        { std::unique_lock lock(mutex);wake.wait(lock,[&]{return quitting || queued.has_value();});if(quitting)return;r=*queued;queued.reset(); }
        Prepared p; p.doc=r.doc;p.serial=r.serial;p.commit=r.commit;
        try
        {
            if(!r.doc.hasType("SoundFont"))throw std::runtime_error("Unsupported SoundFont project state");
            setting(r.doc,"version",1,1,1,true);
            File f(r.doc.getProperty("path").toString());
            if(!f.existsAsFile()) throw std::runtime_error("SoundFont missing. Open the relocated bank to relink; no substitute was loaded.");
            if(!f.hasFileExtension("sf2;sf3") || f.getSize()>1024ll*1024*1024 || f.getSize()<12) throw std::runtime_error("Invalid or oversized SoundFont (1 GiB file limit).");
            auto input=f.createInputStream(); if(!input) throw std::runtime_error("Cannot read SoundFont");
            std::array<char,65536> bytes; uint64_t hash=14695981039346656037ull;
            for(int count;(count=input->read(bytes.data(),int(bytes.size())))>0;)
                for(int i=0;i<count;++i) {hash^=static_cast<unsigned char>(bytes[size_t(i)]);hash*=1099511628211ull;}
            auto fingerprint=String::toHexString(static_cast<int64>(hash));
            const auto expected=r.doc.getProperty("fingerprint").toString();
            if(!r.commit && expected.isEmpty())throw std::runtime_error("Saved SoundFont identity is missing. Open the bank explicitly to accept it.");
            if(expected.isNotEmpty() && expected!=fingerprint) throw std::runtime_error("SoundFont identity changed. Open the bank explicitly to accept it.");
            Options o; o.memoryBudgetMiB=r.memoryMiB;o.rate=r.rate;o.polyphony=int(setting(r.doc,"polyphony",128,1,1024,true));o.interpolation=int(setting(r.doc,"interpolation",4,0,7,true));
            o.attackOffset=float(setting(r.doc,"attackOffset",0,-12000,12000));o.releaseOffset=float(setting(r.doc,"releaseOffset",0,-12000,12000));o.filterOffset=float(setting(r.doc,"filterOffset",0,-12000,12000));
            o.gain=float(setting(r.doc,"gain",.2,0,2));o.bendRange=int(setting(r.doc,"bendRange",2,0,96,true));
            constexpr const char* mappings[]{"ccVolume","ccPan","ccExpression","ccModulation","ccReverb","ccChorus"};
            for(size_t i=0;i<o.controllerSources.size();++i)o.controllerSources[i]=int(setting(r.doc,mappings[i],o.controllerSources[i],0,119,true));
            o.reverb=effectSetting(r.doc,"reverb");o.chorus=effectSetting(r.doc,"chorus");
            p.engine=std::make_unique<Engine>(f.getFullPathName().toStdString(),o);
            p.availablePresets=p.engine->presets();
            const auto first=p.engine->presets().front();
            int bank=int(setting(r.doc,"bank",first.bank,0,65535,true)),program=int(setting(r.doc,"program",first.program,0,127,true));
            if(!p.engine->select(bank,program)) throw std::runtime_error("Requested preset is unavailable. Select an existing bank/program explicitly.");
            p.doc.setProperty("version",1,nullptr);p.doc.setProperty("fingerprint",fingerprint,nullptr);p.doc.setProperty("bank",bank,nullptr);p.doc.setProperty("program",program,nullptr);
            p.doc.setProperty("fileBytes",f.getSize(),nullptr);
            // Detect modifications during parsing/loading as well.
            input=f.createInputStream(); uint64_t after=14695981039346656037ull;
            if(!input) throw std::runtime_error("SoundFont changed while loading");
            for(int n;(n=input->read(bytes.data(),int(bytes.size())))>0;)for(int i=0;i<n;++i){after^=static_cast<unsigned char>(bytes[size_t(i)]);after*=1099511628211ull;}
            if(after!=hash) throw std::runtime_error("SoundFont changed while loading");
        }
        catch(const std::exception& e) {p.engine.reset();p.error=e.what();}
        {std::lock_guard lock(mutex);completed=std::move(p);}
        ready.notify_all();
    }
}
void Plugin::publish(std::unique_ptr<Engine> e)
{
    if(e){activeBank.store(e->selectedBank());activeProgram.store(e->selectedProgram());}
    else {activeBank.store(-1);activeProgram.store(-1);voices.store(0);meter.store(0); }
    published.store(e.get()); if(current)retired.push_back(std::move(current));current=std::move(e);
}
void Plugin::timerCallback()
{
    if (requestedRate!=rate.load() && desired.getProperty("path").toString().isNotEmpty()) request(desired.createCopy(),problem=="Loading SoundFont...");
    std::optional<Prepared> p;
    {std::lock_guard lock(mutex);p=std::move(completed);completed.reset();}
    if(p && p->serial==serial)
    {
        problem=p->error;
        if(!p->engine){failedDoc=p->doc.createCopy();failedCommit=p->commit;}
        const auto lastAutoName=document.getProperty("autoTrackName").toString();
        if(p->engine)
        {
            document=p->doc;catalog=p->engine->presets();publish(std::move(p->engine));
            if(p->commit)
            {
                const ScopedValueSetter<bool> guard(writing,true);
                if(auto* u=getUndoManager())u->beginNewTransaction("Load Studio SoundFont");
                if(auto* track=getOwnerTrack();track && !getOwnerClip())
                {
                    const auto old=track->getName();
                    if(old=="Studio SoundFont" || (lastAutoName.isNotEmpty() && old==lastAutoName))
                        for(const auto& preset:catalog)
                            if(preset.bank==int(document.getProperty("bank")) && preset.program==int(document.getProperty("program")))
                            {
                                const auto name=String(preset.name).trim();
                                if(name.isNotEmpty()){track->setName(name);document.setProperty("autoTrackName",name,nullptr);}
                                break;
                            }
                }
                state.setProperty(stateKey,document.createXml()->toString(),getUndoManager());
            }
            rememberBank(document,catalog,engine.getPropertyStorage().getPropertiesFile());
        }
        else if(!p->commit) {publish(nullptr);catalog=std::move(p->availablePresets);}
        desired=document.createCopy();
        ++changes;
    }
    if(displayBank!=activeBank.load() || displayProgram!=activeProgram.load()){displayBank=activeBank.load();displayProgram=activeProgram.load();++changes;}
    const auto* reading=borrowed.load();
    std::erase_if(retired,[&](const auto& e){return e.get()!=reading;});
}
Result Plugin::prepareForRender(double sampleRate)
{
    // Called by export preparation, never from applyToBuffer.
    if(document.getProperty("path").toString().isEmpty()) return Result::fail("No SoundFont loaded");
    rate.store(sampleRate);request(document.createCopy(),false);
    return waitForLoad();
}
Result Plugin::waitForLoad()
{
    if(problem!="Loading SoundFont...") return current && problem.isEmpty()?Result::ok():Result::fail(problem);
    {
        std::unique_lock lock(mutex);
        if(!ready.wait_for(lock,std::chrono::seconds(30),[&]{return completed && completed->serial==serial;}))
            return Result::fail("Timed out preparing SoundFont");
    }
    timerCallback();
    return current && problem.isEmpty()?Result::ok():Result::fail(problem);
}
void Plugin::initialise(const te::PluginInitialisationInfo& info)
{
    // Graph preparation does not parse banks. The message timer schedules rate rebuilds.
    rate.store(info.sampleRate); reset();
}
void Plugin::preview(int key,int velocity)
{
    if(key<0 || key>127 || velocity<0 || velocity>127)return;
    auto i=sent.load(std::memory_order_relaxed);
    if(i-received.load(std::memory_order_acquire)>=queue.size()){overflow.store(true);return;}
    queue[i%queue.size()]=(key<<8)|velocity;sent.store(i+1,std::memory_order_release);
}
void Plugin::applyToBuffer(const te::PluginRenderContext& c)
{
    if(!c.destBuffer || c.destBuffer->getNumChannels()<1 || c.bufferNumSamples<=0)return;
    auto* e=published.load();borrowed.store(e);
    if(!e || e!=published.load() || e->options.rate!=rate.load()){borrowed.store(nullptr);return;}
    const bool stopped=wasPlaying && !c.isPlaying;wasPlaying=c.isPlaying;
    if(resetPending.exchange(false) || overflow.exchange(false) || stopped || (c.bufferForMidiMessages && c.bufferForMidiMessages->isAllNotesOff))e->panic();
    constexpr int cc[] {7,10,11,1,91,93};
    for(size_t i=0;i<controls.size();++i)
    {
        float v=controls[i]->getCurrentValue();
        if(renderedToken!=e->instanceToken() || v!=lastControls[i]){e->controller(unsigned(cc[i]),unsigned(jlimit(0,127,roundToInt(v))));lastControls[i]=v;}
    }
    renderedToken=e->instanceToken();
    auto pending=sent.load(std::memory_order_acquire);
    for(auto i=received.load();i!=pending;++i)if(!c.isRendering && !stopped){int v=queue[i%queue.size()];e->midi((v&127)?0x90:0x80,unsigned(v>>8),unsigned(v&127));}
    received.store(pending,std::memory_order_release);
    int offset=0;float peakValue=0;
    auto render=[&](int end)
    {
        while(offset<end)
        {
            int n=jmin(512,end-offset);e->render(left.data(),right.data(),n);
            for(int i=0;i<n;++i){peakValue=jmax(peakValue,std::abs(left[size_t(i)]),std::abs(right[size_t(i)]));}
            c.destBuffer->addFrom(0,c.bufferStartSample+offset,left.data(),n);
            if(c.destBuffer->getNumChannels()>1)c.destBuffer->addFrom(1,c.bufferStartSample+offset,right.data(),n);
            offset+=n;
        }
    };
    if(c.bufferForMidiMessages)
    {
        int count=0;
        for(const auto& m:*c.bufferForMidiMessages)
        {
            if(++count>4096){e->panic();break;}
            if(m.getRawDataSize()<2 || m.getRawDataSize()>3 || !std::isfinite(m.getTimeStamp()+c.midiBufferOffset))continue;
            render(jmax(offset,int(jlimit(0.0,double(c.bufferNumSamples),(m.getTimeStamp()+c.midiBufferOffset)*rate.load()+.5))));
            const auto* b=m.getRawData();e->midi(b[0],b[1],m.getRawDataSize()==3?b[2]:0);
        }
    }
    render(c.bufferNumSamples);meter.store(peakValue);voices.store(e->voices());activeBank.store(e->selectedBank());activeProgram.store(e->selectedProgram());borrowed.store(nullptr);
}
InstrumentDiagnosticSnapshot Plugin::resourceSnapshot() const
{
    InstrumentDiagnosticSnapshot r;r.activeVoices=unsigned(voiceCount());
    if(current){r.attribution=ResourceAttribution::estimated;r.memoryBytes=current->estimatedMemoryBytes();r.sampleBytes=current->estimatedSampleBytes();}
    r.detail="Conservative resident budget estimate, not measured RAM: bank file + decoded Vorbis + 32 KiB/voice + 1 MiB engine. Shared PCM can be counted in several instances. No disk streaming.";
    return r;
}
}
