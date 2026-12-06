// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include <functional>

#if JUCE_MAC
// 0 = undetermined, 1 = granted, 2 = denied/restricted. Reading status
// never requests access. Only the explicit user action calls request.
int studioAudioInputAuthorization();
void studioRequestAudioInputPermission (std::function<void(bool)>);
#endif

namespace studio::audioStartup
{
inline constexpr auto rememberedInputKey = "studio.audio.rememberedInputSetup";

inline bool inputAuthorized()
{
   #if JUCE_MAC
    return studioAudioInputAuthorization() == 1;
   #else
    return true;
   #endif
}
inline juce::String inputName (const juce::XmlElement& xml)
{
    const auto legacy = xml.getStringAttribute ("audioDeviceName");
    return legacy.isNotEmpty() ? legacy : xml.getStringAttribute ("audioInputDeviceName");
}
inline bool hasInput (const juce::XmlElement& xml)
{
    return inputName (xml).isNotEmpty() && (! xml.hasAttribute ("audioDeviceInChans")
        || xml.getStringAttribute ("audioDeviceInChans").containsChar ('1'));
}
inline void suppressInput (juce::XmlElement& xml)
{
    if (const auto legacy = xml.getStringAttribute ("audioDeviceName"); legacy.isNotEmpty())
    {
        xml.setAttribute ("audioOutputDeviceName", legacy);
        xml.removeAttribute ("audioDeviceName");
    }
    xml.setAttribute ("audioInputDeviceName", "");
    xml.setAttribute ("audioDeviceInChans", "0");
}
inline bool review()
{
    juce::XmlElement saved ("DEVICESETUP");
    saved.setAttribute ("audioInputDeviceName", "Microphone");
    saved.setAttribute ("audioOutputDeviceName", "Headphones");
    saved.setAttribute ("audioDeviceInChans", "11");
    saved.setAttribute ("audioDeviceOutChans", "11");
    saved.setAttribute ("audioDeviceRate", 48000);
    saved.setAttribute ("audioDeviceBufferSize", 256);
    saved.createNewChildElement ("MIDIINPUT")->setAttribute ("name", "Keyboard");
    if (! hasInput (saved)) return false;
    auto copy = saved;
    suppressInput (copy);
    if (hasInput (copy) || ! copy.getStringAttribute ("audioInputDeviceName").isEmpty()
        || copy.getStringAttribute ("audioDeviceInChans") != "0"
        || copy.getStringAttribute ("audioOutputDeviceName") != "Headphones"
        || copy.getStringAttribute ("audioDeviceOutChans") != "11"
        || copy.getIntAttribute ("audioDeviceRate") != 48000
        || copy.getIntAttribute ("audioDeviceBufferSize") != 256
        || copy.getChildByName ("MIDIINPUT") == nullptr
        || ! hasInput (saved)) return false;
    juce::XmlElement legacy ("DEVICESETUP");
    legacy.setAttribute ("audioDeviceName", "Interface");
    suppressInput (legacy);
    return ! legacy.hasAttribute ("audioDeviceName") && ! hasInput (legacy)
        && legacy.getStringAttribute ("audioOutputDeviceName") == "Interface";
}
}
