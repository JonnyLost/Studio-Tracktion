// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StudioSynth.h"
#include "StudioSampler.h"
#include "StudioInstrumentCatalogData.h"
#include "UniversalInstrumentCatalog.h"
#include <map>

namespace studio::notation
{
struct ScorePart
{
    const char* musicalId;
    const char* preset;
    const char* clef = "G";
    int transpose = 0;
    const char* label = "";
};
inline std::vector<ScorePart> scoreParts (const juce::String& preset)
{
    using Part = ScorePart;
    const Part flute {"flutes.concert-flute", "physical:underscore-hollow-reed-air"};
    const Part violin {"bowed-strings.violin", "physical:strings-bow-resonance"};
    const Part viola {"bowed-strings.viola", "physical:strings-rosin-edge", "C"};
    const Part cello {"bowed-strings.cello", "physical:strings-soft-bow", "F"};
    const Part trumpet {"brass.trumpet-in-b-flat", "physical:brass-bright-fanfare", "G", 2};
    const Part horn {"brass.french-horn", "physical:brass-mellow-horn", "G", 7};
    const Part trombone {"brass.tenor-trombone", "physical:brass-open-brass", "F"};
    const Part tuba {"brass.bass-tuba", "physical:brass-open-brass", "F"};
    const Part oboe {"double-reeds.oboe","physical:winds-bright-oboe"};
    const Part clarinet {"single-reeds.clarinet-in-b-flat","physical:winds-dark-clarinet","G",2};
    const Part bassoon {"double-reeds.bassoon","physical:winds-reed-chamber","F"};
    std::vector<Part> parts;
    if (preset == "flute") parts = { flute };
    if (preset == "piano")
        parts = { {"keyboards.grand-piano", "physical:keys-felt-hammer", "G", 0, "Piano upper"},
                  {"keyboards.grand-piano", "physical:keys-felt-hammer", "F", 0, "Piano lower"} };
    const Part doubleBass {"bowed-strings.double-bass", "physical:strings-soft-bow", "F", 0, "Double Bass"};
    if (preset == "winds") parts = { flute, oboe, clarinet, horn, bassoon };
    if (preset == "film") parts = { flute, clarinet, horn, violin, viola, cello, doubleBass,
                                    {"keyboards.grand-piano", "physical:keys-felt-hammer", "G", 0, "Piano"} };
    if (preset == "quartet") parts = { violin, violin, viola, cello };
    if (preset == "brass") parts = { trumpet, trumpet, horn, trombone, tuba };
    if (preset == "chamber") parts = { flute, oboe, clarinet, horn, violin, violin, viola, cello };
    if (preset == "strings") parts = { violin, violin, viola, cello, doubleBass };
    const Part piccolo {"flutes.piccolo", "physical:underscore-hollow-reed-air", "G", -12, "Piccolo"};
    if (preset == "band")
        parts = { piccolo, flute, oboe, clarinet, clarinet, bassoon,
                  {"single-reeds.alto-saxophone", "physical:winds-dark-clarinet", "G", 9},
                  horn, trumpet, trumpet, trombone, tuba, {"drums.timpani", "physical:percussion-low-timpani", "F"} };
    if (preset == "choir")
        parts = { {"voices.soprano-choir", "fm:factory.fm.pad.halo-choir"},
                  {"voices.alto-choir", "fm:factory.fm.pad.halo-choir"},
                  {"voices.tenor-choir", "fm:factory.fm.pad.halo-choir", "F"},
                  {"voices.bass-choir", "fm:factory.fm.pad.halo-choir", "F"} };
    if (preset == "orchestra") parts = { piccolo, flute, oboe, clarinet, bassoon, horn, horn, trumpet, trombone, tuba,
                                       {"drums.timpani", "physical:percussion-low-timpani", "F"},
                                       violin, violin, viola, cello, doubleBass };
    return parts;
}

inline juce::Result loadScoreCatalog (designer::Catalog& instruments)
{
    int bytes = 0;
    const auto* data = StudioInstrumentCatalogData::getNamedResource (StudioInstrumentCatalogData::namedResourceList[0], bytes);
    return data ? instruments.load (juce::String::fromUTF8 (data, bytes))
                : juce::Result::fail ("The Universal Instrument catalog is unavailable.");
}

inline juce::String scorePartLabel (const designer::Catalog& catalog, const ScorePart& part)
{
    if (*part.label) return part.label;
    const auto label = catalog.instrument (part.musicalId)["name"].toString();
    return label.isNotEmpty() ? label : juce::String (part.musicalId);
}

using ScoreInstruments = std::map<int, sampler::Instrument>;

inline juce::Result createScore (tracktion::Edit& edit, const juce::var& request, ScoreInstruments prepared = {})
{
    namespace te = tracktion;
    using namespace juce;
    const auto preset = request["template"].toString();
    const auto parts = scoreParts (preset);
    const auto name = request["name"].toString().trim().substring (0, 120);
    const auto bars = (int) request["bars"];
    const auto numerator = (int) request["numerator"], denominator = (int) request["denominator"];
    const auto bpm = (double) request["bpm"];
    const auto fifths = (int) request["key"];
    if (parts.empty() || name.isEmpty() || bars < 1 || bars > 128 || ! std::isfinite (bpm) || bpm < 30 || bpm > 300
        || fifths < -7 || fifths > 7 || ! ((denominator == 4 && numerator >= 2 && numerator <= 4)
                                      || (denominator == 8 && numerator == 6)))
        return Result::fail ("Enter a valid title, ensemble, meter, key, tempo and measure count.");

    for (auto* track : te::getClipTracks (edit))
        if (! track->getClips().isEmpty())
            return Result::fail ("Create an empty Studio project before starting a new score.");
    for (auto* track : te::getAudioTracks (edit))
        for (auto* slot : track->getClipSlotList().getClipSlots())
            if (slot->getClip() != nullptr)
                return Result::fail ("Create an empty Studio project before starting a new score.");
    const auto hasAutomation = [] (const auto& self, const ValueTree& node) -> bool
    {
        if (node.hasType ("AUTOMATIONCURVE") && node.getChildWithName ("POINT").isValid()) return true;
        for (const auto& child : node)
            if (self (self, child)) return true;
        return false;
    };
    if (hasAutomation (hasAutomation, edit.state))
        return Result::fail ("Create an empty Studio project before starting a new score.");
    if (edit.state.getChildWithName ("STUDIO_COMPOSED_SCORE").isValid()
        || edit.state.getChildWithName ("STUDIO_NOTATION_SCORE").isValid()
        || edit.tempoSequence.getTempos().size() != 1 || edit.tempoSequence.getTimeSigs().size() != 1)
        return Result::fail ("An existing score or tempo map is already present.");

    designer::Catalog instruments;
    if (loadScoreCatalog (instruments).failed())
        return Result::fail ("The Universal Instrument catalog is unavailable.");
    const auto& sounds = synth::catalog().sounds;
    std::vector<const synth::FactorySound*> presets;
    for (const auto& part : parts)
    {
        const auto sound = std::find_if (sounds.begin(), sounds.end(), [&] (const auto& entry) { return entry.id == part.preset; });
        if (sound == sounds.end() || ! instruments.instrument (part.musicalId).isObject())
            return Result::fail ("A catalog instrument or native synth sound is unavailable.");
        presets.push_back (&*sound);
    }

    auto& undo = edit.getUndoManager();
    undo.beginNewTransaction ("Create notation score");
    const auto fail = [&]
    {
        undo.undoCurrentTransactionOnly();
        edit.tempoSequence.updateTempoData();
        undo.beginNewTransaction();
        return Result::fail ("Studio could not create the score tracks. No score was added.");
    };
    const te::BeatPosition zero;
    auto& tempo = edit.tempoSequence.getTempoAt (zero);
    tempo.set (zero, bpm, tempo.getCurve(), false);
    auto& signature = edit.tempoSequence.getTimeSigAt (zero);
    signature.numerator = numerator;
    signature.denominator = denominator;
    edit.tempoSequence.updateTempoData();
    const auto end = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (bars * 4.0 * numerator / denominator));
    ValueTree model ("STUDIO_COMPOSED_SCORE");
    model.setProperty ("version", 1, nullptr);
    model.setProperty ("id", Uuid().toString(), nullptr);
    model.setProperty ("name", name, nullptr);
    model.setProperty ("fifths", fifths, nullptr);
    for (const auto* key : {"subtitle","composer","copyright"})
        model.setProperty (key, request[key].toString().trim().substring (0, 160), nullptr);

