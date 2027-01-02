// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioSynth.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace studio::synth
{
using namespace juce;
namespace te = tracktion;
namespace
{
constexpr auto presetFormat = "garritan.studio.synth.preset";
const Identifier stateKey ("studioSynthState");
constexpr int maximumDocumentBytes = 1024 * 1024;

var object() { return var (new DynamicObject()); }
void set (const var& target, const Identifier& key, var value) { target.getDynamicObject()->setProperty (key, std::move (value)); }
var newPreset (String name, var patch, String factory = {})
{
    auto preset = object();
    set (preset, "id", Uuid().toDashedString());
    set (preset, "name", name);
    set (preset, "createdAt", static_cast<double> (Time::currentTimeMillis()) / 1000 - 978307200.0);
    set (preset, "patch", std::move (patch));
    auto root = object();
    set (root, "format", presetFormat);
    set (root, "version", 1);
    set (root, "preset", preset);
    set (root, "factoryID", factory);
    return root;
}
bool numeric (const var& v, double low, double high)
{
    return (v.isInt() || v.isInt64() || v.isDouble()) && static_cast<double> (v) >= low && static_cast<double> (v) <= high;
}
bool integer (const var& v, int low, int high)
{
    return numeric (v, low, high) && static_cast<double> (v) == static_cast<int> (v);
}
void fillLegacyLayerDefaults (const var& document)
{
    const auto layers = document["preset"]["patch"]["layers"];
    if (const auto* list = layers.getArray())
        for (const auto& layer : *list)
            if (layer.isObject())
            {
                const auto family = parseFamily (layer["engine"].toString());
                const auto key = patchKey (family);
                if (family != Family::hybrid && layer[key].isVoid())
                {
                    auto patch = object();
                    set (patch, "version", 1);
                    set (patch, "values", object());
                    if (family == Family::granular) set (patch, "source", 0);
                    set (layer, key, patch);
                }
            }
}
bool validEnvelope (const var& root)
{
    const auto name = root["preset"]["name"].toString();
    return root["format"].toString() == presetFormat && integer (root["version"], 1, 1)
           && root["preset"]["patch"].isObject() && name.isNotEmpty() && name.length() <= 80;
}
}
Plugin::Plugin (const te::PluginCreationInfo& info) : te::Plugin (info)
{
    outputTrim = addParam ("studioSynthTrim", "Synth Trim", { -24.0f, 12.0f, .1f });
    trimValue.referTo (state, Identifier ("synthTrimBase"), getUndoManager(), 0.0f);
    outputTrim->attachToCurrentValue (trimValue);
    macroOffset = addParam ("studioSynthMacroOffset", "Synth Macro Offset", { -1.0f, 1.0f, .01f });
    macroValue.referTo (state, Identifier ("synthMacroBase"), getUndoManager(), 0.0f);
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
    if (! validEnvelope (root)) return Result::fail ("Unsupported Studio Synth preset.");
    next = std::make_unique<Bank>();
    if (auto parsed = makePlan (root["preset"]["patch"], base, next->patch, warning); parsed.failed()) return parsed;
    next->rate = rate.load();
    if (std::ranges::any_of (next->patch.lfoBeats, [] (auto beats) { return beats > 0; }))
        next->tempo = std::make_shared<te::tempo::Sequence> (edit.tempoSequence.getInternalSequence());
    const auto compatible = [&]
    {
        if (rebuild || ! current || current->rate != next->rate || current->patch.count != next->patch.count
            || current->patch.receive != next->patch.receive) return false;
        for (int i = 0; i < next->patch.count; ++i)
        {
            const auto& a = next->patch.layers[i];
            const auto& b = current->patch.layers[i];
            if (a.family != b.family || a.enabled != b.enabled || a.voices != b.voices || a.pcm != b.pcm || a.source != b.source) return false;
        }
        return true;
    };
    next->engine = compatible() ? current->engine : std::make_shared<Engine> (next->patch, next->rate);
    if (! next->engine->valid()) return Result::fail ("A legacy Synth patch could not be applied to its original DSP.");
    return Result::ok();
}
void Plugin::publish (std::unique_ptr<Bank> bank)
{
    published.store (bank.get());
    auto previous = std::move (current);
    current = std::move (bank);
    const auto* reading = borrowed.load();
    if (retired.get() != reading) retired.reset();
    if (previous && previous.get() == reading) retired = std::move (previous);
}
void Plugin::timerCallback()
{
    const std::lock_guard lock (publicationMutex);
    if (retired && borrowed.load() != retired.get()) retired.reset();
    if (current && current->tempo && current->tempo->hash() != edit.tempoSequence.getInternalSequence().hash())
    {
        auto next = std::make_unique<Bank> (*current);
        next->tempo = std::make_shared<te::tempo::Sequence> (edit.tempoSequence.getInternalSequence());
        publish (std::move (next));
    }
}
void Plugin::restore()
{
    const std::lock_guard lock (publicationMutex);
    const auto content = state.getProperty (stateKey).toString();
    var root;
    if (content.isEmpty())
    {
        const auto& sounds = catalog().sounds;
        const auto found = std::find_if (sounds.begin(), sounds.end(), [] (const auto& s) { return s.family == Family::analog; });
        if (found != sounds.end()) root = newPreset (found->name, found->patch.clone(), found->id);
    }
    else if (content.getNumBytesAsUTF8() <= maximumDocumentBytes)
        root = JSON::parse (content);
    fillLegacyLayerDefaults (root);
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
    if (auto* undo = getUndoManager()) undo->beginNewTransaction ("Edit Studio Synth");
    state.setProperty (stateKey, json, getUndoManager());
    document = std::move (nextDoc);
    problem = warning;
    ++revision;
    publish (std::move (next));
    return Result::ok();
}
Result Plugin::selectFactory (const FactorySound& sound)
{
    return commit (newPreset (sound.name, sound.patch.clone(), sound.id), true, projectDirectory());
}
Result Plugin::editPatch (var changed, bool rebuild)
{
    auto copy = document.clone();
    set (copy["preset"], "patch", std::move (changed));
    set (copy, "dirty", true);
    return commit (std::move (copy), rebuild, projectDirectory());
}
Result Plugin::loadPreset (const File& file)
{
    if (! file.existsAsFile() || file.getSize() > maximumDocumentBytes) return Result::fail ("Cannot read this Synth preset.");
    auto root = JSON::parse (file.loadFileAsString());
    if (! validEnvelope (root)) return Result::fail ("Unsupported Studio Synth preset.");
    fillLegacyLayerDefaults (root);
    const auto layers = root["preset"]["patch"]["layers"];
    if (layers.isArray())
        for (const auto& layer : *layers.getArray())
        {
            const auto granular = layer["granularPatch"];
            const auto path = granular["importedAudioPath"].toString();
            if (granular.isObject() && path.isNotEmpty() && ! File::isAbsolutePath (path))
                set (granular, "importedAudioPath", file.getSiblingFile (path).getFullPathName());
        }
    set (root, "dirty", false);
    set (root, "userPreset", true);
    return commit (std::move (root), true, projectDirectory());
}
Result Plugin::savePreset (const File& file)
{
    auto next = document.clone();
    if (! validEnvelope (next)) return Result::fail ("No valid Synth patch to save.");
    const auto name = file.getFileNameWithoutExtension().trim().substring (0, 80);
    if (name.isEmpty()) return Result::fail ("Enter a name for the Synth preset.");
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
        return Result::fail ("Could not save the Synth preset.");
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
        next->engine = std::make_shared<Engine> (next->patch, next->rate);
        if (next->engine->valid()) publish (std::move (next));
    }
    reset();
}
void Plugin::deinitialise() { reset(); }
void Plugin::reset() { resetPending.store (true); }
void Plugin::preview (int note, int velocity)
{
    const auto index = sent.load (std::memory_order_relaxed);
    if (index - received.load (std::memory_order_acquire) >= previewQueue.size()) { overflow.store (true); return; }
    previewQueue[index % previewQueue.size()] = (note << 8) | velocity;
    sent.store (index + 1, std::memory_order_release);
}
bool Plugin::noteActive (int note) const noexcept
{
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
    engine.settings (bank->patch);
    const auto* midi = context.bufferForMidiMessages;
    const bool stopped = wasPlaying && ! context.isPlaying;
    const bool previewOverflowed = overflow.exchange (false);
    if (resetPending.exchange (false) || previewOverflowed || (midi && midi->isAllNotesOff) || stopped)
    {
        engine.clear();
        for (auto& bits : noteBits) bits.store (0, std::memory_order_relaxed);
    }
    wasPlaying = context.isPlaying;
    const int channel = bank->patch.receive > 0 ? bank->patch.receive - 1 : 0;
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
    const auto bpm = bank->tempo ? bank->tempo->getBpmAt (context.editTime.getStart()) : 120.0;
    int offset = 0;
    const auto render = [&] (int end)
    {
        if (end <= offset) return;
        engine.render (l + offset, r != nullptr ? r + offset : nullptr, end - offset, trim, macro, bpm);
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
