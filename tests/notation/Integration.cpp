// SPDX-License-Identifier: GPL-3.0-or-later
#include "notation/Window.h"
#include <cstdio>

extern "C" bool studioCaptureScore (const char*);
namespace studio::notation
{
using namespace juce;
using namespace te::literals;

int Window::runTest()
{
    TemporaryFile scratch (".tracktionedit");
    te::Engine engine ("Studio notation test");
    auto edit = te::createEmptyEdit (engine, scratch.getFile());
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    auto clip = track->insertMIDIClip ("First violins", { 0_tp, 8_tp }, nullptr);
    if (! clip) return 1;
    auto& seq = clip->getSequence();
    int beat = 0;
    for (int pitch : { 67, 71, 74, 76, 74, 72, 71, 69, 67, 66, 62, 64, 67, 69, 71, 74 })
        seq.addNote (pitch, te::BeatPosition::fromBeats (beat++ + .03), te::BeatDuration::fromBeats (.96), 93, 0, nullptr);
    seq.addControllerEvent (0_bp, 11, 73<<7, nullptr);
    auto* pulse = seq.addNote (21, 0_bp, te::BeatDuration::fromBeats (.04), 80, 0, nullptr);
    pulse->state.setProperty ("studioPerformanceElement", "manual", nullptr);
    auto target = seq.getNote (3)->state;
    StudioPianoRoll roll;
    roll.performanceProfile = [] (te::MidiClip&) { return std::optional<designer::Profile>(); };
    roll.canWritePerformance = [] { return true; };
    roll.setClip (clip);
    roll.selectFromScore (target);
    Window window (roll, [] (bool) {});
    auto wait = [] (auto ready, int attempts)
    {
        while (attempts-- > 0)
        {
            MessageManager::getInstance()->runDispatchLoopUntil (100);
            if (ready()) return true;
        }
        return false;
    };
    auto check = [&] (String script)
    {
        auto ok = std::make_shared<bool> (false);
        return wait ([&]
        {
            if (*ok) return true;
            window.browser.evaluateJavascript (script, [ok] (auto result)
            {
                if (const auto* value = result.getResult()) *ok = (bool) *value;
            });
            return false;
        }, 400);
    };
    auto fail = [] (const char* msg) { std::fprintf (stderr, "Notation test failed: %s\n", msg); return 1; };
    if (! check ("document.querySelectorAll('#event option').length===17 && !!document.querySelector('#focus')"))
        return fail ("Tracktion to WebKit or initial Piano Roll selection");
    window.browser.evaluateJavascript ("document.getElementById('up').click()");
    if (! wait ([&] { return seq.getNoteFor (target)->getNoteNumber() == 75; }, 120))
        return fail ("WebKit to Tracktion pitch");
    auto* edited = seq.getNoteFor (target);
    if (edited->getVelocity() != 93 || std::abs (edited->getLengthBeats().inBeats()-.96) > .00001
        || std::abs (edited->getStartBeat().inBeats()-2.03) > .00001 || ! edited->state.hasProperty ("studioScoreId")
        || seq.getControllerEvent (0)->getControllerValue() != (73<<7) || pulse->getNoteNumber() != 21)
        return fail ("performance invariants");
    if (! check ("document.getElementById('object').textContent.includes('D#5')"))
        return fail ("written refresh");
    window.browser.evaluateJavascript ("document.getElementById('undo').click()");
    if (! wait ([&] { return seq.getNoteFor (target)->getNoteNumber() == 74; }, 120))
        return fail ("undo");
    if (! check ("document.getElementById('object').textContent.includes('D5')")) return fail ("undo refresh");
    window.browser.evaluateJavascript ("document.getElementById('redo').click()");
    if (! check ("document.getElementById('object').textContent.includes('D#5')")) return fail ("redo");
    window.browser.evaluateJavascript ("send('seek',{start:5.5})");
    if (! wait ([&] { return std::abs (clip->getContentBeatAtTime (edit->getTransport().getPosition()).inBeats()-5.5) < .01; }, 100))
        return fail ("seek");
    if (! check ("!!document.getElementById('cursor')")) return fail ("cursor");
    const auto output = SystemStats::getEnvironmentVariable ("STUDIO_NOTATION_SCREENSHOT", {});
    if (output.isNotEmpty() && (! studioCaptureScore (output.toRawUTF8()) ||
        ! wait ([&] { return File (output).getSize() > 0; }, 100))) return fail ("WKWebView snapshot");
    std::puts ("PASS Studio Notation, Tracktion clip, Piano Roll, pitch, undo/redo, expression and seek");
    return 0;
}
}
