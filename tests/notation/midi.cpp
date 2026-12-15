// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated test of the pinned Tracktion MIDI implementation, no audio devices.
#include <tracktion_engine/tracktion_engine.h>
#include <tracktion_engine/midi/tracktion_MidiList.cpp>
#include <tracktion_engine/selection/tracktion_SelectionManager.cpp>
#include <tracktion_engine/midi/tracktion_SelectedMidiEvents.cpp>
#include <tracktion_engine/utilities/tracktion_CrashTracer.cpp>
#include <juce_graphics/colour/juce_Colour.cpp>
#include "notation/Bridge.h"
#include "tools/notation/TechniqueReview.h"
#include <cassert>
#include <iostream>

int main (int argc, char** argv)
{
    using namespace tracktion;
    using namespace studio::notation;
    assert (argc == 2);
    studio::designer::Catalog catalog;
    assert (catalog.load (juce::File (argv[1]).loadFileAsString()).wasOk());
    studio::designer::Profile profile;
    profile.instrument = "bowed-strings.violin";
    using Decision = TechniqueReview::State;
    juce::ValueTree written ("NOTE");
    written.setProperty ("studioWrittenArt", "staccato", nullptr);
    auto review = [&] { return reviewMark (catalog, profile, written, 1); };
    assert (review().state == Decision::unassigned && review().semantic == "phrasing.staccato");
    // Synthetic, explicit profile binding in a test. Never played.
    profile.elements.push_back ({ juce::Uuid().toString(), "phrasing.staccato", "Short",
                                  "articulation", "button", true, true, { "cc", 1, 22, 80 } });
    const auto unchanged = written.createCopy();
    assert (review().state == Decision::review && review().profileElement == profile.elements[0].id);
    assert (written.isEquivalentTo (unchanged));
    assert (reviewMark (catalog, profile, written, 2).state == Decision::unassigned);
    auto other = profile.elements.front();
    other.id = juce::Uuid().toString();
    profile.elements.push_back (other);
    assert (review().state == Decision::ambiguous);
    written.setProperty ("studioPerformanceElement", "manual", nullptr);
    assert (review().state == Decision::namedEvent);
    using WI = WrittenInstruction;
    auto makeElement = [] (const char* id, const char* label)
    {
        // Mock user-authored binding. The review cannot emit its MIDI value.
        return studio::designer::Element { juce::Uuid().toString(), id, label, "articulation", "button",
                                           true, true, { "cc", 1, 27, 80 } };
    };
    profile.elements.clear();
    const std::pair<const char*, const char*> marks[] {
        { "Pizzicato", "bowed.pizzicato" }, { "Arco", "bowed.arco" },
        { "Staccato", "phrasing.staccato" }, { "Spiccato", "bowed.spiccato" },
        { "Marcato", "phrasing.marcato" }, { "Tremolo bowed", "bowed.tremolo-bowed" },
        { "Con sordino", "bowed.con-sordino" }, { "Senza sordino", "bowed.senza-sordino" },
        { "Legato", "phrasing.legato" }, { "Sustain pedal", "keyboard.sustain-pedal" }
    };
    for (const auto& [label, id] : marks)
        profile.elements.push_back (makeElement (id, label));
    const juce::ValueTree plain ("NOTE");
    const auto profileBefore = profile;
    const auto examine = [&] (WI kind, const char* label, ReviewOptions options = {})
    {
        return reviewInstruction (catalog, profile, plain, 1, kind, label, options);
    };
    for (const auto& [label, id] : marks)
    {
        const auto result = examine (WI::technique, label);
        assert (result.state == Decision::review && result.semantic == id);
    }
    assert (examine (WI::technique, "Tremolo").state == Decision::unknown);
    assert (examine (WI::slur, "slur").state == Decision::notationOnly);
    const auto legato = examine (WI::slur, "slur", { .chosenProfileElement = profile.elements[8].id });
    assert (legato.state == Decision::review && legato.semantic == "phrasing.legato");
    assert (examine (WI::slur, "slur", { .chosenProfileElement = profile.elements[2].id }).state == Decision::invalidOverride);
    assert (examine (WI::dynamic, "mf").state == Decision::notationOnly);
    assert (examine (WI::hairpin, "Crescendo").state == Decision::notationOnly);
    assert (examine (WI::hairpin, "Diminuendo").state == Decision::notationOnly);
    const auto pedal = examine (WI::pedal, "Sustain pedal");
    assert (pedal.state == Decision::review && pedal.semantic == "keyboard.sustain-pedal");
    assert (examine (WI::pedal, "Sustain pedal", { .hasManualExpression = true }).state == Decision::manualExpression);
    assert (examine (WI::technique, "Pizzicato", { .notationOnly = true }).state == Decision::notationOnly);
    assert (profile == profileBefore && plain.getNumProperties() == 0);
    auto ambiguousProfile = profile;
    ambiguousProfile.elements.push_back (makeElement ("phrasing.staccato", "Different short stroke"));
    const auto selectedProfileElement = ambiguousProfile.elements.back().id;
    const auto confirmed = reviewInstruction (catalog, ambiguousProfile, plain, 1, WI::technique, "Staccato",
                                               { .chosenProfileElement = selectedProfileElement });
    assert (confirmed.state == Decision::review && confirmed.profileElement == selectedProfileElement);
    std::cout << "PASS composer overrides, slur policy, exact articulations, pedal and manual-expression protection\n";
    std::cout << "PASS semantic review against " << catalog.techniqueCount() << " techniques\n";
    MidiList seq;
    juce::UndoManager um;
    auto start = BeatPosition::fromBeats (0.03625);
    auto len = BeatDuration::fromBeats (0.853);
    auto* n = seq.addNote (64, start, len, 93, 0, nullptr);
    auto* pulse = seq.addNote (21, {}, BeatDuration::fromBeats (.04), 80, 0, nullptr);
    pulse->state.setProperty ("studioPerformanceElement", "manual", nullptr);
    auto* cc = seq.addControllerEvent (start, 11, 73<<7, nullptr);
    auto* mod = seq.addControllerEvent (start, 1, 99<<7, nullptr);
    const auto original = seq.state.createCopy();
    auto id = juce::Uuid().toString();
    auto state = n->state;
    Note target { start.inBeats()+.25, len.inBeats(), 65 };
    assert (valid (target, 0, 4) && !valid (target, 0, 1));
    assert (!valid ({ 0, .5, 128 }, 0, 4));
    assert (!valid ({ NAN, .5, 60 }, 0, 4));
    assert (!overlaps (target, {0, .1, 65}) && overlaps (target, {.5, .1, 65}));
    um.beginNewTransaction ("Studio Notation");
    n->setStartAndLength (BeatPosition::fromBeats (target.start), n->getLengthBeats(), &um);
    n->setNoteNumber (target.pitch, &um);
    n->state.setProperty ("studioScoreId", id, &um);
    n->state.setProperty ("studioWrittenDynamic", "mf", &um);
    um.beginNewTransaction();
    assert (n->getVelocity()==93 && n->getLengthBeats()==len);
    assert (n->getStartBeat().inBeats()==target.start && n->getNoteNumber()==65);
    assert (cc->getControllerValue()==73<<7 && mod->getControllerValue()==99<<7);
    assert (pulse->state["studioPerformanceElement"].toString()=="manual");
    assert (um.undo() && seq.state.isEquivalentTo (original));
    assert (um.redo() && seq.getNoteFor (state)->getNoteNumber()==65);
    MidiList restored (juce::ValueTree::fromXml (*seq.state.createXml()), nullptr);
    assert (restored.getNumNotes()==2 && restored.getNumControllerEvents()==2);
    auto* saved=restored.getNote (1);
    assert (saved->state["studioScoreId"].toString()==id);
    assert (saved->state["studioWrittenDynamic"].toString()=="mf");
    assert (saved->getVelocity()==93 && saved->getLengthBeats()==len);
    seq.removeNote (*seq.getNoteFor (state), &um);
    assert (seq.getNumNotes()==1 && um.undo() && seq.getNumNotes()==2);
    std::cout << "PASS Tracktion MIDI and JUCE undo, XML and performance invariants\n";
}
