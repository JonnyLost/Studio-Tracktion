// SPDX-License-Identifier: GPL-3.0-or-later
#include "Window.h"
#include "NoteArticulations.h"
#include "StudioUI.h"

namespace studio::notation
{
using namespace juce;
namespace
{
std::optional<WebBrowserComponent::Resource> resource (const String& path)
{
    const auto name = path == "/" ? String ("index.html") : path.substring (1);
    if (name != "index.html" && name != "engine.js" && name != "score.js"
        && name != "editor.js" && name != "style.css") return {};
    auto file = File::getSpecialLocation (File::currentExecutableFile).getParentDirectory()
        .getSiblingFile ("Resources").getChildFile ("Notation").getChildFile (name);
    FileInputStream stream (file);
    if (! stream.openedOk()) return {};
    WebBrowserComponent::Resource r;
    r.mimeType = name.endsWith (".js") ? "text/javascript" : name.endsWith (".css") ? "text/css" : "text/html";
    r.data.resize (static_cast<size_t> (stream.getTotalLength()));
    if (stream.read (r.data.data(), (int) r.data.size()) != (int) r.data.size()) return {};
    return r;
}

Note performed (te::MidiNote& n)
{
    return { n.getStartBeat().inBeats(), n.getLengthBeats().inBeats(), n.getNoteNumber() };
}

double sourceBeat (te::MidiClip& c, te::TimePosition time)
{
    return c.getContentBeatAtTime (time).inBeats();
}

bool reservedPitch (te::MidiClip& c, int pitch, const std::optional<designer::Profile>& profile)
{
    if (auto* sampler = noteart::nativeSampler (c))
        if (sampler->authoredSwitchForInput (c.getMidiChannel().getChannelNumber(), pitch) >= 0) return true;
    if (profile)
        for (const auto& e : profile->elements)
            if (e.binding.type == "note" && e.binding.number == pitch) return true;
    return false;
}
}

Window::Window (StudioPianoRoll& p, std::function<void(bool)> action)
    : DocumentWindow ("Studio Notation", Colour (0xff222934), DocumentWindow::allButtons),
      piano (p), transport (std::move (action)),
      browser (Browser::Options{}.withNativeIntegrationEnabled().withKeepPageLoadedWhenBrowserIsHidden()
               .withResourceProvider (resource)
               .withEventListener ("notation", [this] (var v) { receive (v); }))
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setContentNonOwned (&browser, false);
    centreWithSize (1120, 760);
    setVisible (true);
    browser.goToURL (Browser::getResourceProviderRoot());
}

Window::~Window() { stopTimer(); clearContentComponent(); }
void Window::closeButtonPressed() { setVisible (false); }

void Window::send (const char* name, const var& data)
{
    browser.emitEventIfBrowserIsVisible (Identifier (name), data);
}

void Window::timerCallback()
{
    if (! isShowing()) return;
    if (scale != appearance.interfacePercent()) send ("scale", scale = appearance.interfacePercent());
    if (! source.isValid()) return;
    auto* c = piano.getClip();
    if (! c || ! c->hasValidSequence() || c->getSequence().state != source)
    {
        source = {};
        rows.clear();
        send ("stale", "Active clip changed. Reload from Piano Roll.");
        return;
    }
    const auto now = c->edit.getTransport().getPosition();
    const auto beat = sourceBeat (*c, now) - begin;
    if (! lastBeat || *lastBeat != beat)
    {
        lastBeat = beat;
        send ("beat", beat);
    }
    if (selected != piano.scoreSelection())
    {
        selected = piano.scoreSelection();
        for (auto& row : rows)
            if (row.state == selected) return send ("selection", row.id);
        send ("selection", "");
    }
}

