// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioReverbEffect.h"
#include "SpatialState.h"
#include "SpatialWorkspace.h"
#include "StudioUI.h"
#include "AcousticSpaceBrowser.h"
#include "UnifiedAcousticSpace.h"
#include "StudioImpulseWorkshop.h"
#include "SpatialRouting.h"
#include "tools/convolution/FactorySpaces.h"

namespace studio::spatial
{
using namespace juce;
namespace te = tracktion;

namespace
{
const Identifier roomKey { "studioReverbSettings" }, spaceKey { "studioReverbAcousticSpace" },
    modelNameKey { "studioReverbModeledName" }, wetKey { "studioReverbRecordedControls" };


const std::array creativeRooms {
    FactoryRoom { "Smooth Hall", "Creative", venue (20, 28, 11, .30f, Surface::wood, Surface::wood, Surface::plaster, .23f, .78f, 20,
        { 1.23f, 1.07f, .77f, .91f, .93f, .42f, .31f, 1.17f }), "Soft buildup and a broad tail." },
    FactoryRoom { "Warm Hall", "Creative", venue (22, 27, 13, .40f, Surface::wood, Surface::wood, Surface::plaster, .28f, .75f, 15,
        { 1.3f, 1.10f, .48f, .78f, .8f, .34f, .31f, .98f, .4f, -3.8f }), "Muted highs and a long midrange decay." },
    FactoryRoom { "Bright Hall", "Creative", venue (21, 33, 13, .22f, Surface::plaster, Surface::wood, Surface::plaster, .44f, .73f, 20,
        { 1.06f, 1.09f, .44f, .73f, .83f, .42f, .4f, 1.16f, -3, 2.5f }), "Clear, bright reflections and a wide tail." },
    FactoryRoom { "Dark Hall", "Creative", venue (23, 35, 15, .49f, Surface::wood, Surface::carpet, Surface::plaster, .31f, .67f, 18,
        { 1.4f, 1.22f, .6f, .82f, .88f, .6f, .26f, .91f, -1, -7 }), "Dark, slow-building ambience." },
    FactoryRoom { "Dense Room", "Creative", venue (8, 13, 4, .41f, Surface::plaster, Surface::wood, Surface::plaster, .44f, .64f, 3,
        { .76f, .61f, .68f, .96f, 1, .27f, .48f, .97f }), "A compact tail with tightly spaced echoes." },
    FactoryRoom { "Atmospheric Space", "Creative", venue (31, 53, 24, .23f, Surface::stone, Surface::wood, Surface::plaster, .13f, .87f, 39,
        { 1.9f, 1.36f, .91f, .92f, 1, 1.05f, .34f, 1.34f, -4, -2 }), "An expansive, slowly modulated tail." },
    FactoryRoom { "Algorithmic Plate", "Creative", venue (9, 11, 4, .28f, Surface::plaster, Surface::wood, Surface::plaster, .06f, .9f, 7,
        { 1.8f, .58f, .57f, 1, .96f, .35f, .55f, 1.19f, -5, 2.1f, .34f, Quality::high }), "Bright, compact diffusion with a sustained tail." },
    FactoryRoom { "Spring-inspired", "Creative", venue (5, 8, 3, .24f, Surface::plaster, Surface::wood, Surface::plaster, .37f, .68f, 11,
        { 1.25f, .65f, .12f, .28f, .21f, .92f, 1.08f, .47f, -7, -2, .31f, Quality::eco }), "Fluttery, sparse echoes for a spring-like texture." }
};

PropertiesFile::Options presetOptions()
{
    PropertiesFile::Options options;
    options.applicationName = "Studio Reverb Presets";
    options.filenameSuffix = "xml";
    options.folderName = "Studio";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = PropertiesFile::storeAsXML;
    return options;
}
}

ReverbPlugin::ReverbPlugin (te::PluginCreationInfo info) : Plugin (info) { publish(); }
ReverbPlugin::~ReverbPlugin() { notifyListenersOfDeletion(); }

Room ReverbPlugin::room() const
{
    if (auto xml = parseXML (state.getProperty (roomKey).toString()))
        return readRoom (ValueTree::fromXml (*xml));
    return factoryRooms.front().room;
}

void ReverbPlugin::setRoom (Room settings)
{
    state.setProperty (roomKey, writeRoom (settings, {}).createXml()->toString (XmlElement::TextFormat().singleLine()),
                       getUndoManager());
}

String ReverbPlugin::space() const { return state[spaceKey].toString(); }
String ReverbPlugin::modeledName() const { return state.getProperty(modelNameKey, factoryRooms.front().name).toString(); }

acoustics::Controls ReverbPlugin::recordedControls() const
{
    const auto value = state[wetKey].toString();
    if (value.length() < 512 && !value.containsChar('!'))
        if (const auto xml = parseXML(value); xml && xml->hasTagName("WET"))
            return acoustics::bounded({float(xml->getDoubleAttribute("mix", .25)), float(xml->getDoubleAttribute("gain", 1)),
                float(xml->getDoubleAttribute("width", 1)), xml->getBoolAttribute("bypass")});
    return {.25f, 1.f, 1.f, false};
}

void ReverbPlugin::setRecordedControls(acoustics::Controls controls)
{
    controls = acoustics::bounded(controls);
    XmlElement xml("WET");
    xml.setAttribute("mix", double(controls.mix));
    xml.setAttribute("gain", double(controls.wetGain));
    xml.setAttribute("width", double(controls.width));
    xml.setAttribute("bypass", controls.bypass);
    state.setProperty(wetKey, xml.toString(XmlElement::TextFormat().singleLine()), getUndoManager());
}

Result ReverbPlugin::chooseSpace(const String& encoded, std::optional<Room> modeled, const String& name,
                               std::optional<acoustics::Controls> wet)
{
    if (auto* owner = getOwnerTrack(); owner && owner->isFrozen(te::Track::anyFreeze))
        return Result::fail("Unfreeze the track before changing its space.");
    const auto previous = space();
    const bool switchesGraph = encoded != previous || (modeled.has_value() && encoded.isNotEmpty());
    auto& transport = edit.getTransport();
    if (switchesGraph && (transport.isPlaying() || transport.isRecording()))
        return Result::fail("Stop transport to change recorded space, processing or pre-delay.");
    convolution::Selection selection;
    if (switchesGraph && encoded.isNotEmpty())
    {
        acoustics::Impulse impulse;
        if (!convolution::decode(encoded, selection)) return Result::fail("Choose a valid space up to four seconds.");
        if (auto result = convolution::load(selection, impulse); result.failed()) return result;
    }
    te::Plugin::Ptr keep(this);
    if (switchesGraph) transport.freePlaybackContext();
    auto& undo = edit.getUndoManager();
    undo.beginNewTransaction("Change Studio Reverb space");
    {
        const ScopedValueSetter<bool> changing(stoppedChange, true);
        if (modeled) setRoom(*modeled);
        if (name.isNotEmpty()) state.setProperty(modelNameKey, name, &undo);
        if (wet) setRecordedControls(*wet);
        else if (previous.isEmpty() && encoded.isNotEmpty()) setRecordedControls(selection.preset.controls);
        state.setProperty(spaceKey, encoded, &undo);
    }
    undo.beginNewTransaction();
    if (switchesGraph)
    {
        edit.dispatchPendingUpdatesSynchronously();
        transport.ensureContextAllocated();
    }
    return Result::ok();
}

void ReverbPlugin::publish()
{
    publication.write(makeRoomPlan(room(), RoomMode::effect));
    wetPublication.write(recordedControls());
}

void ReverbPlugin::valueTreePropertyChanged (ValueTree& node, const Identifier& property)
{
    if (node == state && (property == roomKey || property == wetKey)) publish();
    if (node == state && (property == spaceKey || (property == roomKey && space().isNotEmpty())))
    {
        ++spaceRevision;
        irReady.store(false);
        if (!stoppedChange) edit.restartPlayback();
    }
    Plugin::valueTreePropertyChanged (node, property);
}

void ReverbPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    accepted = 0;
    auto plan = makeRoomPlan (factoryRooms.front().room, RoomMode::effect);
    publication.read (plan, accepted);
    dsp.reset();
    ir.reset();
    irReady.store(false);
    preparedSpace = spaceRevision.load();
    const auto encoded = space();
    if (encoded.isEmpty())
    {
        dsp = std::make_unique<RoomReverb>();
        dsp->preparePlan(info.sampleRate, plan);
    }
    else
    {
        convolution::Selection selected;
        acoustics::Impulse impulse;
        if (convolution::decode(encoded, selected) && convolution::load(selected, impulse).wasOk())
        {
            auto layout = selected.preset.room.layout;
            auto mapping = selected.preset.room.mapping;
            if (selected.hybrid) acoustic::addModeledEarly(impulse, layout, mapping, room(), selected.splitMs);
            maximumBlock = std::clamp(int(info.blockSizeSamples), 1, acoustics::maxBlockSize);
            wetAccepted = 0;
            auto wet = recordedControls();
            wetPublication.read(wet, wetAccepted);
            auto next = std::make_unique<acoustics::Core>();
            if (next->prepare(impulse, info.sampleRate, maximumBlock, layout, mapping,
                              selected.preset.room.preSeconds, wet))
            {
                monoScratch.setSize(2, maximumBlock);
                ir = std::move(next);
                irReady.store(true);
            }
        }
    }
    meterFall = (float) std::max (2400., .3 * info.sampleRate);
    input.store (0);
    output.store (0);
}

