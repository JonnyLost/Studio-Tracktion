// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerEditor.h"
#include "StudioAudioStartup.h"
#include "StudioUI.h"

namespace studio::sampler::authoring
{
using namespace juce;
namespace te = tracktion;
inline constexpr auto name = "Studio Sampler";
inline constexpr auto executable = "StudioSampler";
inline constexpr auto studioPrefsName = "Studio 0.1";

inline File libraryDirectory()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory)
        .getChildFile (studioPrefsName).getChildFile ("Imported Instruments");
}

struct AudioBehaviour final : te::EngineBehaviour
{
    explicit AudioBehaviour (bool useHardware) : hardware (useHardware) {}
    bool shouldOpenAudioInputByDefault() override { return false; }
    bool autoInitialiseDeviceManager() override { return hardware; }
    bool hardware;
};

struct AppSettings final : te::PropertyStorage
{
    explicit AppSettings (File overrideDirectory) : PropertyStorage (name), directory (std::move (overrideDirectory)) {}
    File getAppPrefsFolder() override { return directory == File() ? PropertyStorage::getAppPrefsFolder() : directory; }
    std::unique_ptr<XmlElement> getXmlProperty (te::SettingID setting) override
    {
        auto xml = PropertyStorage::getXmlProperty (setting);
        if (setting == te::SettingID::audio_device_setup && xml && xml->hasTagName ("DEVICESETUP"))
            studio::audioStartup::suppressInput (*xml);
        return xml;
    }
    File directory;
};

class Surface final : public Component, private Timer
{
public:
    explicit Surface (bool hardware = true, const File& testFolder = {})
        : engine (std::make_unique<AppSettings> (testFolder), {}, std::make_unique<AudioBehaviour> (hardware))
    {
        addAndMakeVisible (message);
        addAndMakeVisible (midi);
        message.setColour (Label::textColourId, colours::secondary);
        message.setMinimumHorizontalScale (.75f);
        midi.setTitle ("Audition MIDI input");
        midi.setTooltip ("Choose a MIDI keyboard for sampler audition. The on-screen keyboard also works.");
        midi.addItem ("On-screen keyboard only", 1);
        midi.setSelectedId (1, dontSendNotification);
        registerPlugin (engine);
        const auto scratch = (testFolder == File() ? File::getSpecialLocation (File::tempDirectory) : testFolder)
            .getNonexistentChildFile ("Studio Sampler Audition", ".tracktionedit");
        edit = te::createEmptyEdit (engine, scratch);
        if (edit)
        {
            const auto tracks = te::getAudioTracks (*edit);
            track = tracks.isEmpty() ? edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr)
                                    : te::AudioTrack::Ptr (tracks.getFirst());
            if (track)
            {
                const auto instance = edit->getPluginCache().createNewPlugin (Plugin::xmlTypeName, {});
                if (auto* sampler = dynamic_cast<Plugin*> (instance.get()))
                {
                    track->pluginList.insertPlugin (instance, 0, nullptr);
                    track->getOutput().setOutputToDefaultDevice (false);
                    plugin = sampler;
                    editor = std::make_unique<Editor> (*plugin,
                        testFolder == File() ? libraryDirectory() : testFolder.getChildFile ("Imported Instruments"));
                    editor->restoreView ("1");
                    addAndMakeVisible (*editor);
                    if (hardware)
                    {
                        edit->playInStopEnabled = true;
                        edit->dispatchPendingUpdatesSynchronously();
                        edit->getTransport().ensureContextAllocated (true);
                    }
                }
            }
        }
        message.setText (plugin ? "Build and audition here. Save to Studio keeps the original recordings in place."
                                : "Could not start the native sampler.", dontSendNotification);
        midi.onChange = [this]
        {
            const int index = midi.getSelectedId() - 2;
            wantedDevice = isPositiveAndBelow (index, deviceIds.size()) ? deviceIds[index] : String();
            if (track)
                for (int ch = 1; ch <= 16; ++ch)
                    track->injectLiveMidiMessage (MidiMessage::allSoundOff (ch), {});
            route();
        };
        midi.setEnabled (plugin != nullptr && hardware);
        if (plugin && hardware) startTimer (350);
        setSize (1050, 720);
    }

    ~Surface() override
    {
        stopTimer();
        editor.reset();
        track = nullptr;
        edit.reset();
    }

    bool isDirty() const { return plugin != nullptr && plugin->instrument().dirty; }
    void paint (Graphics& g) override { g.fillAll (colours::canvas); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto top = area.removeFromTop (38).reduced (10, 4);
        midi.setBounds (top.removeFromRight (jmin (250, top.getWidth() / 3)));
        message.setBounds (top);
        if (editor) editor->setBounds (area);
    }

   #if STUDIO_SPATIAL_TESTS
    Plugin* testPlugin() const { return plugin; }
   #endif