void Window::snapshot()
{
    auto previous = std::move (rows);
    rows.clear();
    lastBeat.reset();
    source = {};
    auto* c = piano.getClip();
    if (! c || ! designer::supportedPerformanceClip (*c))
        return send ("unavailable", "Choose a linear, unmuted MIDI clip without takes, MPE, groove or quantisation.");
    begin = sourceBeat (*c, c->getPosition().getStart());
    end = sourceBeat (*c, c->getPosition().getEnd());
    if (! (end > begin && end - begin <= 1024) || c->getSequence().getNumNotes() > 8192)
        return send ("unavailable", "Use a clip of up to 1024 beats and 8192 notes.");
    source = c->getSequence().state;
    revision = Uuid().toString();
    selected = piano.scoreSelection();
    var packet (new DynamicObject());
    auto* o = packet.getDynamicObject();
    o->setProperty ("revision", revision);
    o->setProperty ("name", c->getName());
    o->setProperty ("length", end - begin);
    auto& meter = c->edit.tempoSequence.getTimeSigAt (c->getPosition().getStart());
    o->setProperty ("numerator", meter.numerator.get());
    o->setProperty ("denominator", meter.denominator.get());
    const auto profile = piano.performanceProfile (*c);
    Array<var> techniques, notes;
    if (profile)
        for (const auto& e : profile->elements)
            techniques.add (e.label + " / " + e.semantic);
    o->setProperty ("techniques", techniques);
    std::set<String> used;
    for (auto* n : c->getSequence().getNotes())
    {
        auto v = performed (*n);
        if (designer::isNamedEvent (n->state) || reservedPitch (*c, v.pitch, profile)
            || v.start < begin || v.start >= end) continue;
        String id = n->state["studioScoreId"].toString();
        // Read-only projection never marks a project dirty. Retain temporary
        // IDs on refresh, promote the touched ID in the same undo transaction.
        if (id.isEmpty() && rows.size() < previous.size() && previous[rows.size()].state == n->state)
            id = previous[rows.size()].id;
        if (id.isEmpty() || used.count (id)) id = Uuid().toString();
        used.insert (id);
        rows.push_back ({ n->state, v, id });
        var item (new DynamicObject());
        auto* data = item.getDynamicObject();
        data->setProperty ("id", id);
        data->setProperty ("start", v.start - begin);
        data->setProperty ("duration", v.length);
        data->setProperty ("pitch", v.pitch);
        data->setProperty ("art", n->state["studioWrittenArt"].toString());
        data->setProperty ("dynamic", n->state["studioWrittenDynamic"].toString());
        notes.add (item);
        if (selected == n->state) o->setProperty ("selected", id);
    }
    o->setProperty ("notes", notes);
    send ("clip", packet);
}

