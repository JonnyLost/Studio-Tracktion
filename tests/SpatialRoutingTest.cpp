#include "../StudioReverbEffect.h"
#include "../UnifiedAcousticSpace.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ComposerBounce.h"
#include "../SpatialRouting.h"
#include "../SpatialState.h"
#include "../StageConvolution.h"
#include "../StudioSpatialEffect.h"
#include "../StudioReverbEffect.h"
#include "../StudioConvolutionEffect.h"
#include "../StudioFxEffects.h"
#include <limits>

namespace studio::spatial
{
namespace
{
struct OfflineEngine final : tracktion::EngineBehaviour
{
    bool autoInitialiseDeviceManager() override { return false; }
};

namespace te = tracktion;
using juce::AudioBuffer;
using juce::Result;

constexpr int testRate = 48000, blockSize = 256;
constexpr int captureBlocks = 288;

// A deterministic MIDI-driven instrument in the same post-instrument signal
// path as ARIA. The test never loads a device driver or a third-party AU.
class DryPiano final : public te::Plugin
{
public:
    static constexpr const char* xmlTypeName = "studioTestDryPiano";

    explicit DryPiano (te::PluginCreationInfo info) : Plugin (info) {}
    ~DryPiano() override { notifyListenersOfDeletion(); }

    juce::String getName() const override { return "Dry test piano"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getName(); }
    bool isSynth() override { return true; }
    bool takesMidiInput() override { return true; }
    bool takesAudioInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    BusLayout getBusses() const override
    {
        BusLayout layout;
        layout.outputs.push_back (te::ChannelConfiguration::stereo());
        return layout;
    }
    void initialise (const te::PluginInitialisationInfo&) override { age = length; }
    void deinitialise() override {}

    void applyToBuffer (const te::PluginRenderContext& context) override
    {
        auto* audio = context.destBuffer;
        if (audio == nullptr) return;
        if (auto* midi = context.bufferForMidiMessages)
            for (const auto& event : *midi)
                if (event.isNoteOn()) age = 0;
        for (int frame = 0; frame < context.bufferNumSamples; ++frame)
        {
            float value = 0;
            if (age < length)
            {
                const float phase = (float) age * (2.0f * juce::MathConstants<float>::pi * 261.626f / testRate);
                const float window = 1.0f - (float) age++ / length;
                value = 0.35f * window * window * (std::sin (phase) + 0.4f * std::sin (2 * phase) + 0.2f * std::sin (3 * phase));
            }
            for (int ch = 0; ch < audio->getNumChannels(); ++ch)
                audio->setSample (ch, context.bufferStartSample + frame, value);
        }
    }

private:
    static constexpr int length = testRate / 7;
    int age = length;
};

class HostedDevice
{
public:
    explicit HostedDevice (te::Engine& engine)
        : devices (engine.getDeviceManager()), audio (devices.getHostedAudioDeviceInterface())
    {
        devices.setCpuLimitBeforeMuting (1000.0);
        audio.initialise ({ .sampleRate = testRate, .blockSize = blockSize, .inputChannels = 0, .outputChannels = 2 });
        audio.prepareToPlay (testRate, blockSize);
        devices.dispatchPendingUpdates();
    }

    ~HostedDevice()
    {
        devices.deviceManager.closeAudioDevice();
        devices.removeHostedAudioDeviceInterface();
    }

    void changeRate (double rate)
    {
        audio.prepareToPlay (rate, blockSize);
        devices.dispatchPendingUpdates();
    }

    struct Capture
    {
        AudioBuffer<float> output;
        std::array<float, 2> returnDb { -100.0f, -100.0f };
        std::optional<RoomSignal> room;
    };

