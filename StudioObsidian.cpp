// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioObsidian.h"
#include "AlchemyA1.h"
#include <ObsidianData.h>
namespace studio::obsidian {
using namespace juce;
namespace te=tracktion;
namespace {
constexpr int maximumDocumentBytes=maxAudioDocumentBytes;
const Identifier stateKey("studioObsidianState");
var object(){return var(new DynamicObject());}
void set(const var& o,const Identifier& k,var v){o.getDynamicObject()->setProperty(k,std::move(v));}
bool integer(const var& v,int a,int b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b && double(v)==int(v);}
bool number(const var& v,float a,float b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b;}
bool validEnvelope(const var& r){return r["format"].toString()=="studio.obsidian.preset" && integer(r["version"],1,1) && r["preset"]["id"].toString().isNotEmpty() && r["preset"]["name"].toString().isNotEmpty() && r["preset"]["name"].toString().length()<=80;}
// Standalone v2 preset snapshots store performance *base* values, never the
// timeline automation curves. An absent snapshot is valid for legacy recipes.
bool readPerformance(const var& root,std::array<float,6>& values){
    const auto snapshot=root["performance"];
    if(snapshot.isVoid())return true;
    if(int(root["preset"]["patch"]["version"])<2||!snapshot.isArray()||snapshot.size()!=6)return false;
    for(int i=0;i<6;++i){if(!number(snapshot[i],i==0?-1.0f:0.0f,1.0f))return false;values[i]=float(snapshot[i]);}
    return true;
}
bool readBlend(const var& root,std::array<float,3>& values){
    values=blendDefaults;const auto b=root["blend"];
    if(b.isVoid())return true;
    if(!b.isArray()||b.size()!=3)return false;
    for(int i=0;i<3;++i){if(!number(b[i],0,1))return false;values[i]=float(b[i]);}return true;
}
// Scene values are continuous performance parameters only; no topology,
 // embedded recordings or discrete oscillator modes are duplicated.
bool readScenes(const var& root){
    const auto scenes=root["scenes"];
    if(scenes.isVoid())return true;
    if(!scenes.isArray()||scenes.size()!=Plugin::sceneCount)return false;
    for(int i=0;i<Plugin::sceneCount;++i){
        const auto scene=scenes[i];if(scene.isVoid())continue;
        if(!scene.isArray()||scene.size()!=Plugin::sceneParameterCount)return false;
        for(int j=0;j<Plugin::sceneParameterCount;++j)
            if(!number(scene[j],j==0?-1.f:0.f,1.f))return false;
    }
    return true;
}
var newPreset(String name,var patch){auto r=factoryPreset(0);set(r["preset"],"name",name);set(r["preset"],"patch",patch);return r;}
}
namespace {
const var& factoryBank(){static const auto all=JSON::parse(String::fromUTF8(ObsidianData::ObsidianFactory_json,ObsidianData::ObsidianFactory_jsonSize));return all;}
}
int factoryPresetCount(){return factoryBank().size();}
int factoryPresetIndex(const String& id){const auto& bank=factoryBank();for(int i=0;i<bank.size();++i)if(bank[i]["factoryID"].toString()==id)return i;return -1;}
var factoryPreset(int i){return i>=0&&i<factoryPresetCount()?factoryBank()[i].clone():var{};}
Result parsePatch(const var& raw,Plan& plan,String& warning){
    warning.clear();
    if(!integer(raw["version"],1,3)||!raw["nodes"].isArray()||raw["nodes"].size()>maxNodes) return Result::fail("Invalid Obsidian graph schema");
    Definition d;d.version=int(raw["version"]);
    if(d.version>=2){
        const auto e=raw["evolution"];
        if(!e.isObject()||!e["enabled"].isBool()||!e["sync"].isBool()||!number(e["seconds"],8,120)||
            !number(e["beats"],4,256)||!number(e["depth"],0,1)||!number(e["phase"],0,1))
            return Result::fail("Invalid Evolution settings");
        d.evolution={bool(e["enabled"]),bool(e["sync"]),float(e["seconds"]),float(e["beats"]),float(e["depth"]),float(e["phase"])};
    }else if(!raw["evolution"].isVoid())return Result::fail("Evolution requires graph version 2");
    int remainingAudio=maxEmbeddedFrames;
    for(const auto& v:*raw["nodes"].getArray()) {
        Node n;
        if(!integer(v["id"],1,1000000)||!v["enabled"].isBool()||!number(v["gain"],0,1)||!number(v["pan"],-1,1)
            || !number(v["cutoff"],20,20000)||!v["inputs"].isArray()||v["inputs"].size()>maxNodes) return Result::fail("Invalid node properties");
        for(const auto* key:{"motionGain","motionOctaves"})if(!v[key].isVoid()&&!number(v[key],-4,4))return Result::fail("Invalid Motion mapping");
        n.motionGain=v["motionGain"].isVoid()?0:float(v["motionGain"]);n.motionOctaves=v["motionOctaves"].isVoid()?0:float(v["motionOctaves"]);
        n.id=int(v["id"]);n.gain=float(v["gain"]);n.pan=float(v["pan"]);n.enabled=bool(v["enabled"]);n.cutoff=float(v["cutoff"]);
        const auto f=v["field"];
        if(!f.isVoid()){
            const StringArray shapes{"legacy","morph","drift","breath","pulse","arc","orbit"};
            const int shape=shapes.indexOf(f["shape"].toString());
            if(d.version<2||!f.isObject()||shape<1||!number(f["speed"],.125f,16)||!number(f["phase"],-1,1)||!number(f["tone"],-4,4))
                return Result::fail("Invalid module Evolution field");
            for(const auto* key:{"gain","pan","texture","tension","intensity"})if(!number(f[key],-1,1))return Result::fail("Invalid module Evolution depth");
            n.field={static_cast<FieldShape>(shape),float(f["speed"]),float(f["phase"]),float(f["gain"]),float(f["pan"]),float(f["tone"]),float(f["texture"]),float(f["tension"]),float(f["intensity"])};
        }
        StringArray kinds{"source","filter","mixer","output"};int kind=kinds.indexOf(v["type"].toString());
        if(kind<0)return Result::fail("Unknown module type");n.kind=static_cast<Kind>(kind);
        const auto readStage=[&](const var& stage,FilterStage& f){
            if(!stage.isObject()||!integer(stage["model"],1,13)||!number(stage["cutoff"],20,20000)
                ||!number(stage["resonance"],0,1)||!number(stage["drive"],0,1)||!number(stage["wet"],0,1))return false;
            f={static_cast<FilterModel>(int(stage["model"])),float(stage["cutoff"]),float(stage["resonance"]),float(stage["drive"]),float(stage["wet"])};
            if(!stage["stages"].isVoid()){if(!integer(stage["stages"],1,5))return false;f.stages=int(stage["stages"]);}
            if(!stage["character"].isVoid()){if(!integer(stage["character"],0,5))return false;f.character=int(stage["character"]);}
            if(!stage["onePole"].isVoid()){if(!stage["onePole"].isBool())return false;f.onePole=bool(stage["onePole"]);}
            return true;
        };
        if(!v["filterStage"].isVoid()){
            if(n.kind!=Kind::filter||!readStage(v["filterStage"],n.filter))return Result::fail("Invalid native filter");
        }
        if(!v["secondFilter"].isVoid()){
            if(n.filter.model==FilterModel::legacy||!readStage(v["secondFilter"],n.secondFilter)||!number(v["serialMix"],0,1))return Result::fail("Invalid second filter");
            n.dualFilter=true;n.serialMix=float(v["serialMix"]);
        }else if(!v["serialMix"].isVoid())return Result::fail("Routing requires second filter");
        for(const auto& id:*v["inputs"].getArray()){if(!integer(id,1,1000000))return Result::fail("Invalid edge");n.inputs.push_back(int(id));}
        if(n.kind==Kind::source){
            // Standalone Obsidian documents never resolve arbitrary external paths.
            if(v["source"]["layers"].size()!=1 || v["source"]["layers"][0]["granularPatch"]["importedAudioPath"].toString().isNotEmpty())return Result::fail("Obsidian requires one native layer and self-contained audio");
            if(auto r=synth::makePlan(v["source"],{},n.source,warning);r.failed())return r;
            if(warning.isNotEmpty())return Result::fail(warning);
            const auto asset=v["embeddedAudio"];
            if(!asset.isVoid()){
                if(d.version!=3||n.source.layers[0].family!=synth::Family::granular)return Result::fail("Embedded audio requires a Z2.2 granular source");
                if(auto r=decodeEmbeddedAudio(asset,remainingAudio,n.source.layers[0].pcm);r.failed())return r;
            }
        }else if(!v["embeddedAudio"].isVoid())return Result::fail("Embedded audio requires a source module");
        d.nodes.push_back(std::move(n));
    }
    std::string error;if(!compile(d,plan,error))return Result::fail(error);return Result::ok();
}
Plugin::Plugin (const te::PluginCreationInfo& info) : te::Plugin (info)
{
    outputTrim = addParam ("obsidianTrim", "Obsidian Trim", { -24.0f, 12.0f, .1f });
    trimValue.referTo (state, Identifier ("obsidianTrimBase"), getUndoManager(), 0.0f);
    outputTrim->attachToCurrentValue (trimValue);
    macroOffset = addParam ("obsidianMacroOffset", "Obsidian Motion Offset", { -1.0f, 1.0f, .01f });
    macroValue.referTo (state, Identifier ("obsidianMacroBase"), getUndoManager(), 0.0f);
    macroOffset->attachToCurrentValue (macroValue);
    for(int i=0;i<5;++i){
        evolutionParameters[i]=addParam(evolutionParameterIDs[i],String("Obsidian ")+evolutionParameterNames[i],{0.0f,1.0f,.01f});
        evolutionValues[i].referTo(state,Identifier(String(evolutionParameterIDs[i])+"Base"),getUndoManager(),evolutionDefaults[i]);
        evolutionParameters[i]->attachToCurrentValue(evolutionValues[i]);
    }
    for(int i=0;i<3;++i){
        blendParameters[i]=addParam(blendParameterIDs[i],StringArray{"Blend X","Blend Y","Blend amount"}[i],{0.f,1.f,.001f});
        blendValues[i].referTo(state,Identifier(String(blendParameterIDs[i])+"Base"),getUndoManager(),blendDefaults[i]);
        blendParameters[i]->attachToCurrentValue(blendValues[i]);
    }
    clearPerformance();
    restore();
    startTimerHz (20);
}
Plugin::~Plugin()
{
    stopTimer();
    windowState->hideWindowForShutdown();
    notifyListenersOfDeletion();
    outputTrim->detachFromCurrentValue();
    macroOffset->detachFromCurrentValue();
    for(auto& p:evolutionParameters)p->detachFromCurrentValue();
    for(auto& p:blendParameters)p->detachFromCurrentValue();
}
void registerPlugin (te::Engine& engine) { engine.getPluginManager().createBuiltInType<Plugin>(); }
const var& Plugin::getPatch() const { return document.getDynamicObject()->getProperty ("preset").getDynamicObject()->getProperty ("patch"); }
String Plugin::presetName() const { return document["preset"]["name"].toString(); }
String Plugin::factoryID() const { return document["factoryID"].toString(); }
bool Plugin::dirty() const { return static_cast<bool> (document["dirty"]); }
bool Plugin::isUserPreset() const { return static_cast<bool> (document["userPreset"]); }
bool Plugin::hasScene(int index) const {
    return index>=0&&index<sceneCount&&document["scenes"].isArray()&&document["scenes"][index].isArray();
}
Result Plugin::captureScene(int index){
    if(index<0||index>=sceneCount||!validEnvelope(document))return Result::fail("Invalid scene");
    auto next=document.clone();juce::Array<juce::var> scenes;
    for(int i=0;i<sceneCount;++i)scenes.add(hasScene(i)?document["scenes"][i]:var());
    juce::Array<juce::var> values;values.add(var(double(macroValue.get())));
    for(const auto& v:evolutionValues)values.add(var(double(v.get())));
    for(const auto& v:blendValues)values.add(var(double(v.get())));
    scenes.set(index,var(values));set(next,"scenes",var(scenes));set(next,"dirty",true);
    return commit(std::move(next),false,projectDirectory());
}
Result Plugin::clearScene(int index){
    if(!hasScene(index))return Result::ok();
    auto next=document.clone();next["scenes"].getArray()->set(index,var());
    set(next,"dirty",true);return commit(std::move(next),false,projectDirectory());
}
bool Plugin::morphScenes(float x,float y){
    if(!std::isfinite(x)||!std::isfinite(y))return false;
    x=jlimit(0.f,1.f,x);y=jlimit(0.f,1.f,y);
    std::array<double,sceneParameterCount> values{};double total=0;
    for(int i=0;i<sceneCount;++i){
        if(!hasScene(i))continue;
        const double dx=x-double(i%4)/3.0,dy=y-double(i/4);
        const double distance=dx*dx+dy*dy;
        const auto scene=document["scenes"][i];
        if(distance<1e-10){for(int j=0;j<sceneParameterCount;++j)values[j]=double(scene[j]);total=1;break;}
        const double weight=1.0/distance;total+=weight;
        for(int j=0;j<sceneParameterCount;++j)values[j]+=weight*double(scene[j]);
    }
    if(total<=0)return false;
    const auto value=[&](int j){return jlimit(j==0?-1.f:0.f,1.f,float(values[j]/total));};
    macroOffset->setParameter(value(0),sendNotification);
    for(int i=0;i<5;++i)evolutionParameters[i]->setParameter(value(i+1),sendNotification);
    for(int i=0;i<3;++i)blendParameters[i]->setParameter(value(i+6),sendNotification);
    return true;
}
Plugin::BusLayout Plugin::getBusses() const
{
    BusLayout result;
    result.outputs.push_back (te::ChannelConfiguration::stereo());
    return result;
}
File Plugin::projectDirectory() const
{
    if (edit.editFileRetriever)
        if (const auto file = edit.editFileRetriever(); file != File()) return file.getParentDirectory();
    return {};
}
Result Plugin::build (const var& root, bool rebuild, const File& base, std::unique_ptr<Bank>& next, String& warning)
{
    if (! validEnvelope (root)) return Result::fail ("Unsupported Studio Obsidian preset.");
    std::array<float,6> performance{};if(!readPerformance(root,performance))return Result::fail("Invalid performance macro snapshot");
    std::array<float,3> blend{};if(!readBlend(root,blend))return Result::fail("Invalid source blend snapshot");
    if(!readScenes(root))return Result::fail("Invalid performance scenes");
    next = std::make_unique<Bank>();
    if (auto parsed = parsePatch(root["preset"]["patch"], next->plan, warning); parsed.failed()) return parsed;
    next->rate = rate.load();
    auto signature=[](var patch){patch=patch.clone();patch.getDynamicObject()->removeProperty("evolution");for(auto& n:*patch["nodes"].getArray())for(const auto* k:{"gain","pan","enabled","cutoff","motionGain","motionOctaves"})n.getDynamicObject()->removeProperty(k);return JSON::toString(patch,true);};
    const bool same = !rebuild && current && current->rate == next->rate
        && signature(root["preset"]["patch"]) == signature(getPatch());
    next->engine = same ? current->engine : std::make_shared<Runtime>(next->plan, next->rate);
    next->serial=same?current->serial:++nextSerial;
    if(same)next->fade=current->fade;
    else if(current&&current->rate==next->rate){next->fade=std::make_shared<Fade>();next->fade->engine=current->engine;next->fade->plan=current->plan;}
    if (!next->engine->valid()) return Result::fail("Obsidian source preparation failed");
    ignoreUnused(base);
    return Result::ok();
}
void Plugin::publish (std::unique_ptr<Bank> bank)
{
    published.store (bank.get());
    if(current) retired.push_back(std::move(current));
    current = std::move(bank);
    const auto* reading=borrowed.load();
    std::erase_if(retired,[&](const auto& old){return old.get()!=reading;});
}
void Plugin::timerCallback() {
    const std::lock_guard lock(publicationMutex);
    const auto* reading=borrowed.load();
    std::erase_if(retired,[&](const auto& old){return old.get()!=reading;});
}
void Plugin::restore()
{
    const std::lock_guard lock (publicationMutex);
    const auto content = state.getProperty (stateKey).toString();
    var root;
    if (content.isEmpty())
    {
        root = factoryPreset(0);
    }
    else if (content.getNumBytesAsUTF8() <= maximumDocumentBytes)
        root = JSON::parse (content);
    std::unique_ptr<Bank> next;
    const auto result = build (root, true, projectDirectory(), next, problem);
    document = result.wasOk() ? root : newPreset ("Unavailable Preset", object());
    if (result.wasOk()) publish (std::move (next));
    else
    {
        problem = result.getErrorMessage();
        publish (nullptr);
    }
    ++revision;
}
void Plugin::valueTreePropertyChanged (ValueTree& tree, const Identifier& key)
{
    te::Plugin::valueTreePropertyChanged (tree, key);
    if (tree == state && key == stateKey && ! writing) restore();
}
Result Plugin::commit (var nextDoc, bool rebuild, const File& base)
{
    const std::lock_guard lock (publicationMutex);
    const auto json = JSON::toString (nextDoc, true);
    if (json.getNumBytesAsUTF8() > maximumDocumentBytes) return Result::fail ("Obsidian state is too large.");
    std::unique_ptr<Bank> next;
    String warning;
    if (const auto result = build (nextDoc, rebuild, base, next, warning); result.failed()) return result;
    const ScopedValueSetter<bool> scope (writing, true);
    if (auto* undo = getUndoManager()) undo->beginNewTransaction ("Edit Studio Obsidian");
    state.setProperty (stateKey, json, getUndoManager());
    document = std::move (nextDoc);
    problem = warning;
    ++revision;
    publish (std::move (next));
    return Result::ok();
}
Result Plugin::selectFactory(int index) { if(index<0||index>=factoryPresetCount())return Result::fail("Unknown Obsidian factory sound");auto r=commit(factoryPreset(index),true,projectDirectory());if(r.wasOk())for(int i=0;i<3;++i)blendParameters[i]->setParameter(blendDefaults[i],sendNotification);return r; }
Result Plugin::importAudio(const File& file,const AudioImportOptions& options){
    var prepared;
    if(auto r=makeAudioPreset(file,options,prepared);r.failed())return r;
    auto r=commit(std::move(prepared),true,projectDirectory());if(r.wasOk())for(int i=0;i<3;++i)blendParameters[i]->setParameter(blendDefaults[i],sendNotification);return r;
}
Result Plugin::editPatch (var changed, bool rebuild)
{
    auto copy = document.clone();
    set (copy["preset"], "patch", std::move (changed));
    set (copy, "dirty", true);
    return commit (std::move (copy), rebuild, projectDirectory());
}
Result Plugin::prepareAlchemy(const File& file,var& prepared,String& report) const {
    if(!file.existsAsFile()||file.getSize()>2*1024*1024)return Result::fail("Cannot read Alchemy preset.");
    return alchemyA1::translate(file.loadFileAsString(),file.getFileNameWithoutExtension(),prepared,report);
}
Result Plugin::importAlchemy(var prepared){
    if(!prepared["alchemyReport"].isString()||!validEnvelope(prepared))return Result::fail("No reviewed Alchemy preset.");
    auto r=commit(std::move(prepared),true,projectDirectory());
    if(r.wasOk()){
        for(int i=0;i<3;++i)blendParameters[i]->setParameter(blendDefaults[i],sendNotification);
        macroOffset->setParameter(0,sendNotification);outputTrim->setParameter(0,sendNotification);
    }
    return r;
}
Result Plugin::loadPreset (const File& file)
{
    if (! file.existsAsFile() || file.getSize() > maximumDocumentBytes) return Result::fail ("Cannot read this Obsidian preset.");
    auto root = JSON::parse (file.loadFileAsString());
    if (! validEnvelope (root)) return Result::fail ("Unsupported Studio Obsidian preset.");
    std::array<float,6> performance{};if(!readPerformance(root,performance))return Result::fail("Invalid performance macro snapshot");
    const bool hasSnapshot=!root["performance"].isVoid();
    std::array<float,3> blend{};if(!readBlend(root,blend))return Result::fail("Invalid source blend snapshot");
    set (root, "dirty", false);
    set (root, "userPreset", true);
    const auto result=commit (std::move (root), true, projectDirectory());
    if(result.wasOk()&&hasSnapshot){
        macroOffset->setParameter(performance[0],sendNotification);
        for(int i=0;i<5;++i)evolutionParameters[i]->setParameter(performance[i+1],sendNotification);
    }
    if(result.wasOk())for(int i=0;i<3;++i)blendParameters[i]->setParameter(blend[i],sendNotification);
    return result;
}
Result Plugin::savePreset (const File& file)
{
    auto next = document.clone();
    if (! validEnvelope (next)) return Result::fail ("No valid Obsidian patch to save.");
    if(!readScenes(next))return Result::fail("Invalid performance scenes");
    Plan validated; String validationWarning;
    if(auto result=parsePatch(next["preset"]["patch"],validated,validationWarning);result.failed())return result;
    const auto name = file.getFileNameWithoutExtension().trim().substring (0, 80);
    if (name.isEmpty()) return Result::fail ("Enter a name for the Obsidian preset.");
    const auto identity = next["preset"];
    if (! file.existsAsFile())
    {
        set (identity, "id", Uuid().toDashedString());
        set (identity, "createdAt", static_cast<double> (Time::currentTimeMillis()) / 1000 - 978307200.0);
    }
    set (identity, "name", name);
    if(validated.definition.version>=2){
        juce::Array<juce::var> performance;performance.add(var(double(macroValue.get())));
        for(const auto& v:evolutionValues)performance.add(var(double(v.get())));
        set(next,"performance",var(performance));
    }
    juce::Array<juce::var> blend;for(const auto& value:blendValues)blend.add(var(double(value.get())));set(next,"blend",var(blend));
    set (next, "dirty", false);
    set (next, "userPreset", true);
    TemporaryFile temp (file);
    if (! temp.getFile().replaceWithText (JSON::toString (next)) || ! temp.overwriteTargetFileWithTemporary())
        return Result::fail ("Could not save the Obsidian preset.");
    return commit (std::move (next), false, projectDirectory());
}
void Plugin::initialise (const te::PluginInitialisationInfo& info)
{
    const std::lock_guard lock (publicationMutex);
    rate.store (info.sampleRate);
    if (current && current->rate != info.sampleRate)
    {
        auto next = std::make_unique<Bank>();
        next->plan=current->plan;next->serial=++nextSerial;
        next->rate = info.sampleRate;
        next->engine = std::make_shared<Runtime> (next->plan, next->rate);
        if (next->engine->valid()) publish (std::move (next));
    }
    reset();
}
void Plugin::deinitialise() { reset(); }
void Plugin::reset() { resetPending.store (true); }
void Plugin::preview (int note, int velocity)
{
    if (!isPositiveAndBelow(note,128) || velocity<0 || velocity>127) return;
    const auto index = sent.load (std::memory_order_relaxed);
    if (index - received.load (std::memory_order_acquire) >= previewQueue.size()) { overflow.store (true); return; }
    previewQueue[index % previewQueue.size()] = (note << 8) | velocity;
    sent.store (index + 1, std::memory_order_release);
}
bool Plugin::noteActive (int note) const noexcept
{
    if (!isPositiveAndBelow(note,128)) return false;
    return (noteBits[note / 64].load (std::memory_order_relaxed) & (std::uint64_t { 1 } << (note % 64))) != 0;
}

bool Plugin::readScope(std::array<float,scopeSize>& left,std::array<float,scopeSize>& right,unsigned& version) const noexcept {
    const auto before=scopeVersion.load(std::memory_order_seq_cst);if(before==0||(before&1u)||before==version)return false;
    std::array<float,scopeSize> a{},b{};for(int i=0;i<scopeSize;++i){a[i]=scopePublished[0][i].load(std::memory_order_seq_cst);b[i]=scopePublished[1][i].load(std::memory_order_seq_cst);}
    if(scopeVersion.load(std::memory_order_seq_cst)!=before)return false;
    left=a;right=b;version=before;return true;
}
void Plugin::applyToBuffer (const te::PluginRenderContext& context)
{
    if (context.destBuffer == nullptr || context.destBuffer->getNumChannels() < 1 || context.bufferNumSamples <= 0) return;
    const auto* bank = published.load();
    borrowed.store (bank);
    if (! bank || bank != published.load() || bank->rate != rate.load())
    {
        borrowed.store (nullptr);
        return;
    }
    auto& engine = *bank->engine;
    const auto* midi = context.bufferForMidiMessages;
    const bool stopped = wasPlaying && ! context.isPlaying;
    const bool timed=context.isPlaying||context.isRendering;
    const auto position=context.editTime.getStart().inSeconds();
    const bool discontinuity=timed&&std::isfinite(expectedPosition)&&std::abs(position-expectedPosition)>1.5/bank->rate;
    expectedPosition=timed?position+context.bufferNumSamples/bank->rate:std::numeric_limits<double>::quiet_NaN();
    const bool previewOverflowed = overflow.exchange (false);
    if (resetPending.exchange (false) || previewOverflowed || (midi && midi->isAllNotesOff) || stopped || discontinuity)
    {
        engine.clear();
        if(bank->fade){bank->fade->engine->clear();bank->fade->position=int(bank->rate*.005);}
        clearPerformance();
        for (auto& bits : noteBits) bits.store (0, std::memory_order_relaxed);
    }
    if(audioSerial!=bank->serial){replayPerformance(engine,bank->plan);audioSerial=bank->serial;}
    wasPlaying = context.isPlaying;
    const int channel = 0;
    const auto pending = sent.load (std::memory_order_acquire);
    if (! context.isRendering && ! stopped && ! previewOverflowed)
        for (auto index = received.load (std::memory_order_relaxed); index != pending; ++index)
        {
            const auto value = previewQueue[index % previewQueue.size()];
            const int note = value >> 8;
            const int velocity = value & 127;
            rememberMidi((velocity?0x90:0x80)|channel,note,velocity);
            engine.midi ((velocity ? 0x90 : 0x80) | channel, note, velocity);
            auto& bits = noteBits[note / 64];
            const auto mask = std::uint64_t { 1 } << (note % 64);
            if (velocity) bits.fetch_or (mask, std::memory_order_relaxed);
            else bits.fetch_and (~mask, std::memory_order_relaxed);
        }
    received.store (pending, std::memory_order_release);
    const auto start = context.bufferStartSample;
    auto* l = context.destBuffer->getWritePointer (0, start);
    auto* r = context.destBuffer->getNumChannels() >= 2 ? context.destBuffer->getWritePointer (1, start) : nullptr;
    const float trim = Decibels::decibelsToGain (outputTrim->getCurrentValue());
    const float macro = macroOffset->getCurrentValue();
    EvolutionControls evolution{evolutionParameters[0]->getCurrentValue(),evolutionParameters[1]->getCurrentValue(),
        evolutionParameters[2]->getCurrentValue(),evolutionParameters[3]->getCurrentValue(),evolutionParameters[4]->getCurrentValue()};
    evolution.blendX=blendParameters[0]->getCurrentValue();evolution.blendY=blendParameters[1]->getCurrentValue();evolution.blendAmount=blendParameters[2]->getCurrentValue();
    // The internal tempo map is safe to query in a Tracktion audio callback.
    // Interpolate across this short host block, including tempo ramps.
    if(timed&&(bank->plan.definition.evolution.sync||(bank->fade&&bank->fade->plan.definition.evolution.sync))){
        const auto& map=edit.tempoSequence.getInternalSequence();
        auto startBeat=te::toBeats(context.editTime.getStart(),map).inBeats();
        auto endBeat=te::toBeats(te::TimePosition::fromSeconds(position+context.bufferNumSamples/bank->rate),map).inBeats();
        evolution.beatStart=startBeat;evolution.beatStep=(endBeat-startBeat)/context.bufferNumSamples;
    }
    int offset = 0;
    const auto render = [&] (int end)
    {
        if (end <= offset) return;
        int pos=offset;
        while(pos<end){
            const int n=jmin(quantum,end-pos);float nl[quantum]{},nr[quantum]{},ol[quantum]{},orr[quantum]{};
            auto spanEvolution=evolution;spanEvolution.beatStart+=pos*spanEvolution.beatStep;
            engine.render(nl,nr,n,trim,macro,&bank->plan,spanEvolution);
            auto* fade=bank->fade.get();const int length=jmax(1,int(bank->rate*.005));
            if(fade&&fade->position<length)fade->engine->render(ol,orr,n,trim,macro,&fade->plan,spanEvolution);
            for(int i=0;i<n;++i){const float mix=fade?jmin(1.0f,float(fade->position)/length):1;if(fade&&fade->position<length)++fade->position;
                const float a=nl[i]*mix+ol[i]*(1-mix),b=nr[i]*mix+orr[i]*(1-mix);
                l[pos+i]+=r?a:.5f*(a+b);if(r)r[pos+i]+=b;
                if(!context.isRendering && (++scopeDecimation==4)){
                    scopeDecimation=0;scopeCapture[0][scopeCursor]=a;scopeCapture[1][scopeCursor]=b;
                    if(++scopeCursor==scopeSize){scopeCursor=0;scopeVersion.fetch_add(1,std::memory_order_seq_cst);
                        for(int k=0;k<scopeSize;++k)for(int c=0;c<2;++c)scopePublished[c][k].store(scopeCapture[c][k],std::memory_order_seq_cst);
                        scopeVersion.fetch_add(1,std::memory_order_seq_cst);}
                }
            }
            pos+=n;
        }
        offset = end;
    };
    if (midi)
    {
        int events = 0;
        for (const auto& message : *midi)
        {
            if (++events > 4096) { engine.clear(); break; }
            const auto count = message.getRawDataSize();
            const auto time = message.getTimeStamp();
            if (count < 2 || count > 3 || ! std::isfinite (time)) continue;
            const auto* data = message.getRawData();
            if (data[0] < 0x80 || data[0] >= 0xf0) continue;
            const auto sample = static_cast<int> (jlimit (0.0, static_cast<double> (context.bufferNumSamples), time * bank->rate + .5));
            render (sample);
            rememberMidi(data[0],data[1]&127,count==3?data[2]&127:0);
            engine.midi (data[0], data[1] & 127, count == 3 ? data[2] & 127 : 0);
        }
    }
    render (context.bufferNumSamples);
    const unsigned active=engine.activeVoices()+(bank->fade&&bank->fade->position<int(bank->rate*.005)?bank->fade->engine->activeVoices():0);
    reportedSources.store(engine.activeSources(),std::memory_order_relaxed);
    reportedVoices.store(active,std::memory_order_relaxed);if(active>peakVoices.load(std::memory_order_relaxed))peakVoices.store(active,std::memory_order_relaxed);
    borrowed.store (nullptr);
}
void Plugin::clearPerformance() noexcept {
    down={};held={};ages={};noteSequence=0;for(auto& c:cc)c.fill(-1);bends.fill(-1);pressures.fill(-1);
}
void Plugin::rememberMidi(int status,int a,int b) noexcept {
    const int c=status&15,type=status&240;
    if(type==0x90&&b){down[c][a]=held[c][a]=b;ages[c][a]=++noteSequence;}
    else if(type==0x80||type==0x90){down[c][a]=0;if(cc[c][64]<64)held[c][a]=0;}
    else if(type==0xb0){cc[c][a]=b;if(a==64&&b<64)held[c]=down[c];if(a==120||a==123){down[c]={};held[c]={};cc[c][64]=0;}}
    else if(type==0xe0)bends[c]=a|(b<<7);
    else if(type==0xd0)pressures[c]=a;
}
void Plugin::replayPerformance(Runtime& runtime,const Plan& plan) noexcept {
    // Chase the voices that can still sound after native voice stealing, in original note-on order.
    // A union of at most four eight-voice sources bounds replay below the native 256-event queues.
    struct Note {int channel=0,key=0;std::uint64_t age=0;};
    std::array<Note,maxSources*synth::voicesPerLayer> notes{};int count=0;
    for(const auto& node:plan.definition.nodes)if(node.kind==Kind::source&&node.source.layers[0].enabled){
        std::array<Note,synth::voicesPerLayer> latest{};int used=0;const int limit=node.source.layers[0].voices;
        for(int c=0;c<16;++c)if(node.source.receive==0||node.source.receive==c+1)for(int key=0;key<128;++key)if(held[c][key]){
            Note next{c,key,ages[c][key]};int at=used;
            if(used<limit)++used;else{at=0;for(int i=1;i<used;++i)if(latest[i].age<latest[at].age)at=i;if(next.age<=latest[at].age)continue;}
            latest[at]=next;
        }
        for(int i=0;i<used;++i){bool found=false;for(int j=0;j<count;++j)found|=notes[j].channel==latest[i].channel&&notes[j].key==latest[i].key;
            if(!found&&count<int(notes.size()))notes[count++]=latest[i];}
    }
    std::sort(notes.begin(),notes.begin()+count,[](const auto& a,const auto& b){return a.age<b.age;});
    for(int c=0;c<16;++c){
        for(int controller:{1,2,11,64})if(cc[c][controller]>=0)runtime.midi(0xb0|c,controller,cc[c][controller]);
        if(bends[c]>=0)runtime.midi(0xe0|c,bends[c]&127,bends[c]>>7);
        if(pressures[c]>=0)runtime.midi(0xd0|c,pressures[c],0);
    }
    for(int i=0;i<count;++i){const auto n=notes[i];runtime.midi(0x90|n.channel,n.key,held[n.channel][n.key]);
        if(!down[n.channel][n.key])runtime.midi(0x80|n.channel,n.key,0);}
}
InstrumentDiagnosticSnapshot Plugin::resourceSnapshot() const {
    const std::lock_guard lock(publicationMutex); // Never taken by render. Protect preparation-thread ownership.
    InstrumentDiagnosticSnapshot stats;stats.attribution=ResourceAttribution::estimated;
    unsigned sources=0,polyphony=0;std::size_t bytes=sizeof(*this);
    // Resource Inspector runs on the message thread, where preparation/publication is serialized.
    if(current){bytes+=sizeof(Bank)+current->engine->memoryLowerBound();
        for(const auto& node:current->plan.definition.nodes)if(node.kind==Kind::source&&node.enabled){++sources;polyphony+=node.source.layers[0].voices;}
        if(current->fade)bytes+=sizeof(Fade)+current->fade->engine->memoryLowerBound();
    }
    stats.memoryBytes=bytes;stats.activeVoices=current?reportedVoices.load(std::memory_order_relaxed):0;stats.peakVoices=peakVoices.load(std::memory_order_relaxed);
    stats.detail=String(reportedSources.load(std::memory_order_relaxed))+" sounding sources | "+String(sources)+" enabled sources | "+String(polyphony)+" configured voices | Memory lower bound: C++ state + native fixed storage; excludes native dynamic/shared tables, allocator overhead and retired snapshots. Includes retained transition source.";
    return stats;
}
}


