// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "UniversalInstrumentCatalog.h"
#include "InstrumentProfile.h"

namespace studio::notation
{
// Review only. An exact concept is not a MIDI assignment. No note number,
// controller value or audition message can leave this boundary.
struct TechniqueReview
{
    enum class State { unknown, unassigned, ambiguous, namedEvent, review };
    State state = State::unknown;
    juce::String semantic, profileElement;
};

inline TechniqueReview reviewMark (const designer::Catalog& catalog,
                                  const designer::Profile& profile,
                                  const juce::ValueTree& note, int channel)
{
    using State = TechniqueReview::State;
    if (note.hasProperty ("studioNoteSwitch") || note.hasProperty ("studioPerformanceElement")
        || note.hasProperty ("studioNoteArticulationId"))
        return { State::namedEvent, {}, {} };
    if (profile.validate().failed() || ! catalog.instrument (profile.instrument).isObject()) return {};
    const auto id = catalog.exactTechnique (note["studioWrittenArt"].toString());
    if (id.isEmpty() || ! catalog.technique (id).isObject()) return {};
    const designer::Element* found = nullptr;
    for (const auto& element : profile.elements)
    {
        if (element.kind != "articulation" || element.semantic != id) continue;
        if (found) return { State::ambiguous, id, {} };
        found = &element;
    }
    if (! found || found->binding.type == "unassigned"
        || found->binding.resolvedChannel (profile.channel) != channel)
        return { State::unassigned, id, {} };
    return { State::review, id, found->id };
}
}
