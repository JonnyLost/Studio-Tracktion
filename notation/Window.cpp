// SPDX-License-Identifier: GPL-3.0-or-later
#include "Window.h"
#include "NoteArticulations.h"
#include "Expression.h"
#include "StudioUI.h"
#include "FilmScoringState.h"
#include "FilmScoringCueSheet.h"

namespace studio::notation
{
using namespace juce;
namespace
{
File notationResources()
{
    return File::getSpecialLocation (File::currentExecutableFile).getParentDirectory()
        .getSiblingFile ("Resources").getChildFile ("Notation");
}

std::optional<WebBrowserComponent::Resource> resource (const String& path)
{
    const auto name = path == "/" ? String ("index.html") : path.substring (1);
    if (name != "index.html" && name != "engine.js" && name != "score.js"
        && name != "editor.js" && name != "interaction.js" && name != "style.css" && name != "BravuraText.otf") return {};
    auto file = notationResources().getChildFile (name);
    FileInputStream stream (file);
    if (! stream.openedOk()) return {};
    WebBrowserComponent::Resource r;
    r.mimeType = name.endsWith (".js") ? "text/javascript" : name.endsWith (".css") ? "text/css"
               : name.endsWith (".otf") ? "font/otf" : "text/html";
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

constexpr auto followDynamics = "studioNotationFollowDynamics";
constexpr auto generated = "studioNotationGeneratedDynamics";

bool acceptedMark (const String& op, const String& value)
{
    const StringArray choices = op == "art"
        ? StringArray { "", "accent", "staccato", "tenuto", "fermata", "up-bow", "down-bow",
                        "pizzicato", "arco", "spiccato", "marcato", "tremolo", "con sordino", "senza sordino" }
        : StringArray { "", "pp", "p", "mp", "mf", "f", "ff" };
    return choices.contains (value);
}

void setWrittenMark (ValueTree tree, const String& op, const String& value, UndoManager& undo)
{
    if (op == "art" && tree["studioWrittenArt"].toString() != value)
        tree.removeProperty (techniqueBinding, &undo);
    tree.setProperty (op == "art" ? "studioWrittenArt" : "studioWrittenDynamic", value, &undo);
}

struct SpanProperties
{
    const char* end;
    const char* id;
    bool hairpin;
};

std::optional<SpanProperties> spanProperties (const String& kind)
{
    if (kind == "slur") return SpanProperties { "studioSlurEnd", "studioSlurId", false };
    if (kind == "tie") return SpanProperties { "studioTieEnd", "studioTieId", false };
    if (kind == "crescendo" || kind == "diminuendo")
        return SpanProperties { "studioHairpinEnd", "studioHairpinId", true };
    return {};
}

void removeSpan (ValueTree tree, SpanProperties properties, UndoManager& undo)
{
    tree.removeProperty (properties.end, &undo);
    tree.removeProperty (properties.id, &undo);
    if (properties.hairpin) tree.removeProperty ("studioHairpinKind", &undo);
}

void removeInboundSpans (te::MidiList& seq, const std::set<String>& targets, UndoManager& undo)
{
    for (auto* note : seq.getNotes())
        for (const auto* kind : { "slur", "tie", "crescendo" })
        {
            const auto properties = *spanProperties (kind);
            if (targets.count (note->state[properties.end].toString())) removeSpan (note->state, properties, undo);
        }
}

Result reconcileWrittenDynamics (te::MidiClip& clip, UndoManager& undo, bool apply, int controller,
                                 double begin, const std::optional<designer::Profile>& profile, bool automatic)
{
    auto* c = &clip;
    auto* um = &undo;
    auto& seq = c->getSequence();
    const auto controllerName = "CC" + String (controller);
    int initial = 86;
    Array<ValueTree> owned;
    bool manualExpression = false;
    for (auto* event : seq.getControllerEvents())
    {
        if (event->getType() != 1 && event->getType() != 11) continue;
        if ((bool) event->state[generated]) owned.add (event->state);
        else if (event->getType() == controller) manualExpression = true;
    }
    std::map<double, int> plan;
    if (apply)
    {
        auto* track = c->getAudioTrack();
        auto* native = noteart::nativeSampler (*c);
        if (! native || ! track || track->getClips().size() != 1)
            return Result::fail ("Apply dynamics currently requires one linear region on a native sampler track.");
        if (controller == 1)
        {
            const auto authoredInitial = authoredDynamicsDefault (*native);
            if (! authoredInitial)
                return Result::fail ("The loaded preset has no supported authored CC1 curves. CC11 gain is available.");
            initial = *authoredInitial;
        }
        if (manualExpression)
            return Result::fail ("Existing " + controllerName + " is preserved. Choose another supported controller to apply score dynamics.");
        const std::map<String, int> levels { { "pp", 34 }, { "p", 50 }, { "mp", 68 },
                                            { "mf", 86 }, { "f", 106 }, { "ff", 127 } };
        for (auto* note : seq.getNotes())
        {
            if (designer::isNamedEvent (note->state) || reservedPitch (*c, note->getNoteNumber(), profile)) continue;
            const auto found = levels.find (note->state["studioWrittenDynamic"].toString());
            if (found == levels.end()) continue;
            const double at = note->getStartBeat().inBeats();
            if (! designer::fits (*c, at))
                return Result::fail ("A written dynamic is outside the playable region.");
            const auto [item, inserted] = plan.emplace (at, found->second);
            if (! inserted && item->second != found->second)
                return Result::fail ("Different written dynamics at one onset need separate tracks.");
        }
        struct Ramp { double begin, end; bool up; };
        std::vector<Ramp> ramps;
        std::map<String, te::MidiNote*> anchors;
        std::set<String> ambiguous;
        for (auto* note : seq.getNotes())
        {
            if (designer::isNamedEvent (note->state)) continue;
            const auto id = note->state["studioScoreId"].toString();
            if (id.isNotEmpty() && ! anchors.emplace (id, note).second) ambiguous.insert (id);
        }
        for (auto* note : seq.getNotes())
        {
            if (designer::isNamedEvent (note->state)) continue;
            const auto kind = note->state["studioHairpinKind"].toString();
            if (kind != "crescendo" && kind != "diminuendo") continue;
            const auto id = note->state["studioHairpinEnd"].toString();
            const auto target = anchors.find (id);
            const double begin = note->getStartBeat().inBeats();
            if (id.isEmpty() || ambiguous.count (id) || target == anchors.end())
                return Result::fail ("A hairpin endpoint is missing or ambiguous. Repair the marking before applying dynamics.");
            const double end = target->second->getStartBeat().inBeats();
            if (end <= begin || ! designer::fits (*c, begin) || ! designer::fits (*c, end))
                return Result::fail ("A hairpin must end at a later note inside the region.");
            ramps.push_back ({ begin, end, kind == "crescendo" });
        }
        std::sort (ramps.begin(), ramps.end(), [] (const auto& a, const auto& b) { return a.begin < b.begin; });
        double previousEnd = -1;
        for (const auto& ramp : ramps)
        {
            if (ramp.begin < previousEnd)
                return Result::fail ("Overlapping hairpins require separate tracks.");
            previousEnd = ramp.end;
            const auto next = plan.upper_bound (ramp.begin);
            if (! automatic && next != plan.end() && next->first < ramp.end)
                return Result::fail ("A written dynamic lies inside a hairpin. Split the marking at that note.");
            const int from = next == plan.begin() ? initial : std::prev (next)->second;
            std::vector<std::pair<double, int>> stops { { ramp.begin, from } };
            for (auto point = next; point != plan.end() && point->first <= ramp.end; ++point)
                stops.push_back (*point);
            if (stops.back().first < ramp.end)
                stops.emplace_back (ramp.end, jlimit (1, 127, stops.back().second + (ramp.up ? 24 : -24)));
            for (size_t i = 1; i < stops.size(); ++i)
            {
                const auto [start, quiet] = stops[i - 1];
                const auto [finish, loud] = stops[i];
                if (! automatic && ((ramp.up && loud <= quiet) || (! ramp.up && loud >= quiet)))
                    return Result::fail ("The hairpin direction conflicts with its ending dynamic or has no remaining range.");
                const int steps = jlimit (1, 512, (int) std::ceil ((finish - start) * 8.0));
                for (int j = 0; j <= steps; ++j)
                {
                    const double fraction = (double) j / steps;
                    const double beat = j == steps ? finish : start + fraction * (finish - start);
                    plan[beat] = (int) std::round (quiet + fraction * (loud - quiet));
                }
            }
            if (plan.size() > 8192) return Result::fail ("Too many generated expression points in this region.");
        }
        if (plan.empty() && ! automatic)
            return Result::fail ("Add a written dynamic or hairpin first.");
        // A bounded initial value makes a preceding unmarked passage
        // independent of the previous transport run. Explicit marks at
        // the clip start take precedence.
        if (! plan.empty())
        {
            if (! designer::fits (*c, begin))
                return Result::fail ("This region's initial expression position is unsupported.");
            plan.try_emplace (begin, initial);
        }
    }
    if (owned.isEmpty() && plan.empty() && ! automatic) return Result::fail ("No score-generated dynamics to clear.");
    for (const auto& state : owned)
        for (auto* event : seq.getControllerEvents())
            if (event->state == state) { seq.removeControllerEvent (*event, um); break; }
    for (const auto& [beat, level] : plan)
    {
        auto* event = seq.addControllerEvent (te::BeatPosition::fromBeats (beat), controller, level << 7, um);
        if (! event) return Result::fail ("Could not generate score dynamics.");
        event->state.setProperty (generated, true, um);
    }
    return Result::ok();
}

String refreshFollowDynamics (te::MidiClip& clip, UndoManager& undo, double begin,
                              const std::optional<designer::Profile>& profile)
{
    const int controller = (int) clip.state[followDynamics];
    if (controller != 1 && controller != 11) return {};
    const auto result = reconcileWrittenDynamics (clip, undo, true, controller, begin, profile, true);
    if (result.wasOk()) return {};
    // Written edits remain usable if an external controller or patch change
    // makes the previous score-owned playback invalid.
    reconcileWrittenDynamics (clip, undo, false, controller, begin, profile, true);
    return result.getErrorMessage();
}
}

Window::Window (StudioPianoRoll& p, CurrentEdit getEdit, std::function<void(bool)> action, bool openEnsemble)
    : piano (p), currentEdit (std::move (getEdit)), transport (std::move (action)),
      browser (Browser::Options{}.withNativeIntegrationEnabled().withKeepPageLoadedWhenBrowserIsHidden()
               .withResourceProvider (resource)
               .withEventListener ("notation", [this] (var v) { receive (v); })),
      ensemble (openEnsemble)
{
    addAndMakeVisible (browser);
    startTimerHz (20);
}

Window::~Window() { stopTimer(); watch ({}); }
void Window::resized() { browser.setBounds (getLocalBounds()); }

#if STUDIO_SPATIAL_TESTS
void Window::inspectDockedScore (std::function<void(String)> callback)
{
    browser.evaluateJavascript (R"JS(
        typeof clip==='undefined' ? 'loading '+document.readyState :
        [clip?.ensemble, written?.parts.length, !!pages[0]?.img?.complete,
         document.getElementById('picture')?.options.length,
         getComputedStyle(document.body).backgroundColor,
         document.getElementById('status')?.textContent].join('|')
    )JS", [callback = std::move (callback)] (auto result)
    {
        if (const auto* value = result.getResult()) callback (value->toString());
    });
}
#endif

void Window::send (const char* name, const var& data)
{
    browser.emitEventIfBrowserIsVisible (Identifier (name), data);
}

void Window::watch (ValueTree root)
{
    if (root == watched) return;
    watched.removeListener (this);
    nativeDynamics.clear();
    scoreScope = Uuid().toString();
    watched = std::move (root);
    watched.addListener (this);
}

void Window::clipChanged (ValueTree tree)
{
    for (; tree.isValid() && tree != watched; tree = tree.getParent())
        if (tree.hasType ("MIDICLIP") || tree.hasType ("TEMPOSEQUENCE")
            || tree.hasType ("TRACK") || tree.hasType ("FOLDERTRACK") || tree.hasType ("STUDIO_FILM_SCORING"))
        {
            // Ignore plug-in parameter, automation and meter updates.
            changed = true;
            return;
        }
        else if (tree.hasType ("PLUGIN") || tree.hasType ("AUTOMATIONCURVE")) return;
}

bool Window::current (const Source& source, te::MidiClip& c) const
{
    return designer::supportedPerformanceClip (c) && c.getSequence().state == source.state
        && source.begin == sourceBeat (c, c.getPosition().getStart())
        && source.end == sourceBeat (c, c.getPosition().getEnd())
        && source.offset == c.getContentStartBeat().inBeats() - origin;
}

void Window::timerCallback()
{
    if (publication)
    {
        String progress;
        if (auto result = publication->poll (progress))
        {
            publication.reset();
            send ("publishing", *result);
        }
        else if (progress.isNotEmpty() && progress != lastProgress)
        {
            lastProgress = progress;
            send ("notice", progress);
        }
    }
    if (! isShowing() || browser.getLocalBounds().isEmpty())
    {
        if (stepInput.active()) { stepInput.stop(); midiWasHidden = true; }
        if (startedNavigation && ! viewportWasHidden)
        {
            viewportWasHidden = true;
            browser.evaluateJavascript ("window.setScoreViewportVisible?.(false)");
        }
        return;
    }
    if (! startedNavigation)
    {
        // A JUCE dock can be constructed before the native child has a peer
        // or its final bounds. Start WebKit once the panel is actually shown.
        startedNavigation = true;
        browser.goToURL (Browser::getResourceProviderRoot());
        return;
    }
    if (viewportWasHidden)
    {
        viewportWasHidden = false;
        browser.evaluateJavascript ("window.setScoreViewportVisible?.(true)");
    }
    auto* edit = currentEdit();
    if (! edit || edit->state != watched) return;
    if (pendingScore && pendingScore->ready.load (std::memory_order_acquire))
    {
        auto prepared = std::move (pendingScore);
        if (prepared->project == edit->state)
        {
            if (prepared->error.isNotEmpty()) send ("notice", prepared->error);
            else finishScore (*edit, prepared->request, std::move (prepared->instruments));
        }
    }
    if (scale != appearance.interfacePercent() || textScale != appearance.textPercent() || theme != activeTheme)
    {
        scale = appearance.interfacePercent(); textScale = appearance.textPercent(); theme = activeTheme;
        DynamicObject::Ptr data = new DynamicObject();
        data->setProperty ("size", 14.0 * scale * textScale / 10000.);
        const auto& palette = themes::palettes[(size_t) theme];
        data->setProperty ("light", palette.light);
        for (const auto& [key, role] : std::initializer_list<std::pair<const char*, themes::Role>> {
                {"canvas", themes::canvas}, {"rail", themes::rail}, {"panel", themes::panel},
                {"control", themes::control}, {"raised", themes::raised}, {"edge", themes::divider},
                {"well", themes::timeline}, {"text", themes::text}, {"muted", themes::secondary},
                {"accent", themes::action}, {"focus", themes::focus} })
            data->setProperty (key, "#" + Colour (palette.argb[role]).toDisplayString (false));
        send ("appearance", var (data.get()));
    }
    if (midiWasHidden)
    {
        midiWasHidden = false;
        send ("midiState", false);
    }
    if (pendingInitialScore)
    {
        pendingInitialScore = false;
        if (edit->state.getChildWithName ("STUDIO_COMPOSED_SCORE").isValid()) ensemble = true;
        else if (edit->state.getChildWithName ("STUDIO_NOTATION_SCORE").isValid()) return projectScore (false, {});
        return snapshot();
    }
    if (! linked) return;
    if (stepInput.active())
    {
        if (edit->getTransport().isPlaying() || edit->getTransport().isRecording())
        {
            stepInput.stop();
            send ("midiState", false);
        }
        else if (auto chord = stepInput.take (Time::getMillisecondCounterHiRes()); ! chord.isEmpty())
            send ("midiChord", chord);
    }
    const auto hash = edit->tempoSequence.getInternalSequence().hash();
    const auto* active = piano.getClip();
    if (! ensemble && (sources.size() != 1 || ! active || active->itemID != sources.front().id))
        changed = true;
    if (changed || hash != tempoHash)
    {
        if (! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording())
            return snapshot();
    }
    const double beat = edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats() - origin;
    if ((! lastBeat || *lastBeat != beat) && std::isfinite (beat))
    {
        lastBeat = beat;
        send ("beat", beat);
    }
    if (selected != piano.scoreSelection())
    {
        selected = piano.scoreSelection();
        for (const auto& row : rows)
            if (row.state == selected) return send ("selection", row.id);
        send ("selection", "");
    }
}

void Window::snapshot()
{
    auto* edit = currentEdit();
    if (! edit || watched != edit->state) return;
    auto previous = std::move (rows);
    rows.clear();
    sources.clear();
    lastBeat.reset();
    changed = false;
    auto unavailable = [this] (const String& message)
    {
        linked = false;
        send ("unavailable", message);
    };
    const auto eligible = [] (te::MidiClip* clip)
    {
        return clip && designer::supportedPerformanceClip (*clip)
            && clip->getSequence().getNumNotes() <= 8192;
    };
    struct Staff
    {
        te::AudioTrack* track;
        String id;
        std::vector<te::MidiClip*> clips;
    };
    std::vector<Staff> staves;
    int omitted = 0;
    int regionCount = 0;
    if (ensemble)
    {
        for (auto* track : te::getAudioTracks (*edit))
        {
            Staff staff { track, track->itemID.toString(), {} };
            auto* active = piano.getClip();
            if (eligible (active) && active->getAudioTrack() == track
                && staves.size() < 16 && regionCount < 64)
            {
                staff.clips.push_back (active);
                ++regionCount;
            }
            for (auto* item : track->getClips())
            {
                auto* clip = dynamic_cast<te::MidiClip*> (item);
                if (! clip || (clip == active && ! staff.clips.empty() && staff.clips.front() == active)) continue;
                const auto position = clip->getPosition();
                const auto overlapsRegion = [&] (const auto* itemInStaff)
                {
                    const auto other = itemInStaff->getPosition();
                    return position.getStart() < other.getEnd() && other.getStart() < position.getEnd();
                };
                if (! eligible (clip) || staves.size() >= 16 || regionCount >= 64
                    || std::any_of (staff.clips.begin(), staff.clips.end(), overlapsRegion))
                    ++omitted;
                else
                {
                    staff.clips.push_back (clip);
                    ++regionCount;
                }
            }
            if (! staff.clips.empty()) staves.push_back (std::move (staff));
        }
    }
    else if (auto* active = piano.getClip(); eligible (active) && &active->edit == edit)
        staves.push_back ({ active->getAudioTrack(), active->itemID.toString(), { active } });

    if (staves.empty()) return unavailable ("Select an eligible linear MIDI region in Studio, or open MusicXML.");
    auto& tempo = edit->tempoSequence;
    auto first = staves.front().clips.front()->getPosition().getStart();
    auto last = staves.front().clips.front()->getPosition().getEnd();
    for (const auto& staff : staves)
        for (auto* clip : staff.clips)
        {
            first = jmin (first, clip->getPosition().getStart());
            last = jmax (last, clip->getPosition().getEnd());
        }
    auto bar = tempo.toBarsAndBeats (first);
    bar.beats = {};
    origin = ensemble ? tempo.toBeats (bar).inBeats() : tempo.toBeats (first).inBeats();
    length = tempo.toBeats (last).inBeats() - origin;
    if (! (length > 0 && length <= 1024))
        return unavailable ("The linked score can span at most 1024 quarter-note beats.");
    tempoHash = tempo.getInternalSequence().hash();
    linked = true;
    revision = Uuid().toString();
    selected = piano.scoreSelection();
    var packet (new DynamicObject());
    auto* o = packet.getDynamicObject();
    o->setProperty ("revision", revision);
    o->setProperty ("scope", scoreScope);
    const auto score = edit->state.getChildWithName ("STUDIO_COMPOSED_SCORE");
    const bool composed = score.isValid() && (int) score["version"] == 1;
    o->setProperty ("name", ensemble ? (composed ? score["name"].toString() : String ("Ensemble"))
                                      : staves.front().clips.front()->getName());
    if (composed)
    {
        for (const auto* key : {"subtitle", "composer", "copyright"}) o->setProperty (key, score[key]);
        o->setProperty ("key", (int) score["fifths"]);
    }
    o->setProperty ("length", length);
    o->setProperty ("ensemble", ensemble);
    o->setProperty ("omitted", omitted);
    const auto start = te::BeatPosition::fromBeats (origin);
    auto& meter = tempo.getTimeSigAt (start);
    o->setProperty ("numerator", meter.numerator.get());
    o->setProperty ("denominator", meter.denominator.get());
    Array<var> meters, tempi, parts;
    for (auto* m : tempo.getTimeSigs())
        if (const auto at = m->getStartBeat().inBeats() - origin; at > 1.e-8 && at < length)
            meters.add (Array<var> { at, m->numerator.get(), m->denominator.get() });
    tempi.add (Array<var> { 0.0, tempo.getBpmAt (tempo.toTime (start)) });
    for (auto* t : tempo.getTempos())
        if (const auto at = t->getStartBeat().inBeats() - origin; at > 1.e-8 && at < length)
            tempi.add (Array<var> { at, t->getBpm() });
    o->setProperty ("meters", meters);
    o->setProperty ("tempi", tempi);
    const auto film = studio::film::decode (edit->state);
    Array<var> landmarks;
    const auto addLandmark = [&] (const std::string& name, int64_t frame, bool cue)
    {
        if (landmarks.size() >= 256) return;
        const double time = film.timelineSeconds (frame);
        const double beat = tempo.toBeats (te::TimePosition::fromSeconds (time)).inBeats() - origin;
        if (time < 0 || beat < 0 || beat >= length) return;
        landmarks.add (Array<var> { beat, String (name).substring (0, 140),
            String (studio::film::cueTimecode (frame, film.rate)), cue });
    };
    for (const auto& cue : film.cues)
        addLandmark (cue.title.empty() ? cue.id : cue.title, cue.startPictureFrame, true);
    for (const auto& spot : film.spots)
        addLandmark (spot.name.empty() ? spot.id : spot.name, spot.pictureFrame, false);
    o->setProperty ("picture", landmarks);

    // Reuse temporary IDs by ValueTree identity within a clip. Persisted IDs
    // are scoped to their Tracktion clip so a copied region cannot alias it.
    std::map<te::MidiNote*, const Row*> previousByNote;
    for (const auto& row : previous) previousByNote[row.instance] = &row;
    for (const auto& staff : staves)
    {
        auto* track = staff.track;
        const auto profile = piano.performanceProfile (*staff.clips.front());
        var part (new DynamicObject());
        auto* p = part.getDynamicObject();
        p->setProperty ("id", staff.id);
        p->setProperty ("track", track ? track->itemID.toString() : String());
        p->setProperty ("name", profile ? profile->name : (ensemble && track ? track->getName() : staff.clips.front()->getName()));
        p->setProperty ("instrument", profile ? profile->instrument : (track ? track->state["studioNotationInstrument"].toString() : String()));
        p->setProperty ("clef", track ? track->state["studioNotationClef"].toString() : String());
        p->setProperty ("brace", track ? track->state["studioNotationBrace"].toString() : String());
        p->setProperty ("transpose", track ? (int) track->state["studioNotationTranspose"] : 0);
        Array<var> techniques, notes, regions, nativeMappings;
        const auto firstRow = rows.size();
        if (auto* native = noteart::nativeSampler (*staff.clips.front()))
        {
            auto& cached = nativeDynamics[native->itemID.toString()];
            if (cached.state != native->state || cached.revision != native->changeCount())
                cached = { native->state, native->changeCount(), authoredDynamicsDefault (*native).has_value() };
            p->setProperty ("authoredDynamics", cached.authored);
            p->setProperty ("nativeDynamics", track && track->getClips().size() == 1);
            for (const auto& mapping : noteart::mappings (*staff.clips.front()))
            {
                var item (new DynamicObject());
                item.getDynamicObject()->setProperty ("label", mapping.name);
                item.getDynamicObject()->setProperty ("token", techniqueToken (*native, mapping));
                nativeMappings.add (item);
            }
        }
        p->setProperty ("nativeMappings", nativeMappings);
        if (profile)
            for (const auto& e : profile->elements) techniques.add (e.label + " / " + e.semantic);
        p->setProperty ("techniques", techniques);
        for (auto* c : staff.clips)
        {
            const auto label = c->itemID.toString();
            const auto position = c->getPosition();
            const auto offset = c->getContentStartBeat().inBeats() - origin;
            const double begin = sourceBeat (*c, position.getStart()), end = sourceBeat (*c, position.getEnd());
            sources.push_back ({ c->itemID, staff.id, c->getSequence().state, begin, end, offset });
            regions.add (Array<var> { label, begin + offset, end + offset });
            std::set<String> used;
            for (auto* n : c->getSequence().getNotes())
            {
                const auto note = performed (*n);
                if (designer::isNamedEvent (n->state) || reservedPitch (*c, note.pitch, profile)
                    || note.start < begin || note.start >= end) continue;
                String writtenId = n->state["studioScoreId"].toString();
                if (const auto old = previousByNote.find (n); writtenId.isEmpty() && old != previousByNote.end()
                    && old->second->state == n->state)
                    writtenId = old->second->writtenId;
                if (writtenId.isEmpty() || used.count (writtenId)) writtenId = Uuid().toString();
                used.insert (writtenId);
                const auto id = label + "/" + writtenId;
                const double nominal = (double) n->state["studioWrittenDuration"];
                const auto displayedDuration = jmin (nominal > 0 ? nominal : note.length, end - note.start);
                const bool entry = (bool) n->state["studioScoreEntry"];
                const auto [at, len] = writtenTiming (note.start + offset, displayedDuration, entry, nominal > 0);
                rows.push_back ({ c->itemID, n->state, note, id, writtenId, n, at, len });
                if (rows.size() > 16384) return unavailable ("Reduce the ensemble to at most 16384 notes.");
                var item (new DynamicObject());
                auto* data = item.getDynamicObject();
                data->setProperty ("id", id);
                data->setProperty ("start", note.start + offset);
                data->setProperty ("duration", note.length);
                data->setProperty ("displayDuration", displayedDuration);
                data->setProperty ("velocity", n->getVelocity());
                data->setProperty ("writtenDuration", nominal);
                data->setProperty ("spelling", n->state["studioWrittenSpelling"].toString());
                data->setProperty ("pitch", note.pitch);
                data->setProperty ("written", n->state["studioWrittenPitch"].toString());
                data->setProperty ("entry", entry);
                data->setProperty ("art", n->state["studioWrittenArt"].toString());
                data->setProperty ("techniqueBinding", n->state[techniqueBinding].toString());
                data->setProperty ("performedArt", noteart::label (n->state));
                data->setProperty ("generatedArt", (bool) n->state[techniqueOwned]);
                data->setProperty ("followTechniques", (bool) c->state[followTechniques]);
                data->setProperty ("followDynamics", (int) c->state[followDynamics]);
                data->setProperty ("dynamic", n->state["studioWrittenDynamic"].toString());
                const auto hairpinEnd = n->state["studioHairpinEnd"].toString();
                const auto slurEnd = n->state["studioSlurEnd"].toString();
                const auto tieEnd = n->state["studioTieEnd"].toString();
                data->setProperty ("hairpin", n->state["studioHairpinKind"].toString());
                data->setProperty ("hairpinEnd", hairpinEnd.isNotEmpty() ? label + "/" + hairpinEnd : String());
                data->setProperty ("slurEnd", slurEnd.isNotEmpty() ? label + "/" + slurEnd : String());
                data->setProperty ("tieEnd", tieEnd.isNotEmpty() ? label + "/" + tieEnd : String());
                for (const auto& [key, property] : { std::pair { "hairpinId", "studioHairpinId" },
                    { "slurId", "studioSlurId" }, { "tieId", "studioTieId" } })
                {
                    const auto spanId = n->state[property].toString();
                    if (spanId.isNotEmpty()) data->setProperty (key, label + "/" + spanId);
                }
                notes.add (item);
                if (selected == n->state) o->setProperty ("selected", id);
            }
        }
        // Match the editor's written voice allocation while keeping performed time separate.
        std::vector<Row*> order;
        for (size_t i = firstRow; i < rows.size(); ++i) order.push_back (&rows[i]);
        std::stable_sort (order.begin(), order.end(), [] (const Row* a, const Row* b)
        {
            return a->writtenAt != b->writtenAt ? a->writtenAt < b->writtenAt : a->writtenLength > b->writtenLength;
        });
        std::array<int, 4> starts { -1, -1, -1, -1 }, ends { -1, -1, -1, -1 };
        for (auto* item : order)
        {
            const int at = item->writtenAt, end = at + item->writtenLength;
            auto voice = 0u;
            while (voice < starts.size() && (starts[voice] != at || ends[voice] != end)) ++voice;
            if (voice == starts.size())
            {
                voice = 0;
                while (voice < ends.size() && ends[voice] > at) ++voice;
            }
            if (voice == starts.size()) continue;
            starts[voice] = at; ends[voice] = end; item->voice = (int) voice;
        }
        p->setProperty ("regions", regions);
        p->setProperty ("notes", notes);
        parts.add (part);
    }
    o->setProperty ("parts", parts);
    send ("clip", packet);
}

void Window::selectNote (te::MidiClip& clip, ValueTree note)
{
    if (onSelectRegion) onSelectRegion (clip);
    piano.setClip (&clip);
    piano.selectFromScore (std::move (note));
}

void Window::sendScoreParts (const String& name)
{
    designer::Catalog catalog;
    if (loadScoreCatalog (catalog).failed())
        return send ("notice", "The Universal Instrument catalog is unavailable.");
    const auto parts = scoreParts (name);
    const auto choices = scorePresets.find (name);
    std::map<String,int> repetitions;
    Array<var> rows;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        auto label = scorePartLabel (catalog, parts[i]);
        if (const auto repeat = ++repetitions[label]; repeat > 1) label += " " + String (repeat);
        String sound;
        if (choices != scorePresets.end())
            if (const auto choice = choices->second.find ((int) i); choice != choices->second.end())
                sound = choice->second.getFileNameWithoutExtension();
        rows.add (Array<var> { label, sound });
    }
    send ("scoreParts", var (Array<var> { name, rows }));
}