void ReverbPlugin::deinitialise()
{
    dsp.reset(); ir.reset(); monoScratch.setSize(0, 0); irReady.store(false);
    input.store(0); output.store(0);
}
void ReverbPlugin::reset()
{
    if (dsp) dsp->reset();
    if (ir) ir->reset();
    input.store(0); output.store(0);
}
std::array<float, 2> ReverbPlugin::levels() const noexcept { return { input.load(), output.load() }; }

void ReverbPlugin::applyToBuffer (const te::PluginRenderContext& context)
{
    auto* b = context.destBuffer;
    if (b == nullptr || b->getNumChannels() == 0) return;
    const int samples = context.bufferNumSamples;
    if (samples <= 0) return;
    auto* l = b->getWritePointer(0, context.bufferStartSample);
    auto* r = b->getNumChannels() > 1 ? b->getWritePointer(1, context.bufferStartSample) : nullptr;
    float inputPeak = 0;
    if (!dsp || preparedSpace != spaceRevision.load())
        inputPeak = std::max(b->getMagnitude(0, context.bufferStartSample, samples),
                             r ? b->getMagnitude(1, context.bufferStartSample, samples) : 0.f);
    if (preparedSpace == spaceRevision.load())
    {
        if (dsp)
        {
            RoomPlan plan;
            if (publication.read(plan, accepted)) dsp->setPlan(plan);
            inputPeak = dsp->process(l, r, samples).input;
        }
        else if (ir)
        {
            acoustics::Controls wet;
            if (wetPublication.read(wet, wetAccepted)) ir->setControls(wet);
            for (int offset = 0; offset < samples;)
            {
                const auto n = std::min(maximumBlock, samples - offset);
                if (r) ir->process(l + offset, r + offset, n);
                else
                {
                    auto* a = monoScratch.getWritePointer(0);
                    auto* b2 = monoScratch.getWritePointer(1);
                    std::copy_n(l + offset, n, a);
                    std::copy_n(a, n, b2);
                    ir->process(a, b2, n);
                    for (int i=0; i<n; ++i) l[offset+i] = .5f * (a[i] + b2[i]);
                }
                offset += n;
            }
        }
    }
    float sum = 0;
    for (int i = 0; i < samples; ++i)
        sum = std::max (sum, std::max (std::abs (l[i]), r != nullptr ? std::abs (r[i]) : 0.f));
    const auto fall = 1.f / (1.f + float (samples) / meterFall);
    input.store (std::max (input.load (std::memory_order_relaxed) * fall, inputPeak), std::memory_order_relaxed);
    output.store (std::max (output.load (std::memory_order_relaxed) * fall, sum), std::memory_order_relaxed);
}