    Capture capture (te::Edit& edit, const std::function<void()>& onPlay = {}, int seekBlock = -1,
                     const std::function<void(int)>& afterBlock = {})
    {
        auto& transport = edit.getTransport();
        transport.stop (false, false);
        transport.freePlaybackContext();
        transport.setPosition (te::TimePosition());
        edit.dispatchPendingUpdatesSynchronously();
        transport.ensureContextAllocated();
        transport.play (false);
        if (onPlay) onPlay();

        te::LevelMeasurer::Client meter;
        auto* returned = roomReturnTrack (edit);
        auto* level = returned != nullptr ? returned->getLevelMeterPlugin() : nullptr;
        if (level != nullptr) level->measurer.addClient (meter);

        Capture result;
        result.output.setSize (2, captureBlocks * blockSize);
        AudioBuffer<float> block (2, blockSize);
        juce::MidiBuffer midi;
        for (int i = 0; i < captureBlocks; ++i)
        {
            if (i == seekBlock) transport.setPosition (te::TimePosition(), te::TimePosition());
            block.clear();
            audio.processBlock (block, midi);
            for (int ch = 0; ch < 2; ++ch) result.output.copyFrom (ch, i * blockSize, block, ch, 0, blockSize);
            midi.clear();
            if (afterBlock) afterBlock (i);
        }
        result.room = roomSignal (edit);
        if (level != nullptr)
        {
            for (int ch = 0; ch < 2; ++ch) result.returnDb[(size_t) ch] = meter.getAndClearAudioLevel (ch).dB;
            level->measurer.removeClient (meter);
        }
        transport.stop (false, false);
        transport.freePlaybackContext();
        return result;
    }

private:
    te::DeviceManager& devices;
    te::HostedAudioDeviceInterface& audio;
};

float energyDb (const AudioBuffer<float>& signal, int channel, const AudioBuffer<float>* dry = nullptr)
{
    double sum = 0;
    for (int frame = 0; frame < signal.getNumSamples(); ++frame)
    {
        const double value = signal.getSample (channel, frame) - (dry != nullptr ? dry->getSample (channel, frame) : 0.0f);
        if (! std::isfinite (value)) return std::numeric_limits<float>::quiet_NaN();
        sum += value * value;
    }
    return juce::Decibels::gainToDecibels ((float) std::sqrt (sum / signal.getNumSamples()), -160.0f);
}

Result verifySignal()
{
    te::Engine engine ("Studio spatial signal tests", {}, std::make_unique<OfflineEngine>());
    registerPlugins (engine);
    engine.getPluginManager().createBuiltInType<DryPiano>();
    HostedDevice device (engine);
    const juce::TemporaryFile temporary (".tracktionedit");
    auto edit = te::createEmptyEdit (engine, temporary.getFile());
    if (edit == nullptr) return Result::fail ("signal edit");
    auto source = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (source == nullptr) return Result::fail ("signal source track");
    source->getOutput().setOutputToDefaultDevice (false);
    auto instrument = edit->getPluginCache().createNewPlugin (DryPiano::xmlTypeName, {});
    if (instrument == nullptr) return Result::fail ("dry piano fixture");
    source->pluginList.insertPlugin (instrument, 0, nullptr);
    auto clip = source->insertMIDIClip ({ {}, te::TimePosition::fromSeconds (1.4) }, nullptr);
    if (clip == nullptr) return Result::fail ("dry piano MIDI fixture");
    clip->getSequence().addNote (60, te::BeatPosition::fromBeats (0.5), te::BeatDuration::fromBeats (0.2), 96, 0, nullptr);
    edit->getMasterVolumePlugin()->setVolumeDb (0.0f);
    source->getVolumePlugin()->setVolumeDb (0.0f);

    Room room;
    if (auto result = setRoomSend (*source, true, { 0, 0 }, Seat().sendTrim, room); result.failed()) return result;
    auto* returned = roomReturnTrack (*edit);
    if (returned == nullptr || returned->getVolumePlugin() == nullptr || returned->getLevelMeterPlugin() == nullptr)
        return Result::fail ("room return fader and meter");
    returned->getVolumePlugin()->setVolumeDb (0.0f);
    room.bypass = true;
    updateReturn (*edit, room);
    auto dry = device.capture (*edit);
    const auto dryL = energyDb (dry.output, 0);
    if (! std::isfinite (dryL) || dryL < -36.0f)
        return Result::fail ("live graph dry piano did not reach the master, dBFS " + juce::String (dryL));
    if (! dry.room || dry.room->wetPeak != 0.0f || dry.returnDb[0] > -90.0f)
        return Result::fail ("bypassed return must be silent");

    room.bypass = false;
    updateReturn (*edit, room);
    auto front = device.capture (*edit, [&] { updateRoomSend (*source, { 0, 0 }, Seat().sendTrim); });
    auto rear = device.capture (*edit, [&] { updateRoomSend (*source, { 0, 1 }, Seat().sendTrim); });
    const auto frontWet = energyDb (front.output, 0, &dry.output);
    const auto rearWet = energyDb (rear.output, 0, &dry.output);
    const auto rightWet = energyDb (rear.output, 1, &dry.output);
    fprintf (stdout, "Hosted device RMS dBFS: dry L %.2f, front wet L %.2f, rear wet L %.2f, rear wet R %.2f.\n",
             (double) dryL, (double) frontWet, (double) rearWet, (double) rightWet);
    if (! std::isfinite (frontWet) || ! std::isfinite (rearWet) || ! std::isfinite (rightWet)
        || std::abs (rearWet - frontWet - 10.0f) > 0.8f
        || std::min (rearWet, rightWet) < dryL - 23.0f || ! rear.room || ! rear.room->reachesMaster
        || rear.room->inputPeak <= 0.0f || rear.room->wetPeak <= 0.0f
        || std::min (rear.returnDb[0], rear.returnDb[1]) < -55.0f)
        return Result::fail ("audible stereo wet signal, room metering, or live depth gain");

    AudioBuffer<float> wetStereo (rear.output);
    wetStereo.addFrom (0, 0, dry.output, 0, 0, wetStereo.getNumSamples(), -1.0f);
    wetStereo.addFrom (1, 0, dry.output, 1, 0, wetStereo.getNumSamples(), -1.0f);
    wetStereo.addFrom (0, 0, wetStereo, 1, 0, wetStereo.getNumSamples(), -1.0f);
    if (energyDb (wetStereo, 0) < rearWet - 12.0f)
        return Result::fail ("wet left and right must carry distinct reflections");

    returned->getVolumePlugin()->setVolumeDb (-12.0f);
    auto lower = device.capture (*edit);
    if (std::abs (rearWet - energyDb (lower.output, 0, &dry.output) - 12.0f) > 0.7f
        || std::abs (rear.returnDb[0] - lower.returnDb[0] - 12.0f) > 0.7f)
        return Result::fail ("room return fader and post-fader meter");
    returned->getVolumePlugin()->setVolumeDb (0.0f);

    source->setSolo (true);
    auto solo = device.capture (*edit);
    if (! returned->isSoloIsolate (false) || std::abs (rearWet - energyDb (solo.output, 0, &dry.output)) > 0.5f)
        return Result::fail ("managed room return must remain audible when an instrument is soloed");
    source->setSolo (false);

    setRoomCheck (*edit, true);
    auto boosted = device.capture (*edit);
    const float checkDelta = energyDb (boosted.output, 0, &dry.output) - rearWet;
    if (! boosted.room || ! boosted.room->checkEnabled || std::abs (checkDelta - 12.0f) > 0.7f)
        return Result::fail ("temporary wet-only room check");
    setRoomCheck (*edit, false);
    auto stable = device.capture (*edit);
    if (energyDb (stable.output, 0, &rear.output) > -95.0f)
        return Result::fail ("room check should restore the original wet level");

    const auto stone = factoryRooms[5].room;
    auto changed = device.capture (*edit, [&] { updateReturn (*edit, stone); });
    if (energyDb (changed.output, 0, &rear.output) < rearWet - 10.0f)
        return Result::fail ("room preset did not change the audible response while playing");
    auto expected = device.capture (*edit);
    const int seekBlock = captureBlocks / 2, secondStart = (seekBlock + 30) * blockSize;
    auto seek = device.capture (*edit, {}, seekBlock);
    for (int ch = 0; ch < 2; ++ch)
        if (seek.output.getMagnitude (ch, secondStart, seek.output.getNumSamples() - secondStart) < .04f)
            return Result::fail ("seeking while playing did not retrigger the isolated MIDI phrase");
    setRoomCheck (*edit, true);
    auto bypass = stone;
    bypass.bypass = true;
    updateReturn (*edit, bypass);
    auto bypassed = device.capture (*edit);
    if (! bypassed.room || bypassed.room->checkEnabled || energyDb (bypassed.output, 0, &dry.output) > -95.0f)
        return Result::fail ("bypass must clear the diagnostic and preserve the dry signal");

    updateReturn (*edit, stone);
    setRoomCheck (*edit, true);
    // Exercise migration of a saved pre-correction return, which did not mark
    // itself as solo-safe. The runtime check should never become saved state.
    returned->state.removeProperty (te::IDs::soloIsolate, nullptr);
    if (! te::EditFileOperations (*edit).writeToFile (temporary.getFile(), false))
        return Result::fail ("save signal fixture");
    clip = nullptr;
    instrument = nullptr;
    source = nullptr;
    edit.reset();
    edit = te::loadEditFromFile (engine, temporary.getFile());
    if (edit == nullptr) return Result::fail ("reopen signal fixture");
    prepareRoomPlayback (*edit);
    auto restored = device.capture (*edit);
    if (! restored.room || restored.room->checkEnabled || restored.room->bypassed
        || ! roomReturnTrack (*edit)->isSoloIsolate (false)
        || energyDb (restored.output, 0, &expected.output) > -90.0f)
        return Result::fail ("restored preset, wet level, solo safety, or diagnostic persistence");

    return Result::ok();
}

Result verifySourceInsert()
{
    if(valuesOf(decodeSource("1 0 1 0 0 1 1 0 0 0 1 1 1 0"))!=valuesOf(SourceParameters{}))
        return Result::fail("P3 state migration keeps reflections off");
    if (valuesOf(decodeSource("2 1 2")) != valuesOf(SourceParameters{})
        || valuesOf(decodeSource("1 0 1 0 0 1 1 0 0 0 1 1 1 0 trailing")) != valuesOf(SourceParameters{}))
        return Result::fail("invalid source settings must fall back to neutral");
    for(const auto& preset:sourcePresets())
        if(valuesOf(decodeSource(encodeSource(preset.parameters)))!=valuesOf(preset.parameters))
            return Result::fail("source preset serialization");

    te::Engine engine("Studio source insert tests",{},std::make_unique<OfflineEngine>());
    registerPlugins(engine);
    engine.getPluginManager().createBuiltInType<DryPiano>();
    HostedDevice device(engine);
    const juce::TemporaryFile temporary(".tracktionedit");
    auto edit=te::createEmptyEdit(engine,temporary.getFile());
    if(!edit)return Result::fail("source insert edit");
    auto track=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    if(!track)return Result::fail("source insert track");
    const auto trackId=track->itemID;
    track->getOutput().setOutputToDefaultDevice(false);
    auto instrument=edit->getPluginCache().createNewPlugin(DryPiano::xmlTypeName,{});
    auto effect=edit->getPluginCache().createNewPlugin(SourcePlugin::xmlTypeName,{});
    auto* spatial=dynamic_cast<SourcePlugin*>(effect.get());
    if(!instrument||!spatial)return Result::fail("source insert registration");
    track->pluginList.insertPlugin(instrument,0,nullptr);
    auto clip=track->insertMIDIClip({{},te::TimePosition::fromSeconds(1.4)},nullptr);
    if(!clip)return Result::fail("source insert MIDI fixture");
    clip->getSequence().addNote(60,te::BeatPosition::fromBeats(.5),te::BeatDuration::fromBeats(.2),96,0,nullptr);
    edit->getMasterVolumePlugin()->setVolumeDb(0);
    track->getVolumePlugin()->setVolumeDb(0);
    auto dry=device.capture(*edit);
    track->pluginList.insertPlugin(effect,track->pluginList.indexOf(track->getVolumePlugin()),nullptr);
    if(track->pluginList.indexOf(spatial)<0)return Result::fail("source insert placement");
    const auto pluginId=spatial->itemID;
    auto neutral=device.capture(*edit);
    if(energyDb(neutral.output,0,&dry.output)>-95||energyDb(neutral.output,1,&dry.output)>-95)
        return Result::fail("neutral insert transparency through hosted device");

    auto p=SourceParameters{};p.direction.angle=-90;p.direction.timing=0;p.direction.shadow=0;
    spatial->beginGesture("Test source positioning");spatial->setParameters(p);spatial->endGesture();
    auto left=device.capture(*edit);
    if(std::abs((energyDb(left.output,0)-energyDb(left.output,1))-4.f)>.3f)
        return Result::fail("native insert audible left ear difference");
    auto& undo=edit->getUndoManager();
    if(!undo.undo()||valuesOf(spatial->parameters())!=valuesOf(SourceParameters{}))
        return Result::fail("undo source settings");
    if(!undo.redo()||valuesOf(spatial->parameters())!=valuesOf(p))
        return Result::fail("redo source settings");
    spatial->beginGesture("Test bypass");spatial->setEnabled(false);spatial->endGesture();
    auto bypassed=device.capture(*edit);
    if(energyDb(bypassed.output,0,&dry.output)>-95||energyDb(bypassed.output,1,&dry.output)>-95)
        return Result::fail("source insert true bypass");
    spatial->beginGesture("Enable source");spatial->setEnabled(true);spatial->endGesture();

    // Actual editor sliders and preset selector address the attached instance.
    {
        SourceWindow window([&]{return spatial;});
        auto* content=window.getContentComponent();
        juce::Slider* distance=nullptr;juce::ComboBox* preset=nullptr;
        juce::Slider* earlyAmount=nullptr;juce::ComboBox* reflectionRoom=nullptr;
        for(int i=0;content&&i<content->getNumChildComponents();++i)
        {
            auto* child=content->getChildComponent(i);
            if(auto* slider=dynamic_cast<juce::Slider*>(child);slider&&slider->getName()=="Distance")distance=slider;
            if(auto* combo=dynamic_cast<juce::ComboBox*>(child);combo&&combo->getName()=="Spatial preset")preset=combo;
            if(auto* slider=dynamic_cast<juce::Slider*>(child);slider&&slider->getName()=="Early reflections")earlyAmount=slider;
            if(auto* combo=dynamic_cast<juce::ComboBox*>(child);combo&&combo->getName()=="Reflection room")reflectionRoom=combo;
        }
        if(!distance||!preset||!earlyAmount||!reflectionRoom)return Result::fail("editor controls missing");
        distance->setValue(50,juce::sendNotificationSync);
        if(std::abs(spatial->parameters().distance-.5f)>.001f)
            return Result::fail("editor distance binding");
        preset->setSelectedId(4,juce::sendNotificationSync);
        if(valuesOf(spatial->parameters())!=valuesOf(sourcePresets()[3].parameters))
            return Result::fail("editor preset binding");
        earlyAmount->setValue(75,juce::sendNotificationSync);
        reflectionRoom->setSelectedId(2,juce::sendNotificationSync);
        if(spatial->parameters().reflections.amount!=.75f||spatial->parameters().reflections.room!=1)
            return Result::fail("reflection editor bindings");
        window.setVisible(false);
    }
    spatial->beginGesture("Test live source parameter");spatial->setParameters(p);spatial->endGesture();
    auto right=p;right.direction.angle=90;
    auto live=device.capture(*edit,[&]{spatial->setParameters(right);});
    if(std::abs((energyDb(live.output,1)-energyDb(live.output,0))-4.f)>.5f)
        return Result::fail("source parameter publication during playback");
    const auto direct=device.capture(*edit);
    right.reflections={1,2};
    spatial->beginGesture("Test early reflections");spatial->setParameters(right);spatial->endGesture();
    const auto reflected=device.capture(*edit);
    if(energyDb(reflected.output,0,&direct.output)<-85||energyDb(reflected.output,1,&direct.output)<-85)
        return Result::fail("native early reflections must change audible output");
    if(hasRoomSend(*track)||roomReturnTrack(*edit)!=nullptr)
        return Result::fail("source insert changed Stage routing");
    if(!te::EditFileOperations(*edit).writeToFile(temporary.getFile(),false))
        return Result::fail("save source insert");
    clip=nullptr;instrument=nullptr;effect=nullptr;track=nullptr;spatial=nullptr;
    edit.reset();edit=te::loadEditFromFile(engine,temporary.getFile());
    if(!edit)return Result::fail("reopen source insert");
    auto* restored=te::findAudioTrackForID(*edit,trackId);
    if(!restored)return Result::fail("reopen source track");
    for(auto* plugin:restored->pluginList.getPlugins())
        if(plugin->itemID==pluginId)spatial=dynamic_cast<SourcePlugin*>(plugin);
    if(!spatial||valuesOf(spatial->parameters())!=valuesOf(right))
        return Result::fail("restored native spatial type and settings");
    auto reopened=device.capture(*edit);
    if(energyDb(reopened.output,0,&reflected.output)>-90||energyDb(reopened.output,1,&reflected.output)>-90)
        return Result::fail("restored source and early reflection processing");
    return Result::ok();
}

int countReturns (tracktion::Edit& edit)
{
    int count = 0;
    for (auto* track : tracktion::getAudioTracks (edit))
        if (isRoomReturn (*track)) ++count;
    return count;
}

tracktion::AuxSendPlugin* auxSend (tracktion::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* send = dynamic_cast<tracktion::AuxSendPlugin*> (plugin)) return send;
    return nullptr;
}

juce::Result verify()
{
    namespace te = tracktion;
    using juce::Result;
    te::Engine engine ("Studio spatial tests", {}, std::make_unique<OfflineEngine>());
    registerPlugins (engine);
    const juce::TemporaryFile temporary (".tracktionedit");
    const auto file = temporary.getFile();
    auto edit = te::createEmptyEdit (engine, file);
    if (edit == nullptr) return Result::fail ("create edit");
    auto sourceOwner = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (sourceOwner == nullptr) return Result::fail ("source track");
    auto* source = sourceOwner.get();
    source->getOutput().setOutputToDefaultDevice (false);
    sourceOwner = nullptr;
    auto sourceID = source->itemID;

    auto blocked = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    auto oldSend = edit->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
    if (blocked == nullptr || oldSend == nullptr) return Result::fail ("existing routing fixture");
    blocked->getOutput().setOutputToDefaultDevice (false);
    dynamic_cast<te::AuxSendPlugin&> (*oldSend).busNumber = 15;
    blocked->pluginList.insertPlugin (oldSend, blocked->pluginList.size(), nullptr);
    if (setRoomSend (*blocked, true, {}, -12, {}).wasOk()) return Result::fail ("existing aux isolation");
    blocked = nullptr;
    oldSend = nullptr;
    auto reverbTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    auto insert = edit->getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {});
    if (reverbTrack == nullptr || insert == nullptr) return Result::fail ("existing reverb fixture");
    reverbTrack->getOutput().setOutputToDefaultDevice (false);
    reverbTrack->pluginList.insertPlugin (insert, reverbTrack->pluginList.size(), nullptr);
    if (setRoomSend (*reverbTrack, true, {}, -12, {}).wasOk() || hasRoomSend (*reverbTrack))
        return Result::fail ("existing reverb isolation");
    reverbTrack = nullptr;
    insert = nullptr;
    if (countReturns (*edit) != 0 || hasRoomSend (*source)) return Result::fail ("default routing");

    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction ("Test enabling stage audio");
    const Position seat { -0.25f, 0.6f };
    if (auto result = setRoomSend (*source, true, seat, -12, factoryRooms[0].room); result.failed()) return result;
    auto* send = auxSend (*source);
    if (countReturns (*edit) != 1 || send == nullptr || send->getBusNumber() == 15
        || std::abs (send->getGainDb() - sendDb (seat, -12)) > 0.1f)
        return Result::fail ("allocated return and effective send");
    undo.beginNewTransaction ("Test send trim");
    updateRoomSend (*source, seat, -32);
    undo.beginNewTransaction();
    if (std::abs (send->getGainDb() - sendDb (seat, -32)) > 0.1f || ! undo.undo()
        || std::abs (send->getGainDb() - sendDb (seat, -12)) > 0.1f
        || ! undo.redo() || std::abs (send->getGainDb() - sendDb (seat, -32)) > 0.1f)
        return Result::fail ("live send gain or undo");
    const auto returnID = roomReturnTrack (*edit)->itemID;
    const auto bus = send->getBusNumber();
    auto secondSource = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (secondSource == nullptr) return Result::fail ("second source");
    secondSource->getOutput().setOutputToDefaultDevice (false);
    if (auto result = setRoomSend (*secondSource, true, { 0.3f, 0.3f }, -18, {}); result.failed()) return result;
    if (countReturns (*edit) != 1 || auxSend (*secondSource) == nullptr || auxSend (*secondSource)->getBusNumber() != bus
        || ! source->getOutput().usesDefaultAudioOut() || ! secondSource->getOutput().usesDefaultAudioOut())
        return Result::fail ("shared return and independent direct routes");
    const auto secondID = secondSource->itemID;
    secondSource = nullptr;
    if (! te::EditFileOperations (*edit).writeToFile (file, false)) return Result::fail ("write project");
    edit.reset();
    edit = te::loadEditFromFile (engine, file);
    if (edit == nullptr) return Result::fail ("reopen project");
    source = te::findAudioTrackForID (*edit, sourceID);
    auto* returned = roomReturnTrack (*edit);
    if (source == nullptr || returned == nullptr || returned->itemID != returnID || countReturns (*edit) != 1)
        return Result::fail ("saved identities");
    send = auxSend (*source);
    if (! hasRoomSend (*source) || send == nullptr || send->getBusNumber() != bus
        || std::abs (send->getGainDb() - sendDb (seat, -32)) > 0.1f)
        return Result::fail ("restored routing");
    auto& nextUndo = edit->getUndoManager();
    nextUndo.beginNewTransaction ("Disable stage audio");
    if (auto result = setRoomSend (*source, false, seat, -12, {}); result.failed()) return result;
    nextUndo.beginNewTransaction();
    auto* second = te::findAudioTrackForID (*edit, secondID);
    if (hasRoomSend (*source) || second == nullptr || ! hasRoomSend (*second)
        || ! nextUndo.undo() || ! hasRoomSend (*source) || countReturns (*edit) != 1)
        return Result::fail ("undo route removal");
    return Result::ok();
}
Result verifyConvolutionInsert()
{
    te::Engine engine("Studio convolution insert tests",{},std::make_unique<OfflineEngine>());
    registerPlugins(engine);engine.getPluginManager().createBuiltInType<DryPiano>();
    HostedDevice device(engine);
    const auto work=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-c8","");
    struct Cleanup{juce::File f;~Cleanup(){convolution::testRegistryOverride=juce::File();f.deleteRecursively();}} cleanup{work};
    namespace lib=acoustics::library;
    const auto root=work.getChildFile("IR");
    convolution::testRegistryOverride=work.getChildFile("Registry.xml");
    lib::Catalog catalog;juce::String id;
    if(auto r=lib::create(root,"C8 test fixture",catalog);r.failed())return r;
    if(auto r=convolution::makeDemo(root,catalog,id);r.failed())return r;
    lib::Registry registry;
    if(auto r=lib::registerRoot(convolution::testRegistryOverride,root,registry);r.failed())return r;
    const auto preset=catalog.presets.front();
    convolution::Selection room{{catalog.id,id},preset};
    auto session=work.getChildFile("insert.tracktionedit");
    auto edit=te::createEmptyEdit(engine,session);
    if(!edit)return Result::fail("C8 create edit");
    auto track=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    if(!track)return Result::fail("C8 track");
    const auto trackId=track->itemID;
    auto piano=edit->getPluginCache().createNewPlugin(DryPiano::xmlTypeName,{});
    auto effect=edit->getPluginCache().createNewPlugin(ConvolutionPlugin::xmlTypeName,{});
    auto* fx=dynamic_cast<ConvolutionPlugin*>(effect.get());
    if(!piano||!fx)return Result::fail("C8 registration");
    track->pluginList.insertPlugin(piano,0,nullptr);
    auto clip=track->insertMIDIClip({{},te::TimePosition::fromSeconds(1.4)},nullptr);
    if(!clip)return Result::fail("C8 MIDI fixture");
    clip->getSequence().addNote(60,te::BeatPosition::fromBeats(.5),te::BeatDuration::fromBeats(.2),96,0,nullptr);
    edit->getMasterVolumePlugin()->setVolumeDb(0);track->getVolumePlugin()->setVolumeDb(0);
    const auto dry=device.capture(*edit);
    track->pluginList.insertPlugin(effect,track->pluginList.indexOf(track->getVolumePlugin()),nullptr);
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-95)return Result::fail("C8 no room dry pass-through");
    if(auto r=fx->select(convolution::encode(room));r.failed())return r;
    fx->setControls({1,1,1,false});
    const auto wet=device.capture(*edit);
    const auto tail=wet.output.getMagnitude(0,testRate/2,testRate/2);
    if(!std::isfinite(tail)||tail<.0001f||energyDb(wet.output,0,&dry.output)<-60)
        return Result::fail("C8 wet response/tail");
    double stereoDifference=0;
    for(int i=0;i<wet.output.getNumSamples();++i)
        stereoDifference+=std::abs(wet.output.getSample(0,i)-wet.output.getSample(1,i));
    if(stereoDifference<.001)return Result::fail("C8 matrix stereo output");
    fx->setControls({0,1,1,false});
    const auto live=device.capture(*edit,{},-1,[&](int block){if(block==5)fx->setControls({1,1,1,false});});
    if(energyDb(live.output,0,&wet.output)>-75)return Result::fail("C8 live control publication");
    fx->setControls({.65f,.7f,.8f,true});
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C8 bypass dry");
    fx->setControls({0,1,1,false});
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C8 zero mix dry");
    fx->setControls({.65f,.7f,.8f,false});
    room.preset.room.preSeconds=.02f;
    if(auto r=fx->select(convolution::encode(room));r.failed())return r;
    const auto expected=device.capture(*edit);
    auto invalid=room;invalid.preset.audioHash=juce::String::repeatedString("f",64);
    if(fx->select(convolution::encode(invalid)).wasOk()||fx->selection()!=convolution::encode(room))
        return Result::fail("C8 rejects invalid room without replacing current");
    Result running=Result::ok();
    device.capture(*edit,[&]{running=fx->select({});});
    if(running.wasOk())return Result::fail("C8 stopped-only selection");
    const auto effectId=fx->itemID;
    if(!te::EditFileOperations(*edit).writeToFile(session,false))return Result::fail("C8 save");
    track=nullptr;clip=nullptr;piano=nullptr;effect=nullptr;edit.reset();
    edit=te::loadEditFromFile(engine,session);
    if(!edit)return Result::fail("C8 reopen");
    auto* restored=te::findAudioTrackForID(*edit,trackId);
    ConvolutionPlugin* again=nullptr;
    if(restored)for(auto* p:restored->pluginList.getPlugins())if(p->itemID==effectId)again=dynamic_cast<ConvolutionPlugin*>(p);
    if(!again||again->selection()!=convolution::encode(room)||std::abs(again->controls().mix-.65f)>.001f||
       energyDb(device.capture(*edit).output,0,&expected.output)>-75)return Result::fail("C8 project recall");
    // Independently configured master processor, with track insert dry.
    again->setControls({0,1,1,false});
    auto master=edit->getPluginCache().createNewPlugin(ConvolutionPlugin::xmlTypeName,{});
    auto* masterFX=dynamic_cast<ConvolutionPlugin*>(master.get());
    if(!masterFX)return Result::fail("C8 master creation");
    edit->getMasterPluginList().insertPlugin(master,-1,nullptr);
    if(edit->getMasterPluginList().indexOf(master.get())<0)return Result::fail("C8 master insertion");
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C8 master empty dry");
    if(auto r=masterFX->select(convolution::encode(room));r.failed())return r;
    masterFX->setControls({1,1,1,false});
    const auto masterWet=device.capture(*edit);
    if(masterWet.output.getMagnitude(0,testRate/2,testRate/2)<.0001f||
       energyDb(masterWet.output,0,&dry.output)<-60)return Result::fail("C8 master wet playback");
    masterFX->setControls({0,1,1,false});
    auto consolidated=edit->getPluginCache().createNewPlugin(ReverbPlugin::xmlTypeName,{});
    auto* reverb=dynamic_cast<ReverbPlugin*>(consolidated.get());
    if(!reverb)return Result::fail("C9.2 unified insert registration");
    restored->pluginList.insertPlugin(consolidated,restored->pluginList.indexOf(restored->getVolumePlugin()),nullptr);
    auto modeled=reverb->room();
    modeled.bypass=true;
    reverb->setRoom(modeled);
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C9.2 legacy algorithmic settings");
    if(acoustic::preferredMode(room.preset)!=acoustic::Mode::convolution)return Result::fail("C9.2 legacy IR automatic choice");
    if(auto r=reverb->chooseSpace(convolution::encode(room));r.failed())return r;
    reverb->setRecordedControls({.65f,.7f,.8f,false});
    if(energyDb(device.capture(*edit).output,0,&expected.output)>-75)return Result::fail("C9.2 original convolution render parity");
    auto hybridRoom=room;
    hybridRoom.preset.preferHybrid=true;
    hybridRoom.hybrid=true;
    convolution::Selection decoded;
    if(!convolution::decode(convolution::encode(hybridRoom),decoded)
        || acoustic::preferredMode(decoded.preset)!=acoustic::Mode::hybrid)
        return Result::fail("C9.2 explicit preferred-engine metadata recall");
    if(auto r=reverb->chooseSpace(convolution::encode(hybridRoom));r.failed())return r;
    const auto hybridRender=device.capture(*edit);
    if(hybridRender.output.getMagnitude(0,testRate/2,testRate/2)<.0001f
        || energyDb(hybridRender.output,0,&expected.output)<-75)
        return Result::fail("C9.2 hybrid complements the recorded tail");
    if(reverb->chooseSpace(convolution::encode(invalid)).wasOk() || reverb->space()!=convolution::encode(hybridRoom))
        return Result::fail("C9.2 invalid asset leaves the insert unchanged");
    reverb->setRecordedControls({.65f,.7f,.8f,true});
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C9.2 recorded bypass");
    reverb->setRecordedControls({.65f,.7f,.8f,false});
    const auto unifiedId=reverb->itemID;
    if(!te::EditFileOperations(*edit).writeToFile(session,false))return Result::fail("C9.2 save");
    consolidated=nullptr;master=nullptr;edit.reset();
    edit=te::loadEditFromFile(engine,session);
    if(!edit)return Result::fail("C9.2 reopen");
    restored=te::findAudioTrackForID(*edit,trackId);
    reverb=nullptr;
    if(restored)for(auto* p:restored->pluginList.getPlugins())
        if(p->itemID==unifiedId)reverb=dynamic_cast<ReverbPlugin*>(p);
    if(!reverb || reverb->space()!=convolution::encode(hybridRoom)
        || energyDb(device.capture(*edit).output,0,&hybridRender.output)>-75)
        return Result::fail("C9.2 recalls Hybrid, controls and effect identity");
    std::printf("C9.2 original reference parity, automatic metadata, Hybrid and project recall passed.\n");
    const auto asset=lib::audioFile(root,preset);
    if(!asset.deleteFile())return Result::fail("C8 simulate missing audio");
    if(energyDb(device.capture(*edit).output,0,&dry.output)>-90)return Result::fail("C8 missing room dry safety on track and master");
    std::printf("C8 hosted convolution insert: wet tail, bypass, zero mix, live controls, stopped selection, failed load, recall and master playback passed.\n");
    return Result::ok();
}