void Window::scoreSetup (const var& request)
{
    const auto name = request["template"].toString();
    const auto op = request["op"].toString();
    const int index = (int) request["partIndex"];
    const auto count = scoreParts (name).size();
    if (count == 0 || pendingScore) return;
    if (op == "scoreParts") return sendScoreParts (name);
    if (index < 0 || (size_t) index >= count) return;
    if (op == "clearScorePreset")
    {
        scorePresets[name].erase (index);
        return sendScoreParts (name);
    }
    if (chooser) return;
    chooser = std::make_unique<FileChooser> ("Choose a converted Studio Sampler instrument", File(), "*.studiosampler", true);
    const Component::SafePointer<Window> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
        [safe, name, index] (const FileChooser& completed)
        {
            if (! safe) return;
            const auto file = completed.getResult();
            safe->chooser.reset();
            if (! file.existsAsFile() || ! file.hasFileExtension ("studiosampler")) return;
            safe->scorePresets[name][index] = file;
            safe->sendScoreParts (name);
        });
}

void Window::startScore (const var& request)
{
    auto* edit = currentEdit();
    if (! edit || pendingScore || chooser) return;
    if (! piano.canWritePerformance() || edit->getTransport().isPlaying() || edit->getTransport().isRecording())
        return send ("notice", "Stop playback before starting a new score.");
    const auto choices = scorePresets.find (request["template"].toString());
    if (choices == scorePresets.end() || choices->second.empty())
        return finishScore (*edit, request);

    pendingScore = std::make_unique<PendingScore>();
    auto* pending = pendingScore.get();
    pending->project = edit->state;
    pending->request = request;
    pending->worker = std::thread ([pending, files = choices->second]
    {
        try
        {
            for (const auto& [index, file] : files)
            {
                if (pending->cancelled.load()) break;
                sampler::Instrument instrument;
                const auto result = sampler::Plugin::preparePreset (file, {}, instrument, &pending->cancelled);
                if (result.failed() || instrument.zones.empty()
                    || std::any_of (instrument.zones.begin(), instrument.zones.end(), [] (const auto& zone)
                        { return ! zone.mapping.sample || zone.problem.isNotEmpty(); }))
                {
                    pending->error = "Could not load " + file.getFileName() +
                        ". Reconnect its recordings or choose Studio Synth for this part.";
                    break;
                }
                pending->instruments.emplace (index, std::move (instrument));
            }
        }
        catch (const std::exception& e) { pending->error = String::fromUTF8 (e.what()); }
        pending->ready.store (true, std::memory_order_release);
    });
    send ("notice", "Preparing selected native instruments…");
}

