// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by Studio and the headless compatibility checker.
#include "NativePatch.h"
#include "AlchemyLibrary.h"
#include <optional>
#include "ObsidianAudio.h"
#include <StudioSynthData.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <map>
namespace studio::synth {
using namespace juce;
namespace {
constexpr std::array familyKeys { "analog", "fm", "wavetable", "additive", "granular", "physical", "hybrid" };
constexpr std::array familyNames { "Analog", "FM", "Wavetable", "Additive", "Granular", "Physical Modeling", "Hybrid" };
var object() { return var (new DynamicObject()); }
void set (const var& target, const Identifier& key, var value) { target.getDynamicObject()->setProperty (key, std::move (value)); }
bool numeric (const var& v, double low, double high)
{
    return (v.isInt() || v.isInt64() || v.isDouble()) && static_cast<double> (v) >= low && static_cast<double> (v) <= high;
}
float number (const var& o, const char* key, float fallback, float low, float high)
{
    const auto v = o[key];
    return numeric (v, low, high) ? static_cast<float> (v) : fallback;
}
bool integer (const var& v, int low, int high)
{
    return numeric (v, low, high) && static_cast<double> (v) == static_cast<int> (v);
}
std::shared_ptr<SSSharedPCM> readPCM (const File& file)
{
    if (! file.existsAsFile()) return {};
    struct Cached
    {
        File file;
        Time timestamp;
        int64 size;
        std::weak_ptr<SSSharedPCM> data;
    };
    static std::mutex lock;
    static std::vector<Cached> cache;
    const std::lock_guard guard (lock);
    std::erase_if (cache, [] (const auto& item) { return item.data.expired(); });
    const auto timestamp = file.getLastModificationTime();
    const auto size = file.getSize();
    for (auto& item : cache)
        if (item.file == file && item.timestamp == timestamp && item.size == size)
            if (auto data = item.data.lock()) return data;

    AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
    if (! reader || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples < 128
        || ! std::isfinite (reader->sampleRate) || reader->sampleRate < 1000 || reader->sampleRate > 384000)
        return {};
    constexpr int maxFrames = 524288;
    const int length = static_cast<int> (std::min<int64> (reader->lengthInSamples, maxFrames));
    AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), length);
    if (! reader->read (&buffer, 0, length, 0, true, reader->numChannels > 1)) return {};
    auto result = std::shared_ptr<SSSharedPCM> (sspcm_create_copy (buffer.getReadPointer (0),
        reader->numChannels > 1 ? buffer.getReadPointer (1) : nullptr, static_cast<uint32_t> (length),
        reader->sampleRate), sspcm_release);
    if (result) cache.push_back ({ file, timestamp, size, result });
    return result;
}
}

String familyKey (Family f) { return familyKeys[static_cast<int> (f)]; }
String familyName (Family f) { return familyNames[static_cast<int> (f)]; }
Identifier patchKey (Family f) { return Identifier (familyKey (f) + "Patch"); }
Family parseFamily (const String& name)
{
    for (std::size_t i = 0; i < familyKeys.size(); ++i)
        if (name == familyKeys[i]) return static_cast<Family> (i);
    return Family::hybrid; // Hybrid is also the invalid sentinel for a single layer.
}
const Catalog& catalog()
{
    static const auto result = []
    {
        Catalog c;
        const auto json = JSON::parse (String::fromUTF8 (StudioSynthData::StudioSynthFactory_json, StudioSynthData::StudioSynthFactory_jsonSize));
        for (int i = 0; i < 6; ++i)
            if (const auto entries = json["parameters"][Identifier (familyKey (static_cast<Family> (i)))]; entries.isArray())
                for (const auto& parameter : *entries.getArray())
                    c.parameters[i].push_back ({ parameter["name"].toString(), static_cast<float> (parameter["minimum"]),
                        static_cast<float> (parameter["maximum"]), static_cast<float> (parameter["initial"]),
                        static_cast<bool> (parameter["logarithmic"]) });
        const auto sounds = json["sounds"];
        if (sounds.isArray())
            for (const auto& entry : *sounds.getArray())
                c.sounds.push_back ({ entry["id"].toString(), entry["name"].toString(), entry["category"].toString(),
                    entry["summary"].toString(), parseFamily (entry["family"].toString()), entry["patch"] });
        return c;
    }();
    return result;
}