    std::map<String,int> repetitions;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const auto& part = parts[i];
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (! track) return fail();
        String label = scorePartLabel (instruments, part);
        if (const int repeat = ++repetitions[label]; repeat > 1) label += " " + String (repeat);
        track->setName (label);
        track->state.setProperty ("studioNotationInstrument", part.musicalId, &undo);
        track->state.setProperty ("studioNotationClef", part.clef, &undo);
        track->state.setProperty ("studioNotationTranspose", part.transpose, &undo);
        if (preset == "piano")
            track->state.setProperty ("studioNotationBrace", "Piano", &undo);
        if (auto choice = prepared.find ((int) i); choice != prepared.end())
        {
            auto plugin = edit.getPluginCache().createNewPlugin (sampler::Plugin::xmlTypeName, {});
            auto* native = dynamic_cast<sampler::Plugin*> (plugin.get());
            if (! native) return fail();
            native->commitImport (std::move (choice->second), false);
            track->pluginList.insertPlugin (plugin, 0, nullptr);
        }
        else
        {
            auto plugin = edit.getPluginCache().createNewPlugin (synth::Plugin::xmlTypeName, {});
            auto* instrument = dynamic_cast<synth::Plugin*> (plugin.get());
            if (! instrument || instrument->selectFactory (*presets[i]).failed()) return fail();
            track->pluginList.insertPlugin (plugin, 0, nullptr);
        }
        if (! track->insertMIDIClip (label, { {}, end }, nullptr)) return fail();
    }
    edit.state.addChild (model, -1, &undo);
    undo.beginNewTransaction();
    return Result::ok();
}
}
