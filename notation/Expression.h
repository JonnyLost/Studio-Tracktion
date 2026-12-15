// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "NoteArticulations.h"
#include "UniversalInstrumentCatalog.h"
#include "StudioInstrumentCatalogData.h"

namespace studio::notation
{
using namespace juce;
namespace te = tracktion;
inline constexpr auto techniqueOwned = "studioNotationGeneratedTechnique";
inline constexpr auto techniqueBinding = "studioNotationTechniqueBinding";

// These marks have a sustained technique meaning. One-note accents and
// staccato must not leave a latching sampler in a different state.
inline bool sustainedTechnique (const String& mark)
{
    return StringArray { "pizzicato", "arco", "con sordino", "senza sordino", "tremolo" }.contains (mark);
}
inline String techniqueToken (const sampler::Plugin& plugin, const ArticulationMapping& a)
{
    const auto& model = plugin.instrument();
    return JSON::toString (var (Array<var> { model.name, model.preset, model.sourceLibrary, model.sourceInstrument,
        a.id, a.name, a.channel, a.number, a.value }), true);
}
inline const ArticulationMapping* resolveWrittenTechnique (const designer::Catalog& catalog,
    const sampler::Plugin& plugin, const std::vector<ArticulationMapping>& available, const ValueTree& state)
{
    const auto mark = state["studioWrittenArt"].toString();
    if (! sustainedTechnique (mark)) return nullptr;
    const auto binding = state[techniqueBinding].toString();
    const auto semantic = catalog.exactTechnique (mark);
    const ArticulationMapping* match = nullptr;
    for (const auto& a : available)
    {
        const bool exact = binding.isNotEmpty() ? binding == techniqueToken (plugin, a)
            : a.name.trim().equalsIgnoreCase (mark) ||
                (semantic.isNotEmpty() && catalog.exactTechnique (a.name) == semantic);
        if (! exact) continue;
        if (match) return nullptr; // Never guess between two authored groups.
        match = &a;
    }
    return match;
}
inline Result applyWrittenTechniques (te::MidiClip& clip, UndoManager& undo, bool apply)
{
    if (! designer::supportedPerformanceClip (clip))
        return Result::fail ("Use a linear, unmuted MIDI region.");
    auto& seq = clip.getSequence();
    std::vector<ValueTree> owned;
    for (auto* note : seq.getNotes())
        if (! noteart::generated (note->state) && (bool) note->state[techniqueOwned])
            owned.push_back (note->state);
    std::vector<std::pair<ValueTree, ArticulationMapping>> plan;
    if (apply)
    {
        auto* plugin = noteart::nativeSampler (clip);
        auto* track = clip.getAudioTrack();
        if (! plugin || ! track || track->getClips().size() != 1)
            return Result::fail ("Apply techniques currently requires one linear region on a native sampler track.");
        const auto available = noteart::mappings (clip);
        if (available.empty()) return Result::fail ("This instrument has no verified native note switches.");
        designer::Catalog catalog;
        int bytes = 0;
        const auto* data = StudioInstrumentCatalogData::getNamedResource (StudioInstrumentCatalogData::namedResourceList[0], bytes);
        if (! data || catalog.load (String::fromUTF8 (data, bytes)).failed())
            return Result::fail ("The Universal Instrument catalog is unavailable.");
        const int channel = clip.getMidiChannel().getChannelNumber();
        std::map<double, std::vector<te::MidiNote*>> onsets;
        for (auto* note : seq.getNotes())
        {
            if (noteart::generated (note->state)) continue;
            if (designer::isNamedEvent (note->state) || plugin->authoredSwitchForInput (channel, note->getNoteNumber()) >= 0)
                return Result::fail ("Manual keyswitches are preserved. Use a region without manual switches.");
            if (noteart::assigned (note->state) && ! (bool) note->state[techniqueOwned])
                return Result::fail ("Existing Piano Roll articulation assignments are preserved.");
            const double beat = note->getStartBeat().inBeats();
            if (! designer::fits (clip, beat)) return Result::fail ("A note is outside the playable region.");
            onsets[beat].push_back (note);
        }
        const ArticulationMapping* active = nullptr;
        for (const auto& [beat, notes] : onsets)
        {
            (void) beat;
            const ArticulationMapping* at = nullptr;
            for (auto* note : notes)
            {
                const auto mark = note->state["studioWrittenArt"].toString();
                if (! sustainedTechnique (mark)) continue;
                const auto* candidate = resolveWrittenTechnique (catalog, *plugin, available, note->state);
                if (! candidate)
                    return Result::fail ("No unique verified mapping for " + mark + ". Choose its authored group in the palette.");
                if (at && *at != *candidate)
                    return Result::fail ("Different technique markings at the same onset need separate tracks.");
                at = candidate;
            }
            if (at) active = at;
            if (! active)
                return Result::fail ("Mark the first sounding note with its starting technique before applying.");
            for (auto* note : notes) plan.emplace_back (note->state, *active);
        }
        if (plan.empty()) return Result::fail ("Enter music and a written technique first.");
    }
    if (owned.empty() && plan.empty()) return Result::fail ("No notation-generated techniques to clear.");
    undo.beginNewTransaction (apply ? "Apply written techniques" : "Clear written techniques");
    for (auto state : owned) noteart::assign (state, nullptr, &undo);
    for (const auto& [state, mapping] : plan)
    {
        auto mutableState = state; // ValueTree handle shares the original node.
        noteart::assign (mutableState, &mapping, &undo);
        mutableState.setProperty (techniqueOwned, true, &undo);
    }
    if (const auto result = noteart::rebuild (clip, &undo); result.failed())
    {
        undo.undoCurrentTransactionOnly();
        undo.beginNewTransaction();
        return result;
    }
    undo.beginNewTransaction();
    return Result::ok();
}
}
