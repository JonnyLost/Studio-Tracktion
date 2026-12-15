// SPDX-License-Identifier: GPL-3.0-or-later
#include "notation/Window.h"
#include "StudioSynth.h"
#include <atomic>
#include <cstdio>
#include <thread>

extern "C" bool studioCaptureScore (const char*);
namespace studio::notation
{
using namespace juce;
using namespace te::literals;

int Window::runTest()
{
    struct Offline final : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override { return false; }
    };
    TemporaryFile scratch (".tracktionedit");
    te::Engine engine (std::make_unique<te::PropertyStorage> ("Studio notation test"), {}, std::make_unique<Offline>());
    studio::synth::registerPlugin (engine);
    auto& devices = engine.getDeviceManager();
    devices.setCpuLimitBeforeMuting (1000);
    auto& audio = devices.getHostedAudioDeviceInterface();
    constexpr int rate = 48000, blockSize = 256;
    audio.initialise ({ .sampleRate = rate, .blockSize = blockSize, .inputChannels = 0, .outputChannels = 2 });
    audio.prepareToPlay (rate, blockSize);
    devices.rescanMidiDeviceList();
    for (int i = 0; i < 10 && devices.getNumMidiInDevices() == 0; ++i)
        MessageManager::getInstance()->runDispatchLoopUntil (20);
    for (auto& input : devices.getMidiInDevices())
        if (te::HostedAudioDeviceInterface::isHostedMidiInputDevice (*input)) input->setEnabled (true);
    MessageManager::getInstance()->runDispatchLoopUntil (20);
    devices.dispatchPendingUpdates();
    auto edit = te::createEmptyEdit (engine, scratch.getFile());
    edit->clickTrackEnabled = false;
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    auto clip = track->insertMIDIClip ("First violins", { 0_tp, 8_tp }, nullptr);
    if (! clip) return 1;
    const auto synth = edit->getPluginCache().createNewPlugin (studio::synth::Plugin::xmlTypeName, {});
    auto* instrument = dynamic_cast<studio::synth::Plugin*> (synth.get());
    if (! instrument || studio::synth::catalog().sounds.empty()
        || instrument->selectFactory (studio::synth::catalog().sounds.front()).failed()) return 1;
    track->pluginList.insertPlugin (synth, 0, nullptr);
    track->getOutput().setOutputToDefaultDevice (false);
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
    auto* shownEdit = edit.get();
    Window window (roll, [&] { return shownEdit; }, [&] (bool play)
    {
        if (play) shownEdit->getTransport().play (false);
        else shownEdit->getTransport().stop (false, false);
    });
    DocumentWindow host ("Studio Notation integration test", Colours::black, 0);
    host.setUsingNativeTitleBar (true);
    host.setContentNonOwned (&window, false);
    host.centreWithSize (1200, 690);
    host.setVisible (true);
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
    std::array<te::MidiClip::Ptr, 3> others;
    for (int i = 0; i < 3; ++i)
    {
        auto extra = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
        extra->setName (StringArray { "Flute", "Viola", "Cello" }[i]);
        others[(size_t) i] = extra->insertMIDIClip ("Phrase", { 1_tp, 8_tp }, nullptr);
        auto& line = others[(size_t) i]->getSequence();
        for (int n = 0; n < 10; ++n)
            line.addNote (60 - 5 * i + n % 3, te::BeatPosition::fromBeats (n + .045),
                          te::BeatDuration::fromBeats (.9), 81, 0, nullptr);
    }
    window.browser.evaluateJavascript ("document.getElementById('ensemble').click()");
    if (! check ("!!(clip?.ensemble && written?.parts.length===4 && pages[0]?.img)"))
        return fail ("four real Tracktion staves");
    auto& other = others[2]->getSequence();
    auto bass = other.getNote (0)->state;
    auto* original = seq.getNoteFor (target);
    window.browser.evaluateJavascript ("selectStaff(written.parts[3].id,written.events.find(n=>n.part===written.parts[3].id).id);"
                                       "document.getElementById('up').click()");
    if (! wait ([&] { return other.getNoteFor (bass)->getNoteNumber() == 51; }, 120))
        return fail ("ensemble edit routing");
    if (original->getNoteNumber() != 75 || other.getNoteFor (bass)->getVelocity() != 81)
        return fail ("ensemble data isolation");
    if (! check ("document.getElementById('object').textContent.includes('D#3')"))
        return fail ("ensemble selection");
    others[2]->getSequence().addNote (57, te::BeatPosition::fromBeats (11.0),
                                      te::BeatDuration::fromBeats (.75), 88, 0, nullptr);
    if (! check ("written.events.some(n=>n.pitch===57 && n.part===written.parts[3].id)"))
        return fail ("external MIDI edit refresh");