Result verifyPhysicalStage()
{
    te::Engine engine ("Studio physical Stage tests", {}, std::make_unique<OfflineEngine>());
    registerPlugins (engine);
    engine.getPluginManager().createBuiltInType<DryPiano>();
    HostedDevice device (engine);
    const juce::TemporaryFile session (".tracktionedit"), rendered (".wav");
    auto edit = te::createEmptyEdit (engine, session.getFile());
    auto source = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (source == nullptr) return Result::fail ("physical source track");
    source->getOutput().setOutputToDefaultDevice (false);
    auto instrument = edit->getPluginCache().createNewPlugin (DryPiano::xmlTypeName, {});
    source->pluginList.insertPlugin (instrument, 0, nullptr);
    auto clip = source->insertMIDIClip ({ {}, te::TimePosition::fromSeconds (1.4) }, nullptr);
    if (clip == nullptr) return Result::fail ("physical MIDI fixture");
    clip->getSequence().addNote (60, te::BeatPosition::fromBeats (.5), te::BeatDuration::fromBeats (.2), 96, 0, nullptr);
    const auto sourceId = source->itemID;
    edit->getMasterVolumePlugin()->setVolumeDb (0);
    source->getVolumePlugin()->setVolumeDb (0);
    Room room;
    room.bypass = true;
    auto root = juce::ValueTree (sceneType).setProperty ("version", version, nullptr);
    root.addChild (writeRoom (room, "Hosted fixture"), -1, nullptr);
    edit->state.addChild (root, -1, nullptr);
    auto seat = writeSeat (sourceId.toString(), { { -.6f, .57f }, Section::strings, -8 });
    source->state.addChild (seat, -1, nullptr);
    auto original = device.capture (*edit);
    if (const auto result = setRoomSend (*source, true, { -.6f, .57f }, -8, room); result.failed()) return result;
    auto legacy = device.capture (*edit);
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction ("Adopt physical Stage");
    if (const auto result = adoptPhysicalStage (*edit); result.failed()) return result;
    undo.beginNewTransaction();
    if (! hasStageSource (*source) || ! usesPhysicalStage (*edit) || ! seat.hasProperty ("xMetres"))
        return Result::fail ("physical migration and stable seat identity");
    auto physical = device.capture (*edit);
    const auto physicalL = energyDb (physical.output, 0), physicalR = energyDb (physical.output, 1);
    const auto unprocessed = energyDb (original.output, 0);
    if (energyDb (physical.output, 0, &legacy.output) < -55.f || physicalL <= physicalR
        || physicalL < unprocessed - 18.f || physicalL > unprocessed - 3.f)
        return Result::fail ("physical direct path must be audible, distinct and left-biased: "
            + juce::String (physicalL) + " L, " + juce::String (physicalR) + " R, " + juce::String (unprocessed) + " dry dBFS");
    if (! undo.undo() || usesPhysicalStage (*edit) || hasStageSource (*source)
        || energyDb (device.capture (*edit).output, 0, &legacy.output) > -90.f)
        return Result::fail ("undo migration restores legacy audio");
    if (! undo.redo() || ! usesPhysicalStage (*edit) || ! hasStageSource (*source))
        return Result::fail ("redo physical migration");

    const auto previousX = (double) seat["xMetres"];
    const auto moved = device.capture (*edit, [&] { seat.setProperty ("xMetres", -previousX, nullptr); });
    if (energyDb (moved.output, 1) <= energyDb (moved.output, 0))
        return Result::fail ("moving the physical seat during playback must move the hosted stereo image");
    seat.setProperty ("xMetres", previousX, nullptr);

    root.setProperty ("stageBypass", true, nullptr);
    if (energyDb (device.capture (*edit).output, 0, &original.output) > -90.f)
        return Result::fail ("Stage bypass restores the single dry path");
    root.setProperty ("stageBypass", false, nullptr);
    auto mics = root.getOrCreateChildWithName (microphonesType, nullptr);
    Mic left;
    left.pattern = Pattern::omni;
    left.pan = -1;
    Mic right = left;
    right.pan = 1;
    right.delay = 13;
    mics.addChild (writeMic ("left", "Main L", left), -1, nullptr);
    mics.addChild (writeMic ("right", "Main R", right), -1, nullptr);
    root.setProperty ("microphoneMix", true, nullptr);
    auto pair = device.capture (*edit);
    const auto pairL = energyDb (pair.output, 0), pairR = energyDb (pair.output, 1);
    if (std::min (pairL, pairR) < unprocessed - 18.f || std::abs (pairL - pairR) > .5f)
        return Result::fail ("hosted microphone pair: " + juce::String (pairL) + " L, " + juce::String (pairR) + " R dBFS");
    mics.getChild (1).setProperty ("solo", true, nullptr);
    auto solo = device.capture (*edit);
    if (energyDb (solo.output, 0) > -100 || energyDb (solo.output, 1) < unprocessed - 18.f)
        return Result::fail ("microphone solo must replace the original dry output");
    mics.getChild (1).setProperty ("mute", true, nullptr);
    auto muted = device.capture (*edit);
    if (energyDb (muted.output, 0) > -100 || energyDb (muted.output, 1) > -100)
        return Result::fail ("microphone mute must silence the direct and local reflection paths");
    mics.getChild (1).setProperty ("solo", false, nullptr).setProperty ("mute", false, nullptr);
    room.bypass = false;
    room.gain = -6;
    root.removeChild (root.getChildWithName (roomType), nullptr);
    root.addChild (writeRoom (room, "Hosted fixture"), -1, nullptr);
    auto expected = device.capture (*edit);
    if (! expected.room || expected.room->wetPeak < .001f || ! expected.room->reachesMaster)
        return Result::fail ("managed shared late-field contribution");
    undo.beginNewTransaction ("Stage makeup test");
    root.setProperty ("stageMakeupDb", 6.f, &undo);
    undo.beginNewTransaction();
    const auto makeup = device.capture (*edit);
    if (! makeup.room || std::abs (energyDb (makeup.output, 1) - energyDb (expected.output, 1) - 6.f) > .8f
        || std::abs (20.f * std::log10 (makeup.room->wetPeak / expected.room->wetPeak) - 6.f) > .8f)
        return Result::fail ("scene makeup must scale both hosted source and shared wet paths");
    if (! undo.undo() || std::abs (energyDb (device.capture (*edit).output, 1) - energyDb (expected.output, 1)) > .8f)
        return Result::fail ("undo Stage makeup");
    source->setMute (true);
    const auto trackMuted = device.capture (*edit);
    if (energyDb (trackMuted.output, 0) > -100 || energyDb (trackMuted.output, 1) > -100)
        return Result::fail ("track mute must silence both Stage paths");
    source->setMute (false);
    mics.getChild (0).setProperty ("mute", true, nullptr);
    mics.getChild (1).setProperty ("mute", true, nullptr);
    if (const auto silence = device.capture (*edit); energyDb (silence.output, 0) > -100 || energyDb (silence.output, 1) > -100)
        return Result::fail ("the shared tail must follow microphone mixer mute");
    mics.getChild (0).setProperty ("mute", false, nullptr);
    mics.getChild (1).setProperty ("mute", false, nullptr);
    source->getVolumePlugin()->setVolumeDb (-12.f);
    auto lowered = device.capture (*edit);
    if (std::abs (energyDb (expected.output, 1) - energyDb (lowered.output, 1) - 12.f) > .8f)
        return Result::fail ("physical Stage track fader must control the direct and wet paths");
    source->getVolumePlugin()->setVolumeDb (0.f);

    bounce::Options options;
    options.destination = rendered.getFile();
    options.range = { {}, te::TimePosition::fromSeconds (1.4) };
    options.tail = recommendedStageTail (*edit);
    if (options.tail <= 2.) return Result::fail ("render tail should follow the active Stage room");
    std::unique_ptr<bounce::Job> job;
    if (auto status = bounce::Job::create (*edit, options, job); status.failed()) return status;
    job->start();
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 10000;
    while (! job->isFinished() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    if (! job->isFinished()) return Result::fail ("Stage WAV export timed out");
    if (auto status = job->publish(); status.failed()) return status;
    job.reset();
    juce::WavAudioFormat wave;
    auto stream = options.destination.createInputStream();
    if (stream == nullptr) return Result::fail ("Stage WAV file was not written");
    std::unique_ptr<juce::AudioFormatReader> reader (wave.createReaderFor (stream.release(), true));
    if (reader == nullptr || reader->numChannels != 2 || std::abs (reader->lengthInSamples - std::llround ((1.4 + options.tail) * testRate)) > 1)
        return Result::fail ("offline Stage WAV capture");
    AudioBuffer<float> exported (2, int (reader->lengthInSamples));
    if (! reader->read (&exported, 0, exported.getNumSamples(), 0, true, true)
        || exported.getMagnitude (1, testRate, testRate) < .00012f)
        return Result::fail ("offline export must include the late tail beyond the dry phrase");
    const auto liveRms = energyDb (expected.output, 1);
    AudioBuffer<float> span (2, expected.output.getNumSamples());
    for (int ch = 0; ch < 2; ++ch) span.copyFrom (ch, 0, exported, ch, 0, span.getNumSamples());
    const auto offlineRms = energyDb (span, 1);
    if (std::abs (liveRms - offlineRms) > 1.2f)
        return Result::fail ("offline and hosted Stage RMS diverged: " + juce::String (liveRms) + " vs " + juce::String (offlineRms));

    // C5: a local synthetic true-stereo library and separate project snapshot.
    // Never read or write the product owner's actual registry during this test.
    namespace lib = acoustics::library;
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getNonexistentChildFile ("studio-c5-hosted", "");
    struct Cleanup
    {
        juce::File folder;
        ~Cleanup() { convolution::testRegistryOverride = juce::File(); folder.deleteRecursively(); }
    } cleanup { scratch };
    if (auto status = scratch.createDirectory(); status.failed()) return status;
    const auto libraryRoot = scratch.getChildFile ("Spaces");
    lib::Catalog library;
    if (auto status = lib::create (libraryRoot, "C5 hosted test", library); status.failed()) return status;
    juce::String demoId;
    if (auto status = convolution::makeDemo (libraryRoot, library, demoId); status.failed()) return status;
    lib::Registry roots;
    convolution::testRegistryOverride = scratch.getChildFile ("Registry.xml");
    if (auto status = lib::registerRoot (convolution::testRegistryOverride, libraryRoot, roots); status.failed()) return status;
    const auto* demo = lib::find (library, demoId);
    if (! demo) return Result::fail ("C5 demo identity");
    const convolution::Selection selection { { library.id, demoId }, *demo };
    const auto encoded = convolution::encode (selection);
    if (auto status = setStageConvolution (*edit, encoded); status.failed()) return status;
    const auto convolved = device.capture (*edit);
    te::AuxSendPlugin* managedSend = nullptr;
    for (auto* plugin : source->pluginList)
        if (auto* candidate = dynamic_cast<te::AuxSendPlugin*> (plugin))
            if (candidate->getPluginType() == "studioRoomSendV1") managedSend = candidate;
    if (! managedSend) return Result::fail ("C6.1 managed send");
    const float originalBalance = managedSend->studioWetBalance();
    seat.setProperty ("xMetres", -previousX, nullptr);
    const float reflectedBalance = managedSend->studioWetBalance();
    seat.setProperty ("xMetres", previousX, nullptr);
    if (!(originalBalance < -.01f && reflectedBalance > .01f)
        || std::abs (managedSend->studioWetBalance() - originalBalance) > .0001f)
        return Result::fail ("C6.1 wet excitation must follow physical seat and restore");
    auto changedSelection = selection;
    changedSelection.preset.room.preSeconds = .015f;
    changedSelection.preset.controls.wetGain = .8f;
    const auto changedEncoded = convolution::encode (changedSelection);
    Result liveRequest = Result::fail ("not requested");
    bool committed = false;
    const auto changedLive = device.capture (*edit, [&] { liveRequest = setStageConvolution (*edit, changedEncoded); }, -1,
        [&] (int)
        {
            if (! committed)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (4);
                committed = root[convolution::selectionProperty].toString() == changedEncoded;
            }
        });
    if (liveRequest.failed() || ! committed || ! changedLive.room || changedLive.room->wetPeak < .00001f)
        return Result::fail ("C6.2 live room adoption: " + liveRequest.getErrorMessage());
    auto unavailable = changedSelection;
    unavailable.preset.audioHash = juce::String::repeatedString ("f",64);
    Result failedRequest = Result::fail ("not requested");
    bool failureReported = false;
    const auto failedLive = device.capture (*edit, [&] { failedRequest = setStageConvolution (*edit, convolution::encode (unavailable)); }, -1,
        [&] (int)
        {
            if (! failureReported)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (4);
                failureReported = stageConvolutionStatus (*edit).contains ("Previous room retained");
            }
        });
    if (failedRequest.failed() || ! failureReported || root[convolution::selectionProperty].toString() != changedEncoded
        || ! failedLive.room || failedLive.room->wetPeak < .00001f)
        return Result::fail ("C6.2 failed load must retain active room and snapshot");
    if (auto status = setStageConvolution (*edit, encoded); status.failed()) return status;
    std::printf ("C6.1/C6.2 hosted directional send, live adoption and failed-load retention passed.\n");
    if (! convolved.room || convolved.room->wetPeak < .0001f
        || ! std::isfinite (energyDb (convolved.output, 1))
        || energyDb (convolved.output, 1, &expected.output) < -80.f)
        return Result::fail ("C5 shared convolution must render a distinct wet field");
    mics.getChild (0).setProperty ("mute", true, nullptr);
    mics.getChild (1).setProperty ("mute", true, nullptr);
    const auto convMuted = device.capture (*edit);
    if (energyDb (convMuted.output, 0) > -100.f || energyDb (convMuted.output, 1) > -100.f)
        return Result::fail ("C5 convolution must respect microphone mute");
    mics.getChild (0).setProperty ("mute", false, nullptr);
    mics.getChild (1).setProperty ("mute", false, nullptr);
    const auto convProject = scratch.getChildFile ("Convolution.tracktionedit");
    if (! te::EditFileOperations (*edit).writeToFile (convProject, false))
        return Result::fail ("C5 save project");
    {
        auto copy = te::loadEditFromFile (engine, convProject);
        if (! copy || copy->state.getChildWithName (sceneType)[convolution::selectionProperty].toString() != encoded)
            return Result::fail ("C5 reopen selection");
        const auto recalled = device.capture (*copy);
        if (! recalled.room || recalled.room->wetPeak < .0001f
            || energyDb (recalled.output, 1, &convolved.output) > -70.f)
            return Result::fail ("C5 recalled convolution audio");
    }
    // C6: full IR is unchanged, hybrid applies a complementary physical-time
    // window to all four paths without shortening or shifting the recording.
    auto hybridSelection = selection; hybridSelection.hybrid = true;
    acoustics::Impulse fullIR, tailIR;
    if (auto status = convolution::load (selection, fullIR); status.failed()) return status;
    if (auto status = convolution::load (hybridSelection, tailIR); status.failed()) return status;
    for (int ch = 0; ch < fullIR.samples.getNumChannels(); ++ch)
        for (int i = 0; i < fullIR.samples.getNumSamples(); ++i)
        {
            const auto seconds = double (i) / fullIR.rate;
            const auto weight = hybrid::tailWeight (seconds, hybridSelection.splitMs);
            if (std::abs (tailIR.samples.getSample (ch, i) - fullIR.samples.getSample (ch, i) * weight) > 1.e-7f
                || std::abs (hybrid::earlyWeight (seconds, hybridSelection.splitMs) + weight - 1.f) > 1.e-6f)
                return Result::fail ("C6 complementary windows");
        }
    if (std::abs (hybrid::tailWeight (.06, 80) - 0.f) > 1.e-6f ||
        std::abs (hybrid::tailWeight (.08, 80) - .5f) > 1.e-6f ||
        std::abs (hybrid::tailWeight (.10, 80) - 1.f) > 1.e-6f)
        return Result::fail ("C6 handoff reference times");
    auto legacyXml = juce::parseXML (encoded);
    if (! legacyXml) return Result::fail ("C6 selection XML");
    legacyXml->setAttribute ("version", 1);
    legacyXml->removeAttribute ("mode"); legacyXml->removeAttribute ("splitMs");
    convolution::Selection legacySelection;
    if (! convolution::decode (legacyXml->toString(), legacySelection) || legacySelection.hybrid)
        return Result::fail ("C6 must read accepted C5 project selections");
    const auto hybridEncoded = convolution::encode (hybridSelection);
    if (auto status = setStageConvolution (*edit, hybridEncoded); status.failed()) return status;
    const auto hybridAudio = device.capture (*edit);
    if (! hybridAudio.room || hybridAudio.room->wetPeak < .00001f ||
        ! std::isfinite (energyDb (hybridAudio.output, 1)) ||
        energyDb (hybridAudio.output, 1, &convolved.output) < -90.f)
        return Result::fail ("C6 hybrid must produce a distinct wet and early field");
    const auto hybridProject = scratch.getChildFile ("Hybrid.tracktionedit");
    if (! te::EditFileOperations (*edit).writeToFile (hybridProject, false))
        return Result::fail ("C6 save hybrid");
    {
        auto copy = te::loadEditFromFile (engine, hybridProject);
        if (! copy || ! convolution::hybridMode (copy->state.getChildWithName (sceneType)))
            return Result::fail ("C6 hybrid project recall");
        const auto recalled = device.capture (*copy);
        if (! recalled.room || recalled.room->wetPeak < .00001f ||
            energyDb (recalled.output, 1, &hybridAudio.output) > -70.f)
            return Result::fail ("C6 recalled hybrid audio");
    }
    mics.getChild (0).setProperty ("mute", true, nullptr);
    mics.getChild (1).setProperty ("mute", true, nullptr);
    const auto hybridMuted = device.capture (*edit);
    if (energyDb (hybridMuted.output, 0) > -100.f || energyDb (hybridMuted.output, 1) > -100.f)
        return Result::fail ("C6 hybrid microphone mute");
    mics.getChild (0).setProperty ("mute", false, nullptr);
    mics.getChild (1).setProperty ("mute", false, nullptr);
    if (auto status = setStageConvolution (*edit, encoded); status.failed()) return status;
    std::printf ("C6 hybrid complementary windows, hosted playback, recall and mute passed.\n");
    const auto media = lib::audioFile (libraryRoot, *demo);
    const auto movedMedia = scratch.getChildFile ("missing.wav");
    if (! media.moveFileTo (movedMedia)) return Result::fail ("C5 missing fixture setup");
    const auto missing = device.capture (*edit);
    if (! missing.room || missing.room->wetPeak > .000001f)
        return Result::fail ("C5 missing IR must fail closed");
    if (! movedMedia.moveFileTo (media)) return Result::fail ("C5 restore fixture");
    if (auto status = setStageConvolution (*edit, {}); status.failed()) return status;
    if (root[convolution::lastSelectionProperty].toString() != encoded)
        return Result::fail ("C6 remember last selected IR for A/B");
    if (std::abs (managedSend->studioWetBalance()) > .0001f)
        return Result::fail ("C6.1 algorithmic send balance must be neutral");
    const auto restoredAlgorithmic = device.capture (*edit);
    if (energyDb (restoredAlgorithmic.output, 1, &expected.output) > -75.f)
        return Result::fail ("C5 algorithmic restoration changed accepted audio");
    std::printf ("C5 hosted convolution: wet peak %.6f, recall, microphone mute, missing-resource silence, algorithmic restoration passed.\n",
                 double (convolved.room->wetPeak));

    auto effect = edit->getPluginCache().createNewPlugin (ReverbPlugin::xmlTypeName, {});
    auto* reverb = dynamic_cast<ReverbPlugin*> (effect.get());
    if (reverb == nullptr) return Result::fail ("native reverb registered");
    reverb->setRoom (room);
    auto fxRoom = room;
    fxRoom.shape.mix = 0;
    fxRoom.shape.quality = Quality::high;
    reverb->setRoom (fxRoom);
    source->pluginList.insertPlugin (effect, 1, nullptr);
    if (! te::EditFileOperations (*edit).writeToFile (session.getFile(), false))
        return Result::fail ("save physical Stage");
    source = nullptr; clip = nullptr; instrument = nullptr; effect = nullptr;
    edit.reset();
    edit = te::loadEditFromFile (engine, session.getFile());
    if (edit == nullptr) return Result::fail ("reopen physical Stage");
    auto* restored = te::findAudioTrackForID (*edit, sourceId);
    if (restored == nullptr || ! hasStageSource (*restored) || ! usesPhysicalStage (*edit))
        return Result::fail ("restore physical source and Stage scene");
    auto* reopened = dynamic_cast<ReverbPlugin*> (restored->pluginList[1]);
    if (reopened == nullptr || reopened->room().shape.quality != Quality::high
        || reopened->room().shape.mix != 0 || energyDb (device.capture (*edit).output, 1, &expected.output) > -75)
        return Result::fail ("restored microphone audio and reverb parameters");
    for (const double rate : { 44100., 96000. })
    {
        device.changeRate (rate);
        const auto changed = device.capture (*edit);
        if (energyDb (changed.output, 1) < -55.f || ! changed.room || changed.room->wetPeak < .0001f)
            return Result::fail ("Stage stopped rendering after changing the hosted sample rate to " + juce::String (rate));
    }
    edit->deleteTrack (restored);
    if (energyDb (device.capture (*edit).output, 1) > -100)
        return Result::fail ("deleted source leaked audio into the room");
    std::printf ("Physical Stage hosted %.2f dBFS, offline %.2f dBFS, tail at 1–2 s %.6f FS.\n",
                 double (liveRms), double (offlineRms), double (exported.getMagnitude (1, testRate, testRate)));
    return Result::ok();
}