void Window::finishScore (te::Edit& edit, const var& request, ScoreInstruments instruments)
{
    if (! piano.canWritePerformance() || edit.getTransport().isPlaying() || edit.getTransport().isRecording())
        return send ("notice", "Stop playback before creating the prepared score.");
    if (const auto result = createScore (edit, request, std::move (instruments)); result.failed())
        return send ("notice", result.getErrorMessage());
    scorePresets.clear();
    ensemble = true;
    snapshot();
}

void Window::receive (const var& v)
{
    const auto op = v["op"].toString();
    auto* edit = currentEdit();
    if (! edit) return;
    if (op == "ready")
    {
        watch (edit->state);
        scale = textScale = theme = -1;
        pendingInitialScore = true;
        return;
    }
    if (edit->state != watched) return;
    auto& timeline = edit->getTransport();
    if (op == "newScore") return startScore (v);
    if (op == "scoreParts" || op == "chooseScorePreset" || op == "clearScorePreset") return scoreSetup (v);
    if (op == "midiStep")
    {
        const bool armed = (bool) v["enabled"] && linked && isShowing()
            && ! timeline.isPlaying() && ! timeline.isRecording()
            && stepInput.start (edit->engine.getDeviceManager());
        if (! armed) stepInput.stop();
        send ("midiState", armed);
        if ((bool) v["enabled"] && ! armed) send ("notice", "Enable a physical MIDI input and stop the transport to use step entry.");
        return;
    }
    if (op == "publish") return publishScore (v);
    if (op == "cancelPublish")
    {
        publication.reset();
        return send ("publishing", "Publishing cancelled.");
    }
    if (op == "transport") return transport (! timeline.isPlaying() && ! timeline.isRecording());
    if (op == "save" || op == "open") return xmlFile (op == "save", v["xml"].toString());
    if (op == "storeScore" || op == "reopenScore") return projectScore (op == "storeScore", v);
    if (op == "detach") { stepInput.stop(); send ("midiState", false); linked = false; sources.clear(); rows.clear(); return; }
    if (op == "reload" || op == "ensemble")
    {
        if (timeline.isRecording()) return send ("notice", "Finish recording before refreshing the score.");
        ensemble = op == "ensemble";
        return snapshot();
    }
    if (! linked || v["revision"].toString() != revision)
        return send ("notice", "The score changed. Try the edit again.");
    if (timeline.isRecording()) return send ("notice", "Stop recording before editing.");
    if (op == "stop") return transport (false);
    if (op == "play") return transport (true);
    if (op == "seek")
    {
        const double beat = v["start"];
        if (beat >= 0 && beat < length)
            timeline.setPosition (edit->tempoSequence.toTime (te::BeatPosition::fromBeats (origin + beat)));
        return;
    }
    if (op == "undo" || op == "redo")
    {
        if (! piano.canWritePerformance()) return send ("notice", "Stop playback and finish other edits first.");
        if (op == "undo") edit->undo(); else edit->redo();
        return snapshot();
    }
    if (op == "batch") return editSelection (*edit, v);
    if (op == "pasteNotes") return pasteSelection (*edit, v);
    const auto staffId = v["part"].toString();
    if (op == "transpose")
    {
        if (! piano.canWritePerformance() || timeline.isPlaying()) return send ("notice", "Stop playback to edit the staff.");
        auto s = std::find_if (sources.begin(), sources.end(), [&] (const auto& item) { return item.staff == staffId; });
        auto* clip = s == sources.end() ? nullptr : dynamic_cast<te::MidiClip*> (te::findClipForID (*edit, s->id));
        if (! clip || ! clip->getAudioTrack()) return;
        const int value = (int) v["value"];
        if (value != 0 && value != 2 && value != 7 && value != 9) return;
        auto& undo = edit->getUndoManager();
        undo.beginNewTransaction ("Written staff transposition");
        clip->getAudioTrack()->state.setProperty ("studioNotationTranspose", value, &undo);
        undo.beginNewTransaction();
        return snapshot();
    }
    Row* row = nullptr;
    if (op != "add")
        for (auto& r : rows)
            if (r.id == v["id"].toString()) { row = &r; break; }
    const auto source = std::find_if (sources.begin(), sources.end(), [&] (const auto& s)
    {
        if (row) return s.id == row->clip;
        const double beat = (double) v["start"] - s.offset;
        return op == "add" && s.staff == staffId && beat >= s.begin && beat < s.end;
    });
    auto* c = source != sources.end() ? dynamic_cast<te::MidiClip*> (te::findClipForID (*edit, source->id)) : nullptr;
    if (! c && op == "add") return send ("notice", "Choose a position inside a region on the entry staff.");
    if (! c || ! current (*source, *c) || (op != "add" && ! row) || changed)
        return send ("notice", "Region changed. Wait for the score to refresh.");
    auto& seq = c->getSequence();
    auto* n = row ? seq.getNoteFor (row->state) : nullptr;
    if (row && (! n || performed (*n) != row->note || designer::isNamedEvent (n->state)))
        return send ("notice", "Note changed. Wait for the score to refresh.");
    if (op == "select")
    {
        selectNote (*c, n->state);
        return;
    }
    if (! piano.canWritePerformance() || timeline.isPlaying())
        return send ("notice", "Stop playback and finish other edits first.");
    const auto profile = piano.performanceProfile (*c);
    if (n && reservedPitch (*c, n->getNoteNumber(), profile)) return send ("notice", "Reserved instrument pitch.");
    auto* um = c->getUndoManager();
    if (! um) return;
    if (op == "bindTechnique" || op == "applyTechniques" || op == "clearTechniques" || op == "followTechniques")
    {
        if (! n || ! row) return;
        if (op == "bindTechnique")
        {
            const auto mark = n->state["studioWrittenArt"].toString();
            if (! sustainedTechnique (mark))
                return send ("notice", "Select a written pizzicato, arco, mute or tremolo marking first.");
            const auto token = v["value"].toString();
            auto* native = noteart::nativeSampler (*c);
            const auto mappings = noteart::mappings (*c);
            if (token.isNotEmpty() && (! native || std::none_of (mappings.begin(), mappings.end(),
                [&] (const auto& a) { return techniqueToken (*native, a) == token; })))
                return send ("notice", "The sampler mapping has changed. Choose a current authored group.");
            um->beginNewTransaction ("Review written technique binding");
            if (token.isEmpty()) n->state.removeProperty (techniqueBinding, um);
            else n->state.setProperty (techniqueBinding, token, um);
            n->state.setProperty ("studioScoreId", row->writtenId, um);
            const bool follow = (bool) c->state[followTechniques];
            if (follow)
                if (const auto result = reconcileWrittenTechniques (*c, *um, true); result.failed())
                {
                    um->undoCurrentTransactionOnly();
                    um->beginNewTransaction();
                    return send ("notice", result.getErrorMessage());
                }
            um->beginNewTransaction();
            if (follow) piano.refresh();
            if (follow && piano.onMidiChanged) piano.onMidiChanged();
            snapshot();
            return send ("notice", follow ? "Updated score-generated techniques." : "Written binding saved.");
        }
        const bool following = op == "followTechniques";
        const bool enable = (bool) v["enabled"];
        if (following && ! enable)
        {
            um->beginNewTransaction ("Stop following score techniques");
            c->state.removeProperty (followTechniques, um);
            um->beginNewTransaction();
            snapshot();
            return send ("notice", "Live technique updates are off. Existing generated playback remains.");
        }
        const bool apply = following || op == "applyTechniques";
        um->beginNewTransaction (apply ? "Apply written techniques" : "Clear written techniques");
        if (const auto result = reconcileWrittenTechniques (*c, *um, apply); result.failed())
        {
            um->undoCurrentTransactionOnly();
            um->beginNewTransaction();
            return send ("notice", result.getErrorMessage());
        }
        if (following) c->state.setProperty (followTechniques, true, um);
        if (! apply) c->state.removeProperty (followTechniques, um);
        um->beginNewTransaction();
        piano.refresh();
        if (piano.onMidiChanged) piano.onMidiChanged();
        snapshot();
        return send ("notice", apply ? "Applied verified written techniques to native sampler notes."
                                     : "Removed notation-generated articulation assignments.");
    }
    if (op == "span" || op == "clearSpan")
    {
        const auto kind = v["kind"].toString();
        const auto properties = spanProperties (kind);
        if (! n || ! row || (! properties && kind != "all")) return;
        if (op == "clearSpan")
        {
            um->beginNewTransaction ("Remove written marking");
            if (kind == "all")
                for (const auto* type : { "slur", "tie", "crescendo" }) removeSpan (n->state, *spanProperties (type), *um);
            else if (! properties->hairpin || n->state["studioHairpinKind"].toString() == kind)
                removeSpan (n->state, *properties, *um);
            const auto notice = ! properties || properties->hairpin
                ? refreshFollowDynamics (*c, *um, source->begin, profile) : String();
            um->beginNewTransaction();
            piano.refresh();
            if (piano.onMidiChanged) piano.onMidiChanged();
            snapshot();
            if (notice.isNotEmpty()) send ("notice", notice);
            return;
        }
        if (! properties) return;
        const auto find = [&] (const String& id)
        {
            return std::find_if (rows.begin(), rows.end(), [&] (const auto& r) { return r.id == id && r.clip == row->clip; });
        };
        const auto endpoint = find (v["end"].toString());
        if (endpoint == rows.end() || endpoint->writtenAt <= row->writtenAt || endpoint->note.start <= row->note.start)
            return send ("notice", "Choose a later note in the same region for the end of the marking.");
        auto* endNote = seq.getNoteFor (endpoint->state);
        if (! endNote || performed (*endNote) != endpoint->note || designer::isNamedEvent (endNote->state))
            return send ("notice", "The endpoint changed. Choose the notes again.");
        const bool tie = kind == "tie";
        if (! properties->hairpin && (row->voice < 0 || row->voice != endpoint->voice))
            return send ("notice", "Choose two notes in the same written voice.");
        if (tie && (row->note.pitch != endpoint->note.pitch || row->writtenAt + row->writtenLength != endpoint->writtenAt))
            return send ("notice", "A written tie connects adjacent notes at the same pitch.");
        const auto previousId = v["previous"].toString();
        const auto previous = find (previousId);
        if (previousId.isNotEmpty() && (previous == rows.end()
            || previous->state[properties->end].toString().isEmpty()
            || (properties->hairpin && previous->state["studioHairpinKind"].toString() != kind)))
            return send ("notice", "The marking has changed. Select it again.");
        if ((previous == rows.end() || previous->state != row->state)
            && n->state[properties->end].toString().isNotEmpty())
            return send ("notice", "This note already starts a marking of this type.");
        for (const auto& other : rows)
        {
            if (other.clip != row->clip || other.state == row->state
                || (previous != rows.end() && previous->state == other.state)) continue;
            const auto previousEnd = other.state[properties->end].toString();
            if (previousEnd.isEmpty()) continue;
            if (tie)
            {
                if (previousEnd == endpoint->writtenId)
                    return send ("notice", "The destination note already has an incoming tie.");
                continue;
            }
            const auto end = std::find_if (rows.begin(), rows.end(), [&] (const auto& candidate)
                { return candidate.clip == row->clip && candidate.writtenId == previousEnd; });
            if (end != rows.end() && end->writtenAt > other.writtenAt
                && other.writtenAt < endpoint->writtenAt && end->writtenAt > row->writtenAt)
                return send ("notice", "Overlapping markings of this type are not supported yet.");
        }
        auto spanId = previous != rows.end() ? previous->state[properties->id].toString() : String();
        if (spanId.isEmpty()) spanId = Uuid().toString();
        um->beginNewTransaction (previous == rows.end() ? "Add written marking" : "Move written marking");
        if (previous != rows.end() && previous->state != row->state) removeSpan (previous->state, *properties, *um);
        n->state.setProperty ("studioScoreId", row->writtenId, um);
        endNote->state.setProperty ("studioScoreId", endpoint->writtenId, um);
        n->state.setProperty (properties->id, spanId, um);
        n->state.setProperty (properties->end, endpoint->writtenId, um);
        if (properties->hairpin) n->state.setProperty ("studioHairpinKind", kind, um);
        const auto notice = properties->hairpin ? refreshFollowDynamics (*c, *um, source->begin, profile) : String();
        um->beginNewTransaction();
        piano.refresh();
        if (piano.onMidiChanged) piano.onMidiChanged();
        snapshot();
        if (notice.isNotEmpty()) send ("notice", notice);
        return;
    }
    if (op == "applyDynamics" || op == "clearDynamics" || op == "followDynamics")
    {
        const bool follow = op == "followDynamics";
        const bool apply = op == "applyDynamics" || (follow && (bool) v["enabled"]);
        int controller = (int) v["controller"] == 1 ? 1 : 11;
        if (follow)
        {
            auto* native = noteart::nativeSampler (*c);
            controller = native && authoredDynamicsDefault (*native).has_value() ? 1 : 11;
        }
        um->beginNewTransaction (follow ? "Follow score dynamics"
            : apply ? "Apply written dynamics" : "Clear score-generated dynamics");
        if (const auto result = reconcileWrittenDynamics (*c, *um, apply, controller, source->begin, profile, follow);
            result.failed())
        {
            um->undoCurrentTransactionOnly();
            um->beginNewTransaction();
            return send ("notice", result.getErrorMessage());
        }
        if (follow && apply) c->state.setProperty (followDynamics, controller, um);
        else c->state.removeProperty (followDynamics, um);
        um->beginNewTransaction();
        piano.refresh();
        if (piano.onMidiChanged) piano.onMidiChanged();
        snapshot();
        return send ("notice", follow && apply ? "Playback follows written dynamics and hairpins."
            : apply ? "Applied written dynamics through CC" + String (controller) + "."
                    : "Removed only score-generated dynamics.");
    }
    const String value = v["value"].toString();
    const bool written = op == "spelling" || op == "writtenDuration";
    const bool mark = op == "art" || op == "dynamic";
    if (written)
    {
        if (op == "spelling" && value != "flat" && value != "sharp" && value.isNotEmpty()) return;
        if (op == "writtenDuration" && ! StringArray { "0", "0.25", "0.5", "1", "2", "4" }.contains (value)) return;
    }
    if (mark)
    {
        if (! acceptedMark (op, value)) return;
    }
    else if (! written)
    {
        if (op != "add" && op != "move" && op != "delete" && op != "length") return;
        for (auto* event : seq.getNotes())
            if (noteart::assigned (event->state) && ! noteart::generated (event->state)
                && ! (bool) event->state[techniqueOwned])
                return send ("notice", "This region contains manual Piano Roll assignments. Edit its performance in Piano Roll.");
    }
    struct Entry { Note note; int velocity; String written; };
    std::vector<Entry> entries;
    if (op == "add")
    {
        const auto chord = v["notes"];
        const auto* notes = chord.getArray();
        if (notes && (notes->isEmpty() || notes->size() > 12))
            return send ("notice", "Enter a chord of one to twelve notes.");
        const auto collect = [&] (const var& item)
        {
            const double suppliedPitch = item["pitch"];
            if (! std::isfinite (suppliedPitch) || suppliedPitch < 0 || suppliedPitch > 127
                || suppliedPitch != std::floor (suppliedPitch)) return false;
            const int pitch = (int) suppliedPitch;
            if (std::any_of (entries.begin(), entries.end(), [pitch] (const auto& e) { return e.note.pitch == pitch; }))
                return false;
            entries.push_back ({ { (double) v["start"] - source->offset, (double) v["duration"], pitch },
                                ! item["velocity"].isVoid() ? jlimit (1,127,(int) item["velocity"]) : 100,
                                item["written"].toString().substring (0, 5) });
            return true;
        };
        if (notes)
        {
            for (const auto& item : *notes)
                if (! item.isObject() || item["pitch"].isVoid() || ! collect (item))
                    return send ("notice", "Choose different valid pitches for the chord.");
        }
        else if (v["pitch"].isVoid() || ! collect (v))
            return send ("notice", "Choose a valid pitch.");
        if (seq.getNumNotes() + (int) entries.size() > 8192)
            return send ("notice", "Split this region before adding more notes.");
    }
    Note target {};
    if (op == "move" || op == "length")
    {
        target = row->note;
        if (op == "move") { target.start += (double) v["delta"]; target.pitch += jlimit (-127, 127, (int) v["steps"]); }
        if (op == "length") target.length += jlimit (-4., 4., (double) v["delta"]);
        if (! valid (target, source->begin, source->end) || reservedPitch (*c, target.pitch, profile))
            return send ("notice", "Outside region bounds, invalid duration or reserved instrument pitch.");
        for (auto* other : seq.getNotes())
            if (other != n && (overlaps (target, performed (*other))
                || (designer::isNamedEvent (other->state) && other->getNoteNumber() == target.pitch)))
                return send ("notice", "That pitch overlaps another event.");
    }
    for (const auto& entry : entries)
    {
        if (! valid (entry.note, source->begin, source->end) || reservedPitch (*c, entry.note.pitch, profile))
            return send ("notice", "Outside region bounds, invalid duration or reserved instrument pitch.");
        for (auto* other : seq.getNotes())
            if (overlaps (entry.note, performed (*other))
                || (designer::isNamedEvent (other->state) && other->getNoteNumber() == entry.note.pitch))
                return send ("notice", "That pitch overlaps another event. The chord was not entered.");
    }
    const bool follow = (bool) c->state[followTechniques];
    const bool rebuildTechnique = ((! written && ! mark) && (follow || hasWrittenTechniques (*c)))
        || (op == "art" && follow);
    um->beginNewTransaction ("Studio Notation");
    if (op == "delete")
    {
        removeInboundSpans (seq, { row->writtenId }, *um);
        seq.removeNote (*n, um);
        n = nullptr;
    }
    else if (op == "add")
    {
        for (const auto& entry : entries)
        {
            n = seq.addNote (entry.note.pitch, te::BeatPosition::fromBeats (entry.note.start),
                             te::BeatDuration::fromBeats (entry.note.length), entry.velocity, 0, um);
            n->state.setProperty ("studioScoreEntry", true, um);
            n->state.setProperty ("studioScoreId", Uuid().toString(), um);
            if (entry.written.isNotEmpty()) n->state.setProperty ("studioWrittenPitch", entry.written, um);
            if (v["spelling"].toString() == "flat") n->state.setProperty ("studioWrittenSpelling", "flat", um);
        }
    }
    else if (op == "move" || op == "length")
    {
        if (target.start != row->note.start || target.length != row->note.length)
            n->setStartAndLength (te::BeatPosition::fromBeats (target.start), te::BeatDuration::fromBeats (target.length), um);
        if (target.pitch != row->note.pitch) n->setNoteNumber (target.pitch, um);
    }
    else if (op == "spelling")
    {
        n->state.removeProperty ("studioWrittenPitch", um);
        n->state.setProperty ("studioWrittenSpelling", value, um);
    }
    else if (op == "writtenDuration") n->state.setProperty ("studioWrittenDuration", value.getDoubleValue(), um);
    else setWrittenMark (n->state, op, value, *um);
    if (n && row) n->state.setProperty ("studioScoreId", row->writtenId, um);
    if (rebuildTechnique)
        if (const auto result = reconcileWrittenTechniques (*c, *um, true); result.failed())
        {
            um->undoCurrentTransactionOnly();
            um->beginNewTransaction();
            snapshot();
            return send ("notice", result.getErrorMessage());
        }
    const auto notice = op == "dynamic" || op == "delete" || op == "move"
        ? refreshFollowDynamics (*c, *um, source->begin, profile) : String();
    um->beginNewTransaction();
    selectNote (*c, n ? n->state : ValueTree());
    if (n && entries.size() == 1 && (bool) v["audition"])
        piano.previewScoreNote (n->getNoteNumber(), n->getVelocity());
    piano.refresh();
    if (piano.onMidiChanged) piano.onMidiChanged();
    snapshot();
    if (notice.isNotEmpty()) send ("notice", notice);
}