    // A split keeps the source MIDI data attached to two distinct regions.
    auto* originalBass = others[2].get();
    auto* bassTrack = originalBass->getAudioTrack();
    auto* right = dynamic_cast<te::MidiClip*> (bassTrack->splitClip (*originalBass, 4_tp));
    if (! right || ! check ("written.parts[3].regions.length===2"))
        return fail ("split-region ensemble refresh");
    const auto copySpec = te::ClipCopy::fromClip (*originalBass).withNewItemID (*edit);
    auto copiedTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    copiedTrack->setName ("Cello copy");
    auto* copy = dynamic_cast<te::MidiClip*> (te::insertClipCopy (*copiedTrack, copySpec));
    if (! copy || copy->itemID == originalBass->itemID
        || ! check ("written.parts.length===5 && new Set(written.events.map(n=>n.id)).size===written.events.length"))
        return fail ("copied clip IDs scoped to their own region and staff");
    if (! check ("written.events.some(n=>n.pitch===51)")) return fail ("original edit after splitting");

    auto& tr = edit->getTransport();
    edit->dispatchPendingUpdatesSynchronously();
    tr.ensureContextAllocated (true);
    tr.setPosition (1_tp);
    window.browser.evaluateJavascript ("send('transport')");
    if (! wait ([&] { return tr.isPlaying(); }, 100)) return fail ("notation transport start");
    AudioBuffer<float> buffer (2, blockSize);
    MidiBuffer midi;
    float peak = 0.f;
    for (int i = 0; i < 148; ++i)
    {
        buffer.clear();
        midi.clear();
        audio.processBlock (buffer, midi);
        peak = jmax (peak, buffer.getMagnitude (0, blockSize));
        if ((i % 12) == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    if (! std::isfinite (peak) || peak < .0005f) return fail ("edited MIDI was silent in the Studio synth");
    window.browser.evaluateJavascript ("send('transport')");
    if (! wait ([&] { return ! tr.isPlaying(); }, 100)) return fail ("notation transport stop");
    std::printf ("Studio synth peak %.5f during score playback\n", (double) peak);

    // Use the existing hosted MIDI input, with an armed Tracktion track
    // and real record transport. No keyboard or audio device is required.
    tr.ensureContextAllocated (true);
    bool armed = false;
    if (auto* context = tr.getCurrentPlaybackContext())
        for (auto* input : context->getAllInputs())
            if (auto* device = dynamic_cast<te::MidiInputDevice*> (&input->owner);
                device && te::HostedAudioDeviceInterface::isHostedMidiInputDevice (*device))
            {
                device->mergeRecordings = false;
                device->replaceExistingClips = false;
                if (input->setTarget (copiedTrack->itemID, true, &edit->getUndoManager(), 0).has_value())
                {
                    input->setRecordingEnabled (copiedTrack->itemID, true);
                    armed = true;
                }
                break;
            }
    if (! armed) return fail ("arm hosted MIDI input");
    edit->dispatchPendingUpdatesSynchronously();
    edit->setCountInMode (te::Edit::CountIn::none);
    tr.setPosition (10_tp);
    {
        std::atomic<int> pending { 0 };
        std::atomic<bool> running { true };
        std::thread pump ([&]
        {
            AudioBuffer<float> block (2, blockSize);
            MidiBuffer events;
            while (running.load())
            {
                const auto message = pending.exchange (0);
                if (message == 1) events.addEvent (MidiMessage::noteOn (1, 87, (uint8) 101), 0);
                if (message == 2) events.addEvent (MidiMessage::noteOff (1, 87), 0);
                block.clear();
                audio.processBlock (block, events);
                events.clear();
                std::this_thread::sleep_for (std::chrono::milliseconds (5));
            }
        });
        const ScopeGuard join { [&] { running.store (false); pump.join(); } };
        tr.record (false);
        if (! tr.isRecording()) return fail ("begin hosted MIDI recording");
        auto* recording = tr.getCurrentPlaybackContext();
        if (! recording || ! wait ([&] { return recording->getUnloopedPosition() >= 10.15_tp; }, 55))
            return fail ("advance recording position");
        pending.store (1);
        if (! wait ([&] { return recording->getUnloopedPosition() >= 10.45_tp && pending.load() == 0; }, 55))
            return fail ("record MIDI note-on");
        pending.store (2);
        if (! wait ([&] { return recording->getUnloopedPosition() >= 10.65_tp && pending.load() == 0; }, 55))
            return fail ("record MIDI note-off");
        tr.stop (false, false);
        if (! wait ([&] { return ! tr.isRecording() && ! tr.isPlaying(); }, 60)) return fail ("stop recording");
    }
    edit->dispatchPendingUpdatesSynchronously();
    if (! check ("written.events.some(n=>n.pitch===87)")) return fail ("recorded note appears in ensemble");
    std::puts ("Hosted MIDI recording appeared in the linked ensemble.");

    tr.setPosition (0_tp);
    window.browser.evaluateJavascript ("document.getElementById('view').scrollTo(0,0)");
    const auto output = SystemStats::getEnvironmentVariable ("STUDIO_NOTATION_SCREENSHOT", {});
    if (output.isNotEmpty() && (! studioCaptureScore (output.toRawUTF8()) ||
        ! wait ([&] { return File (output).getSize() > 0; }, 100))) return fail ("WKWebView snapshot");
    window.browser.evaluateJavascript ("queue(async()=>{await loadScore(Score.study());window.scoreLoaded=true;})");
    if (! check ("window.scoreLoaded===true"))
        return fail ("prepare independent score");
    window.browser.evaluateJavascript ("document.getElementById('store').click()");
    if (! wait ([&] { return edit->state.getChildWithName ("STUDIO_NOTATION_SCORE").isValid(); }, 120))
        return fail ("persisted written score");
    auto saved = ValueTree::fromXml (*edit->state.createXml()).getChildWithName ("STUDIO_NOTATION_SCORE");
    if ((int) saved["version"] != 1 || ! saved["musicxml"].toString().contains ("<score-partwise")
        || saved["id"].toString().isEmpty()) return fail ("written score XML round trip");
    if (! edit->getUndoManager().undo() || edit->state.getChildWithName ("STUDIO_NOTATION_SCORE").isValid()
        || ! edit->getUndoManager().redo() || ! edit->state.getChildWithName ("STUDIO_NOTATION_SCORE").isValid())
        return fail ("written score project transaction");
    const auto project = scratch.getFile();
    if (! te::EditFileOperations (*edit).writeToFile (project, false)
        || ! te::EditFileOperations (*edit).writeToFile (project, false))
        return fail ("repeated project save");
    auto reopened = te::loadEditFromFile (engine, project);
    if (! reopened || ! reopened->state.getChildWithName ("STUDIO_NOTATION_SCORE").isEquivalentTo (saved))
        return fail ("stored written score reopened from disk");
    auto* restoredClip = dynamic_cast<te::MidiClip*> (te::findClipForID (*reopened, clip->itemID));
    if (! restoredClip) return fail ("performed region reopened from disk");
    bool retained = false;
    for (auto* note : restoredClip->getSequence().getNotes())
        if (note->state["studioScoreId"] == target["studioScoreId"]) retained = note->getNoteNumber() == 75;
    if (! retained) return fail ("linked identity and performed MIDI reopened");
    std::puts ("PASS Studio notation, audio, ensemble routing, region splitting/copy, Piano Roll, seek and project save/reopen");
    TemporaryFile composedFile (".tracktionedit");
    auto composed = te::createEmptyEdit (engine, composedFile.getFile());
    composed->clickTrackEnabled = false;
    roll.setClip (nullptr);
    shownEdit = composed.get();
    const ScopeGuard restoreEdit { [&] { roll.setClip (nullptr); shownEdit = edit.get(); } };
    window.receive (JSON::parse (R"({"op":"ready"})"));
    if (! check ("!!engine && !clip && document.getElementById('status').textContent.includes('Select an eligible')"))
        return fail ("open the composition workspace on an empty Studio project");
    window.browser.evaluateJavascript (R"JS(
        document.getElementById('new-score').click();
        document.getElementById('score-title').value='Morning quartet';
        document.getElementById('score-template').value='quartet';
        document.getElementById('score-composer').value='Studio acceptance';
        document.getElementById('score-bars').value='4';
        document.getElementById('score-bpm').value='108';
        document.getElementById('score-setup-form').requestSubmit();
    )JS");
    if (! check ("!!(clip?.name==='Morning quartet' && written?.parts.length===4 && pages[0]?.img?.complete "
                 "&& !$('view').hasAttribute('aria-busy') && $('title').textContent==='Morning quartet' "
                 "&& staffBands.length>=4)"))
        return fail ("New Score form created a linked quartet");
    te::MidiClip* first = nullptr;
    int instrumentTracks = 0;
    for (auto* t : te::getAudioTracks (*composed))
        if (t->state.hasProperty ("studioNotationInstrument"))
        {
            ++instrumentTracks;
            if (! dynamic_cast<studio::synth::Plugin*> (t->pluginList[0]) || t->getClips().size() != 1)
                return fail ("New Score native instrument assignment");
            if (! first) first = dynamic_cast<te::MidiClip*> (t->getClips()[0]);
        }
    if (instrumentTracks != 4 || ! first || first->getSequence().getNumNotes() != 0)
        return fail ("New Score created four empty MIDI staves");
    auto& entered = first->getSequence();
    window.browser.evaluateJavascript (R"JS(
        document.getElementById('note').click();
        queue(async()=>{
            const firstSegment=segments[0], firstMeasure=measures[0];
            const firstBand=bandFor(firstMeasure,firstMeasure.y,0);
            await point(firstSegment.page,firstSegment.x,firstBand.y,false);
        });
    )JS");
    if (! wait ([&] { return entered.getNumNotes() == 1; }, 100))
    {
        window.browser.evaluateJavascript (
            "[$('status').textContent,mode,entryBeat,staffBands.length,clip?.revision].join(' | ')", [] (auto result)
        {
            if (const auto* value = result.getResult())
                std::fprintf (stderr, "Staff entry UI: %s\n", value->toString().toRawUTF8());
        });
        MessageManager::getInstance()->runDispatchLoopUntil (500);
        return fail ("staff entry did not insert a real Tracktion note");
    }
    if (entered.getNote (0)->getNoteNumber() != 77
        || entered.getNote (0)->state["studioWrittenPitch"].toString() != "F5")
    {
        std::fprintf (stderr, "Staff entry pitch %d\n", entered.getNote (0)->getNoteNumber());
        return fail ("staff-based pitch or spelling");
    }
    if (! check ("entryBeat===1 && !!document.getElementById('entry-mark')"))
        return fail ("staff-entry cursor advanced after the edit was acknowledged");
    window.browser.evaluateJavascript (R"JS(queue(()=>stepByLetter('c',false)))JS");
    if (! wait ([&] { return entered.getNumNotes() == 2; }, 100) || entered.getNote (1)->getNoteNumber() != 60)
        return fail ("letter entry created a real Tracktion note");
    if (! check ("entryBeat===2")) return fail ("keyboard step cursor");

    window.stepInput.injectTestNote (MidiMessage::noteOn (1, 65, (uint8) 79));
    window.stepInput.injectTestNote (MidiMessage::noteOn (1, 69, (uint8) 102));
    window.stepInput.injectTestNote (MidiMessage::noteOff (1, 69));
    window.stepInput.injectTestNote (MidiMessage::noteOff (1, 65));
    auto chord = window.stepInput.take (Time::getMillisecondCounterHiRes() + 40.0);
    if (chord.size() != 2) return fail ("MIDI note messages grouped as one step chord");
    window.send ("midiState", true);
    window.send ("midiChord", chord);
    if (! wait ([&] { return entered.getNumNotes() == 4; }, 100))
        return fail ("MIDI step chord reached Tracktion");
    if (entered.getNote (2)->getVelocity() != 79 || entered.getNote (3)->getVelocity() != 102
        || entered.getNote (2)->getStartBeat() != entered.getNote (3)->getStartBeat())
        return fail ("MIDI step entry preserved velocity and chord onset");
    if (! check ("entryBeat===3")) return fail ("MIDI step cursor");
    window.browser.evaluateJavascript ("document.getElementById('undo').click()");
    if (! wait ([&] { return entered.getNumNotes() == 2; }, 100))
        return fail ("MIDI chord undid as one transaction");
    if (! check ("written.events.length===2")) return fail ("MIDI undo refresh");
    window.browser.evaluateJavascript ("document.getElementById('redo').click()");
    if (! wait ([&] { return entered.getNumNotes() == 4; }, 100))
        return fail ("MIDI chord redo");
    if (! check ("written.events.length===4")) return fail ("MIDI redo refresh");
    const auto scoreImage = SystemStats::getEnvironmentVariable ("STUDIO_NOTATION_COMPOSITION_SCREENSHOT", {});
    if (scoreImage.isNotEmpty() && (! studioCaptureScore (scoreImage.toRawUTF8()) ||
        ! wait ([&] { return File (scoreImage).getSize() > 0; }, 100))) return fail ("composition screenshot");
    composed->dispatchPendingUpdatesSynchronously();
    auto& scoreTransport = composed->getTransport();
    scoreTransport.ensureContextAllocated (true);
    window.browser.evaluateJavascript ("send('transport')");
    if (! wait ([&] { return scoreTransport.isPlaying(); }, 80)) return fail ("created score transport start");
    peak = 0.f;
    for (int i = 0; i < 100; ++i)
    {
        buffer.clear();
        midi.clear();
        audio.processBlock (buffer, midi);
        peak = jmax (peak, buffer.getMagnitude (0, blockSize));
        if ((i % 12) == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    scoreTransport.stop (false, false);
    if (! std::isfinite (peak) || peak < .0005f) return fail ("new score staves are silent");
    std::printf ("New score native synth peak %.5f after direct notation entry.\n", (double) peak);
    if (! te::EditFileOperations (*composed).writeToFile (composedFile.getFile(), false))
        return fail ("save the new score project");
    auto scoreReopened = te::loadEditFromFile (engine, composedFile.getFile());
    auto* firstReopened = scoreReopened ? dynamic_cast<te::MidiClip*> (te::findClipForID (*scoreReopened, first->itemID)) : nullptr;
    if (! firstReopened || firstReopened->getSequence().getNumNotes() != 4
        || firstReopened->getSequence().getNote (0)->state["studioWrittenPitch"].toString() != "F5"
        || scoreReopened->state.getChildWithName ("STUDIO_COMPOSED_SCORE")["name"].toString() != "Morning quartet")
        return fail ("reopen the composed score and its four notes");
    std::puts ("PASS New Score, native instruments, direct staff and keyboard entry, injected MIDI step chord, playback and reopen");
    return 0;
}
}