class ReverbControls::Field final : public SpatialField
{
public:
    Field (const char* label, double low, double high, double step, const char* suffix,
           std::function<float(Room)> getValue, std::function<void(Room&, float)> setValue)
        : SpatialField (label, low, high, step, suffix), read (std::move (getValue)), write (std::move (setValue)) {}
    std::function<float(Room)> read;
    std::function<void(Room&, float)> write;
};

ReverbControls::ReverbControls (bool effect, bool advanced) : composerKnobs(effect && !advanced)
{
    const auto control = [&] (const char* label, double low, double high, double step, const char* suffix,
                              auto read, auto write)
    {
        auto field = std::make_unique<Field> (label, low, high, step, suffix, read, write);
        if (effect && ! advanced) field->setControlStyle (Slider::RotaryHorizontalVerticalDrag);
        field->onChange = [this] { if (onChange) onChange(); };
        addAndMakeVisible (*field);
        fields.push_back (std::move (field));
    };
    const auto shape = [&] (const char* label, float ReverbShape::*member, double low, double high, double step,
                            const char* suffix, float scale = 1.f)
    {
        control (label, low, high, step, suffix, [member, scale] (Room r) { return r.shape.*member * scale; },
                 [member, scale] (Room& r, float v) { r.shape.*member = v / scale; });
    };
    const auto roomField = [&] (const char* label, float Room::*member, double low, double high, double step,
                                const char* suffix, float scale = 1.f)
    {
        control (label, low, high, step, suffix, [member, scale] (Room r) { return r.*member * scale; },
                 [member, scale] (Room& r, float v) { r.*member = v / scale; });
    };
    shape ("Decay", &ReverbShape::decay, .25, 3, .05, " x");
    if (effect)
    {
        shape ("Wet mix", &ReverbShape::mix, 0, 100, 1, "%", 100);
        roomField ("Predelay", &Room::preDelayMs, 0, 100, 1, " ms");
        roomField ("Wet trim", &Room::gain, -60, 0, .5, " dB");
        if (! advanced)
        {
            shape ("Room size", &ReverbShape::size, .5, 1.5, .01, " x");
            shape ("Stereo width", &ReverbShape::width, 0, 140, 1, "%", 100);
        }
    }
    if (advanced)
    {
        shape ("Room size", &ReverbShape::size, .5, 1.5, .01, " x");
        shape ("Buildup", &ReverbShape::attack, 0, 100, 1, "%", 100);
        shape ("Diffusion", &ReverbShape::diffusion, 0, 100, 1, "%", 100);
        shape ("Density", &ReverbShape::density, 0, 100, 1, "%", 100);
        shape ("Mod depth", &ReverbShape::motionDepthMs, 0, 1.3, .01, " ms");
        shape ("Mod rate", &ReverbShape::motionRate, .07, 1.25, .01, " Hz");
        shape ("Stereo width", &ReverbShape::width, 0, 140, 1, "%", 100);
        shape ("Low EQ", &ReverbShape::lowEq, -12, 6, .5, " dB");
        shape ("High EQ", &ReverbShape::highEq, -12, 6, .5, " dB");
        if (effect)
        {
            roomField ("Width", &Room::width, 3, 80, .1, " m");
            roomField ("Length", &Room::length, 3, 80, .1, " m");
            roomField ("Ceiling height", &Room::height, 2.2, 35, .1, " m");
            roomField ("Treatment", &Room::treatment, 0, 100, 1, "%", 100);
            constexpr std::array labels{"Wall material","Floor material","Ceiling material"};
            for (size_t i=0; i<surfaces.size(); ++i)
            {
                auto& selector=surfaces[i];
                selector.setTitle(labels[i]);
                for (int surface=0; surface<int(surfaceNames.size()); ++surface)
                    selector.addItem(String(labels[i])+": "+surfaceNames[size_t(surface)],surface+1);
                selector.onChange=[this]{if(onChange)onChange();};
                addAndMakeVisible(selector);
            }
            roomField ("Early", &Room::early, 0, 100, 1, "%", 100);
            roomField ("Late", &Room::late, 0, 100, 1, "%", 100);
            for (size_t band = 0; band < bandNames.size(); ++band)
                control (bandNames[band], .25, 2, .05, " x", [band] (Room r) { return r.decayTrim[band]; },
                         [band] (Room& r, float v) { r.decayTrim[band] = v; });
        }
    }
    if (advanced || effect)
    {
        for (int i = 0; i < (int) qualityNames.size(); ++i) quality.addItem (qualityNames[(size_t) i], i + 1);
        quality.setTitle ("Reverb quality");
        quality.setTextWhenNothingSelected ("Quality");
        quality.setTooltip ("Eco uses four delay lines, Standard eight, High sixteen.");
        quality.onChange = [this] { if (onChange) onChange(); };
        addAndMakeVisible (quality);
    }
}