void Window::receive (const var& v)
{
    const auto op = v["op"].toString();
    if (op == "ready") { startTimerHz (20); return snapshot(); }
    if (op == "reload") return snapshot();
    if (op == "save" || op == "open") return xmlFile (op == "save", v["xml"].toString());
    if (op == "detach") { source = {}; rows.clear(); return; }
    auto* c = piano.getClip();
    if (! c || ! c->hasValidSequence() || c->getSequence().state != source
        || v["revision"].toString() != revision || begin != sourceBeat (*c, c->getPosition().getStart())
        || end != sourceBeat (*c, c->getPosition().getEnd()))
        return send ("stale", "Clip changed. Reload from Piano Roll.");
    if (c->edit.getTransport().isRecording()) return send ("notice", "Stop recording before editing.");
    if (op == "stop") return transport (false);
    if (! piano.canWritePerformance() || ! designer::supportedPerformanceClip (*c))
        return send ("notice", "Stop playback and finish other edits first.");
    if (op == "play") return transport (true);
    if (op == "seek")
    {
        const double beat = begin + (double) v["start"];
        if (beat >= begin && beat < end)
            c->edit.getTransport().setPosition (c->getTimeOfContentBeat (te::BeatPosition::fromBeats (beat)));
        return;
    }
    if (op == "undo" || op == "redo")
    {
        if (op == "undo") c->edit.undo(); else c->edit.redo();
        // Undo can replace the current clip. Refresh only through the active roll.
        return snapshot();
    }
    auto& seq = c->getSequence();
    Row* row = nullptr;
    if (op != "add")
        for (auto& r : rows)
            if (r.id == v["id"].toString()) { row = &r; break; }
    auto* n = row ? seq.getNoteFor (row->state) : nullptr;
    if (op != "add" && (! n || performed (*n) != row->note || designer::isNamedEvent (n->state)))
        return send ("stale", "Note changed. Reload from Piano Roll.");
    if (op == "select") { piano.selectFromScore (n->state); return; }
    const auto profile = piano.performanceProfile (*c);
    if (n && reservedPitch (*c, n->getNoteNumber(), profile)) return send ("notice", "Reserved instrument pitch.");
    auto* um = c->getUndoManager();
    if (! um) return;
    const String value = v["value"].toString();
    const bool mark = op == "art" || op == "dynamic";
    if (mark)
    {
        const StringArray allowed = op == "art" ? StringArray { "", "accent", "staccato", "tenuto" }
                                                : StringArray { "", "pp", "p", "mp", "mf", "f", "ff" };
        if (! allowed.contains (value)) return;
    }
    else
    {
        if (op != "add" && op != "move" && op != "delete") return;
        if (noteart::assigned (n ? n->state : ValueTree()))
            return send ("notice", "Edit assigned performance notes in Piano Roll.");
        for (auto* event : seq.getNotes())
            if (noteart::assigned (event->state))
                return send ("notice", "Edit clips with generated switches in Piano Roll.");
    }
    Note target {};
    if (op == "move" || op == "add")
    {
        target = op == "move" ? Note { row->note.start + (double) v["delta"], row->note.length,
                                       row->note.pitch + jlimit (-127, 127, (int) v["steps"]) }
                              : Note { begin + (double) v["start"], (double) v["duration"], (int) v["pitch"] };
        if (! valid (target, begin, end) || reservedPitch (*c, target.pitch, profile))
            return send ("notice", "Outside clip or reserved instrument pitch.");
        for (auto* other : seq.getNotes())
            if (other != n && (overlaps (target, performed (*other))
                || (designer::isNamedEvent (other->state) && other->getNoteNumber() == target.pitch)))
                return send ("notice", "That pitch overlaps another event.");
    }
    um->beginNewTransaction ("Studio Notation");
    if (op == "delete") { seq.removeNote (*n, um); n = nullptr; }
    else if (op == "add")
        n = seq.addNote (target.pitch, te::BeatPosition::fromBeats (target.start),
                         te::BeatDuration::fromBeats (target.length), 100, 0, um);
    else if (op == "move")
    {
        if (target.start != row->note.start)
            n->setStartAndLength (te::BeatPosition::fromBeats (target.start), n->getLengthBeats(), um);
        if (target.pitch != row->note.pitch) n->setNoteNumber (target.pitch, um);
    }
    else n->state.setProperty (op == "art" ? "studioWrittenArt" : "studioWrittenDynamic", value, um);
    if (n) n->state.setProperty ("studioScoreId", row && op != "add" ? row->id : Uuid().toString(), um);
    um->beginNewTransaction();
    piano.selectFromScore (n ? n->state : ValueTree());
    piano.refresh();
    if (piano.onMidiChanged) piano.onMidiChanged();
    snapshot();
}

void Window::xmlFile (bool save, String xml)
{
    if (chooser || (save && xml.isEmpty())) return;
    const auto suggestion = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Score.musicxml");
    chooser = std::make_unique<FileChooser> (save ? "Export MusicXML" : "Open MusicXML",
                                             save ? suggestion : File(), "*.musicxml;*.xml");
    const int mode = save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                          : FileBrowserComponent::openMode;
    chooser->launchAsync (mode | FileBrowserComponent::canSelectFiles,
        [safe = Component::SafePointer<Window> (this), save, xml] (const FileChooser& dialog)
        {
            if (! safe) return;
            auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == File()) return;
            if (save)
            {
                if (! file.hasFileExtension ("musicxml;xml")) return safe->send ("notice", "Choose a .musicxml or .xml file.");
                safe->send ("notice", file.replaceWithText (xml) ? "MusicXML saved." : "Save failed.");
            }
            else if (file.getSize() > 0 && file.getSize() <= 8 * 1024 * 1024)
                safe->send ("openXml", file.loadFileAsString());
            else safe->send ("notice", "Choose an uncompressed MusicXML file up to 8 MiB.");
        });
}
}