void Window::editSelection (te::Edit& edit, const var& request)
{
    if (changed || ! piano.canWritePerformance() || edit.getTransport().isPlaying())
        return send ("notice", "Stop playback and wait for the score to refresh.");
    const auto action = request["action"].toString(), value = request["value"].toString();
    const bool mark = action == "art" || action == "dynamic";
    const bool move = action == "move";
    if ((! mark && action != "delete" && ! move) || (mark && ! acceptedMark (action, value))) return;
    const auto delta = (double) request["delta"];
    if (move && (! std::isfinite (delta) || delta == 0 || std::abs (delta) > length)) return;
    const auto ids = request["ids"];
    const auto* selectedIds = ids.getArray();
    if (! selectedIds || selectedIds->isEmpty() || selectedIds->size() > 16384) return;
    struct Target { const Row* row; te::MidiNote* note; Note destination; };
    struct Region { te::MidiClip* clip; const Source* source; std::vector<Target> targets; };
    std::map<String, const Row*> byId;
    for (const auto& row : rows) byId.emplace (row.id, &row);
    std::map<String, Region> regions;
    std::set<String> seen;
    for (const auto& item : *selectedIds)
    {
        const auto id = item.toString();
        const auto found = byId.find (id);
        if (found == byId.end() || ! seen.insert (id).second)
            return send ("notice", "The selected notes have changed. Select the passage again.");
        const auto* row = found->second;
        const auto key = row->clip.toString();
        auto region = regions.find (key);
        if (region == regions.end())
        {
            const auto source = std::find_if (sources.begin(), sources.end(),
                [row] (const auto& s) { return s.id == row->clip; });
            auto* clip = dynamic_cast<te::MidiClip*> (te::findClipForID (edit, row->clip));
            if (source == sources.end() || ! clip || ! current (*source, *clip))
                return send ("notice", "A selected region has changed. Try the edit again.");
            region = regions.emplace (key, Region { clip, &*source, {} }).first;
        }
        auto* note = region->second.clip->getSequence().getNoteFor (row->state);
        if (! note || performed (*note) != row->note || designer::isNamedEvent (note->state))
            return send ("notice", "A selected note has changed. Try the edit again.");
        auto destination = row->note;
        if (move) destination.start += delta;
        region->second.targets.push_back ({ row, note, destination });
    }
    for (const auto& [key, region] : regions)
    {
        if (mark) continue;
        const auto& seq = region.clip->getSequence();
        std::set<const te::MidiNote*> selectedNotes;
        for (const auto& target : region.targets) selectedNotes.insert (target.note);
        for (auto* note : seq.getNotes())
            if (noteart::assigned (note->state) && ! noteart::generated (note->state) && ! (bool) note->state[techniqueOwned])
                return send ("notice", "A selected region contains manual articulation assignments. Edit its performance in Piano Roll.");
        if (move)
            for (const auto& target : region.targets)
            {
                if (! valid (target.destination, region.source->begin, region.source->end))
                    return send ("notice", "The passage would move outside a region.");
                for (auto* other : seq.getNotes())
                    if (! selectedNotes.count (other) && ! noteart::generated (other->state) &&
                        overlaps (target.destination, performed (*other)))
                        return send ("notice", "The passage would overlap existing notes.");
            }
    }

    auto& undo = edit.getUndoManager();
    String notice;
    undo.beginNewTransaction (mark ? "Apply marking to score selection" : move ? "Move score selection" : "Delete score selection");
    for (auto& [key, region] : regions)
    {
        auto& seq = region.clip->getSequence();
        std::set<String> deleted;
        for (const auto& target : region.targets)
        {
            auto tree = target.note->state;
            if (! mark && ! move)
            {
                deleted.insert (target.row->writtenId);
                seq.removeNote (*target.note, &undo);
                continue;
            }
            if (mark) setWrittenMark (tree, action, value, undo);
            else target.note->setStartAndLength (te::BeatPosition::fromBeats (target.destination.start),
                                                te::BeatDuration::fromBeats (target.destination.length), &undo);
            tree.setProperty ("studioScoreId", target.row->writtenId, &undo);
        }
        if (! deleted.empty()) removeInboundSpans (seq, deleted, undo);
        if (((bool) region.clip->state[followTechniques] && action != "dynamic")
            || (! mark && hasWrittenTechniques (*region.clip)))
        {
            const auto result = reconcileWrittenTechniques (*region.clip, undo, true);
            if (result.failed())
            {
                undo.undoCurrentTransactionOnly();
                undo.beginNewTransaction();
                snapshot();
                return send ("notice", result.getErrorMessage());
            }
        }
        if (action != "art")
        {
            const auto result = refreshFollowDynamics (*region.clip, undo, region.source->begin,
                                                       piano.performanceProfile (*region.clip));
            if (result.isNotEmpty()) notice = result;
        }
    }
    undo.beginNewTransaction();
    piano.refresh();
    if (piano.onMidiChanged) piano.onMidiChanged();
    snapshot();
    if (notice.isNotEmpty()) send ("notice", notice);
}

