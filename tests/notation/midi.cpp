// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated test of the pinned Tracktion MIDI implementation, no audio devices.
#include <tracktion_engine/tracktion_engine.h>
#include <tracktion_engine/midi/tracktion_MidiList.cpp>
#include <tracktion_engine/selection/tracktion_SelectionManager.cpp>
#include <tracktion_engine/midi/tracktion_SelectedMidiEvents.cpp>
#include <tracktion_engine/utilities/tracktion_CrashTracer.cpp>
#include <juce_graphics/colour/juce_Colour.cpp>
#include "notation/Bridge.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace tracktion;
    using namespace studio::notation;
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
