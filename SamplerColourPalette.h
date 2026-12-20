// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::sampler::samplerColours
{
// Carbon / Ice, shared by the Studio-hosted and standalone sampler.
// Ice blue marks selection and focus. Lilac is reserved for keyswitches
// and the matching ordered markers. Playable but unselected keys are slate.
inline const juce::Colour canvas { 0xff191d23 };
inline const juce::Colour panel { 0xff232831 };
inline const juce::Colour control { 0xff313844 };
inline const juce::Colour divider { 0xff3a4554 };
inline const juce::Colour text { 0xffedf2fa };
inline const juce::Colour secondary { 0xffb5c0d2 };
inline const juce::Colour action { 0xff9bc7ff };
inline const juce::Colour focus { 0xff9bc7ff };
inline const juce::Colour selected { 0xff25384d };
inline const juce::Colour rail { 0xff11141a };
inline const juce::Colour warning { 0xfff2ca88 };
inline const juce::Colour keyswitch { 0xffe2b8f6 };
inline const juce::Colour keyswitchDark { 0xff806397 };
inline const juce::Colour playable { 0xffa8b8cc };
inline const juce::Colour playableDark { 0xff293440 };
inline const juce::Colour whiteKey { 0xffd0d9e6 };
inline const juce::Colour ink { 0xff181f2a };
inline const juce::Colour subtle { 0xff8997aa };
inline const juce::Colour header { 0xff252d38 };
inline const juce::Colour inset { 0xff151920 };
inline const juce::Colour raised { 0xff2b3441 };
inline const juce::Colour outline { 0xff4d596a };
inline const juce::Colour stroke { 0xff627084 };
inline const juce::Colour hover { 0xff394758 };
inline const juce::Colour selectionTop { 0xff304e72 };
inline const juce::Colour selectionBottom { 0xff233750 };
inline const juce::Colour metalLight { 0xff7a899a };
inline const juce::Colour metalDark { 0xff343d49 };
inline const juce::Colour metalRim { 0xff8797aa };
inline const juce::Colour knobLight { 0xff66788c };
inline const juce::Colour knobDark { 0xff28323f };
inline const juce::Colour thumbTop { 0xffc0d8f6 };
inline const juce::Colour thumbBottom { 0xff7796bd };
inline const juce::Colour zoneA { 0xff354150 };
inline const juce::Colour zoneB { 0xff3e4a59 };
inline const juce::Colour zoneC { 0xff4b4658 };
inline const juce::Colour zoneD { 0xff465160 };
}