void Window::pasteSelection (te::Edit& edit, const var& request)
{
    if (changed || ! piano.canWritePerformance() || edit.getTransport().isPlaying())
        return send ("notice", "Stop playback and wait for the score to refresh.");
    const auto part = request["part"].toString();
    const auto start = (double) request["start"];
    const auto notes = request["notes"];
    const auto* input = notes.getArray();
    if (! input || input->isEmpty() || input->size() > 8192 || ! std::isfinite (start)) return;
    const auto source = std::find_if (sources.begin(), sources.end(), [&] (const auto& s)
        { return s.staff == part && start - s.offset >= s.begin && start - s.offset < s.end; });
    auto* clip = source == sources.end() ? nullptr : dynamic_cast<te::MidiClip*> (te::findClipForID (edit, source->id));
    if (! clip || ! current (*source, *clip))
        return send ("notice", "Choose a destination inside one editable region.");
    const auto profile = piano.performanceProfile (*clip);
    auto& seq = clip->getSequence();
    if (seq.getNumNotes() + input->size() > 8192)
        return send ("notice", "The destination region is too large for this passage.");
    struct Entry { Note note; int velocity; var original; String id; };
    std::vector<Entry> entries;
    std::map<String, size_t> indexes;
    // Validate the entire paste first. Clipboard pitches are sounding pitch,
    // and the destination keeps its original instrument and performance data.
    std::map<int, std::vector<Note>> used;
    for (auto* event : seq.getNotes())
        if (! noteart::generated (event->state)) used[event->getNoteNumber()].push_back (performed (*event));
    for (const auto& item : *input)
    {
        const auto old = item["id"].toString();
        const auto pitch = (double) item["pitch"], offset = (double) item["start"];
        if (! item.isObject() || old.isEmpty() || ! indexes.emplace (old, entries.size()).second
            || item["pitch"].isVoid() || ! std::isfinite (pitch) || pitch < 0 || pitch > 127 || pitch != std::floor (pitch)
            || item["start"].isVoid() || offset < 0
            || ! acceptedMark ("dynamic", item["dynamic"].toString()) || ! acceptedMark ("art", item["art"].toString()))
            return send ("notice", "The copied passage contains an invalid note or marking.");
        const Note note { start - source->offset + offset, (double) item["duration"], (int) pitch };
        if (! valid (note, source->begin, source->end) || reservedPitch (*clip, note.pitch, profile))
            return send ("notice", "The pasted passage would extend outside the region or use a reserved pitch.");
        auto& samePitch = used[note.pitch];
        if (std::any_of (samePitch.begin(), samePitch.end(), [&] (Note existing) { return overlaps (note, existing); }))
            return send ("notice", "The pasted passage overlaps existing notes. Choose a different destination.");
        samePitch.push_back (note);
        entries.push_back ({ note, jlimit (1, 127, item["velocity"].isVoid() ? 100 : (int) item["velocity"]), item, Uuid().toString() });
    }
    auto& undo = edit.getUndoManager();
    undo.beginNewTransaction ("Paste score passage");
    for (const auto& item : entries)
    {
        const auto& note = item.note;
        auto* created = seq.addNote (note.pitch, te::BeatPosition::fromBeats (note.start),
            te::BeatDuration::fromBeats (note.length), item.velocity, 0, &undo);
        created->state.setProperty ("studioScoreId", item.id, &undo);
        if ((bool) item.original["entry"]) created->state.setProperty ("studioScoreEntry", true, &undo);
        const auto nominal = (double) item.original["writtenDuration"];
        if (std::isfinite (nominal) && nominal > 0 && nominal <= 16)
            created->state.setProperty ("studioWrittenDuration", nominal, &undo);
        if (const auto written = item.original["written"].toString(); written.isNotEmpty() && written.length() <= 5)
            created->state.setProperty ("studioWrittenPitch", written, &undo);
        if (const auto spelling = item.original["spelling"].toString(); spelling == "flat" || spelling == "sharp")
            created->state.setProperty ("studioWrittenSpelling", spelling, &undo);
        for (const auto* kind : { "art", "dynamic" })
            if (const auto mark = item.original[kind].toString(); mark.isNotEmpty())
                setWrittenMark (created->state, kind, mark, undo);
        for (const auto* kind : { "slur", "tie", "hairpin" })
        {
            const auto type = String (kind);
            const auto actual = type == "hairpin" ? item.original["hairpin"].toString() : type;
            const auto properties = spanProperties (actual);
            const auto end = indexes.find (item.original[Identifier (type + "End")].toString());
            if (! properties || end == indexes.end() || entries[end->second].note.start <= note.start) continue;
            const auto& destination = entries[end->second];
            if (type == "tie" && destination.note.pitch != note.pitch) continue;
            created->state.setProperty (properties->end, destination.id, &undo);
            created->state.setProperty (properties->id, Uuid().toString(), &undo);
            if (properties->hairpin) created->state.setProperty ("studioHairpinKind", actual, &undo);
        }
    }
    if ((bool) clip->state[followTechniques])
        if (const auto result = reconcileWrittenTechniques (*clip, undo, true); result.failed())
        {
            undo.undoCurrentTransactionOnly();
            undo.beginNewTransaction();
            snapshot();
            return send ("notice", result.getErrorMessage());
        }
    const auto notice = refreshFollowDynamics (*clip, undo, source->begin, profile);
    undo.beginNewTransaction();
    piano.refresh();
    if (piano.onMidiChanged) piano.onMidiChanged();
    snapshot();
    if (notice.isNotEmpty()) send ("notice", notice);
}