private:
    void timerCallback() override { route(); }
    void route()
    {
        if (! edit || ! track) return;
        const auto devices = engine.getDeviceManager().getMidiInDevices();
        StringArray ids, labels;
        for (const auto& input : devices)
            if (input && input->getDeviceType() == te::InputDevice::physicalMidiDevice)
            {
                ids.add (input->getDeviceID());
                labels.add (input->getName());
            }
        if (ids != deviceIds || labels != deviceLabels)
        {
            deviceIds = ids;
            deviceLabels = labels;
            midi.clear (dontSendNotification);
            midi.addItem ("On-screen keyboard only", 1);
            for (int i = 0; i < ids.size(); ++i) midi.addItem (labels[i], i + 2);
            midi.setSelectedId (ids.contains (wantedDevice) ? ids.indexOf (wantedDevice) + 2 : 1, dontSendNotification);
        }

        bool changed = false;
        for (auto* connection : edit->getAllInputDevices())
        {
            auto& input = connection->getInputDevice();
            if (input.getDeviceType() != te::InputDevice::physicalMidiDevice) continue;
            const bool assigned = connection->getTargets().contains (track->itemID);
            const bool use = wantedDevice.isNotEmpty() && input.getDeviceID() == wantedDevice && input.isEnabled();
            if (assigned && ! use)
            {
                connection->removeTarget (track->itemID, nullptr);
                changed = true;
            }
            else if (use && ! assigned && connection->setTarget (track->itemID, true, nullptr, 0))
            {
                input.setMonitorMode (te::InputDevice::MonitorMode::on);
                connection->setRecordingEnabled (track->itemID, true);
                changed = true;
            }
        }
        if (changed)
        {
            edit->dispatchPendingUpdatesSynchronously();
            edit->getTransport().ensureContextAllocated();
        }
        // Enabling can rebuild input instances; do it only after iterating them.
        for (const auto& input : devices)
            if (input && wantedDevice.isNotEmpty() && input->getDeviceID() == wantedDevice && ! input->isEnabled())
            {
                input->setEnabled (true);
                break;
            }
    }

    te::Engine engine;
    std::unique_ptr<te::Edit> edit;
    te::AudioTrack::Ptr track;
    Plugin* plugin = nullptr;
    std::unique_ptr<Editor> editor;
    Label message;
    ComboBox midi;
    StringArray deviceIds, deviceLabels;
    String wantedDevice;
};

class Window final : public DocumentWindow
{
public:
    Window() : DocumentWindow (authoring::name, colours::canvas, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (640, 440, 2400, 1600);
        setContentOwned (new Surface, true);
        centreWithSize (1050, 720);
        setVisible (true);
    }

    void closeButtonPressed() override { requestQuit(); }
    void requestQuit()
    {
        if (confirmingClose) return;
        if (! static_cast<Surface*> (getContentComponent())->isDirty())
        {
            JUCEApplicationBase::quit();
            return;
        }
        confirmingClose = true;
        AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Discard unsaved instrument?",
            "Save the instrument first if you want to use these changes in Studio.",
            "Discard and quit", "Keep editing", this,
            ModalCallbackFunction::create ([safe = Component::SafePointer<Window> (this)] (int result)
            {
                if (safe == nullptr) return;
                safe->confirmingClose = false;
                if (result != 0) JUCEApplicationBase::quit();
            }));
    }

