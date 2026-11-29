// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioObsidian.h"
#include <ObsidianData.h>
namespace studio::obsidian {
using namespace juce;
namespace te=tracktion;
namespace {
constexpr int maximumDocumentBytes=1024*1024;
const Identifier stateKey("studioObsidianState");
var object(){return var(new DynamicObject());}
void set(const var& o,const Identifier& k,var v){o.getDynamicObject()->setProperty(k,std::move(v));}
bool integer(const var& v,int a,int b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b && double(v)==int(v);}
bool number(const var& v,float a,float b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b;}
bool validEnvelope(const var& r){return r["format"].toString()=="studio.obsidian.preset" && integer(r["version"],1,1) && r["preset"]["id"].toString().isNotEmpty() && r["preset"]["name"].toString().isNotEmpty() && r["preset"]["name"].toString().length()<=80;}
var newPreset(String name,var patch){auto r=factoryPreset(0);set(r["preset"],"name",name);set(r["preset"],"patch",patch);return r;}
}
var factoryPreset(int i){auto all=JSON::parse(String::fromUTF8(ObsidianData::ObsidianFactory_json,ObsidianData::ObsidianFactory_jsonSize));return all[jlimit(0,1,i)].clone();}
Result parsePatch(const var& raw,Plan& plan,String& warning){
    warning.clear();
    if(!integer(raw["version"],1,1)||!raw["nodes"].isArray()||raw["nodes"].size()>maxNodes) return Result::fail("Invalid Obsidian graph schema");
    Definition d;
    for(const auto& v:*raw["nodes"].getArray()) {
        Node n;
        if(!integer(v["id"],1,1000000)||!v["enabled"].isBool()||!number(v["gain"],0,1)||!number(v["pan"],-1,1)
            || !number(v["cutoff"],20,20000)||!v["inputs"].isArray()||v["inputs"].size()>maxNodes) return Result::fail("Invalid node properties");
        n.id=int(v["id"]);n.gain=float(v["gain"]);n.pan=float(v["pan"]);n.enabled=bool(v["enabled"]);n.cutoff=float(v["cutoff"]);
        StringArray kinds{"source","filter","mixer","output"};int kind=kinds.indexOf(v["type"].toString());
        if(kind<0)return Result::fail("Unknown module type");n.kind=static_cast<Kind>(kind);
        for(const auto& id:*v["inputs"].getArray()){if(!integer(id,1,1000000))return Result::fail("Invalid edge");n.inputs.push_back(int(id));}
        if(n.kind==Kind::source){
            // Z1 assets are procedural only: never silently resolve files or disable a missing source.
            if(v["source"]["layers"].size()!=1 || v["source"]["layers"][0]["granularPatch"]["importedAudioPath"].toString().isNotEmpty())return Result::fail("Z1 requires one procedural native layer per source");
            if(auto r=synth::makePlan(v["source"],{},n.source,warning);r.failed())return r;
            if(warning.isNotEmpty())return Result::fail(warning);
        }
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
}
void registerPlugin (te::Engine& engine) { engine.getPluginManager().createBuiltInType<Plugin>(); }
const var& Plugin::getPatch() const { return document.getDynamicObject()->getProperty ("preset").getDynamicObject()->getProperty ("patch"); }
String Plugin::presetName() const { return document["preset"]["name"].toString(); }
String Plugin::factoryID() const { return document["factoryID"].toString(); }
bool Plugin::dirty() const { return static_cast<bool> (document["dirty"]); }
bool Plugin::isUserPreset() const { return static_cast<bool> (document["userPreset"]); }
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
    next = std::make_unique<Bank>();
    if (auto parsed = parsePatch(root["preset"]["patch"], next->plan, warning); parsed.failed()) return parsed;
    next->rate = rate.load();
    auto signature=[](var patch){patch=patch.clone();for(auto& n:*patch["nodes"].getArray())for(const auto* k:{"gain","pan","enabled","cutoff"})n.getDynamicObject()->removeProperty(k);return JSON::toString(patch,true);};
    const bool same = !rebuild && current && current->rate == next->rate
        && signature(root["preset"]["patch"]) == signature(getPatch());
    next->engine = same ? current->engine : std::make_shared<Runtime>(next->plan, next->rate);
    if(!same && current && current->rate==next->rate){next->fading=current->engine;next->fadePlan=current->plan;}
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
    if (json.getNumBytesAsUTF8() > maximumDocumentBytes) return Result::fail ("Synth state is too large.");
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
Result Plugin::selectFactory(int index) { return commit(factoryPreset(index),true,projectDirectory()); }
Result Plugin::editPatch (var changed, bool rebuild)
{
    auto copy = document.clone();
    set (copy["preset"], "patch", std::move (changed));
    set (copy, "dirty", true);
    return commit (std::move (copy), rebuild, projectDirectory());
}
Result Plugin::loadPreset (const File& file)
{
    if (! file.existsAsFile() || file.getSize() > maximumDocumentBytes) return Result::fail ("Cannot read this Obsidian preset.");
    auto root = JSON::parse (file.loadFileAsString());
    if (! validEnvelope (root)) return Result::fail ("Unsupported Studio Obsidian preset.");
    set (root, "dirty", false);
    set (root, "userPreset", true);
    return commit (std::move (root), true, projectDirectory());
}
Result Plugin::savePreset (const File& file)
{
    auto next = document.clone();
    if (! validEnvelope (next)) return Result::fail ("No valid Obsidian patch to save.");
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
        auto next = std::make_unique<Bank> (*current);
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
        if(bank->fading){bank->fading->clear();bank->transition=int(bank->rate*.005);}
        for (auto& bits : noteBits) bits.store (0, std::memory_order_relaxed);
    }
    wasPlaying = context.isPlaying;
    const int channel = 0;
    const auto pending = sent.load (std::memory_order_acquire);
    if (! context.isRendering && ! stopped && ! previewOverflowed)
        for (auto index = received.load (std::memory_order_relaxed); index != pending; ++index)
        {
            const auto value = previewQueue[index % previewQueue.size()];
            const int note = value >> 8;
            const int velocity = value & 127;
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
    int offset = 0;
    const auto render = [&] (int end)
    {
        if (end <= offset) return;
        if(bank->fading && bank->transition<int(bank->rate*.005)) {
            for(int i=offset;i<end;++i){
                float nl=0,nr=0,ol=0,orr=0;
                engine.render(&nl,&nr,1,trim,macro,&bank->plan);
                bank->fading->render(&ol,&orr,1,trim,macro,&bank->fadePlan);
                const float mix=jlimit(0.0f,1.0f,float(bank->transition++)/float(bank->rate*.005));
                const float a=nl*mix+ol*(1-mix),b=nr*mix+orr*(1-mix);
                l[i]+=r?a:.5f*(a+b);if(r)r[i]+=b;
            }
        } else engine.render(l+offset,r?r+offset:nullptr,end-offset,trim,macro,&bank->plan);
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
            engine.midi (data[0], data[1] & 127, count == 3 ? data[2] & 127 : 0);
        }
    }
    render (context.bufferNumSamples);
    borrowed.store (nullptr);
}
}
