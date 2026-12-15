// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "UniversalInstrumentCatalog.h"
#include "InstrumentProfile.h"

namespace studio::notation
{
// A review returns a catalog concept and a profile element. It never exposes
// a MIDI binding or edits the written score, performance or device.
struct TechniqueReview
{
    enum class State { unknown, notationOnly, unassigned, ambiguous, namedEvent, manualExpression, invalidOverride, review };
    State state = State::unknown;
    juce::String semantic, profileElement;
};

enum class WrittenInstruction { technique, slur, dynamic, hairpin, pedal };

struct ReviewOptions
{
    juce::String chosenProfileElement;
    bool notationOnly = false;
    // The caller sets this after checking the relevant channel and playback interval.
    bool hasManualExpression = false;
};

inline TechniqueReview reviewInstruction (const designer::Catalog& catalog,
                                          const designer::Profile& profile,
                                          const juce::ValueTree& note,
                                          int channel, WrittenInstruction instruction,
                                          const juce::String& label, const ReviewOptions& options = {})
{
    using State = TechniqueReview::State;
    if (note.hasProperty ("studioNoteSwitch") || note.hasProperty ("studioPerformanceElement")
        || note.hasProperty ("studioNoteArticulationId"))
        return { State::namedEvent, {}, {} };
    if (options.hasManualExpression) return { State::manualExpression, {}, {} };

    // A written contour or dynamic level alone cannot determine a device
    // envelope. A slur can be purely notational unless the composer elects
    // an explicit legato binding.
    if (options.notationOnly || instruction == WrittenInstruction::dynamic || instruction == WrittenInstruction::hairpin
        || (instruction == WrittenInstruction::slur && options.chosenProfileElement.isEmpty()))
        return { State::notationOnly, {}, {} };
    if (channel < 1 || channel > 16 || profile.validate().failed()
        || ! catalog.instrument (profile.instrument).isObject()) return {};
    const auto name = instruction == WrittenInstruction::slur ? juce::String ("Legato") : label;
    const auto id = catalog.exactTechnique (name);
    if (id.isEmpty() || ! catalog.technique (id).isObject()) return {};
    if (instruction == WrittenInstruction::pedal && id != "keyboard.sustain-pedal") return {};

    const designer::Element* found = nullptr;
    for (const auto& element : profile.elements)
    {
        if (element.kind != "articulation" || element.semantic != id) continue;
        if (options.chosenProfileElement.isNotEmpty() && options.chosenProfileElement != element.id) continue;
        if (found) return { State::ambiguous, id, {} };
        found = &element;
    }
    if (! found || found->binding.type == "unassigned"
        || found->binding.resolvedChannel (profile.channel) != channel)
        return { options.chosenProfileElement.isEmpty() ? State::unassigned : State::invalidOverride, id, {} };
    return { State::review, id, found->id };
}

inline TechniqueReview reviewMark (const designer::Catalog& catalog,
                                   const designer::Profile& profile,
                                   const juce::ValueTree& note, int channel)
{
    return reviewInstruction (catalog, profile, note, channel, WrittenInstruction::technique,
                              note["studioWrittenArt"].toString());
}
}