Result verifyFxHosted()
{
    te::Engine engine("Studio FX1 hosted tests",{},std::make_unique<OfflineEngine>());
    studio::fx::registerPlugins(engine);
    engine.getPluginManager().createBuiltInType<DryPiano>();
    HostedDevice device(engine);
    const juce::TemporaryFile temporary(".tracktionedit");
    auto edit=te::createEmptyEdit(engine,temporary.getFile());
    if(!edit)return Result::fail("FX1 create edit");
    edit->getMasterVolumePlugin()->setVolumeDb(0.f);
    namespace fx=studio::fx;
    for(auto k:fx::kinds){
        auto plugin=edit->getPluginCache().createNewPlugin(fx::id(k),{});
        if(!plugin||plugin->getPluginType()!=fx::id(k))return Result::fail("FX1 registration: "+juce::String(fx::name(k)));
        const auto spec=fx::parameters(k);
        const auto params=plugin->getAutomatableParameters();
        for(const auto& p:spec){
            bool found=false;
            for(auto* a:params)if(a->paramID==p.id){found=true;break;}
            if(!found)return Result::fail("FX1 missing automatable parameter: "+juce::String(p.id));
        }
        for(const auto& preset:fx::factoryPresets(k))
            for(std::size_t i=0;i<spec.size();++i)
                if(!std::isfinite(preset.values[i])||preset.values[i]<spec[i].low||preset.values[i]>spec[i].high)
                    return Result::fail("FX1 preset out of range: "+juce::String(preset.title)+" / "+spec[i].id);
        auto editor=plugin->createEditor();
        if(!editor||editor->getWidth()<100||editor->getHeight()<100)return Result::fail("FX1 editor: "+juce::String(fx::name(k)));
    }
    auto set=[](te::Plugin& plugin,const char* id,float value){
        for(auto* a:plugin.getAutomatableParameters())if(a->paramID==id){
            a->setParameter(value,juce::sendNotification);
            return std::abs(a->getCurrentValue()-value)<.001f;
        }
        return false;
    };
    auto insert=[&](te::AudioTrack& track,fx::Kind k){
        auto p=edit->getPluginCache().createNewPlugin(fx::id(k),{});
        if(p)track.pluginList.insertPlugin(p,track.pluginList.indexOf(track.getVolumePlugin()),nullptr);
        return p;
    };
    auto makeTrack=[&](){
        auto track=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
        if(!track)return decltype(track){};
        auto piano=edit->getPluginCache().createNewPlugin(DryPiano::xmlTypeName,{});
        if(!piano)return decltype(track){};
        track->pluginList.insertPlugin(piano,0,nullptr);
        auto clip=track->insertMIDIClip({{},te::TimePosition::fromSeconds(1.4)},nullptr);
        if(!clip)return decltype(track){};
        clip->getSequence().addNote(60,te::BeatPosition::fromBeats(.5),te::BeatDuration::fromBeats(.2),96,0,nullptr);
        track->getVolumePlugin()->setVolumeDb(0.f);
        track->getOutput().setOutputToDefaultDevice(false);
        return track;
    };
    auto left=makeTrack(),right=makeTrack();
    if(!left||!right)return Result::fail("FX1 parallel fixture");
    const auto leftId=left->itemID,rightId=right->itemID;
    const auto dry=device.capture(*edit);
    if(!std::isfinite(energyDb(dry.output,0))||energyDb(dry.output,0)<-36.f)return Result::fail("FX1 fixture silent");
    {
        auto polarity=insert(*right,fx::Kind::stereo);
        if(!polarity||!set(*polarity,"invertL",1)||!set(*polarity,"invertR",1))
            return Result::fail("FX1 polarity setup");
    }
    auto null=device.capture(*edit);
    if(energyDb(null.output,0)>-85.f||energyDb(null.output,1)>-85.f)return Result::fail("FX1 parallel reference did not cancel");
    {
        auto limiter=insert(*left,fx::Kind::limiter),saturation=insert(*right,fx::Kind::saturation);
        if(!limiter||!saturation||!set(*limiter,"bypass",1)||!set(*saturation,"bypass",1)||!set(*saturation,"quality",2))
            return Result::fail("FX1 latency fixture setup");
    }
    auto silentKey=edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    if(!silentKey)return Result::fail("FX1 silent detector track");
    const auto silentId=silentKey->itemID;
    {
        auto compressor=insert(*left,fx::Kind::compressor);
        auto* comp=dynamic_cast<fx::Effect<fx::Kind::compressor>*>(compressor.get());
        if(!comp||!set(*comp,"threshold",-55)||!set(*comp,"ratio",12)||!set(*comp,"attack",.1f)||!set(*comp,"knee",0))
            return Result::fail("FX1 sidechain fixture");
        // With no assigned external source, main input must drive compression.
        auto internal=device.capture(*edit);
        if(energyDb(internal.output,0)<-45.f)return Result::fail("U2.4.1 compressor internal detector did not alter main path");
        if(!set(*comp,"bypass",1))return Result::fail("U2.4.1 compressor bypass setup");
        auto bypassed=device.capture(*edit);
        if(energyDb(bypassed.output,0)>-75.f)return Result::fail("U2.4.1 compressor bypass did not preserve reference");
        if(!set(*comp,"bypass",0))return Result::fail("U2.4.1 compressor re-enable");
        // Compare a silent external key with the active right-track key.
        if(!comp->selectSidechain(silentId))return Result::fail("FX1 silent sidechain routing");
        auto silent=device.capture(*edit);
        if(energyDb(silent.output,0)>-75.f)return Result::fail("FX1 silent external key did not preserve the parallel null");
        if(!comp->selectSidechain(rightId)||comp->getNumWires()!=4)
            return Result::fail("FX1 sidechain wiring");
        auto triggered=device.capture(*edit);
        if(energyDb(triggered.output,0)<-45.f)return Result::fail("FX1 sidechain did not alter main path");
        if(!comp->selectSidechain(silentId))return Result::fail("FX1 restore silent key");
    }
    const auto aligned=device.capture(*edit);
    if(energyDb(aligned.output,0)>-75.f||energyDb(aligned.output,1)>-75.f)
        return Result::fail("FX1 hosted plug-in delay compensation did not align bypass paths: "+juce::String(energyDb(aligned.output,0),2)+" dBFS");
    if(!te::EditFileOperations(*edit).writeToFile(temporary.getFile(),false))return Result::fail("FX1 save");
    left=nullptr;right=nullptr;silentKey=nullptr;
    edit.reset();edit=te::loadEditFromFile(engine,temporary.getFile());
    if(!edit)return Result::fail("FX1 reopen");
    auto* l=te::findAudioTrackForID(*edit,leftId);auto* r=te::findAudioTrackForID(*edit,rightId);
    if(!l||!r)return Result::fail("FX1 track identity");
    bool lim=false,sat=false,sidechain=false;
    for(auto* p:l->pluginList.getPlugins())if(p->getPluginType()==fx::id(fx::Kind::compressor))sidechain=p->getSidechainSourceID()==silentId&&p->getNumWires()==4;
    if(!sidechain)return Result::fail("FX1 persisted sidechain source and channel wires");
    for(auto* p:l->pluginList.getPlugins())if(p->getPluginType()==fx::id(fx::Kind::limiter))
        for(auto* a:p->getAutomatableParameters())if(a->paramID=="bypass"&&a->getCurrentValue()>.5f)lim=true;
    for(auto* p:r->pluginList.getPlugins())if(p->getPluginType()==fx::id(fx::Kind::saturation))
        for(auto* a:p->getAutomatableParameters())if(a->paramID=="quality"&&std::abs(a->getCurrentValue()-2.f)<.001f)sat=true;
    if(!lim||!sat)return Result::fail("FX1 parameter recall");
    auto recalled=device.capture(*edit);
    if(energyDb(recalled.output,0)>-75.f||energyDb(recalled.output,1)>-75.f)return Result::fail("FX1 recalled latency alignment");
    return Result::ok();
}

}

int runFxHostedTest()
{
    const auto result=verifyFxHosted();
    if(result.failed())fprintf(stderr,"Studio FX1 hosted test failed: %s\n",result.getErrorMessage().toRawUTF8());
    else fprintf(stdout,"FX1 registration, editor construction, preset ranges, latency alignment and recall passed.\n");
    return result.wasOk()?0:1;
}

int runSpatialRoutingTest()
{
    auto result = verify();
    if (result.wasOk()) result = verifySignal();
    if (result.wasOk()) result = verifySourceInsert();
    if (result.wasOk()) result = verifyPhysicalStage();
    if (result.wasOk()) result = verifyConvolutionInsert();
    if (result.failed()) fprintf (stderr, "Studio spatial routing test failed: %s\n", result.getErrorMessage().toRawUTF8());
    else fprintf (stdout, "Tracktion room routing, audible stereo wet signal, meters, depth, solo, bypass, project reopen, native inserts, physical Stage, microphone mixer and offline export passed.\n");
    return result.wasOk() ? 0 : 1;
}
}