void Window::projectScore (bool save, const var& request)
{
    auto* edit = currentEdit();
    if (! edit || edit->state != watched) return;
    const Identifier type ("STUDIO_NOTATION_SCORE");
    auto score = watched.getChildWithName (type);
    if (! save)
    {
        if (! score.isValid()) return send ("notice", "This project has no saved MusicXML score.");
        if ((int) score["version"] != 1) return send ("notice", "This project uses an unsupported score version.");
        var data (new DynamicObject());
        for (auto key : { "musicxml", "layout", "zoom" }) data.getDynamicObject()->setProperty (key, score[key]);
        return send ("projectScore", data);
    }
    if (linked || ! piano.canWritePerformance()) return send ("notice", "Stop transport and open an independent score first.");
    const auto xml = request["xml"].toString();
    if (xml.getNumBytesAsUTF8() > 8 * 1024 * 1024 || ! xml.contains ("<score-partwise"))
        return send ("notice", "Only partwise MusicXML up to 8 MiB can be stored.");
    if (score.isValid() && (int) score["version"] != 1)
        return send ("notice", "This project uses an unsupported score version.");
    auto& undo = edit->getUndoManager();
    undo.beginNewTransaction ("Store written score");
    if (! score.isValid())
    {
        score = ValueTree (type);
        score.setProperty ("version", 1, nullptr);
        score.setProperty ("id", Uuid().toString(), nullptr);
        watched.addChild (score, -1, &undo);
    }
    score.setProperty ("musicxml", xml, &undo);
    score.setProperty ("layout", ((int) request["layout"] == 2) ? 2 : 0, &undo);
    score.setProperty ("zoom", jlimit (.4, 3., (double) request["zoom"]), &undo);
    undo.beginNewTransaction();
    send ("notice", "Written score stored. Save the Studio project to keep it.");
}