ReverbControls::~ReverbControls() = default;

void ReverbControls::setRoom (Room value)
{
    reference = value;
    for (auto& field : fields)
        if (! field->hasKeyboardFocus (true)) field->set (field->read (value));
    if (surfaces.front().isVisible() && surfaces.front().getNumItems()>0)
    {
        const std::array values{value.wall,value.floor,value.ceiling};
        for(size_t i=0;i<surfaces.size();++i) surfaces[i].setSelectedId(int(values[i])+1,dontSendNotification);
    }
    if (quality.isVisible()) quality.setSelectedId ((int) value.shape.quality + 1, dontSendNotification);
}

Room ReverbControls::readRoom() const
{
    auto result = reference;
    for (auto& field : fields) field->write (result, field->get());
    if (surfaces.front().getNumItems()>0)
    {
        result.wall=validSurface(Surface(surfaces[0].getSelectedId()-1));
        result.floor=validSurface(Surface(surfaces[1].getSelectedId()-1));
        result.ceiling=validSurface(Surface(surfaces[2].getSelectedId()-1));
    }
    if (quality.isVisible() && quality.getSelectedId() > 0) result.shape.quality = (Quality) (quality.getSelectedId() - 1);
    return validate (result);
}

int ReverbControls::preferredHeight (int width) const
{
    const bool knobs = composerKnobs;
    const auto columns = jmax (1, jmin ((int) fields.size(), width / appearance.span (knobs ? 95 : 140)));
    const auto rows = ((int) fields.size() + columns - 1) / columns;
    return rows * (knobs ? appearance.px (112) : appearance.line (12, 2) + appearance.control (29))
        + (quality.isVisible() ? appearance.control (28) : 0)
        + (surfaces.front().getNumItems()>0 ? toolbarHeight(width, {{nullptr,180},{nullptr,180},{nullptr,190}}, appearance.control(28)) : 0);
}

void ReverbControls::resized()
{
    auto area = getLocalBounds();
    const bool knobs = composerKnobs;
    const auto columns = jmax (1, jmin ((int) fields.size(), getWidth() / appearance.span (knobs ? 95 : 140)));
    Rectangle<int> row;
    for (int i = 0; i < (int) fields.size(); ++i)
    {
        if (i % columns == 0) row = area.removeFromTop (knobs ? appearance.px (112) : appearance.line (12, 2) + appearance.control (29));
        fields[(size_t) i]->setBounds (row.removeFromLeft (row.getWidth() / (columns - i % columns)));
    }
    if (surfaces.front().getNumItems()>0)
        layoutToolbar(area, {{&surfaces[0],180},{&surfaces[1],180},{&surfaces[2],190}}, appearance.control(28));
    if (quality.isVisible()) quality.setBounds (area.removeFromTop (appearance.control (28)).withWidth (appearance.span (150)));
}

