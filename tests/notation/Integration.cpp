// SPDX-License-Identifier: GPL-3.0-or-later
#include "notation/Window.h"
#include "StudioSynth.h"
#include "notation/Expression.h"
#include <cmath>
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
    studio::sampler::registerPlugin (engine);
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
    if (! check ("document.querySelectorAll('#event option').length===17 && !!document.querySelector('.score-note-selection')"))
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

    // Keep the application round trip on the same quartet and dispatch the
    // public score gestures through its real WKWebView.
    for (int beat = 3; beat < 8; ++beat)
    {
        auto* note = entered.addNote (beat == 3 || beat == 4 ? 67 : 71 + beat,
            te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (1), 88 + beat, 0, nullptr);
        note->state.setProperty ("studioScoreEntry", true, nullptr);
        note->state.setProperty ("studioScoreId", Uuid().toString(), nullptr);
    }
    window.snapshot();
    if (! check ("clip?.name==='Morning quartet' && written.events.length===9 && !document.getElementById('view').hasAttribute('aria-busy')"))
        return fail ("direct editing quartet fixture refresh");
    window.browser.evaluateJavascript (R"JS(
        document.getElementById('select').click();
        window.scoreTestId=beat=>written.events.find(n=>n.at===beat*Score.divisions)?.id;
        window.scoreTestPoint=beat=>{
            const n=ScoreInteraction.noteBox(scoreTestId(beat)), p=pages[n.page], r=p.el.getBoundingClientRect();
            return [r.left+(n.x+n.width/2)*r.width/p.width, r.top+(n.y+n.height/2)*r.height/p.height];
        };
        window.scoreTestPointer=(type,point,options={})=>{
            (document.elementFromPoint(...point)||$('view')).dispatchEvent(new PointerEvent(type,{
                bubbles:true,button:0,pointerId:8,clientX:point[0],clientY:point[1],...options}));
        };
        window.scoreTestClick=(beat,options)=>{
            const p=scoreTestPoint(beat);scoreTestPointer('pointerdown',p,options);scoreTestPointer('pointerup',p,options);
        };
        window.scoreTestTool=name=>[...document.querySelectorAll('.symbol-palettes button')]
            .find(b=>b.getClientRects().length && b.getAttribute('aria-label')===name).click();
        const n=ScoreInteraction.noteBox(scoreTestId(0));
        const p=pages[n.page];
        $('view').scrollTop=p.el.offsetTop+n.y*p.el.clientHeight/p.height-185;
        const a=scoreTestPoint(0), b=scoreTestPoint(1);
        window.scoreTestLasso=[b[0]+8,Math.max(a[1],b[1])+8];
        window.scoreTestImage=pages[0].img;
        scoreTestPointer('pointerdown',[a[0]-8,Math.min(a[1],b[1])-8]);
        scoreTestPointer('pointermove',scoreTestLasso);
    )JS");
    if (! check ("ScoreInteraction.selection.ids.size===2 && pages[0].img===scoreTestImage"))
        return fail ("lasso used cached note geometry with both quartet notes");
    const auto lassoImage = SystemStats::getEnvironmentVariable ("STUDIO_NOTATION_LASSO_SCREENSHOT", {});
    if (lassoImage.isNotEmpty() && (! studioCaptureScore (lassoImage.toRawUTF8()) ||
        ! wait ([&] { return File (lassoImage).getSize() > 0; }, 100))) return fail ("lasso screenshot");
    window.browser.evaluateJavascript ("scoreTestPointer('pointerup',scoreTestLasso);scoreTestClick(3,{shiftKey:true})");
    if (! check ("ScoreInteraction.selection.range && ScoreInteraction.selection.ids.size===5"))
        return fail ("shift extends a quartet range through its chord");
    window.browser.evaluateJavascript ("scoreTestClick(1,{metaKey:true})");
    if (! check ("!ScoreInteraction.selection.range && ScoreInteraction.selection.ids.size===4"))
        return fail ("command-click toggles one note in a range");
    window.browser.evaluateJavascript ("scoreTestTool('accent')");
    if (! wait ([&] { return std::count_if (entered.getNotes().begin(), entered.getNotes().end(), [] (const auto* note)
            { return note->state["studioWrittenArt"].toString() == "accent"; }) == 4; }, 80))
        return fail ("apply accent to a quartet selection as one transaction");
    if (! check ("written.xml.includes('<accent/>')&&ScoreInteraction.selection.ids.size===4"))
        return fail ("bulk marking reprojects while selection keeps written IDs");
    window.browser.evaluateJavascript ("scoreTestTool('Crescendo')");
    auto firstMusical = entered.getNote (0)->state;
    auto beforeBarline = entered.getNote (4)->state;
    auto afterBarline = entered.getNote (5)->state;
    if (! wait ([&] { return firstMusical["studioHairpinEnd"] == beforeBarline["studioScoreId"]; }, 80)
        || ! check ("document.querySelector('.score-span-handle[data-handle=end]')!==null"))
        return fail ("add and select a crescendo over the selected quartet passage");
    const auto dynamicId = firstMusical["studioHairpinId"].toString();
    window.browser.evaluateJavascript (R"JS(
        const h=document.querySelector('.score-span-handle[data-handle=end]').getBoundingClientRect();
        scoreTestPointer('pointerdown',[h.left+h.width/2,h.top+h.height/2]);
        window.scoreTestHairpin=scoreTestPoint(4);
        window.scoreTestImage=pages[0].img;
        scoreTestPointer('pointermove',scoreTestHairpin);
    )JS");
    if (! check ("!!document.querySelector('.score-span-preview') && pages[0].img===scoreTestImage"))
        return fail ("hairpin drag previews without engraving");
    const auto hairpinImage = SystemStats::getEnvironmentVariable ("STUDIO_NOTATION_HAIRPIN_SCREENSHOT", {});
    if (hairpinImage.isNotEmpty() && (! studioCaptureScore (hairpinImage.toRawUTF8()) ||
        ! wait ([&] { return File (hairpinImage).getSize() > 0; }, 100))) return fail ("interactive hairpin screenshot");
    window.browser.evaluateJavascript ("scoreTestPointer('pointerup',scoreTestHairpin)");
    if (! wait ([&] { return firstMusical["studioHairpinEnd"] == afterBarline["studioScoreId"]; }, 80)
        || firstMusical["studioHairpinId"].toString() != dynamicId)
        return fail ("resize crescendo across the measure boundary with its stable marking identity");
    if (! composed->getUndoManager().undo() || firstMusical["studioHairpinEnd"] != beforeBarline["studioScoreId"]
        || ! composed->getUndoManager().redo() || firstMusical["studioHairpinEnd"] != afterBarline["studioScoreId"])
        return fail ("hairpin resize is one undoable edit");
    window.snapshot();
    if (! check ("written.spans.some(s=>s.kind==='crescendo' && s.last===scoreTestId(4))"))
        return fail ("edited hairpin survives the host redraw");
    window.browser.evaluateJavascript (R"JS(
        ScoreInteraction.clear();
        scoreTestClick(3);
        queue(()=>scoreTestTool('Tie'));
    )JS");
    if (! wait ([&] { return beforeBarline["studioTieEnd"] == afterBarline["studioScoreId"]; }, 80))
        return fail ("single-click tie finds the contiguous note of the same pitch and voice");
    if (! check ("written.xml.includes('<tied type=\"stop\"/>')"))
        return fail ("direct quartet tie reaches MusicXML");
    window.browser.evaluateJavascript (R"JS(
        ScoreInteraction.clear();
        scoreTestClick(4);
        queue(()=>scoreTestTool('Slur'));
    )JS");
    if (! wait ([&] { return afterBarline["studioSlurEnd"].toString().isNotEmpty(); }, 80)
        || ! te::EditFileOperations (*composed).writeToFile (composedFile.getFile(), false))
        return fail ("slur applies to a new pitch and the edited quartet saves");
    auto markedQuartet = te::loadEditFromFile (engine, composedFile.getFile());
    auto* markedClip = markedQuartet ? dynamic_cast<te::MidiClip*> (te::findClipForID (*markedQuartet, first->itemID)) : nullptr;
    if (! markedClip || markedClip->getSequence().getNote (0)->state["studioHairpinId"].toString() != dynamicId
        || markedClip->getSequence().getNote (4)->state["studioTieEnd"] != afterBarline["studioScoreId"]
        || markedClip->getSequence().getNote (5)->state["studioSlurEnd"] != afterBarline["studioSlurEnd"])
        return fail ("reopen written hairpin, tie and slur identities from the quartet");
    if (! check ("written.spans.some(s=>s.kind==='slur' && s.first===scoreTestId(4))"))
        return fail ("quartet slur snapshot before copying");
    window.browser.evaluateJavascript (R"JS(
        ScoreInteraction.clear();
        const notes=written.events.filter(n=>n.id===scoreTestId(3)||n.id===scoreTestId(4));
        ScoreInteraction.selectNote(notes[0]);
        ScoreInteraction.selectNote(notes[1],{shiftKey:true});
        $('view').focus({preventScroll:true});
        $('view').dispatchEvent(new KeyboardEvent('keydown',{key:'c',metaKey:true,bubbles:true}));
        tool('note');entryBeat=9;
        $('view').dispatchEvent(new KeyboardEvent('keydown',{key:'v',metaKey:true,bubbles:true}));
    )JS");
    if (! wait ([&] { return entered.getNumNotes() == 11; }, 80))
        return fail ("score clipboard inserts a passage through the native bridge");
    auto* pastedStart = entered.getNote (9);
    auto* pastedEnd = entered.getNote (10);
    if (pastedStart->getStartBeat() != 9_bp || pastedEnd->getStartBeat() != 10_bp || pastedStart->getVelocity() != 91
        || pastedStart->state["studioScoreId"] == beforeBarline["studioScoreId"]
        || pastedStart->state["studioTieEnd"] != pastedEnd->state["studioScoreId"]
        || pastedEnd->state["studioSlurEnd"].toString().isNotEmpty())
        return fail ("paste preserves performed offsets and internal tie while leaving outside slurs out");
    if (! composed->getUndoManager().undo() || entered.getNumNotes() != 9
        || ! composed->getUndoManager().redo() || entered.getNumNotes() != 11)
        return fail ("pasting the quartet passage undoes and redoes as one transaction");
    std::puts ("PASS N4.8 quartet lasso, range, command toggle, bulk accent, cached hairpin drag, tie, slur, clipboard, undo and reopen");

    // Split underneath existing notation, then author another spanner and copy
    // a passage whose destination is distributed across three real MIDI clips.
    auto* violinTrack = first->getAudioTrack();
    const auto atBeat = [&] (te::BeatPosition beat) { return composed->tempoSequence.toTime (beat); };
    auto* violinRight = dynamic_cast<te::MidiClip*> (violinTrack->splitClip (*first, atBeat (4_bp)));
    auto* violinTail = violinRight ? dynamic_cast<te::MidiClip*> (violinTrack->splitClip (*violinRight, atBeat (12_bp))) : nullptr;
    te::MidiClip* secondStaff = nullptr;
    for (auto* staff : te::getAudioTracks (*composed))
        if (staff != violinTrack && staff->state.hasProperty ("studioNotationInstrument"))
        {
            secondStaff = dynamic_cast<te::MidiClip*> (staff->getClips().getFirst());
            break;
        }
    if (! violinRight || ! violinTail || ! secondStaff) return fail ("create adjacent quartet regions");
    auto* answer = secondStaff->getSequence().addNote (62, 4_bp, te::BeatDuration::fromBeats (.95), 83, 0, nullptr);
    answer->state.setProperty ("studioScoreId", Uuid().toString(), nullptr);
    window.snapshot();
    if (! check ("written.parts[0].regions.length===3 && written.spans.some(s=>s.kind==='tie' && "
                 "s.first.startsWith(written.parts[0].regions[0][0]+'/') && s.last.startsWith(written.parts[0].regions[1][0]+'/'))"
                 " && written.spans.some(s=>s.kind==='crescendo'&&s.last===scoreTestId(4))"))
        return fail ("hairpin and tie resolve across the split without moving musical notes");
    window.browser.evaluateJavascript (R"JS(
        send('span',{kind:'slur',id:scoreTestId(2),end:scoreTestId(4)});
    )JS");
    if (! check ("written.spans.some(s=>s.kind==='slur' && s.first===scoreTestId(2) && s.last===scoreTestId(4))"))
        return fail ("author a slur across a MIDI region boundary");
    if (! te::EditFileOperations (*composed).writeToFile (composedFile.getFile(), false))
        return fail ("save cross-region quartet");
    auto splitReopened = te::loadEditFromFile (engine, composedFile.getFile());
    auto* splitStart = splitReopened ? dynamic_cast<te::MidiClip*> (te::findClipForID (*splitReopened, first->itemID)) : nullptr;
    const auto retainedSlur = splitStart && std::any_of (splitStart->getSequence().getNotes().begin(),
        splitStart->getSequence().getNotes().end(), [&] (const auto* note)
        { return note->state["studioSlurEnd"].toString().startsWith (violinRight->itemID.toString() + "/"); });
    if (! retainedSlur) return fail ("cross-region slur reference survives project reopen");
    // The projection arrives before the worker finishes engraving it. The
    // score deliberately ignores clipboard shortcuts until the canvas is ready.
    if (! check ("!$('view').hasAttribute('aria-busy') && written.events.some(n=>n.part===written.parts[1].id && n.start===4)"))
        return fail ("wait for the split quartet canvas before the clipboard gesture");

    window.browser.evaluateJavascript (R"JS(
        tool('select');ScoreInteraction.clear();
        const startNote=written.events.find(n=>n.id===scoreTestId(3)),
              lastNote=written.events.find(n=>n.part===written.parts[1].id && n.start===4);
        ScoreInteraction.selectNote(startNote);
        ScoreInteraction.selectNote(lastNote,{shiftKey:true});
        $('view').focus({preventScroll:true});
        $('view').dispatchEvent(new KeyboardEvent('keydown',{key:'c',metaKey:true,bubbles:true}));
        tool('note');selectStaff(written.parts[0].id,'');entryBeat=11;
        $('view').dispatchEvent(new KeyboardEvent('keydown',{key:'v',metaKey:true,bubbles:true}));
    )JS");
    const auto at = [&] (te::MidiClip* region, te::BeatPosition beat, int pitch) -> te::MidiNote*
    {
        const auto local = region->getContentBeatAtTime (atBeat (beat));
        for (auto* item : region->getSequence().getNotes())
            if (std::abs ((item->getStartBeat() - local).inBeats()) < 1.e-7 && item->getNoteNumber() == pitch)
                return item;
        return nullptr;
    };
    if (! wait ([&] { return at (violinRight, 11_bp, 67) && at (violinTail, 12_bp, 67) && at (secondStaff, 12_bp, 62); }, 80))
    {
        window.browser.evaluateJavascript (
            "[$('status').textContent,mode,entryPart,entryBeat,ScoreInteraction.selected().length, "
            "$('view').hasAttribute('aria-busy')].join(' | ')", [] (auto result)
        {
            if (const auto* value = result.getResult())
                std::fprintf (stderr, "Cross-region clipboard UI: %s\n", value->toString().toRawUTF8());
        });
        MessageManager::getInstance()->runDispatchLoopUntil (500);
        return fail ("multi-staff clipboard targets each available region");
    }
    const auto* copiedLeft = at (violinRight, 11_bp, 67);
    const auto* copiedRight = at (violinTail, 12_bp, 67);
    if (copiedLeft->state["studioTieEnd"].toString() != violinTail->itemID.toString() + "/" + copiedRight->state["studioScoreId"].toString()
        || at (secondStaff, 12_bp, 62)->getVelocity() != 83)
        return fail ("multi-staff paste keeps the cross-region tie and performed velocity");
    if (! composed->getUndoManager().undo() || at (violinRight, 11_bp, 67) || at (secondStaff, 12_bp, 62)
        || ! composed->getUndoManager().redo() || ! at (violinTail, 12_bp, 67) || ! at (secondStaff, 12_bp, 62))
        return fail ("all regions in the pasted passage share one undo and redo");
    window.snapshot();
    if (! check ("!$('view').hasAttribute('aria-busy') && written.events.some(n=>n.start===12&&n.part===written.parts[1].id)"))
        return fail ("multi-staff paste reaches the score view");
    window.browser.evaluateJavascript (R"JS(
        tool('select');ScoreInteraction.clear();
        const chosen=written.events.filter(n=>n.start===12);
        ScoreInteraction.selectNote(chosen[0]);
        ScoreInteraction.selectNote(chosen[1],{shiftKey:true});
        $('duration').value='5';setDots(2);$('write-duration').click();
    )JS");
    if (! wait ([&] { return (double) at (violinTail, 12_bp, 67)->state["studioWrittenDuration"] == .875
                         && (double) at (secondStaff, 12_bp, 62)->state["studioWrittenDuration"] == .875; }, 80)
        || std::abs (at (secondStaff, 12_bp, 62)->getLengthBeats().inBeats() - .95) > 1.e-6
        || ! check ("written.xml.includes('<type>eighth</type><dot/><dot/>')"))
        return fail ("double-dotted written duration changes several voices while preserving MIDI lengths");
    std::puts ("PASS N4.9 cross-region spanners and reopen, multi-staff cross-region paste and written rhythm");

    // N4: synthetic original recording, no installed commercial library
    // required. Exercise the same native bridge commands the palette sends.
    TemporaryFile sampleFile (".wav");
    {
        WavAudioFormat format;
        std::unique_ptr<OutputStream> stream = sampleFile.getFile().createOutputStream();
        if (! stream) return fail ("create expressive sampler recording");
        auto writer = format.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (rate)
            .withNumChannels (1).withBitsPerSample (24));
        if (! writer) return fail ("open expressive sampler recording");
        AudioBuffer<float> tone (1, rate * 2);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, .25f * std::sin (6.283185307179586 * 261.626 * i / rate));
        if (! writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples()))
            return fail ("write expressive sampler recording");
    }
    TemporaryFile expressionFile (".tracktionedit");
    auto expressionEdit = te::createEmptyEdit (engine, expressionFile.getFile());
    expressionEdit->clickTrackEnabled = false;
    auto voiceTrack = expressionEdit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*expressionEdit), nullptr);
    if (! voiceTrack) return fail ("create expressive sampler track");
    voiceTrack->setName ("Notation expression fixture");
    auto samplerPlugin = expressionEdit->getPluginCache().createNewPlugin (studio::sampler::Plugin::xmlTypeName, {});
    auto* native = dynamic_cast<studio::sampler::Plugin*> (samplerPlugin.get());
    if (! native) return fail ("create native sampler for notation");
    voiceTrack->pluginList.insertPlugin (samplerPlugin, 0, nullptr);
    voiceTrack->getOutput().setOutputToDefaultDevice (false);
    studio::sampler::Instrument model;
    if (studio::sampler::Plugin::prepareSample ({}, sampleFile.getFile(), -1, model).failed() || model.zones.size() != 1)
        return fail ("prepare native expression fixture");
    model.name = "Original notation fixture";
    model.groups.clear();
    model.zones.push_back (model.zones.front());
    for (int i = 0; i < 2; ++i)
    {
        studio::sampler::InstrumentGroup group { i, i == 0 ? "Sustain" : "Pizzicato" };
        group.playback.id = i;
        group.playback.trigger = studio::sampler::GroupTrigger::keyswitch;
        group.playback.key = 24 + i;
        model.groups.push_back (group);
        auto& zone = model.zones[(size_t) i];
        zone.folder = i;
        zone.mapping.root = 60; zone.mapping.low = 48; zone.mapping.high = 84;
        zone.mapping.oneShot = false; zone.mapping.loop = false;
        zone.mapping.gainDb = i == 0 ? 0.f : -12.f;
    }
    native->commitImport (std::move (model));
    auto voice = voiceTrack->insertMIDIClip ("Written expression", { 0_tp, 4_tp }, nullptr);
    if (! voice) return fail ("create written expression region");
    voice->setMidiChannel (te::MidiChannel (1));
    auto& performed = voice->getSequence();
    std::array<ValueTree, 4> musical;
    for (int i = 0; i < 4; ++i)
    {
        auto* note = performed.addNote (60, te::BeatPosition::fromBeats (i * 2.0),
            te::BeatDuration::fromBeats (1.0), 93, 0, nullptr);
        if (! note) return fail ("create expressive note");
        musical[(size_t) i] = note->state;
        note->state.setProperty ("studioScoreId", Uuid().toString(), nullptr);
        note->state.setProperty ("studioWrittenDynamic", StringArray { "pp", "ff", "p", "f" }[i], nullptr);
    }
    musical[0].setProperty ("studioWrittenArt", "arco", nullptr);
    musical[2].setProperty ("studioWrittenArt", "pizzicato", nullptr);
    musical[3].setProperty ("studioWrittenArt", "arco", nullptr);
    const auto nativeMaps = noteart::mappings (*voice);
    const auto sustain = std::find_if (nativeMaps.begin(), nativeMaps.end(), [] (const auto& a) { return a.name == "Sustain"; });
    if (nativeMaps.size() != 2 || sustain == nativeMaps.end()) return fail ("authored groups available for review");
    roll.setClip (voice.get());
    shownEdit = expressionEdit.get();
    const ScopeGuard restoreExpression { [&] { roll.setClip (nullptr); shownEdit = composed.get(); window.watch (composed->state); } };
    window.watch (expressionEdit->state);
    window.ensemble = true;
    window.snapshot();
    auto issue = [&] (const char* op, const ValueTree& state, String value = {}, String kind = {}, String end = {}, double delta = 0.0, bool enabled = false, int controller = 11)
    {
        const auto row = std::find_if (window.rows.begin(), window.rows.end(),
            [&] (const auto& item) { return item.state == state; });
        if (row == window.rows.end()) return false;
        var command (new DynamicObject());
        auto* p = command.getDynamicObject();
        p->setProperty ("op", op); p->setProperty ("id", row->id); p->setProperty ("revision", window.revision);
        p->setProperty ("value", value); p->setProperty ("kind", kind); p->setProperty ("end", end);
        p->setProperty ("delta", delta); p->setProperty ("enabled", enabled);
        p->setProperty ("controller", controller);
        window.receive (command);
        return true;
    };
    const auto targetId = voice->itemID.toString() + "/" + musical[1]["studioScoreId"].toString();
    if (! issue ("span", musical[0], {}, "crescendo", targetId)
        || musical[0]["studioHairpinEnd"] != musical[1]["studioScoreId"])
        return fail ("persistent linked hairpin anchor");
    const auto dimEnd = voice->itemID.toString() + "/" + musical[2]["studioScoreId"].toString();
    if (! issue ("span", musical[1], {}, "diminuendo", dimEnd)
        || musical[1]["studioHairpinEnd"] != musical[2]["studioScoreId"])
        return fail ("persistent diminuendo anchor");
    const auto token = techniqueToken (*native, *sustain);
    if (! issue ("bindTechnique", musical[0], token) || ! issue ("bindTechnique", musical[3], token)
        || musical[0][techniqueBinding].toString() != token || musical[3][techniqueBinding].toString() != token)
        return fail ("explicit arco mapping to authored sustain group");
    if (! issue ("applyTechniques", musical[0])) return fail ("apply native written techniques command");
    auto switchCount = [&]
    {
        int count = 0;
        for (auto* n : performed.getNotes()) if (noteart::generated (n->state)) ++count;
        return count;
    };
    if (switchCount() != 4 || noteart::label (musical[0]) != "Sustain" || noteart::label (musical[1]) != "Sustain"
        || noteart::label (musical[2]) != "Pizzicato" || noteart::label (musical[3]) != "Sustain")
        return fail ("verified sustained technique inheritance and arco return");
    if (! issue ("applyTechniques", musical[0]) || switchCount() != 4)
        return fail ("technique generation must be idempotent");
    auto* conflictingNote = performed.addNote (64, 4_bp, te::BeatDuration::fromBeats (1), 87, 0, nullptr);
    if (! conflictingNote) return fail ("prepare conflicting written technique");
    conflictingNote->state.setProperty ("studioWrittenArt", "arco", nullptr);
    conflictingNote->state.setProperty (techniqueBinding, token, nullptr);
    window.snapshot();
    if (! issue ("applyTechniques", musical[2]) || switchCount() != 4
        || noteart::assigned (conflictingNote->state) || noteart::label (musical[2]) != "Pizzicato")
        return fail ("conflicting techniques cannot damage prior performance");
    performed.removeNote (*conflictingNote, nullptr);
    window.snapshot();

    if (! issue ("clearTechniques", musical[0]) || switchCount() != 0 || noteart::assigned (musical[0]))
        return fail ("clear only generated techniques");
    if (! issue ("applyTechniques", musical[0]) || switchCount() != 4)
        return fail ("reapply cleared techniques");
    if (! issue ("followTechniques", musical[0], {}, {}, {}, 0.0, true) || ! (bool) voice->state[followTechniques])
        return fail ("opt in to following written techniques");
    if (! issue ("move", musical[2], {}, {}, {}, .25) || switchCount() != 4
        || performed.getNoteFor (musical[2])->getStartBeat().inBeats() != 4.25)
        return fail ("edit a note with a generated technique");
    if (! expressionEdit->getUndoManager().undo()
        || performed.getNoteFor (musical[2])->getStartBeat().inBeats() != 4.0 || switchCount() != 4
        || ! expressionEdit->getUndoManager().redo()
        || performed.getNoteFor (musical[2])->getStartBeat().inBeats() != 4.25 || switchCount() != 4
        || ! expressionEdit->getUndoManager().undo())
        return fail ("edit and regenerate a technique in the same undo and redo transaction");
    window.snapshot();
    noteart::assign (musical[1], &*sustain, nullptr);
    window.snapshot();
    if (! issue ("applyTechniques", musical[0]) || (bool) musical[1][techniqueOwned]
        || noteart::label (musical[1]) != "Sustain" || switchCount() != 4)
        return fail ("manual Piano Roll technique remains protected");
    musical[1].setProperty (techniqueOwned, true, nullptr);
    window.snapshot();
    auto* manual = performed.addControllerEvent (1_bp, 11, 72 << 7, nullptr);
    if (! manual) return fail ("create manual expression");
    const auto manualState = manual->state;
    window.snapshot();
    if (! issue ("applyDynamics", musical[0]) || performed.getControllerEvents().size() != 1
        || (bool) manualState.getProperty ("studioNotationGeneratedDynamics", false))
        return fail ("protect manual expression against notation");
    performed.removeControllerEvent (*manual, nullptr);
    window.snapshot();
    if (! issue ("applyDynamics", musical[0])) return fail ("apply native written dynamics command");
    const auto ccCount = performed.getControllerEvents().size();
    if (ccCount < 12 || ! issue ("applyDynamics", musical[0]) || performed.getControllerEvents().size() != ccCount)
        return fail ("hairpin expression generation and reapply idempotence");
    for (int i = 0; i < 4; ++i)
    {
        auto* note = performed.getNoteFor (musical[(size_t) i]);
        if (! note || note->getVelocity() != 93 || note->getStartBeat().inBeats() != i * 2.0
            || note->getLengthBeats().inBeats() != 1.0)
            return fail ("generated expression preserves performed notes");
    }
    expressionEdit->dispatchPendingUpdatesSynchronously();
    auto& expressionTransport = expressionEdit->getTransport();
    expressionTransport.ensureContextAllocated (true);
    expressionTransport.setPosition (0_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80))
        return fail ("start written native sampler playback");
    auto* expressionPlayback = expressionTransport.getCurrentPlaybackContext();
    if (! expressionPlayback) return fail ("written native sampler playback context");
    std::array<float, 4> peaks {};
    std::array<bool, 4> keys {};
    for (int i = 0; i < 780; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        const double at = expressionEdit->tempoSequence.toBeats (expressionPlayback->getPosition()).inBeats();
        const int index = (int) std::floor (at / 2.0);
        if (index >= 0 && index < 4 && at - index * 2.0 > .20 && at - index * 2.0 < .65)
        {
            peaks[(size_t) index] = jmax (peaks[(size_t) index], buffer.getRMSLevel (0, 0, blockSize));
            keys[(size_t) index] = keys[(size_t) index] || native->activeKeyswitch (1) == (index == 2 ? 25 : 24);
        }
        if (i % 12 == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    expressionTransport.stop (false, false);
    std::printf ("N4 native expression RMS p/ramp %.6f ff %.6f pizz %.6f arco %.6f; keys %d %d %d %d\n",
        (double) peaks[0], (double) peaks[1], (double) peaks[2], (double) peaks[3],
        (int) keys[0], (int) keys[1], (int) keys[2], (int) keys[3]);
    if (! std::all_of (keys.begin(), keys.end(), [] (bool b) { return b; })
        || ! std::all_of (peaks.begin(), peaks.end(), [] (float p) { return std::isfinite (p) && p > .0001f; })
        || peaks[1] < peaks[0] * 1.35f || peaks[2] >= peaks[0] * .8f)
        return fail ("audible native CC11 contrast and authored keyswitch playback");
    // Start within the sounding pizzicato note after the prior transport
    // run finished on arco. Tracktion should chase both CC11 and the switch.
    expressionTransport.setPosition (2.125_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80)) return fail ("start inside a technique note");
    float seekRms = 0.f;
    bool soughtPizzicato = false;
    for (int i = 0; i < 30; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        seekRms = jmax (seekRms, buffer.getRMSLevel (0, 0, blockSize));
        soughtPizzicato |= native->activeKeyswitch (1) == 25;
    }
    expressionTransport.stop (false, false);
    std::printf ("N4 seek inside pizzicato RMS %.6f; keyswitch %d\n", (double) seekRms, (int) soughtPizzicato);
    if (! soughtPizzicato || ! std::isfinite (seekRms) || seekRms < .0001f)
        return fail ("seek restores audible native pizzicato playback");
    expressionTransport.setLoopRange ({ 2.125_tp, 2.375_tp });
    expressionTransport.looping = true;
    expressionTransport.setPosition (2.125_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80)) return fail ("start native sampler loop");
    auto* playback = expressionTransport.getCurrentPlaybackContext();
    if (! playback) return fail ("native sampler loop context");
    auto previous = playback->getPosition();
    bool wrapped = false;
    float loopRms = 0.f;
    for (int i = 0; i < 124; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        const auto at = playback->getPosition();
        wrapped |= at + te::TimeDuration::fromSeconds (.01) < previous;
        previous = at;
        if (wrapped && native->activeKeyswitch (1) == 25)
            loopRms = jmax (loopRms, buffer.getRMSLevel (0, 0, blockSize));
    }
    expressionTransport.stop (false, false);
    expressionTransport.looping = false;
    std::printf ("N4 loop inside pizzicato RMS %.6f; wrapped %d\n", (double) loopRms, (int) wrapped);
    if (! wrapped || ! std::isfinite (loopRms) || loopRms < .0001f)
        return fail ("loop restores audible native pizzicato playback");
    if (! te::EditFileOperations (*expressionEdit).writeToFile (expressionFile.getFile(), false))
        return fail ("save written native expression");
    auto expressionReopened = te::loadEditFromFile (engine, expressionFile.getFile());
    auto* voiceReopened = expressionReopened ? dynamic_cast<te::MidiClip*> (te::findClipForID (*expressionReopened, voice->itemID)) : nullptr;
    if (! voiceReopened || voiceReopened->getSequence().getControllerEvents().size() != ccCount)
        return fail ("reopen generated expression");
    int retainedMarks = 0;
    for (auto* note : voiceReopened->getSequence().getNotes())
        if ((bool) note->state[techniqueOwned]) ++retainedMarks;
    if (retainedMarks != 4) return fail ("reopen notation-generated technique ownership");
    std::puts ("PASS N4 persistent hairpin, protected manual expression, native CC11 contrast, verified pizzicato/arco switches and reopen");
    const auto refreshAfterPlayback = [&]
    {
        if (! wait ([&] { return ! expressionTransport.isPlaying() && ! expressionTransport.isRecording(); }, 50))
            return false;
        expressionEdit->dispatchPendingUpdatesSynchronously();
        window.snapshot();
        return true;
    };
    TemporaryFile presetFile (".studiosampler");
    if (native->savePreset (presetFile.getFile()).failed()) return fail ("save original native fixture preset");
    // Saving the preset updates the sampler state watched by the notation editor.
    if (! refreshAfterPlayback()) return fail ("refresh the expression editor after playback and preset save");
    if (! issue ("applyDynamics", musical[0], {}, {}, {}, 0.0, false, 1)
        || performed.getControllerEvents().size() != ccCount
        || std::any_of (performed.getControllerEvents().begin(), performed.getControllerEvents().end(),
            [] (const auto* event) { return event->getType() == 1; }))
        return fail ("unsupported CC1 request leaves the prior CC11 performance intact");
    if (! issue ("clearDynamics", musical[0]) || ! performed.getControllerEvents().isEmpty())
    {
        std::fprintf (stderr, "Hosted dynamics remained at %d points after clear. Transport %d, dirty region %d\n",
            performed.getControllerEvents().size(), (int) expressionTransport.isPlaying(), (int) window.changed);
        return fail ("clear score-owned dynamics before choosing authored modulation");
    }
    auto responsive = native->instrument();
    responsive.zones.push_back (responsive.zones.front());
    for (size_t index : { 0u, 2u })
    {
        auto& layer = responsive.zones[index].mapping;
        layer.gainDb = index == 0 ? -20.f : 0.f;
        auto& shape = layer.sfz;
        shape.enabled = shape.cc1GainEnabled = true;
        shape.cc1Default = 86;
        for (size_t v = 0; v < shape.cc1Gain.size(); ++v)
        {
            const auto fraction = (float) v / 127.f;
            shape.cc1Gain[v] = index == 0 ? 1.f - fraction : fraction;
        }
    }
    native->commitImport (std::move (responsive));
    window.snapshot();
    if (! authoredDynamicsDefault (*native).has_value()) return fail ("recognize verified gain crossfade tables");
    auto* manualCC1 = performed.addControllerEvent (1_bp, 1, 50 << 7, nullptr);
    if (! manualCC1) return fail ("prepare manual mod-wheel fixture");
    window.snapshot();
    if (! issue ("applyDynamics", musical[0], {}, {}, {}, 0.0, false, 1)
        || performed.getControllerEvents().size() != 1 || manualCC1->getControllerValue() != (50 << 7))
        return fail ("authored modulation protects recorded CC1");
    performed.removeControllerEvent (*manualCC1, nullptr);
    auto* manualGain = performed.addControllerEvent (0_bp, 11, 96 << 7, nullptr);
    if (! manualGain) return fail ("prepare manual gain fixture");
    window.snapshot();
    if (! issue ("applyDynamics", musical[0], {}, {}, {}, 0.0, false, 1)
        || performed.getControllerEvents().size() != ccCount + 1
        || manualGain->getControllerValue() != (96 << 7))
        return fail ("author CC1 while preserving independent manual CC11");
    expressionEdit->dispatchPendingUpdatesSynchronously();
    expressionTransport.ensureContextAllocated (true);
    expressionTransport.setPosition (0_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80))
        return fail ("start authored native crossfade");
    expressionPlayback = expressionTransport.getCurrentPlaybackContext();
    if (! expressionPlayback) return fail ("authored modulation playback context");
    float quietLayer = 0.f, loudLayer = 0.f;
    for (int i = 0; i < 270; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        const double at = expressionEdit->tempoSequence.toBeats (expressionPlayback->getPosition()).inBeats();
        const auto rms = buffer.getRMSLevel (0, 0, blockSize);
        if (at > .15 && at < .35) quietLayer = jmax (quietLayer, rms);
        if (at > 2.15 && at < 2.35) loudLayer = jmax (loudLayer, rms);
        if (i % 12 == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    expressionTransport.stop (false, false);
    std::printf ("N4 authored CC1 layer crossfade RMS pp %.6f ff %.6f\n", (double) quietLayer, (double) loudLayer);
    if (! std::isfinite (quietLayer) || ! std::isfinite (loudLayer)
        || quietLayer < .0001f || loudLayer < quietLayer * 1.6f)
        return fail ("authored routing audibly crossfades native layers");
    if (! refreshAfterPlayback()) return fail ("settle the authored modulation editor after playback");
    if (! issue ("clearDynamics", musical[0]) || performed.getControllerEvents().size() != 1
        || performed.getControllerEvents().getFirst() != manualGain)
        return fail ("clear CC1 generated data without touching manual CC11");
    std::puts ("PASS N4 authored CC1 native layer crossfade and per-controller manual ownership");
    auto* middle = performed.addNote (66, 1_bp, te::BeatDuration::fromBeats (.25), 86, 0, nullptr);
    if (! middle) return fail ("create an earlier endpoint for automatic score dynamics");
    middle->state.setProperty ("studioScoreId", Uuid().toString(), nullptr);
    window.snapshot();
    if (! issue ("followDynamics", musical[0], {}, {}, {}, 0.0, true)
        || (int) voice->state["studioNotationFollowDynamics"] != 1
        || performed.getControllerEvents().size() != ccCount + 1)
        return fail ("Follow Score chooses compatible authored CC1 and retains manual CC11");
    auto countOwned = [&]
    {
        return std::count_if (performed.getControllerEvents().begin(), performed.getControllerEvents().end(),
            [] (const auto* point) { return (bool) point->state["studioNotationGeneratedDynamics"]; });
    };
    const auto priorAnchor = musical[0]["studioHairpinEnd"].toString();
    const auto oldRow = voice->itemID.toString() + "/" + musical[0]["studioScoreId"].toString();
    const auto newRow = voice->itemID.toString() + "/" + middle->state["studioScoreId"].toString();
    auto request = JSON::parse (R"({"op":"span","kind":"crescendo"})");
    request.getDynamicObject()->setProperty ("id", oldRow);
    request.getDynamicObject()->setProperty ("previous", oldRow);
    request.getDynamicObject()->setProperty ("end", newRow);
    request.getDynamicObject()->setProperty ("revision", window.revision);
    window.receive (request);
    const auto resized = countOwned();
    if (resized >= ccCount || resized < 8 || musical[0]["studioHairpinEnd"] != middle->state["studioScoreId"]
        || manualGain->getControllerValue() != (96 << 7))
        return fail ("editing the hairpin regenerates only score-owned CC1");
    if (! expressionEdit->getUndoManager().undo() || countOwned() != ccCount
        || musical[0]["studioHairpinEnd"].toString() != priorAnchor
        || ! expressionEdit->getUndoManager().redo() || countOwned() != resized
        || musical[0]["studioHairpinEnd"] != middle->state["studioScoreId"])
        return fail ("undo and redo update written hairpin and generated expression together");
    window.snapshot();
    expressionEdit->dispatchPendingUpdatesSynchronously();
    expressionTransport.ensureContextAllocated (true);
    expressionTransport.setPosition (0_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80))
        return fail ("start automatic score dynamics playback");
    expressionPlayback = expressionTransport.getCurrentPlaybackContext();
    if (! expressionPlayback) return fail ("automatic score dynamics playback context");
    float followedQuiet = 0.f, followedLoud = 0.f;
    for (int i = 0; i < 270; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        const auto beat = expressionEdit->tempoSequence.toBeats (expressionPlayback->getPosition()).inBeats();
        if (beat > .15 && beat < .35) followedQuiet = jmax (followedQuiet, buffer.getRMSLevel (0, 0, blockSize));
        if (beat > 2.15 && beat < 2.35) followedLoud = jmax (followedLoud, buffer.getRMSLevel (0, 0, blockSize));
        if (i % 12 == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    expressionTransport.stop (false, false);
    std::printf ("N4.8 Follow Score RMS pp %.6f ff %.6f; resize %lld to %lld CC1 points\n",
        (double) followedQuiet, (double) followedLoud, (long long) ccCount, (long long) resized);
    if (! std::isfinite (followedQuiet) || ! std::isfinite (followedLoud)
        || followedQuiet < .0001f || followedLoud < followedQuiet * 1.6f || ! refreshAfterPlayback())
        return fail ("automatically regenerated score dynamics produce audible layer contrast");
    auto* performedOverride = performed.addControllerEvent (7_bp, 1, 38 << 7, nullptr);
    if (! performedOverride) return fail ("manual override fixture");
    window.snapshot();
    if (! issue ("clearSpan", musical[0], {}, "crescendo") || countOwned() != 0
        || performedOverride->getControllerValue() != (38 << 7) || manualGain->getControllerValue() != (96 << 7)
        || musical[0]["studioHairpinEnd"].toString().isNotEmpty())
        return fail ("deleting a score marking respects a newly recorded expression override");
    std::puts ("PASS N4.8 automatic expression regeneration, audible native routing and manual controller ownership");
    performed.removeControllerEvent (*performedOverride, nullptr);
    const auto splitTime = expressionEdit->tempoSequence.toTime (1_bp);
    auto* expressionRight = dynamic_cast<te::MidiClip*> (voiceTrack->splitClip (*voice, splitTime));
    if (! expressionRight) return fail ("split a native sampler passage inside the hairpin");
    window.snapshot();
    const auto later = std::find_if (window.rows.begin(), window.rows.end(), [&] (const auto& item)
        { return item.clip == expressionRight->itemID && item.writtenId == musical[1]["studioScoreId"].toString(); });
    if (later == window.rows.end() || ! issue ("span", musical[0], {}, "crescendo", later->id))
        return fail ("apply a written crescendo across the native region split");
    const auto nativeSeam = expressionRight->getContentBeatAtTime (splitTime);
    const auto pointAtSeam = std::find_if (expressionRight->getSequence().getControllerEvents().begin(),
        expressionRight->getSequence().getControllerEvents().end(), [&] (const auto* point)
        { return point->getType() == 1 && point->getBeatPosition() == nativeSeam
            && (bool) point->state["studioNotationGeneratedDynamics"]; });
    if (pointAtSeam == expressionRight->getSequence().getControllerEvents().end()
        || (*pointAtSeam)->getControllerValue() != (81 << 7) || manualGain->getControllerValue() != (96 << 7))
        return fail ("own the correct authored cross-region seam level and preserve manual gain");
    expressionEdit->dispatchPendingUpdatesSynchronously();
    expressionTransport.ensureContextAllocated (true);
    expressionTransport.setPosition (0_tp);
    expressionTransport.play (false);
    if (! wait ([&] { return expressionTransport.isPlaying(); }, 80))
        return fail ("start automatic cross-region score dynamics");
    expressionPlayback = expressionTransport.getCurrentPlaybackContext();
    if (! expressionPlayback) return fail ("cross-region score dynamics playback context");
    float splitQuiet = 0.f, splitLoud = 0.f;
    for (int i = 0; i < 270; ++i)
    {
        buffer.clear(); midi.clear();
        audio.processBlock (buffer, midi);
        const auto beat = expressionEdit->tempoSequence.toBeats (expressionPlayback->getPosition()).inBeats();
        if (beat > .15 && beat < .35) splitQuiet = jmax (splitQuiet, buffer.getRMSLevel (0, 0, blockSize));
        if (beat > 2.15 && beat < 2.35) splitLoud = jmax (splitLoud, buffer.getRMSLevel (0, 0, blockSize));
        if (i % 12 == 0) MessageManager::getInstance()->runDispatchLoopUntil (2);
    }
    expressionTransport.stop (false, false);
    std::printf ("N4.9 native cross-region hairpin RMS pp %.6f ff %.6f\n", (double) splitQuiet, (double) splitLoud);
    if (! std::isfinite (splitQuiet) || ! std::isfinite (splitLoud)
        || splitQuiet < .0001f || splitLoud < splitQuiet * 1.6f)
        return fail ("audible score-derived layer contrast survives clip boundaries");
    TemporaryFile arrangedFile (".tracktionedit");
    auto arranged = te::createEmptyEdit (engine, arrangedFile.getFile());
    const ScopeGuard restoreArrangement { [&] { roll.setClip (nullptr); shownEdit = expressionEdit.get(); window.watch (expressionEdit->state); } };
    roll.setClip (nullptr);
    shownEdit = arranged.get();
    window.watch (arranged->state);
    const auto setup = JSON::parse (R"({"op":"newScore","template":"winds","name":"Wind study","bars":4,
        "bpm":108,"numerator":4,"denominator":4,"key":0})");
    window.scorePresets["winds"][0] = presetFile.getFile().getNonexistentSibling (false);
    window.receive (setup);
    if (! wait ([&] { return ! window.pendingScore; }, 100)
        || arranged->state.getChildWithName ("STUDIO_COMPOSED_SCORE").isValid())
        return fail ("missing native preset leaves the project empty");
    window.scorePresets["winds"][0] = presetFile.getFile();
    window.receive (setup);
    if (! wait ([&] { return ! window.pendingScore; }, 100)
        || ! arranged->state.getChildWithName ("STUDIO_COMPOSED_SCORE").isValid())
        return fail ("New Score installs a local preset prepared in the background");
    int nativeTracks = 0, fallbackTracks = 0;
    for (auto* track : te::getAudioTracks (*arranged))
    {
        if (! track->state.hasProperty ("studioNotationInstrument")) continue;
        if (auto* installed = dynamic_cast<studio::sampler::Plugin*> (track->pluginList[0]))
        {
            if (installed->instrument().zones.size() != 2 || installed->noteArticulations (1).size() != 2)
                return fail ("New Score preserves the local preset's native zones and authored techniques");
            ++nativeTracks;
        }
        else if (dynamic_cast<studio::synth::Plugin*> (track->pluginList[0])) ++fallbackTracks;
    }
    if (nativeTracks != 1 || fallbackTracks != 4) return fail ("preset targets only its selected score part");
    std::puts ("PASS N4 native preset selection, missing-source rollback, woodwind template and explicit Studio Synth fallbacks");
    return 0;
}
}