void Window::publishScore (const var& request)
{
    if (publication || chooser) return send ("publishing", "Finish the current file operation first.");
    const auto xml = request["xml"].toString();
    if (xml.getNumBytesAsUTF8() > 8 * 1024 * 1024 || ! xml.contains ("<score-partwise"))
        return send ("publishing", "Publishing needs partwise MusicXML up to 8 MiB.");
    const auto format = request["format"].toString(), scope = request["scope"].toString();
    const auto paper = request["paper"].toString();
    if (! StringArray { "pdf", "svg", "both" }.contains (format)
        || ! StringArray { "conductor", "parts", "all" }.contains (scope)
        || ! StringArray { "a4", "letter", "a3" }.contains (paper))
        return send ("publishing", "Choose a format, scope and paper size.");
    StringArray args { "--format=" + format, "--scope=" + scope, "--paper=" + paper,
                      "--staff-size=" + String (jlimit (12, 24, (int) request["staff"])),
                      "--title=" + request["title"].toString().substring (0, 180),
                      "--composer=" + request["composer"].toString().substring (0, 180) };
    if (publisherTools.getChildFile ("musicxml2ly").existsAsFile() && ! (bool) request["changeTools"])
        return choosePublicationFolder (xml, std::move (args));

    chooser = std::make_unique<FileChooser> ("Choose the installed LilyPond bin directory", publisherTools);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
        [safe = Component::SafePointer<Window> (this), xml, args] (const FileChooser& dialog)
        {
            if (! safe) return;
            const auto folder = dialog.getResult();
            safe->chooser.reset();
            if (folder == File()) return safe->send ("publishing", "Publishing cancelled.");
            if (! folder.getChildFile ("lilypond").existsAsFile() || ! folder.getChildFile ("musicxml2ly").existsAsFile())
                return safe->send ("publishing", "Choose the LilyPond bin folder containing lilypond and musicxml2ly.");
            safe->publisherTools = folder;
            MessageManager::callAsync ([safe, xml, args] { if (safe) safe->choosePublicationFolder (xml, args); });
        });
}