namespace
{
class ReverbMeters final : public Component
{
public:
    void display (std::array<float, 2> values, bool ready)
    {
        peaks = values; available = ready; repaint();
    }
    void paint (Graphics& g) override
    {
        auto area = getLocalBounds().reduced (appearance.px (3), 1);
        g.setFont (uiFont (11.f));
        if (! available)
        {
            g.setColour (colours::secondary);
            g.drawFittedText ("Reverb unavailable while the project is busy.", area, Justification::centredLeft, 1);
            return;
        }
        for (int i = 0; i < 2; ++i)
        {
            auto row = area.removeFromTop (area.getHeight() / (2 - i)).reduced (0, 2);
            g.setColour (colours::secondary);
            g.drawFittedText (i == 0 ? "INPUT" : "OUTPUT", row.removeFromLeft (appearance.span (58)), Justification::centredLeft, 1);
            const float db = Decibels::gainToDecibels (peaks[(size_t) i], -90.f);
            g.drawFittedText (String (db, 1) + " dBFS", row.removeFromRight (appearance.span (88)), Justification::centredRight, 1);
            auto track = row.toFloat().reduced (3.f, 1.f);
            g.setColour (colours::well);
            g.fillRoundedRectangle (track, 2.f);
            const float fill = jlimit (0.f, 1.f, (db + 60.f) / 60.f);
            g.setColour (db > -3.f ? colours::warning : Colour (0xff72b58e));
            g.fillRoundedRectangle (track.withWidth (track.getWidth() * fill), 2.f);
        }
    }
private:
    std::array<float, 2> peaks {};
    bool available = false;
};
class ReverbEditor final : public Component, private Timer
{
public:
    explicit ReverbEditor (ReverbWindow::Resolve resolver) : resolve (std::move (resolver))
    {
        for (Component* item : std::initializer_list<Component*> { &browser, &saveName, &save, &advanced,
             &bypass, &undo, &redo, &meters, &chart, &viewport, &details, &mode, &workshop, &library,
             &wetMix, &wetWidth, &wetGain, &delay, &delayApply, &split, &geometry })
            addAndMakeVisible(*item);
        details.setColour(Label::textColourId, colours::secondary);
        saveName.setTextToShowWhenEmpty("User preset name", colours::secondary);
        saveName.setInputRestrictions(64);
        mode.addItemList({"Automatic", "Algorithmic", "Convolution", "Hybrid"}, 1);
        mode.setTitle("Reverb processing preference");
        mode.setSelectedId(1, dontSendNotification);
        mode.onChange = [this]
        {
            if (auto* item = browser.selected()) choose(*item);
            else if (auto* plugin = resolve();
                plugin && plugin->space().isNotEmpty() && mode.getSelectedId() == int(acoustic::Mode::algorithmic))
                select({});
        };
        browser.onChoose = [this](const auto& item) { choose(item); };
        save.onClick = [this]
        {
            auto* plugin = resolve();
            const auto key = saveName.getText().trim();
            if (!plugin || key.isEmpty()) return;
            auto xml = writeRoom(plugin->room(), key).createXml();
            if (plugin->space().isNotEmpty())
            {
                xml->setAttribute("recordedSpace", plugin->space());
                const auto wet = plugin->recordedControls();
                xml->setAttribute("wetMix", double(wet.mix));
                xml->setAttribute("wetGain", double(wet.wetGain));
                xml->setAttribute("wetWidth", double(wet.width));
                xml->setAttribute("wetBypass", wet.bypass);
            }
            user.setValue(key, xml.get());
            user.saveIfNeeded();
            populate();
            details.setText("Saved " + key, dontSendNotification);
        };
        library.onClick = [this]
        {
            PopupMenu menu;
            menu.addItem(1,"Refresh spaces");
            const auto* plugin = resolve();
            menu.addItem(2,"Install or repair Original Spaces", plugin && !plugin->edit.getTransport().isPlaying() && !plugin->edit.getTransport().isRecording());
            const SafePointer<ReverbEditor> safe(this);
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&library), [safe](int item)
            {
                if (!safe || item == 0) return;
                auto* plugin = safe->resolve();
                if (item == 2 && plugin && !plugin->edit.getTransport().isPlaying() && !plugin->edit.getTransport().isRecording())
                {
                    acoustics::factory::InstallReport report;
                    const auto result = acoustics::factory::install(acoustics::factory::root(), spaces::defaultRegistry(), report);
                    safe->details.setText(result.failed() ? result.getErrorMessage() : String("Original Spaces available"), dontSendNotification);
                }
                safe->populate();
            });
        };
        workshop.onClick = [this]
        {
            const SafePointer<ReverbEditor> safe(this);
            workshopWindow = std::make_unique<WorkshopWindow>([safe]() -> te::Edit*
            {
                if (safe) if (auto* plugin = safe->resolve()) return &plugin->edit;
                return nullptr;
            });
        };
        const auto editWet = [this]
        {
            if (auto* plugin = resolve())
            {
                auto wet = plugin->recordedControls();
                wet.mix = wetMix.get() / 100.f;
                wet.width = wetWidth.get() / 100.f;
                wet.wetGain = wetGain.get();
                changeWet(*plugin, wet);
            }
        };
        wetMix.onChange = wetWidth.onChange = wetGain.onChange = editWet;
        geometry.onClick = [this] { designHybrid(); };
        delayApply.onClick = [this]
        {
            if (auto* plugin = resolve())
            {
                convolution::Selection selected;
                if (!convolution::decode(plugin->space(), selected)) return;
                selected.preset.room.preSeconds = delay.get() / 1000.f;
                if (expanded && selected.hybrid) selected.splitMs = split.get();
                select(convolution::encode(selected));
            }
        };
        advanced.onClick = [this] { showControls (! expanded); };
        bypass.onClick = [this]
        {
            if (auto* plugin = resolve())
            {
                if (plugin->space().isNotEmpty())
                {
                    auto wet = plugin->recordedControls();
                    wet.bypass = !wet.bypass;
                    changeWet(*plugin, wet);
                    return;
                }
                auto room = plugin->room();
                room.bypass = ! room.bypass;
                change (room, "Bypass Studio Reverb");
            }
        };
        undo.onClick = [this] { if (auto* plugin = resolve()) plugin->edit.getUndoManager().undo(); };
        redo.onClick = [this] { if (auto* plugin = resolve()) plugin->edit.getUndoManager().redo(); };
        viewport.setScrollBarsShown (true, false);
        populate();
        showControls (false);
        startTimerHz (12);
    }

    Point<int> minimumSize() const
    {
        return {appearance.span(480), 2*appearance.px(10) + AcousticSpaceBrowser::height()
            + 6*appearance.control(30) + appearance.px(145)};
    }
    void resized() override
    {
        auto box = getLocalBounds().reduced(appearance.px(10));
        const auto h = appearance.control(30);
        auto row = box.removeFromTop(h);
        library.setBounds(row.removeFromRight(appearance.span(126)).reduced(2,0));
        workshop.setBounds(row.removeFromRight(appearance.span(110)).reduced(2,0));
        if (expanded) mode.setBounds(row.removeFromLeft(appearance.span(150)));
        if (geometry.isVisible()) geometry.setBounds(row);
        browser.setBounds(box.removeFromTop(AcousticSpaceBrowser::height()));
        details.setBounds(box.removeFromTop(h));
        row = box.removeFromTop(h);
        save.setBounds(row.removeFromRight(appearance.span(75)));
        saveName.setBounds(row.withTrimmedRight(6));
        row = box.removeFromTop(h);
        const std::array buttons{&advanced,&bypass,&undo,&redo};
        for (size_t i=0; i<buttons.size(); ++i)
            buttons[i]->setBounds(row.removeFromLeft(row.getWidth()/int(buttons.size()-i)).withTrimmedRight(3));
        meters.setBounds(box.removeFromTop(2*appearance.line(11,2)));
        if (recorded)
        {
            const auto height = appearance.line(12,2) + h;
            row = box.removeFromTop(height);
            const std::array fields{&wetMix,&wetWidth,&wetGain};
            for (size_t i=0; i<fields.size(); ++i)
                fields[i]->setBounds(row.removeFromLeft(row.getWidth()/int(fields.size()-i)));
            row = box.removeFromTop(height);
            delayApply.setBounds(row.removeFromRight(appearance.span(136)).withTrimmedTop(appearance.line(12,2)));
            delay.setBounds(row.removeFromLeft(row.getWidth() / 2));
            if (split.isVisible()) split.setBounds(row);
        }
        else
        {
            if (expanded) chart.setBounds(box.removeFromTop(appearance.px(93)));
            viewport.setBounds(box);
            if (controls)
            {
                const auto w=std::max(1,box.getWidth()-appearance.scrollbar());
                controls->setSize(w,controls->preferredHeight(w));
            }
        }
    }