Result makePlan (const var& raw, const File& base, Patch& out, String& warning)
{
    const auto sourceLayers = raw["layers"];
    if (! integer (raw["version"], 1, 1) || ! sourceLayers.isArray()
        || sourceLayers.size() < 1 || sourceLayers.size() > maxLayers)
        return Result::fail ("Unsupported Synth patch version or layer count.");
    out = {};
    warning.clear();
    out.count = sourceLayers.size();
    out.receive = static_cast<int> (number (raw, "receive", 0, 0, 16));
    out.gain = number (raw, "output", 1, 0, 1);
    StringArray ids;
    for (int i = 0; i < out.count; ++i)
    {
        const auto layer = sourceLayers[i];
        const auto id = layer["id"].toString();
        auto& target = out.layers[i];
        target.family = parseFamily (layer["engine"].toString());
        if (id.isEmpty() || ids.contains (id) || target.family == Family::hybrid || ! layer["enabled"].isBool()
            || ! numeric (layer["gain"], 0, 1) || ! numeric (layer["pan"], -1, 1))
            return Result::fail ("A Synth layer has invalid settings.");
        ids.add (id);
        const auto voiceCount = layer["voices"];
        if (! voiceCount.isVoid() && ! integer (voiceCount, 1, voicesPerLayer))
            return Result::fail ("Synth polyphony is outside the supported range.");
        if (! voiceCount.isVoid()) target.voices = static_cast<int> (voiceCount);
        target.enabled = static_cast<bool> (layer["enabled"]);
        target.gain = layer["gain"];
        target.pan = layer["pan"];
        auto rawPatch = layer[patchKey (target.family)];
        if (rawPatch.isVoid())
        {
            rawPatch = object();
            set (rawPatch, "version", 1);
            set (rawPatch, "values", object());
            if (target.family == Family::granular) set (rawPatch, "source", 0);
        }
        const auto version = rawPatch["version"];
        const auto values = rawPatch["values"];
        if (! integer (version, 1, target.family == Family::analog ? 2 : 1) || ! values.isObject())
            return Result::fail ("Unsupported engine parameter format.");
        const auto& meta = catalog().parameters[static_cast<int> (target.family)];
        if (static_cast<int> (meta.size()) != parameterCounts[static_cast<int> (target.family)])
            return Result::fail ("The factory parameter catalog could not be read.");
        for (std::size_t j = 0; j < meta.size(); ++j) target.values[j] = meta[j].initial;
        for (const auto& property : values.getDynamicObject()->getProperties())
        {
            const auto key = property.name.toString();
            const int j = key.getIntValue();
            if (key != String (j) || ! isPositiveAndBelow (j, static_cast<int> (meta.size()))
                || ! numeric (property.value, meta[static_cast<std::size_t> (j)].minimum - 0.00001,
                                              meta[static_cast<std::size_t> (j)].maximum + 0.00001))
                return Result::fail ("A Synth parameter is out of range or unknown.");
            target.values[j] = jlimit (meta[j].minimum, meta[j].maximum, static_cast<float> (property.value));
        }

        const auto sourceConfig=rawPatch["sourceConfig"];
        if(!sourceConfig.isVoid()) {
            if(target.family!=Family::analog||!sourceConfig.isObject()||
               !numeric(sourceConfig["tune"],-98,98)||!numeric(sourceConfig["noiseHP"],0,1)||
               !numeric(sourceConfig["noiseLP"],0,1))
                return Result::fail("Invalid analog source configuration.");
            target.analogTune=static_cast<float>(sourceConfig["tune"]);
            target.analogNoiseHP=static_cast<float>(sourceConfig["noiseHP"]);
            target.analogNoiseLP=static_cast<float>(sourceConfig["noiseLP"]);
            if(!sourceConfig["noiseColor"].isVoid()) {
                const auto c=sourceConfig["noiseColor"];
                if(!numeric(c,0,12)||double(c)!=int(c))return Result::fail("Invalid noise color.");
                target.analogNoiseColor=int(c);
            }
        }
        if(sourceConfig.isObject()){
            auto& c=target.character;
            for(auto [key,value]:{std::pair{"sync",&c.sync},{"phase",&c.phase},{"hold",&c.hold},
                                 {"additiveGain",&c.additiveGain},{"spread",&c.spread}}){
                const auto v=sourceConfig[key];
                if(v.isVoid())continue;
                if(!numeric(v,0,value==&c.hold?10:1))return Result::fail("Invalid oscillator or envelope setting");
                *value=float(v);
            }
            for(auto [key,value]:{std::pair{"tempoSync",&c.tempoSync},{"fixedKey",&c.fixedKey}}){
                const auto v=sourceConfig[key];
                if(v.isVoid())continue;
                if(!v.isBool())return Result::fail("Invalid oscillator flag");
                *value=bool(v);
            }
            for(auto [key,valuesOut]:{std::pair{"wave",c.wave},{"additive",c.additive}}){
                const auto v=sourceConfig[key];
                if(v.isVoid())continue;
                if(!v.isArray()||v.size()!=16)return Result::fail("Expected 16 partials");
                for(int j=0;j<16;++j){
                    if(!numeric(v[j],-1,1))return Result::fail("Invalid partial");
                    valuesOut[j]=float(v[j]);
                }
            }
        }
        const auto wires = rawPatch["connections"];
        if (target.family == Family::analog && ! wires.isVoid())
        {
            if (! wires.isArray() || wires.size() > static_cast<int> (target.wires.size()))
                return Result::fail ("Invalid Analog routing.");
            target.wireCount = wires.size();
            for (int j = 0; j < wires.size(); ++j)
            {
                const auto w = wires[j];
                if (! integer (w["source"], 0, 9) || ! integer (w["destination"], 0, 9)
                    || ! integer (w["input"], 0, 2) || ! numeric (w["gain"], -4, 4))
                    return Result::fail ("Invalid Analog connection.");
                target.wires[j] = { static_cast<int> (w["source"]), static_cast<int> (w["destination"]),
                    static_cast<int> (w["input"]), static_cast<float> (w["gain"]) };
            }
        }
        if (target.family == Family::granular)
        {
            if (! integer (rawPatch["source"], 0, 3)) return Result::fail ("Invalid Granular source.");
            target.source = rawPatch["source"];
            const auto path = rawPatch["importedAudioPath"].toString();
            if (target.enabled && path.isNotEmpty())
            {
                const auto file = File::isAbsolutePath (path) ? File (path) : base != File() ? base.getChildFile (path) : File();
                target.pcm = readPCM (file);
                if (! target.pcm)
                {
                    warning << (warning.isEmpty() ? "" : "\n") << "Unavailable Granular audio: " << path;
                    target.enabled = false;
                }
            }
        }
    }

    const auto destination = [&] (int layer, const var& rawDestination)
    {
        Destination result;
        if (! isPositiveAndBelow (layer, out.count)) return result;
        const auto engine = out.layers[layer].family;
        const auto value = rawDestination[Identifier (familyKey (engine))]["_0"];
        const auto& parameters = catalog().parameters[static_cast<int> (engine)];
        if (! integer (value, 0, static_cast<int> (parameters.size()) - 1)) return result;
        const auto id = static_cast<int> (value);
        const auto& p = parameters[id];
        return Destination { layer, id, p.minimum, p.maximum, p.logarithmic };
    };
    if (const auto modulation = raw["modulation"]; ! modulation.isVoid())
    {
        const auto routes = modulation["routes"];
        if (! integer (modulation["version"], 1, 1) || ! routes.isArray() || routes.size() > maxRoutes)
            return Result::fail ("Unsupported modulation settings.");
        constexpr auto names = std::array { "lfo1", "lfo2", "envelope", "modWheel", "macro1" };
        out.attack = number (modulation, "envelopeAttack", .08f, .01f, 20);
        out.decay = number (modulation, "envelopeDecay", .3f, .01f, 20);
        out.sustain = number (modulation, "envelopeSustain", .7f, 0, 1);
        out.release = number (modulation, "envelopeRelease", .5f, .01f, 20);
        out.macro = number (modulation, "macro1", 0, 0, 1);
        out.lfoRate = { number (modulation, "lfo1Rate", .45f, .03f, 15), number (modulation, "lfo2Rate", .18f, .03f, 15) };
        out.lfoPhase = { number (modulation, "lfo1Phase", 0, 0, 1), number (modulation, "lfo2Phase", 0, 0, 1) };
        const StringArray notes { "whole", "half", "quarter", "eighth", "sixteenth", "thirtySecond", "sixtyFourth" };
        for (int i = 0; i < 2; ++i)
            if (const auto sync = modulation[Identifier ("lfo" + String (i + 1) + "Sync")]; sync.isObject())
            {
                const auto note = notes.indexOf (sync["note"].toString());
                const auto timing = sync["timing"].toString();
                if (note < 0 || (timing != "straight" && timing != "triplet" && timing != "dotted"))
                    return Result::fail ("Invalid synchronized LFO division.");
                out.lfoBeats[i] = std::ldexp (4.0f, -note) * (timing == "triplet" ? 2.0f / 3 : timing == "dotted" ? 1.5f : 1);
            }
        for (const auto& route : *routes.getArray())
        {
            const auto kind = route["source"].toString();
            const auto found = std::find_if (names.begin(), names.end(), [&] (auto name) { return kind == name; });
            const auto target = destination (ids.indexOf (route["layerID"].toString()), route["destination"]);
            if (found == names.end() || target.layer < 0 || ! numeric (route["depth"], -1, 1))
                return Result::fail ("Invalid modulation route.");
            if (static_cast<bool> (route["enabled"]))
                out.routes[out.routeCount++] = { static_cast<Source> (found - names.begin()), target, route["depth"] };
        }
    }
    if (const auto controls = raw["midiControls"]; ! controls.isVoid())
    {
        const auto mappings = controls["mappings"];
        if (! integer (controls["version"], 1, 1) || ! mappings.isArray() || mappings.size() > maxMappings)
            return Result::fail ("Unsupported MIDI Learn settings.");
        for (const auto& mapping : *mappings.getArray())
        {
            const auto rawTarget = mapping["target"];
            const auto parameter = rawTarget["parameter"];
            const auto target = destination (ids.indexOf (parameter["layerID"].toString()), parameter["destination"]);
            const auto channel = mapping["channel"];
            if ((target.layer < 0 && ! rawTarget["macro1"].isObject())
                || ! integer (mapping["controller"], 0, 119) || (! channel.isVoid() && ! integer (channel, 0, 15))
                || ! numeric (mapping["minimum"], 0, 1) || ! numeric (mapping["maximum"], 0, 1))
                return Result::fail ("Invalid MIDI Learn mapping.");
            if (static_cast<bool> (mapping["enabled"]))
                out.mappings[out.mappingCount++] = { mapping["controller"], channel.isVoid() ? -1 : static_cast<int> (channel),
                    target, mapping["minimum"], mapping["maximum"] };
        }
    }
    return Result::ok();
}

}
namespace studio::obsidian {
using namespace juce;
namespace {
bool integer(const var& v,int a,int b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b && double(v)==int(v);}
bool number(const var& v,float a,float b){return (v.isInt()||v.isInt64()||v.isDouble()) && std::isfinite(double(v)) && double(v)>=a && double(v)<=b;}
}
File localSampleRoot(){
    const auto dir=SystemStats::getEnvironmentVariable("STUDIO_OBSIDIAN_SAMPLES",{});
    if(dir.isNotEmpty())return File::isAbsolutePath(dir)?File(dir):File();
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio/Obsidian Samples");
}

namespace {
// No absolute document paths, search, embedded PCM, symlinks or partial reads.
// One cache per graph, at most 4M frames total (48 MiB decoded stereo + mono).
struct ZoneLoader {
    struct Asset {std::shared_ptr<SSSharedPCM> pcm;int start=0,end=0;};
    std::map<String,Asset> cache;
    std::optional<alchemy::Library> registration;
    int remaining=4*1024*1024;
    Result load(const var& list,const File& root,synth::Layer& layer){
        if(layer.family!=synth::Family::analog||!list.isArray()||list.size()<1||list.size()>32)
            return Result::fail("Invalid native zone list");

        auto bank=std::make_shared<synth::ZoneBank>();
        for(const auto& v:*list.getArray()){
            const auto name=v["file"].toString();
            File file;
            if(!v["library"].isVoid()){
                if(v["library"].toString()!="alchemy"||!v["file"].isString())return Result::fail("Unknown recording library");
                if(!registration)registration=alchemy::Library::read();
                if(auto r=registration->resolve(name,file);r.failed())return r;
            }else{
                if(root==File()||!root.isDirectory()||root.isSymbolicLink())return Result::fail("Local sample folder unavailable");
                if(!v["file"].isString()||name.isEmpty()||name.startsWithChar('.')||name.startsWithChar('~')||
                   name.containsAnyOf("/\\:\r\n")||name.length()>255)return Result::fail("Invalid local sample name");
                file=root.getChildFile(name);
                if(file.getParentDirectory()!=root||!file.hasFileExtension("wav;aiff;aif")||file.isSymbolicLink()||!file.existsAsFile())
                    return Result::fail("Missing or unsupported authorized recording: "+name);
            }
            for(const auto* k:{"root","loKey","hiKey","loVel","hiVel"})
                if(!integer(v[k],0,127))return Result::fail("Invalid sample key or velocity");
            if(int(v["loKey"])>int(v["hiKey"])||int(v["loVel"])>int(v["hiVel"])||
               !number(v["gain"],0,1)||!number(v["tune"],-49,49)||!number(v["grain"],0,.5f)||
               (float(v["grain"])!=0&&float(v["grain"])<.005f))return Result::fail("Invalid sample zone");
            auto& a=cache[file.getFullPathName()];
            if(!a.pcm){
                AudioFormatManager formats;
                formats.registerFormat(new WavAudioFormat(),true);
                formats.registerFormat(new AiffAudioFormat(),false);
                std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(file));
                if(!reader||reader->numChannels<1||reader->numChannels>2||reader->lengthInSamples<128||
                   reader->lengthInSamples>jmin(remaining,2000000)||!std::isfinite(reader->sampleRate)||
                   reader->sampleRate<8000||reader->sampleRate>384000)return Result::fail("Invalid or oversized recording: "+name);
                const int frames=int(reader->lengthInSamples);
                AudioBuffer<float> data(int(reader->numChannels),frames);
                if(!reader->read(&data,0,frames,0,true,true))return Result::fail("Cannot decode "+name);
                a.pcm={sspcm_create_copy(data.getReadPointer(0),reader->numChannels==2?data.getReadPointer(1):nullptr,
                                         uint32_t(frames),reader->sampleRate),sspcm_release};
                if(!a.pcm)return Result::fail("Invalid sample data");
                remaining-=frames;
                const auto loop=alchemy::forwardLoop(reader->metadataValues,frames);
                a.start=loop.start;
                a.end=loop.end;
            }
            bank->recordings.push_back(a.pcm);
            bank->zones.push_back({sspcm_mono(a.pcm.get()),int(sspcm_frames(a.pcm.get())),a.start,a.end,
                int(v["root"]),int(v["loKey"]),int(v["hiKey"]),int(v["loVel"]),int(v["hiVel"]),
                sspcm_sample_rate(a.pcm.get()),double(v["tune"]),float(v["gain"]),float(v["grain"])});
        }
        layer.bank=std::move(bank);
        return Result::ok();
    }
};
}
Result parsePatch(const var& raw,Plan& plan,String& warning){
    return parsePatchWithSamples(raw,plan,warning,localSampleRoot());
}
Result parsePatchWithSamples(const var& raw,Plan& plan,String& warning,const File& sampleRoot){
    ZoneLoader loader;
    warning.clear();
    if(!integer(raw["version"],1,3)||!raw["nodes"].isArray()||raw["nodes"].size()>maxNodes) return Result::fail("Invalid Obsidian graph schema");
    Definition d;d.version=int(raw["version"]);
    if(!raw["protectOutput"].isVoid()){
        if(!raw["protectOutput"].isBool())return Result::fail("Invalid output protection flag");
        d.protectOutput=bool(raw["protectOutput"]);
    }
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
            if(!stage.isObject()||!integer(stage["model"],1,int(FilterModel::mech))||!number(stage["cutoff"],20,20000)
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
        if(!v["thirdFilter"].isVoid()){
            if(!n.dualFilter||!readStage(v["thirdFilter"],n.thirdFilter))return Result::fail("Invalid third filter");
            n.tripleFilter=true;
        }
        for(const auto& id:*v["inputs"].getArray()){if(!integer(id,1,1000000))return Result::fail("Invalid edge");n.inputs.push_back(int(id));}
        if(n.kind==Kind::source){
            // Standalone Obsidian documents never resolve arbitrary external paths.
            if(v["source"]["layers"].size()!=1 || v["source"]["layers"][0]["granularPatch"]["importedAudioPath"].toString().isNotEmpty())return Result::fail("Obsidian requires one native layer and self-contained audio");
            if(auto r=synth::makePlan(v["source"],{},n.source,warning);r.failed())return r;
            if(warning.isNotEmpty())return Result::fail(warning);
            if(!v["localZones"].isVoid()){
                if(auto r=loader.load(v["localZones"],sampleRoot,n.source.layers[0]);r.failed())return r;
            }
            const auto asset=v["embeddedAudio"];
            if(!asset.isVoid()){
                if(d.version!=3||n.source.layers[0].family!=synth::Family::granular)return Result::fail("Embedded audio requires a Z2.2 granular source");
                if(auto r=decodeEmbeddedAudio(asset,remainingAudio,n.source.layers[0].pcm);r.failed())return r;
            }
        }else if(!v["embeddedAudio"].isVoid()||!v["localZones"].isVoid())return Result::fail("Embedded audio requires a source module");
        d.nodes.push_back(std::move(n));
    }
    std::string error;if(!compile(d,plan,error))return Result::fail(error);return Result::ok();
}
}