void Window::choosePublicationFolder (String xml, StringArray args)
{
    if (chooser || publication) return send ("publishing", "Finish the current file operation first.");
    chooser = std::make_unique<FileChooser> ("Choose the parent folder for this publication",
                                             File::getSpecialLocation (File::userDocumentsDirectory));
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
        [safe = Component::SafePointer<Window> (this), xml, args] (const FileChooser& dialog)
        {
            if (! safe) return;
            const auto folder = dialog.getResult();
            safe->chooser.reset();
            if (folder == File()) return safe->send ("publishing", "Publishing cancelled.");
            auto job = std::make_unique<Publication>();
            const auto result = job->start (safe->publisherTools, folder, notationResources().getChildFile ("publish.py"), xml, args);
            if (result.failed()) return safe->send ("publishing", result.getErrorMessage());
            safe->lastProgress = {};
            safe->publication = std::move (job);
            safe->send ("notice", "Starting local publisher…");
        });
}

void Window::xmlFile (bool save, String xml)
{
    if (chooser || (save && xml.isEmpty())) return;
    const auto suggestion = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Score.musicxml");
    chooser = std::make_unique<FileChooser> (save ? "Export MusicXML" : "Open MusicXML",
                                             save ? suggestion : File(), "*.musicxml;*.xml");
    const int mode = save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                          : FileBrowserComponent::openMode;
    const auto project = watched;
    chooser->launchAsync (mode | FileBrowserComponent::canSelectFiles,
        [safe = Component::SafePointer<Window> (this), save, xml, project] (const FileChooser& dialog)
        {
            if (! safe) return;
            auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == File() || safe->watched != project) return;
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