private:
    struct Entry { String name; Room room; String encoded; std::optional<acoustics::Controls> wet; String id; };
    std::vector<Entry> entries;
    ReverbWindow::Resolve resolve;
    PropertiesFile user { presetOptions() };
    AcousticSpaceBrowser browser;
    ComboBox mode;
    TextEditor saveName;
    TextButton save{"Save"}, advanced{"Engineer"}, bypass{"Bypass"}, undo{"Undo"}, redo{"Redo"},
               workshop{"IR Workshop"}, library{"Library options"}, delayApply{"Set delay / split"}, geometry{"Hybrid Designer"};
    SpatialField wetMix{"Reverb amount",0,100,1,"%"}, wetWidth{"Stereo width",0,200,1,"%"},
        wetGain{"Wet gain",0,4,.01," x"}, delay{"Pre-delay",0,250,1," ms"},
        split{"Hybrid handoff",40,180,1," ms"};
    ReverbMeters meters;
    Label details;
    RoomGraphic chart;
    std::unique_ptr<ReverbControls> controls;
    std::unique_ptr<WorkshopWindow> workshopWindow;
    Viewport viewport;
    bool expanded=false, recorded=false;
    String lastSpace, notice;
    bool initial=true;

    void designHybrid()
    {
        auto* plugin=resolve();
        if (!plugin || plugin->edit.getTransport().isPlaying() || plugin->edit.getTransport().isRecording()) return;
        convolution::Selection selected;
        const auto space=plugin->space();
        if (!convolution::decode(space,selected) || !selected.hybrid) return;
        auto room=plugin->room();
        auto panel=std::make_unique<AlertWindow>("Hybrid Designer","Model the early field and balance the recorded tail.",MessageBoxIconType::NoIcon);
        for (const auto& value : {std::pair{"Width",room.width}, {"Length",room.length}, {"Height",room.height},
                                 {"Treatment %",room.treatment*100}, {"Early %",room.early*100}, {"Late %",room.late*100}})
            panel->addTextEditor(value.first,String(value.second,2),value.first);
        const std::array<std::pair<const char*, Surface>,3> materials{{{"Walls",room.wall}, {"Floor",room.floor}, {"Ceiling",room.ceiling}}};
        for (const auto& [name,surface] : materials)
        {
            StringArray names;
            for (const auto* surfaceName : surfaceNames) names.add(surfaceName);
            panel->addComboBox(name,names,name);
            panel->getComboBoxComponent(name)->setSelectedId(int(surface)+1,dontSendNotification);
        }
        panel->addButton("Apply",1,KeyPress(KeyPress::returnKey));
        panel->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
        auto* dialog=panel.release();
        const SafePointer<ReverbEditor> safe(this);
        const auto owner=plugin->itemID;
        dialog->enterModalState(true,ModalCallbackFunction::create([safe,dialog,room,space,owner](int result) mutable
        {
            if (!safe || result!=1) return;
            auto* active=safe->resolve();
            if (!active || active->itemID!=owner || active->space()!=space) return;
            const auto read=[dialog](const char* name){return dialog->getTextEditorContents(name).getFloatValue();};
            room.width=read("Width"); room.length=read("Length"); room.height=read("Height");
            room.treatment=read("Treatment %")/100.f; room.early=read("Early %")/100.f; room.late=read("Late %")/100.f;
            room.wall=Surface(dialog->getComboBoxComponent("Walls")->getSelectedId()-1);
            room.floor=Surface(dialog->getComboBoxComponent("Floor")->getSelectedId()-1);
            room.ceiling=Surface(dialog->getComboBoxComponent("Ceiling")->getSelectedId()-1);
            safe->select(space,validate(room));
        }),true);
    }

    void populate()
    {
        entries.clear();
        std::vector<spaces::LocatedPreset> rows;
        const auto append = [&](Entry entry, String category, String description, bool custom)
        {
            spaces::Preset preset;
            preset.name=entry.name;
            preset.category=category;
            preset.description=description;
            preset.collection=custom ? spaces::Collection::user : spaces::Collection::factory;
            const auto id=(custom ? "user:" : "factory:")+entry.name;
            entry.id=id;
            rows.push_back({{acoustic::modeledLibrary,id},{},std::move(preset)});
            entries.push_back(std::move(entry));
        };
        for (const auto& p : factoryRooms) append({p.name,p.room,{},{}},p.category,p.description,false);
        for (const auto& p : creativeRooms) append({p.name,p.room,{},{}},p.category,p.description,false);
        for (const auto& key : user.getAllProperties().getAllKeys())
            if (const auto xml=user.getXmlValue(key))
            {
                Entry entry{key,readRoom(ValueTree::fromXml(*xml)),xml->getStringAttribute("recordedSpace"),{}};
                if (entry.encoded.isNotEmpty())
                    entry.wet=acoustics::bounded({float(xml->getDoubleAttribute("wetMix",.25)),float(xml->getDoubleAttribute("wetGain",1)),
                        float(xml->getDoubleAttribute("wetWidth",1)),xml->getBoolAttribute("wetBypass")});
                append(std::move(entry),"User","Saved reverb settings",true);
            }
        browser.setModeled(std::move(rows));
    }

    bool select(const String& encoded, std::optional<Room> room = {}, const String& name = {},
                std::optional<acoustics::Controls> wet = {})
    {
        auto* plugin = resolve();
        if (!plugin) return false;
        const auto result=plugin->chooseSpace(encoded,room,name,wet);
        notice=result.getErrorMessage();
        initial=true;
        timerCallback();
        return result.wasOk();
    }

    void choose(const spaces::LocatedPreset& item)
    {
        const auto requested=static_cast<acoustic::Mode>(mode.getSelectedId());
        if (item.ref.libraryId == acoustic::modeledLibrary)
        {
            const auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==item.ref.presetId;});
            if (found==entries.end()) return;
            if (requested==acoustic::Mode::convolution || requested==acoustic::Mode::hybrid)
            {
                notice="Choose a recorded response for Convolution or Hybrid.";
                return;
            }
            const bool useRecorded = requested == acoustic::Mode::automatic && found->encoded.isNotEmpty();
            select(useRecorded ? found->encoded : String(),found->room,item.ref.presetId,
                   useRecorded ? found->wet : std::optional<acoustics::Controls>{});
            return;
        }
        if (requested==acoustic::Mode::algorithmic)
        {
            notice="Choose a modeled space for Algorithmic processing.";
            return;
        }
        convolution::Selection selection{item.ref,item.preset};
        selection.hybrid=requested==acoustic::Mode::hybrid
            || (requested==acoustic::Mode::automatic && acoustic::preferredMode(item.preset)==acoustic::Mode::hybrid);
        select(convolution::encode(selection));
    }

    void changeWet(ReverbPlugin& plugin,acoustics::Controls wet)
    {
        auto& undo=plugin.edit.getUndoManager();
        undo.beginNewTransaction("Edit recorded reverb");
        plugin.setRecordedControls(wet);
        undo.beginNewTransaction();
    }

    void showControls (bool value)
    {
        expanded = value;
        advanced.setButtonText(expanded ? "Composer" : "Engineer");
        initial=true;
        viewport.setViewedComponent (nullptr);
        controls = std::make_unique<ReverbControls> (true, value);
        viewport.setViewedComponent (controls.get(), false);
        controls->onChange = [this] { change (controls->readRoom(), "Edit Studio Reverb"); };
        timerCallback();
        resized();
    }

    void change (Room room, const String& action)
    {
        if (auto* plugin = resolve())
        {
            auto* manager = plugin->getUndoManager();
            if (manager == nullptr) return;
            manager->beginNewTransaction (action);
            plugin->setRoom (room);
            manager->beginNewTransaction();
            timerCallback();
        }
    }

    void timerCallback() override
    {
        auto* plugin = resolve();
        const bool available = plugin != nullptr;
        controls->setEnabled (available);
        bypass.setEnabled (available);
        save.setEnabled (available);
        browser.setEnabled(available);
        undo.setEnabled (available && plugin->edit.getUndoManager().canUndo());
        redo.setEnabled (available && plugin->edit.getUndoManager().canRedo());
        if (! available)
        {
            meters.display ({}, false);
            return;
        }
        const auto raw = plugin->space();
        const auto room = plugin->room();
        if (initial || raw != lastSpace)
        {
            const bool changed = raw != lastSpace;
            initial=false;
            lastSpace=raw;
            recorded=raw.isNotEmpty();
            convolution::Selection selected;
            const bool valid=convolution::decode(raw,selected);
            if (valid)
            {
                browser.setActive(selected.ref);
                if (changed || !delay.hasKeyboardFocus(true)) delay.set(selected.preset.room.preSeconds*1000.f);
                if (changed || !split.hasKeyboardFocus(true)) split.set(selected.splitMs);
            }
            for (Component* c : std::initializer_list<Component*>{&delay,&wetMix,&wetWidth,&wetGain,&delayApply}) c->setVisible(recorded);
            split.setVisible(expanded && valid && selected.hybrid);
            mode.setVisible(expanded);
            geometry.setVisible(expanded && valid && selected.hybrid);
            viewport.setVisible(!recorded);
            chart.setVisible(!recorded && expanded);
            resized();
        }
        const auto modeled = plugin->modeledName();
        if (!recorded)
        {
            browser.setActive({acoustic::modeledLibrary,modeled.containsChar(':') ? modeled : "factory:"+modeled});
            controls->setRoom(room);
            if (expanded) chart.setRoom(room);
        }
        const bool stopped=!plugin->edit.getTransport().isPlaying() && !plugin->edit.getTransport().isRecording();
        delayApply.setEnabled(stopped);
        geometry.setEnabled(stopped);
        const auto wet=plugin->recordedControls();
        if (recorded)
        {
            if (!wetMix.hasKeyboardFocus(true)) wetMix.set(wet.mix*100.f);
            if (!wetWidth.hasKeyboardFocus(true)) wetWidth.set(wet.width*100.f);
            if (!wetGain.hasKeyboardFocus(true)) wetGain.set(wet.wetGain);
        }
        const auto bypassed = recorded ? wet.bypass : room.bypass;
        bypass.setToggleState(bypassed,dontSendNotification);
        bypass.setButtonText(bypassed ? "Enable" : "Bypass");
        convolution::Selection active;
        String status="Algorithmic / mixer reverb";
        if (recorded)
        {
            status=convolution::decode(raw,active) ? String(active.hybrid ? "Hybrid" : "Convolution") : String("Invalid space");
            status += plugin->recordedReady() ? " / mixer reverb" : " / preparing or unavailable";
        }
        if (auto* track=dynamic_cast<te::AudioTrack*>(plugin->getOwnerTrack()); track && hasStageSource(*track))
            status += " / this insert adds to the shared Stage reverb";
        details.setText(notice.isNotEmpty() ? notice : status,dontSendNotification);
        details.setTooltip(details.getText());
        const auto peaks = plugin->levels();
        meters.display (peaks, true);
    }
};
}

ReverbWindow::ReverbWindow (Resolve resolve)
    : DocumentWindow ("Studio Reverb", colours::canvas, DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new AcousticEditorViewport<ReverbEditor> (std::move (resolve)), true);
    setResizable (true, false);
    setResizeLimits (470, 385, 1200, 900);
    centreWithSize (740, 590);
    setVisible (true);
}

void ReverbWindow::appearanceChanged()
{
    setBackgroundColour (colours::canvas);
    if (auto* content = getContentComponent()) { content->resized(); content->repaint(); }
}
}
