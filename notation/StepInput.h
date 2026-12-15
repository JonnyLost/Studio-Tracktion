// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PianoRoll.h"
#include <array>
#include <memory>
#include <vector>

namespace studio::notation
{
// Uses Tracktion's enabled inputs. The device callback records only bounded
// note state. The notation timer consumes complete chords on the message thread.
class StepInput final : private te::PhysicalMidiInputDevice::Listener
{
public:
    ~StepInput() override { stop(); }
    bool start (te::DeviceManager& manager)
    {
        stop();
        for (const auto& device : manager.getMidiInDevices())
            if (auto midi = std::dynamic_pointer_cast<te::PhysicalMidiInputDevice> (device); midi && midi->isEnabled())
            {
                devices.push_back (midi);
                midi->addListener (this);
            }
        return ! devices.empty();
    }

    void stop()
    {
        for (const auto& device : devices) device->removeListener (this);
        devices.clear();
        const juce::SpinLock::ScopedLockType lock (mutex);
        reset();
    }

    bool active() const { return ! devices.empty(); }

    juce::Array<juce::var> take (double now)
    {
        std::array<int,128> chord;
        {
            const juce::SpinLock::ScopedLockType lock (mutex);
            if (count == 0 || now - lastEvent < (held == 0 ? 35.0 : 180.0)) return {};
            chord = velocity;
            reset();
        }
        juce::Array<juce::var> result;
        for (int pitch = 0; pitch < 128; ++pitch)
            if (const int value = chord[(size_t) pitch]; value != 0)
            {
                juce::var note (new juce::DynamicObject());
                note.getDynamicObject()->setProperty ("pitch", pitch);
                note.getDynamicObject()->setProperty ("velocity", value);
                result.add (std::move (note));
            }
        return result;
    }

   #if STUDIO_SPATIAL_TESTS
    void injectTestNote (const juce::MidiMessage& midi) { handleIncomingMidiMessage (midi); }
   #endif

private:
    juce::SpinLock mutex;
    std::array<int,128> velocity {};
    std::array<bool,128> down {};
    int held = 0, count = 0;
    double lastEvent = 0;
    std::vector<std::shared_ptr<te::PhysicalMidiInputDevice>> devices;

    void reset()
    {
        velocity.fill (0);
        down.fill (false);
        held = count = 0;
    }

    void handleIncomingMidiMessage (const juce::MidiMessage& midi) override
    {
        if (! midi.isNoteOnOrOff()) return;
        const juce::SpinLock::ScopedTryLockType lock (mutex);
        if (! lock.isLocked()) return;
        const auto pitch = (size_t) midi.getNoteNumber();
        if (midi.isNoteOn())
        {
            if (velocity[pitch] == 0 && count >= 12) return;
            if (velocity[pitch] == 0) ++count;
            velocity[pitch] = midi.getVelocity();
            if (! down[pitch]) { down[pitch] = true; ++held; }
        }
        else
        {
            if (! down[pitch]) return;
            down[pitch] = false;
            --held;
        }
        lastEvent = juce::Time::getMillisecondCounterHiRes();
    }
};
}