private:
    bool confirmingClose = false;
};
#if STUDIO_SPATIAL_TESTS
inline int roundTripTest()
{
    struct Fixture
    {
        File folder = File::getSpecialLocation (File::tempDirectory)
            .getNonexistentChildFile ("StudioSamplerRoundTrip", "");
        ~Fixture() { folder.deleteRecursively(); }
    } fixture;
    const auto root = fixture.folder;
    const auto out = root.getChildFile ("Imported Instruments");
    if (out.createDirectory().failed()) return 1;
    Array<File> recordings;
    for (const auto fileName : { "Test C4.wav", "Test G4.wav" })
    {
        const auto file = root.getChildFile (fileName);
        std::unique_ptr<OutputStream> stream = file.createOutputStream();
        if (! stream) return 2;
        WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (48000)
            .withNumChannels (1).withBitsPerSample (16));
        AudioBuffer<float> signal (1, 4800);
        for (int i = 0; i < 4800; ++i) signal.setSample (0, i, 0.2f * std::sin (i * 0.055f));
        if (! writer || ! writer->writeFromAudioSampleBuffer (signal, 0, 4800)) return 3;
        recordings.add (file);
    }

    const auto saved = out.getChildFile ("Standalone handoff.studiosampler");
    const auto single = out.getChildFile ("Single fade handoff.studiosampler");
    {
        Surface surface (false, root);
        auto* sampler = surface.testPlugin();
        Instrument instrument;
        String summary;
        if (! sampler || Plugin::prepareImport ({}, recordings, true, instrument, summary).failed()
            || instrument.zones.size() != 2) return 4;
        instrument.name = "Standalone handoff";
        auto& a = instrument.zones[0].mapping;
        a.loop = true; a.loopStart = 120; a.loopEnd = 2400;
        a.soft = 15; a.hard = 93; a.gainDb = -3.75f;
        a.controllerFades[0] = { 74, 12, 117, true };
        const auto& b = instrument.zones[1].mapping;
        if (a.root == b.root || a.low > a.root || a.high < a.root) return 5;
        sampler->commitImport (instrument);
        if (sampler->savePreset (single).failed()) return 9;
        a.controllerFades[1] = { 74, 4, 40, false };
        a.controllerFades[7] = { 1, 100, 127, false };
        sampler->commitImport (std::move (instrument));
        if (sampler->savePreset (saved).failed() || surface.isDirty()) return 6;
    }
    // The standalone edit is gone. Reopen via Studio's existing preset reader.
    Instrument previous;
    if (Plugin::preparePreset(single, {}, previous).failed() || previous.zones.size() != 2
        || previous.zones[0].mapping.controllerFades[0] != ControllerCrossfade { 74, 12, 117, true }
        || previous.zones[0].mapping.controllerFades[1].number != -1) return 10;
    Instrument reopened;
    if (Plugin::preparePreset (saved, {}, reopened).failed() || reopened.name != "Standalone handoff"
        || reopened.zones.size() != 2 || reopened.zones[0].file != recordings[0]
        || reopened.zones[1].file != recordings[1]
        || ! reopened.zones[0].mapping.sample || ! reopened.zones[1].mapping.sample) return 7;
    const auto& a = reopened.zones[0].mapping;
    return a.loop && a.loopStart == 120 && a.loopEnd == 2400
        && a.soft == 15 && a.hard == 93 && a.gainDb == -3.75f
        && a.controllerFades[0].number == 74 && a.controllerFades[0].low == 12
        && a.controllerFades[0].high == 117 && a.controllerFades[0].falling
        && a.controllerFades[1] == ControllerCrossfade { 74, 4, 40, false }
        && a.controllerFades[7] == ControllerCrossfade { 1, 100, 127, false }
        && a.controllerFades[6].number == -1
        && reopened.zones[1].mapping.controllerFades[0].number == -1 ? 0 : 8;
}
#endif
}
