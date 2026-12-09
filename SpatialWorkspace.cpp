// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpatialWorkspace.h"
#include "SpatialRouting.h"
#include "StudioSampler.h"
#include "StudioMixing.h"
#include "StudioUI.h"
#include "Seating/SeatingAtlas.h"
#include "StudioStageData.h"
#include "StudioReverbEffect.h"
#include "StageConvolution.h"
#include "AcousticSpaceBrowser.h"
#include "tools/convolution/FactorySpaces.h"
#include "tools/convolution/MeasuredSpaces.h"
#include "StudioImpulseWorkshop.h"

using namespace juce;
namespace te = tracktion;

namespace studio::spatial
{
namespace
{
const Identifier setupType { "MIC_SETUP" };
constexpr int firstCustomRoom = 100;
constexpr int maximumMics = (int) stage::microphoneLimit;

template <typename Parent, typename... Items>
void add (Parent& parent, Items&... items)
{
    (parent.addAndMakeVisible (items), ...);
}

template <typename Items>
void populate (ComboBox& combo, const Items& names, int selected = 1)
{
    int index = 1;
    for (auto* name : names) combo.addItem (name, index++);
    combo.setSelectedId (selected, dontSendNotification);
}

std::optional<std::array<float,2>> sourceStagePosition(te::AudioTrack& track)
{
    std::optional<std::array<float,2>> hint;
    int samplers=0;
    for(auto* plugin:track.pluginList)
        if(auto* native=dynamic_cast<studio::sampler::Plugin*>(plugin)){
            ++samplers;hint=native->instrument().sourceStageHint;
        }
    return samplers==1?hint:std::nullopt;
}

Section inferSection (te::AudioTrack& track)
{
    const auto name = track.getName().toLowerCase();
    const auto contains = [&] (std::initializer_list<const char*> words)
    {
        return std::any_of (words.begin(), words.end(), [&] (auto* word) { return name.contains (word); });
    };
    if (contains ({ "violin", "viola", "cello", "contrabass", "strings", "harp" })) return Section::strings;
    if (contains ({ "flute", "oboe", "clarinet", "bassoon", "woodwind", "piccolo", "english horn", "basset horn", "saxophone" })) return Section::woodwinds;
    if (contains ({ "horn", "trumpet", "trombone", "tuba", "brass" })) return Section::brass;
    if (contains ({ "perc", "timpani", "drum", "mallet" })) return Section::percussion;
    if (contains ({ "piano", "keys", "organ", "celesta" })) return Section::keys;
    return Section::other;
}

int fieldHeight() { return appearance.line (12, 1) + appearance.control (28) + appearance.px (4); }
bool sideBySide (int width) { return width >= appearance.span (650); }
int mapHeight() { return appearance.px (290); }

int fieldRows (int width, int fields)
{
    const int columns = jmax (1, width / appearance.span (134));
    return (fields + columns - 1) / columns;
}

void layoutFields (Rectangle<int>& area, std::initializer_list<SpatialField*> fields)
{
    const int columns = jmax (1, area.getWidth() / appearance.span (134));
    int i = 0;
    Rectangle<int> row;
    for (auto* field : fields)
    {
        if (i % columns == 0) row = area.removeFromTop (fieldHeight());
        field->setBounds (row.removeFromLeft (row.getWidth() / (columns - i % columns)));
        ++i;
    }
}

ValueTree namedChild (const ValueTree& tree, const String& name)
{
    return tree.getChildWithProperty ("name", name);
}

String nameOf (const ValueTree& state) { return state.getProperty ("name").toString(); }
String keyOf (const ValueTree& state) { return state.getProperty ("key").toString(); }
}

class MicStrip final : public Component
{
public:
    explicit MicStrip (String keyToUse) : key (std::move (keyToUse))
    {
        add (*this, name, level, gain, pan, delay, mute, solo);
        level.setTitle ("Capsule signal peak (maximum source contribution, not summed output)");
        name.setJustificationType (Justification::centred);
        level.setJustificationType (Justification::centred);
        gain.setControlStyle (Slider::LinearVertical);
        pan.setControlStyle (Slider::RotaryHorizontalVerticalDrag);
        name.setFont (FontOptions (13.0f, Font::bold));
        gain.onChange = pan.onChange = delay.onChange = mute.onClick = solo.onClick = [this]
        {
            auto next = state;
            next.gain = gain.get(); next.pan = pan.get(); next.delay = delay.get();
            next.mute = mute.getToggleState(); next.solo = solo.getToggleState();
            if (onChange) onChange (key, next);
        };
        mute.setClickingTogglesState (true);
        solo.setClickingTogglesState (true);
        mute.setTooltip ("Mute this capsule in the microphone perspective.");
        solo.setTooltip ("Listen to the soloed capsules in the microphone perspective.");
    }

    const String key;
    std::function<void(const String&, Mic)> onChange;
    void display (const ValueTree& tree, bool canEdit)
    {
        state = readMic (tree);
        name.setText (nameOf (tree), dontSendNotification);
        name.setTooltip (name.getText());
        gain.set (state.gain); pan.set (state.pan); delay.set (state.delay);
        mute.setToggleState (state.mute, dontSendNotification);
        solo.setToggleState (state.solo, dontSendNotification);
        setEnabled (canEdit);
    }

    void setPeak (float peak)
    {
        meterPeak = std::isfinite (peak) ? jmax (0.f, peak) : 0.f;
        repaint();
        level.setText (peak > .0001f ? String (Decibels::gainToDecibels (peak), 1) + " dBFS" : "Silent",
                       dontSendNotification);
    }

    void paint (Graphics& g) override
    {
        g.setColour (colours::control);
        const auto panel = getLocalBounds().toFloat().reduced (2.0f);
        g.fillRoundedRectangle (panel, (float) appearance.px (5));
        g.setColour (colours::divider);
        g.drawRoundedRectangle (panel, (float) appearance.px (5), 1.f);
        const auto well = meterBounds.toFloat().reduced (2.f, 0.f);
        g.setColour (colours::well);
        g.fillRoundedRectangle (well, 2.f);
        const float db = Decibels::gainToDecibels (meterPeak, -60.f);
        const auto fraction = jlimit (0.f, 1.f, (db + 60.f) / 60.f);
        const int segments = 24;
        const float step = well.getHeight() / float (segments);
        for (int i = 0; i < segments; ++i)
        {
            const bool lit = float (i + 1) / segments <= fraction;
            g.setColour (! lit ? colours::divider.withAlpha (.28f) : i > 21 ? colours::warning
                : Colour (0xff72b58e));
            g.fillRect (Rectangle<float> (well.getX() + 1.f, well.getBottom() - (i + 1) * step + 1.f,
                jmax (0.f, well.getWidth() - 2.f), jmax (0.f, step - 2.f)));
        }
    }

    static int height()
    {
        return 2 * appearance.line (13, 4) + appearance.px (82) + appearance.px (136)
            + fieldHeight() + appearance.control (25) + appearance.px (12);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (appearance.px (5));
        name.setBounds (area.removeFromTop (appearance.line (13, 4)));
        level.setBounds (area.removeFromTop (appearance.line (13, 4)));
        pan.setBounds (area.removeFromTop (appearance.px (82)));
        auto fader = area.removeFromTop (appearance.px (136));
        meterBounds = fader.removeFromLeft (appearance.px (18)).withTrimmedTop (appearance.line (12, 2))
            .withTrimmedBottom (appearance.line (13, 4));
        gain.setBounds (fader);
        delay.setBounds (area.removeFromTop (fieldHeight()));
        auto row = area.removeFromTop (appearance.control (25));
        mute.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (appearance.px (1)));
        solo.setBounds (row.reduced (appearance.px (1)));
    }

private:
    Mic state;
    float meterPeak = 0.f;
    Rectangle<int> meterBounds;
    Label name, level;
    SpatialField gain { "Level", -60, 12, 0.5, " dB" }, pan { "Pan", -1, 1, 0.01 },
                 delay { "Delay", 0, 30, 0.1, " ms" };
    TextButton mute { "Mute" }, solo { "Solo" };
};

SpatialWorkspace::SpatialWorkspace()
    : decay { SpatialField (bandNames[0], 0.25, 2, 0.05, " x"), SpatialField (bandNames[1], 0.25, 2, 0.05, " x"),
              SpatialField (bandNames[2], 0.25, 2, 0.05, " x"), SpatialField (bandNames[3], 0.25, 2, 0.05, " x"),
              SpatialField (bandNames[4], 0.25, 2, 0.05, " x"), SpatialField (bandNames[5], 0.25, 2, 0.05, " x") }
{
    add (*this, stagePage, roomPage, micPage);
    add (stagePage, stageToolbar, stageRoster, stageInspector, stageMap);
    stagePage.addChildComponent (stageSummary);
    stagePage.addChildComponent (openStage);
    openStage.onClick = [this] { if (onExpandStage) onExpandStage(); };
   #if JUCE_MAC
    stageToolbar.addAndMakeVisible (seatingDesigner);
    seatingDesigner.setTooltip ("Browse the VSL catalog and reference seating without changing acoustic positions");
    seatingDesigner.onClick = [this] { if (onOpenSeating) onOpenSeating(); };
   #endif
    add (stageToolbar, stageCheck, seating, arrangeScope, arrange, stageOptions, atlasButton);
    stageToolbar.addChildComponent (floatStage);
    add (stageRoster, rosterTitle, trackList);
    add (stageInspector, selectedName, sections, pan, depth, trim, placeSelected, resetSeat, toggleSend, sourceOptions, stageStatus, stageSignal,
         directLevel, sourceWidth, sourceEarly, distanceInfo);
    distanceInfo.setFont (uiFont (11.f));
    distanceInfo.setColour (Label::textColourId, colours::secondary);
    sourceOptions.setButtonText ("Advanced source");
    directLevel.onChange = [this] { editSourceField (&stage::Source::directDb, directLevel.get()); };
    sourceWidth.onChange = [this] { editSourceField (&stage::Source::width, sourceWidth.get()); };
    sourceEarly.onChange = [this] { editSourceField (&stage::Source::early, sourceEarly.get()); };
    rosterTitle.setText ("Project Tracks", dontSendNotification);
    trackList.setColour (ListBox::backgroundColourId, colours::canvas);
    add (roomPage, roomStatus, roomDraftStatus, roomSignalLabel, roomCheck, roomMixer, roomGraphic, roomList, roomName,
         wall, floor, ceiling, applyRoom, saveRoom,
         renameRoom, deleteRoom, bypassRoom, resetRoom, widthField, lengthField, heightField, treatment,
         early, late, roomGain, preDelay, roomOptions, acousticSpaces, algorithmicMode, convolutionMode, hybridMode, geometryLabel);
    for (auto& band : decay) roomPage.addAndMakeVisible (band);
    add (roomPage, spaceIntro, spaceDescription, modeDescription, composerView, engineerView, designerView,
         spaceSearch, spaceList, modeledArtwork, amount, musicalDecay, warmth, musicalDelay, impulseDelay, setIRDelay, libraryOptions);
    spaceIntro.setText ("Shared Stage reverb / heard on tracks with Stage audio enabled", dontSendNotification);
    spaceIntro.setColour (Label::textColourId, colours::secondary);
    spaceSearch.setTitle ("Search modeled spaces");
    spaceSearch.setTextToShowWhenEmpty ("Search modeled spaces", colours::secondary);
    spaceList.setTitle ("Modeled acoustic space");
    spaceSearch.onTextChange = [this] { filterSpaces(); };
    spaceList.onChange = [this]
    {
        const auto id = spaceList.getSelectedId();
        if (isPositiveAndBelow (id - 1, (int) factoryRooms.size()))
        {
            const auto& preset = factoryRooms[(size_t) id - 1];
            apply (preset.room, preset.name);
        }
        else if (id >= firstCustomRoom)
        {
            auto preset = library().getChild (id - firstCustomRoom);
            if (preset.isValid()) apply (readRoom (preset), nameOf (preset));
        }
    };
    const auto show = [this] (RoomView next)
    {
        roomView = next;
        syncRooms();
        layoutChanged();
    };
    composerView.onClick = [show] { show (RoomView::composer); };
    engineerView.onClick = [show] { show (RoomView::engineer); };
    designerView.onClick = [show] { show (RoomView::designer); };
    amount.onChange = [this]
    {
        auto current = readRoom (activeRoom());
        current.late = amount.get() / 100;
        apply (current, nameOf (activeRoom()));
    };
    const auto changeCharacter = [this]
    {
        auto current = readRoom (activeRoom());
        current.shape.decay = musicalDecay.get();
        current.shape.highEq = -warmth.get();
        current.preDelayMs = musicalDelay.get();
        apply (current, nameOf (activeRoom()));
    };
    musicalDecay.onChange = warmth.onChange = musicalDelay.onChange = changeCharacter;
    setIRDelay.onClick = [this] { setImpulseDelay(); };
    libraryOptions.onClick = [this] { showAcousticLibraryOptions (convolution::hybridMode (scene())); };

    add (micPage, micStatus, micMap, micList, patterns, stereo, setups, micName, setupName, placement, micMixer,
         addMic, removeMic, addStereo, renameMic, saveSetup, recallSetup, removeSetup, micRoomBypass, monitorMics,
         micX, micDepth, micHeight, azimuth, elevation, spacing, pairAngle, micBankViewport);
    micBankViewport.setViewedComponent (&micBank, false);
    micBankViewport.setScrollBarsShown (false, true);
    for (auto* status : { &stageStatus, &roomStatus, &roomDraftStatus, &micStatus, &stageSignal, &roomSignalLabel, &stageSummary })
    {
        status->setFont (FontOptions (12.0f));
        status->setColour (Label::textColourId, colours::secondary);
    }
    populate (seating, seatingNames);
    populate (arrangeScope, std::array { "All tracks", "Selected tracks", "Selected section" });
    populate (sections, sectionNames);
    for (int i = 0; i < (int) surfaceNames.size(); ++i)
    {
        const String material = surfaceNames[(size_t) i];
        wall.addItem ("Walls: " + material, i + 1);
        floor.addItem ("Floor: " + material, i + 1);
        ceiling.addItem ("Ceiling: " + material, i + 1);
    }
    populate (patterns, patternNames, 2);
    populate (stereo, stereoNames, 2);
    seating.setTitle ("Stage seating preset");
    seating.setTooltip ("Choose a layout, then Auto Arrange to apply it");
    arrange.setTooltip ("Place instruments in the chosen layout and scope. Undo restores the previous placement.");
    applyRoom.setTooltip ("Use the draft room for the shared Stage return");
    arrangeScope.setTitle ("Auto Arrange scope");
    trackList.setTitle ("Project tracks by instrument family");
    sections.setTitle ("Track instrument section");
    roomList.setTitle ("Room Library");
    wall.setTitle ("Wall material");
    floor.setTitle ("Floor material");
    ceiling.setTitle ("Ceiling material");
    micList.setTitle ("Virtual capsule");
    setups.setTitle ("Named microphone setup");
    patterns.setTitle ("Pickup pattern");
    stereo.setTitle ("Microphone array preset");
    stereo.setTooltip ("Select an array, adjust spacing and angle, then place it. Existing microphones remain until removed.");
    for (auto* field : { &roomName, &micName, &setupName, &spaceSearch }) field->setInputRestrictions (64);
    roomName.setTitle ("Room name"); roomName.setTextToShowWhenEmpty ("Room name", colours::secondary);
    micName.setTitle ("Capsule name"); micName.setTextToShowWhenEmpty ("Capsule name", colours::secondary);
    setups.setTextWhenNothingSelected ("Saved setups");
    setupName.setTitle ("Setup name"); setupName.setTextToShowWhenEmpty ("Setup name", colours::secondary);
    stageMap.setWantsKeyboardFocus (true);
    stageMap.setTitle ("Orchestral Stage seating plan");
    micMap.setWantsKeyboardFocus (true);
    micMap.setTitle ("Virtual microphone geometry");
    micMap.setDescription ("Select a diamond capsule and use arrow keys to move it.");
    stageMap.onSelect = [this] (const String& key)
    {
        auto found = std::find_if (tracks.begin(), tracks.end(), [&] (const auto& t) { return t.id.toString() == key; });
        if (found == tracks.end()) return;
        selectedTrack = found->id;
        if (onSelectTrack) onSelectTrack (selectedTrack);
        syncStage();
        syncMaps();
    };
    stageMap.onMove = [this] (const String& key, Position p, bool section) { moveTrack (key, p, section); };
    stageMap.onBeginLiveMove = [this] (const String& key)
    {
        auto* track = lookup (te::EditItemID::fromString (key));
        if (! editable || track == nullptr || ! hasStageSource (*track) || track->isFrozen (te::Track::anyFreeze))
            return false;
        liveSeatGesture = true;
        begin ("Move Stage sources");
        return true;
    };
    stageMap.onEndLiveMove = [this]
    {
        liveSeatGesture = false;
        if (edit != nullptr) finish();
    };
    stageMap.trackFromDrag = [this] (const DragAndDropTarget::SourceDetails& details) -> String
    {
        const auto payload = details.description.toString();
        if (! editable || dragSession.isEmpty() || ! payload.startsWith (dragSession + "|")
            || details.sourceComponent == nullptr || ! stagePage.isParentOf (details.sourceComponent.get())) return {};
        const auto key = payload.fromFirstOccurrenceOf ("|", false, false);
        const auto found = std::find_if (tracks.begin(), tracks.end(), [&] (const auto& row) { return row.id.toString() == key; });
        if (found != tracks.end())
            if (auto* track = lookup (found->id); track != nullptr && ! track->isFrozen (te::Track::anyFreeze)) return key;
        return {};
    };
    placeSelected.onClick = [this] { placeSelectedTrack(); };
    arrange.onClick = [this] { arrangeTracks(); };
    stageMap.setDescription ("Drag a project track here to place it. Move a seat by dragging or using the arrow keys. Shift moves its section.");
    resetSeat.onClick = [this]
    {
        if (auto* track = lookup (selectedTrack); editable && track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
        {
            auto value = readSeat (track->state.getChildWithName (seatType), inferSection (*track));
            value.position = {};
            begin ("Reset seat");
            setSeat (*track, value);
            finish();
        }
    };
    toggleSend.onClick = [this] { toggleTrackAudio(); };
    stageOptions.onClick = [this] { showStageOptions(); };
    sourceOptions.onClick = [this] { showSourceOptions(); };
    atlasButton.onClick = [this] { showAtlas(); };
    roomOptions.onClick = [this] { showRoomOptions(); };
    acousticSpaces.onClick = [this] { showSpaceSelector(); };
    algorithmicMode.onClick = [this] { chooseAcousticMode (0); };
    convolutionMode.onClick = [this] { chooseAcousticMode (1); };
    hybridMode.onClick = [this] { chooseAcousticMode (2); };
    geometryLabel.setText ("Stage geometry and shared return", dontSendNotification);
    acousticSpaces.setTooltip ("Select a modeled, convolution or hybrid space directly; library tools remain available.");
    roomCheck.setTitle ("Audition Stage reverb");

    monitorMics.onClick = [this]
    {
        if (! editable || ! isPhysicalScene (scene()) || microphones().getNumChildren() == 0
            || microphones().getNumChildren() > maximumMics) return;
        auto root = scene();
        begin ("Change Stage listening perspective");
        root.setProperty ("microphoneMix", ! (bool) root.getProperty ("microphoneMix", false), &edit->getUndoManager());
        finish();
    };
    sections.onChange = [this] { editSeat (SeatField::family); };
    pan.onChange = [this] { editSeat (SeatField::pan); };
    depth.onChange = [this] { editSeat (SeatField::depth); };
    trim.onChange = [this] { editSeat (SeatField::trim); };

    roomList.onChange = [this]
    {
        const auto id = roomList.getSelectedId();
        if (isPositiveAndBelow (id - 1, (int) factoryRooms.size()))
        {
            const auto& preset = factoryRooms[(size_t) id - 1];
            setDraft (preset.room, preset.name);
            roomList.setTooltip (preset.description);
        }
        else if (id >= firstCustomRoom)
        {
            auto preset = library().getChild (id - firstCustomRoom);
            if (preset.isValid()) setDraft (readRoom (preset), nameOf (preset));
        }
        roomDraftDirty = true;
        syncRooms();
    };
    const auto draftChanged = [this]
    {
        roomDraftDirty = true;
        roomGraphic.setRoom (readDraft());
        syncRooms();
    };
    for (auto* field : { &widthField, &lengthField, &heightField, &treatment, &early, &late, &roomGain, &preDelay })
        field->onChange = draftChanged;
    for (auto& band : decay) band.onChange = draftChanged;
    wall.onChange = floor.onChange = ceiling.onChange = draftChanged;
    applyRoom.onClick = [this] { apply (readDraft(), roomName.getText().trim()); };
    bypassRoom.onClick = micRoomBypass.onClick = [this] { toggleRoomBypass(); };
    stageCheck.onClick = roomCheck.onClick = [this] { toggleRoomCheck(); };
    for (auto* button : { &stageCheck, &roomCheck })
        button->setTooltip ("Play your instrument to audition the room. This temporarily raises only the wet return by 12 dB for up to 15 seconds.");
    roomMixer.onClick = [this]
    {
        if (edit != nullptr && onOpenRoomMixer)
            if (auto* track = roomReturnTrack (*edit)) onOpenRoomMixer (track->itemID);
    };
    resetRoom.onClick = [this, draftChanged]
    {
        auto current = readDraft();
        current.early = Room().early; current.late = Room().late; current.gain = Room().gain;
        current.preDelayMs = Room().preDelayMs;
        setDraft (current, roomName.getText());
        draftChanged();
    };
    roomName.onTextChange = draftChanged;
    saveRoom.onClick = [this] { writeRoomPreset (false, false); };
    renameRoom.onClick = [this] { writeRoomPreset (true, false); };
    deleteRoom.onClick = [this] { writeRoomPreset (false, true); };

    placement.onClick = [this] { mixer = false; layoutChanged(); };
    micMixer.onClick = [this] { mixer = true; layoutChanged(); };
    stereo.onChange = [this]
    {
        const auto i = stereo.getSelectedItemIndex();
        if (isPositiveAndBelow (i, (int) stereoPairs.size()))
        {
            spacing.set (stereoPairs[(size_t) i].spacingMetres);
            pairAngle.set (stereoPairs[(size_t) i].angleDegrees);
            syncMicrophones();
        }
    };
    stereo.onChange();
    micMap.onSelect = [this] (const String& key)
    {
        selectedMic = key;
        micName.setText (nameOf (selectedMicState()), false);
        syncMicrophones();
        syncMaps();
    };
    micMap.onMove = [this] (const String& key, Position point, bool)
    {
        auto old = microphones().getChildWithProperty ("key", key);
        if (! old.isValid()) return;
        auto value = readMic (old);
        value.position = point;
        updateMic (key, value);
    };
    micList.onChange = [this]
    {
        const int index = micList.getSelectedItemIndex();
        if (index >= 0) micMap.onSelect (keyOf (microphones().getChild (index)));
    };
    for (auto* field : { &micX, &micDepth, &micHeight, &azimuth, &elevation })
        field->onChange = [this] { editMic(); };
    patterns.onChange = [this] { editMic(); };
    addMic.onClick = [this] { createMics (false); };
    addStereo.onClick = [this] { createMics (true); };
    renameMic.onClick = [this] { renameSelectedMic (false); };
    removeMic.onClick = [this] { renameSelectedMic (true); };
    saveSetup.onClick = [this] { manageSetup (false, false); };
    recallSetup.onClick = [this] { manageSetup (true, false); };
    removeSetup.onClick = [this] { manageSetup (false, true); };
    setDraft ({}, "Chamber Hall");
    setView (View::stage);
}

SpatialWorkspace::~SpatialWorkspace()
{
    workshopWindow.reset();
    trackList.setModel (nullptr);
    micBankViewport.setViewedComponent (nullptr);
}

void SpatialWorkspace::setFloatAction (std::function<void()> action)
{
    floatStage.onClick = std::move (action);
    floatStage.setVisible (floatStage.onClick != nullptr && ! compactStage);
}

void SpatialWorkspace::setEdit (te::Edit* next)
{
    if(next!=edit)workshopWindow.reset();
    if (edit != nullptr) setRoomCheck (*edit, false);
    edit = next;
    liveSeatGesture = false;
    editable = routable = false;
    selectedTrack = lastArrangementSelection = {};
    arrangementSelection.clear();
    selectedMic.clear();
    statusMessage.clear();
    lastRoomStamp.clear(); lastMicStamp.clear(); lastSpaceListStamp.clear(); lastImpulseDelay.clear();
    lastAcousticLayout = -1; roomGraphic.setImpulse ({});
    tracks.clear();
    trackListRows.clear();
    dragSession = next == nullptr ? String() : Uuid().toString();
    appliedSeating = -1;
    {
        const ScopedValueSetter<bool> refreshing (refreshingTrackList, true);
        trackList.updateContent();
    }
    roomDraftDirty = false;
    setDraft (readRoom (activeRoom()), activeRoom().isValid() ? nameOf (activeRoom()) : String ("Chamber Hall"));
    syncRooms();
    syncStage();
    syncMicrophones();
    syncMaps();
}

void SpatialWorkspace::setView (View next)
{
    view = next;
    statusMessage.clear();
    stagePage.setVisible (view == View::stage);
    roomPage.setVisible (view == View::rooms);
    micPage.setVisible (view == View::microphones);
    resized();
}

void SpatialWorkspace::setCompactStage (bool value)
{
    if (compactStage == value) return;
    compactStage = value;
    floatStage.setVisible (floatStage.onClick != nullptr && ! value);
    stageMap.setOverview (value);
    for (auto* item : { &stageToolbar, &stageRoster, &stageInspector }) item->setVisible (! value);
    stageSummary.setVisible (value);
    openStage.setVisible (value);
    resized();
}

ValueTree SpatialWorkspace::scene() const { return edit != nullptr ? edit->state.getChildWithName (sceneType) : ValueTree(); }

bool SpatialWorkspace::supported() const
{
    auto root = scene();
    return ! root.isValid() || (int) root.getProperty ("version", -1) == version || isPhysicalScene (root);
}

ValueTree SpatialWorkspace::ensureChild (ValueTree parent, const Identifier& type)
{
    return parent.isValid() ? parent.getOrCreateChildWithName (type, &edit->getUndoManager()) : ValueTree();
}

ValueTree SpatialWorkspace::requireScene()
{
    if (edit == nullptr || ! supported()) return {};
    auto root = scene();
    if (! root.isValid())
    {
        root = ValueTree (sceneType);
        root.setProperty ("version", version, nullptr);
        edit->state.addChild (root, -1, &edit->getUndoManager());
    }
    return root;
}

void SpatialWorkspace::begin (const char* action) { edit->getUndoManager().beginNewTransaction (action); }

void SpatialWorkspace::finish()
{
    edit->getUndoManager().beginNewTransaction();
    updateTracks (te::getAudioTracks (*edit));
    syncStage();
    syncRooms();
    syncMicrophones();
    syncMaps();
}

void SpatialWorkspace::setStatus (const String& status)
{
    statusMessage = status;
    syncStage();
    syncRooms();
    syncMicrophones();
}

te::AudioTrack* SpatialWorkspace::lookup (te::EditItemID id) const
{
    return edit != nullptr && id.isValid() ? te::findAudioTrackForID (*edit, id) : nullptr;
}

void SpatialWorkspace::refresh (const Array<te::AudioTrack*>& items, const Array<te::AudioTrack*>& selection,
                               bool canEdit, bool canRoute)
{
    editable = canEdit && edit != nullptr && supported();
    routable = editable && canRoute;
    arrangementSelection.clear();
    for (auto* track : selection)
        if (! isRoomReturn (*track)) arrangementSelection.addIfNotAlreadyThere (track->itemID);
    const auto next = arrangementSelection.isEmpty() ? te::EditItemID() : arrangementSelection.getFirst();
    if (next != lastArrangementSelection)
    {
        lastArrangementSelection = next;
        if (next.isValid()) selectedTrack = next;
    }
    updateTracks (items);
    if (view == View::stage) syncStage();
    if (view == View::rooms) syncRooms();
    if (view == View::microphones) syncMicrophones();
    if (view != View::rooms) syncMaps();
}

void SpatialWorkspace::updateTracks (const Array<te::AudioTrack*>& items)
{
    std::vector<TrackRow> next;
    const auto physical = isPhysicalScene (scene());
    const auto room = readRoom (activeRoom());
    std::array<int, sectionNames.size()> totals {}, counts {};
    for (auto* track : items)
        if (! isRoomReturn (*track))
        {
            auto v = track->state.getChildWithName (seatType);
            auto data = physical ? readPhysicalSeat (v, room, inferSection (*track)) : readSeat (v, inferSection (*track));
            ++totals[(size_t) data.section];
            auto* instrument = studio::findInstrument (*track);
            next.push_back ({ track->itemID, track->getName(), instrument != nullptr ? instrument->getName() : String(),
                              data, v.isValid(), hasRoomSend (*track) });
        }

    const auto style = (Seating) jlimit (0, 2, (int) scene().getProperty ("seating", 0));
    if (appliedSeating != (int) style)
    {
        appliedSeating = (int) style;
        seating.setSelectedId (appliedSeating + 1, dontSendNotification);
    }
    for (auto& row : next)
    {
        const auto group = (size_t) row.seat.section;
        const auto index = counts[group]++;
        if (! row.placed) row.seat.position = seat (style, row.seat.section, index, totals[group]);
    }
    const bool listChanged = next.size() != tracks.size()
        || ! std::equal (next.begin(), next.end(), tracks.begin(), [] (const auto& a, const auto& b)
        {
            return a.id == b.id && a.name == b.name && a.instrument == b.instrument && a.placed == b.placed
                && a.stageAudio == b.stageAudio && a.seat.section == b.seat.section;
        });
    tracks = std::move (next);
    if (listChanged)
    {
        trackListRows.clear();
        for (size_t group = 0; group < totals.size(); ++group)
            if (totals[group] > 0)
            {
                const auto section = static_cast<Section> (group);
                trackListRows.push_back ({ section, -1 });
                for (int i = 0; i < (int) tracks.size(); ++i)
                    if (tracks[(size_t) i].seat.section == section) trackListRows.push_back ({ section, i });
            }
        const ScopedValueSetter<bool> refreshing (refreshingTrackList, true);
        trackList.updateContent();
        trackList.repaint();
    }
    if (std::none_of (tracks.begin(), tracks.end(), [this] (const auto& row) { return row.id == selectedTrack; }))
        selectedTrack = tracks.empty() ? te::EditItemID() : tracks.front().id;
}

int SpatialWorkspace::getNumRows() { return (int) trackListRows.size(); }

String SpatialWorkspace::getNameForRow (int index)
{
    if (! isPositiveAndBelow (index, getNumRows())) return {};
    const auto group = trackListRows[(size_t) index];
    if (group.trackIndex < 0) return sectionNames[(size_t) group.section];
    const auto& row = tracks[(size_t) group.trackIndex];
    return row.name + (row.placed ? ", on stage" : ", unplaced");
}

void SpatialWorkspace::paintListBoxItem (int index, Graphics& g, int width, int height, bool selected)
{
    if (refreshingTrackList || ! isPositiveAndBelow (index, getNumRows())) return;
    const auto group = trackListRows[(size_t) index];
    auto area = Rectangle<int> (width, height).reduced (appearance.px (8), 0);
    if (group.trackIndex < 0)
    {
        g.setColour (colours::secondary);
        g.setFont (uiFont (11.0f, Font::bold));
        g.drawText (sectionNames[(size_t) group.section], area, Justification::centredLeft);
        return;
    }
    const auto& row = tracks[(size_t) group.trackIndex];
    if (selected) { g.setColour (colours::selected); g.fillRect (0, 0, width, height); }
    g.setColour (colours::text);
    g.setFont (uiFont (12.0f, Font::bold));
    g.drawFittedText (row.name, area.removeFromTop (height / 2 + appearance.px (2)), Justification::centredLeft, 1);
    g.setColour (colours::secondary);
    g.setFont (uiFont (10.0f));
    const auto status = ! row.placed ? "Unplaced" : row.stageAudio ? "Stage audio on" : "On stage";
    const auto instrument = row.instrument == row.name ? String() : row.instrument;
    g.drawFittedText (instrument.isEmpty() ? String (status) : instrument + "  |  " + status, area, Justification::centredLeft, 1);
}

void SpatialWorkspace::selectedRowsChanged (int index)
{
    if (refreshingTrackList || ! isPositiveAndBelow (index, getNumRows())) return;
    const auto row = trackListRows[(size_t) index];
    if (row.trackIndex >= 0) stageMap.onSelect (tracks[(size_t) row.trackIndex].id.toString());
    else syncStage();
}

void SpatialWorkspace::returnKeyPressed (int index)
{
    if (! isPositiveAndBelow (index, getNumRows()) || trackListRows[(size_t) index].trackIndex < 0) return;
    selectedRowsChanged (index);
    placeSelectedTrack();
}

var SpatialWorkspace::getDragSourceDescription (const SparseSet<int>& rows)
{
    if (rows.size() != 1 || ! isPositiveAndBelow (rows[0], getNumRows())) return {};
    const auto row = trackListRows[(size_t) rows[0]];
    if (row.trackIndex < 0 || ! editable) return {};
    return dragSession + "|" + tracks[(size_t) row.trackIndex].id.toString();
}

void SpatialWorkspace::syncStage()
{
    auto found = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& row) { return row.id == selectedTrack; });
    auto* track = lookup (selectedTrack);
    const bool hasTrack = found != tracks.end() && track != nullptr;
    const bool enabled = hasTrack && found->stageAudio;
    const bool canChangeSeat = editable && hasTrack && ! track->isFrozen (te::Track::anyFreeze);
    SparseSet<int> selectedRows;
    if (hasTrack)
        for (int i = 0; i < getNumRows(); ++i)
            if (trackListRows[(size_t) i].trackIndex == (int) (found - tracks.begin())) selectedRows.addRange ({ i, i + 1 });
    if (trackList.getSelectedRows() != selectedRows) trackList.setSelectedRows (selectedRows, dontSendNotification);
    for (Component* component : std::initializer_list<Component*> { &sections, &pan, &depth, &trim, &resetSeat })
        component->setEnabled (canChangeSeat);
    resetSeat.setEnabled (canChangeSeat && found->placed);
    placeSelected.setEnabled (canChangeSeat && ! found->placed);
    selectedName.setText (! hasTrack ? String ("Select a project track") : found->name
        + (found->instrument.isEmpty() || found->instrument == found->name ? String() : "  |  " + found->instrument), dontSendNotification);
    selectedName.setTooltip (selectedName.getText());
    seating.setEnabled (editable); arrangeScope.setEnabled (editable);
    arrange.setEnabled (editable && ! tracks.empty());
    toggleSend.setButtonText (enabled ? "Disable stage audio" : "Enable stage audio");
    toggleSend.setEnabled (routable && hasTrack);
    const bool physicalControls = canChangeSeat && isPhysicalScene (scene());
    sourceOptions.setEnabled (physicalControls);
    for (auto* control : { &directLevel, &sourceWidth, &sourceEarly }) control->setEnabled (physicalControls);
    stageOptions.setEnabled (editable);
    atlasButton.setEnabled (editable);
    distanceInfo.setText ("", dontSendNotification);
    if (hasTrack)
    {
        const auto seatValue = found->seat;
        sections.setSelectedId ((int) seatValue.section + 1, dontSendNotification);
        pan.set (seatValue.position.x); depth.set (seatValue.position.depth); trim.set (seatValue.sendTrim);
        const auto source = readSource (track->state.getChildWithName (seatType));
        directLevel.set (source.directDb); sourceWidth.set (source.width); sourceEarly.set (source.early);
        toggleSend.setTooltip (enabled ? "Remove the Stage processor and its shared room send."
            : "Place this track in the Stage audio graph with one source and one room send.");
        const auto point = stage::sourcePoint (readRoom (activeRoom()), seatValue.position,
                                               readSource (track->state.getChildWithName (seatType)).height);
        if (isPhysicalScene (scene()))
        {
            const auto root = scene();
            const auto room = readRoom (activeRoom());
            const Position listener { (float) root.getProperty ("listenerX", 0.f), (float) root.getProperty ("listenerDepth", .08f) };
            const float height = (float) root.getProperty ("listenerHeight", 1.4f);
            const auto metres = early::length (point, stage::receiverPoint (room, listener, height));
            const float loss = 20.f * std::log10 (stage::distanceGain (metres));
            const float makeup = stage::stageMakeupDb (room, listener, height, (float) root.getProperty ("stageMakeupDb", 0.f),
                (bool) root.getProperty ("stageCompensate", false));
            const auto detail = String (metres, 1) + " m | Distance " + String (loss, 1) + " dB | Makeup " + String (makeup, 1) + " dB";
            distanceInfo.setText (detail, dontSendNotification);
            distanceInfo.setTooltip (detail + " (listener geometry only; direction and other gains not included)");
            selectedName.setTooltip (selectedName.getText() + " | " + String (point.x, 1) + " m across, "
                + String (point.y, 1) + " m from front wall, " + String (point.z, 1) + " m high");
        }
    }
    const auto liveGain = enabled ? activeRoomSendDb (*track) : std::nullopt;
    const auto signal = liveGain ? "Stage audio on | Room send " + String (*liveGain, 1) + " dB"
        : enabled ? String ("Stage audio | Room send bypassed")
                  : hasTrack && ! found->placed ? String ("Unplaced | Drag this track onto the stage") : String ("Stage audio off");
    String ownership;
    if (enabled && track)
        for (auto* plugin : track->pluginList)
        {
            const auto type = plugin->getPluginType();
            if (type == "studioSpatialSourceV1" || type == "studioReverbV1" || type == "studioConvolutionV1")
            {
                ownership = " / Additional spatial or reverb insert is active";
                break;
            }
        }
    stageStatus.setText (edit == nullptr ? "Create or open a project to place instruments." : ! supported()
        ? "This project uses a newer spatial state version." : statusMessage.isNotEmpty() ? statusMessage : signal + ownership, dontSendNotification);
    stageStatus.setTooltip (stageStatus.getText());
    const auto placed = (int) std::count_if (tracks.begin(), tracks.end(), [] (const auto& row) { return row.placed; });
    stageSummary.setText (tracks.empty() ? String ("Stage | Open a project to place tracks")
        : String (placed) + " placed  |  " + String ((int) tracks.size() - placed) + " unplaced", dontSendNotification);
    syncRoomAudioControls();
}

void SpatialWorkspace::syncMaps()
{
    std::vector<SpatialMap::Marker> markers;
    markers.reserve (tracks.size() + (size_t) microphones().getNumChildren());
    for (const auto& row : tracks)
        if (row.placed || view == View::microphones)
            markers.push_back ({ row.id.toString(), row.name, row.seat.position, (int) row.seat.section, false, 0, Pattern::omni });
    const auto root = scene();
    const bool physical = isPhysicalScene (root);
    if (physical)
    {
        const Position point { (float) root.getProperty ("listenerX", 0.f), (float) root.getProperty ("listenerDepth", .08f) };
        markers.push_back ({ {}, "Listener", validPosition (point), 0, true, 0, Pattern::omni, true });
    }
    if (view == View::microphones || physical)
        for (auto mic : microphones())
        {
            const auto value = readMic (mic);
            markers.push_back ({ keyOf (mic), nameOf (mic), value.position, 0, true, value.azimuth, value.pattern });
        }
    const auto seatingLayout = (Seating) jlimit (0, 2, (int) scene().getProperty ("seating", 0));
    if (view == View::microphones) micMap.display (std::move (markers), selectedMic, true, seatingLayout, physical);
    else stageMap.display (std::move (markers), selectedTrack.toString(), false, seatingLayout, physical);
}

void SpatialWorkspace::setSeat (te::AudioTrack& track, Seat value)
{
    auto& undo = edit->getUndoManager();
    const auto properties = writeSeat (track.itemID.toString(), value);
    auto existing = track.state.getChildWithName (seatType);
    if (! existing.isValid()) track.state.addChild (properties, -1, &undo);
    else
        for (int i = 0; i < properties.getNumProperties(); ++i)
        {
            const auto key = properties.getPropertyName (i);
            existing.setProperty (key, properties.getProperty (key), &undo);
        }
    if (isPhysicalScene (scene()))
    {
        const auto room = readRoom (activeRoom());
        auto node = track.state.getChildWithName (seatType);
        if (! node.hasProperty ("xMetres") || readPhysicalSeat (node, room).position != validPosition (value.position))
            writeMetres (node, room, value.position, undo);
    }
    updateRoomSend (track, value.position, value.sendTrim);
}

void SpatialWorkspace::moveTrack (const String& key, Position point, bool group)
{
    if (! editable) return;
    const auto found = std::find_if (tracks.begin(), tracks.end(), [&] (const auto& row) { return row.id.toString() == key; });
    if (found == tracks.end()) return;
    auto* selected = lookup (found->id);
    if (selected == nullptr || selected->isFrozen (te::Track::anyFreeze)) return;
    point = validPosition (point);
    group = group && found->placed;
    auto delta = Position { point.x - found->seat.position.x, point.depth - found->seat.position.depth };
    if (group)
    {
        float left = -2, right = 2, front = -1, back = 1;
        for (const auto& row : tracks)
            if (row.placed && row.seat.section == found->seat.section)
            {
                const auto p = row.seat.position;
                left = jmax (left, -1.0f - p.x); right = jmin (right, 1.0f - p.x);
                front = jmax (front, -p.depth); back = jmin (back, 1.0f - p.depth);
            }
        delta = { jlimit (left, right, delta.x), jlimit (front, back, delta.depth) };
    }
    if (found->placed && delta.x == 0.0f && delta.depth == 0.0f) return;
    if (! liveSeatGesture) begin (! found->placed ? "Place stage track" : group ? "Move stage section" : "Move stage seat");
    for (const auto& row : tracks)
        if (row.id == found->id || (group && row.placed && row.seat.section == found->seat.section))
            if (auto* track = lookup (row.id); track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
            {
                auto value = row.seat;
                value.position = validPosition ({ value.position.x + delta.x, value.position.depth + delta.depth });
                setSeat (*track, value);
            }
    statusMessage.clear();
    if (liveSeatGesture)
    {
        updateTracks (te::getAudioTracks (*edit));
        syncMaps();
    }
    else finish();
}

void SpatialWorkspace::placeSelectedTrack()
{
    const auto found = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& row) { return row.id == selectedTrack; });
    if (found != tracks.end() && ! found->placed) moveTrack (found->id.toString(), found->seat.position, false);
}

void SpatialWorkspace::editSeat (SeatField field)
{
    auto* track = lookup (selectedTrack);
    const auto found = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& row) { return row.id == selectedTrack; });
    if (! editable || track == nullptr || track->isFrozen (te::Track::anyFreeze) || found == tracks.end()) return;
    auto value = found->seat;
    switch (field)
    {
        case SeatField::family: value.section = (Section) jlimit (0, (int) sectionNames.size() - 1, sections.getSelectedId() - 1); break;
        case SeatField::pan: value.position.x = pan.get(); break;
        case SeatField::depth: value.position.depth = depth.get(); break;
        case SeatField::trim: value.sendTrim = trim.get(); break;
    }
    begin ("Edit stage seat");
    setSeat (*track, value);
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::arrangeTracks()
{
    if (! editable || tracks.empty()) return;
    auto selected = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& row) { return row.id == selectedTrack; });
    const int scope = arrangeScope.getSelectedId();
    const auto included = [&] (const TrackRow& row)
    {
        return scope == 1 || (scope == 2 && arrangementSelection.contains (row.id))
            || (scope == 3 && selected != tracks.end() && row.seat.section == selected->seat.section);
    };
    std::array<int, sectionNames.size()> totals {}, counts {};
    for (const auto& row : tracks)
        if (included (row)) ++totals[(size_t) row.seat.section];
    if (std::all_of (totals.begin(), totals.end(), [] (int count) { return count == 0; }))
    {
        setStatus ("Select tracks in the arrangement before applying this scope.");
        return;
    }
    const auto style = (Seating) jlimit (0, 2, seating.getSelectedId() - 1);
    begin ("Auto arrange stage");
    requireScene().setProperty ("seating", (int) style, &edit->getUndoManager());
    for (const auto& row : tracks)
        if (included (row))
            if (auto* track = lookup (row.id); track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
            {
                auto value = row.seat;
                const auto index = (size_t) value.section;
                value.position = seat (style, value.section, counts[index]++, totals[index]);
                setSeat (*track, value);
            }
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::toggleTrackAudio()
{
    auto* track = lookup (selectedTrack);
    const auto row = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& item) { return item.id == selectedTrack; });
    if (! routable || track == nullptr || row == tracks.end()) return;
    begin ("Change stage routing");
    const bool enabling = ! hasRoomSend (*track);
    const bool newScene = enabling && ! usesPhysicalStage (*edit) && ! hasLegacyStageSources (*edit);
    if (newScene)
    {
        if (const auto result = adoptPhysicalStage (*edit); result.failed())
        {
            statusMessage = result.getErrorMessage();
            finish();
            return;
        }
    }
    const auto result = setRoomSend (*track, enabling, row->seat.position, row->seat.sendTrim, readRoom (activeRoom()));
    statusMessage = result.getErrorMessage();
    if (result.failed() && newScene) edit->getUndoManager().undoCurrentTransactionOnly();
    if (result.wasOk() && enabling && ! row->placed) setSeat (*track, row->seat);
    finish();
}

namespace
{
class StagePanel final : public Component
{
public:
    template <typename Item, typename... Args>
    Item& make (Args&&... args)
    {
        auto item = std::make_unique<Item> (std::forward<Args> (args)...);
        auto& ref = *item;
        addAndMakeVisible (ref);
        items.push_back (std::move (item));
        return ref;
    }

    void open (TextButton& anchor, int width = 330)
    {
        const auto w = jmin (appearance.span (width), 490);
        int height = appearance.px (14);
        for (const auto& item : items) height += rowHeight (*item, w);
        setSize (w, height);
        CallOutBox::launchAsynchronously (std::unique_ptr<StagePanel> (this), anchor.getScreenBounds(), nullptr);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (appearance.px (7));
        for (const auto& item : items) item->setBounds (area.removeFromTop (rowHeight (*item, getWidth())));
    }

    void dismiss()
    {
        if (auto* callout = findParentComponentOfClass<CallOutBox>()) callout->dismiss();
    }

private:
    std::vector<std::unique_ptr<Component>> items;

    static int rowHeight (Component& item, int width)
    {
        if (auto* controls = dynamic_cast<ReverbControls*> (&item))
            return controls->preferredHeight (width - 2 * appearance.px (7));
        if (dynamic_cast<SpatialField*> (&item) != nullptr) return fieldHeight();
        if (dynamic_cast<AcousticSpaceBrowser*> (&item) != nullptr) return AcousticSpaceBrowser::height();
        return appearance.control (29);
    }
};
}

void SpatialWorkspace::showStageOptions()
{
    if (! editable) return;
    auto* panel = new StagePanel;
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    const auto sceneState = scene();
    if (! isPhysicalScene (sceneState))
    {
        auto& adopt = panel->make<TextButton> ("Adopt physical Stage");
        adopt.setEnabled (routable);
        adopt.setTooltip ("Convert the legacy Stage routes and room in one undoable transaction.");
        adopt.onClick = [safe, project, panel]
        {
            if (safe == nullptr || safe->edit != project || ! safe->routable) return;
            safe->begin ("Adopt physical Stage");
            const auto result = adoptPhysicalStage (*project);
            safe->statusMessage = result.failed() ? result.getErrorMessage() : "Physical Stage active. Undo restores legacy routing.";
            safe->finish();
            panel->dismiss();
        };
    }
    else
    {
        auto& bypass = panel->make<TextButton> ((bool) sceneState.getProperty ("stageBypass", false) ? "Enable Stage" : "Bypass Stage");
        bypass.onClick = [safe, project, panel]
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            auto root = safe->scene();
            safe->begin ("Toggle Stage bypass");
            root.setProperty ("stageBypass", ! (bool) root.getProperty ("stageBypass", false), &project->getUndoManager());
            safe->finish();
            panel->dismiss();
        };
        const auto listener = [&] (const char* label, const char* key, float fallback, double low, double high, double step)
        {
            auto& field = panel->make<SpatialField> (label, low, high, step);
            field.set ((float) sceneState.getProperty (key, fallback));
            field.onChange = [safe, project, &field, key]
            {
                if (safe == nullptr || safe->edit != project || ! safe->editable) return;
                auto root = safe->scene();
                safe->begin ("Move the Stage listener");
                root.setProperty (key, field.get(), &project->getUndoManager());
                safe->finish();
            };
        };
        listener ("Listener left / right", "listenerX", 0, -1, 1, .01);
        listener ("Listener front / rear", "listenerDepth", .08f, 0, 1, .01);
        listener ("Listener height (m)", "listenerHeight", 1.4f, .25, 20, .05);
        auto& trim = panel->make<SpatialField> ("Stage output trim", -12, 12, .5, " dB");
        trim.set ((float) sceneState.getProperty ("stageMakeupDb", 0.f));
        trim.setTooltip ("Applies to all managed Stage sources and shared wet output; watch Master headroom.");
        trim.onChange = [safe, project, &trim]
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            safe->begin ("Adjust Stage output trim");
            safe->scene().setProperty ("stageMakeupDb", trim.get(), &project->getUndoManager());
            safe->finish();
        };
        auto& compensate = panel->make<ToggleButton> ("Compensate listening distance");
        compensate.setToggleState ((bool) sceneState.getProperty ("stageCompensate", false), dontSendNotification);
        compensate.setTooltip ("Optional scene-wide front-center distance makeup, capped at +12 dB; combined trim capped at +18 dB.");
        compensate.onClick = [safe, project, &compensate]
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            safe->begin ("Toggle Stage distance compensation");
            safe->scene().setProperty ("stageCompensate", compensate.getToggleState(), &project->getUndoManager());
            safe->finish();
        };
    }
    panel->open (stageOptions);
}

void SpatialWorkspace::editSourceField (float stage::Source::*member, float value)
{
    auto* target = lookup (selectedTrack);
    if (! editable || target == nullptr || target->isFrozen (te::Track::anyFreeze) || ! isPhysicalScene (scene())) return;
    const auto row = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& t) { return t.id == selectedTrack; });
    if (row == tracks.end()) return;
    auto state = target->state.getChildWithName (seatType);
    if (readSource (state).*member == value) return;
    begin ("Edit physical Stage source");
    if (! state.isValid())
    {
        setSeat (*target, row->seat);
        state = target->state.getChildWithName (seatType);
    }
    auto source = readSource (state);
    source.*member = value;
    writeSource (state, source, edit->getUndoManager());
    finish();
}

void SpatialWorkspace::showSourceOptions()
{
    auto* track = lookup (selectedTrack);
    if (! editable || track == nullptr || ! isPhysicalScene (scene())) return;
    auto* panel = new StagePanel;
    const auto id = track->itemID;
    const auto settings = readSource (track->state.getChildWithName (seatType));
    auto* project = edit;
    const SafePointer<SpatialWorkspace> safe (this);
    const auto change = [safe, project, id] (auto update)
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        auto* target = safe->lookup (id);
        if (target == nullptr || target->isFrozen (te::Track::anyFreeze)) return;
        safe->begin ("Edit physical Stage source");
        auto state = target->state.getChildWithName (seatType);
        if (! state.isValid())
        {
            const auto row = std::find_if (safe->tracks.begin(), safe->tracks.end(), [id] (const auto& t) { return t.id == id; });
            if (row == safe->tracks.end()) return;
            safe->setSeat (*target, row->seat);
            state = target->state.getChildWithName (seatType);
        }
        auto source = readSource (state);
        update (source);
        writeSource (state, source, project->getUndoManager());
        safe->finish();
    };
    auto& family = panel->make<ComboBox>();
    populate (family, stage::familyNames, (int) settings.family + 1);
    family.setTitle ("Radiation family");
    family.onChange = [change, &family] { change ([&] (auto& source)
        { source.family = (stage::Family) (family.getSelectedId() - 1); }); };
    const auto field = [&] (const char* label, float stage::Source::*member, double low, double high,
                            double step, const char* suffix)
    {
        auto& control = panel->make<SpatialField> (label, low, high, step, suffix);
        control.set (settings.*member);
        control.onChange = [change, member, &control] { change ([&] (auto& source) { source.*member = control.get(); }); };
    };
    field ("Height", &stage::Source::height, .25, 20, .05, " m");
    field ("Orientation", &stage::Source::orientation, -180, 180, 1, " deg");
    field ("Stereo width", &stage::Source::width, 0, 2, .01, " x");
    field ("Direct level", &stage::Source::directDb, -24, 6, .5, " dB");
    field ("Directivity strength", &stage::Source::direction, 0, 1, .01, " x");
    field ("Reflections", &stage::Source::early, 0, 1, .01, " x");
    auto& reset = panel->make<TextButton> ("Reset source");
    reset.onClick = [change, panel] { change ([] (auto& source) { source = {}; }); panel->dismiss(); };
    panel->open (sourceOptions);
}

void SpatialWorkspace::chooseAcousticMode (int mode)
{
    if (! editable || edit == nullptr || ! isPhysicalScene (scene())) return;
    convolution::Selection selection;
    const bool hasIR = convolution::decode (scene()[convolution::selectionProperty].toString(), selection)
        || convolution::decode (scene()[convolution::lastSelectionProperty].toString(), selection);
    if (mode != 0 && ! hasIR) { showAcousticSpaces (mode == 2); return; }
    if (mode != 0) selection.hybrid = mode == 2;
    const auto status = setStageConvolution (*edit, mode == 0 ? String() : convolution::encode (selection));
    if (status.wasOk()) roomGraphic.setImpulse ({});
    setStatus (status.failed() ? status.getErrorMessage() : String());
    finish();
}

void SpatialWorkspace::showSpaceSelector()
{
    if(!editable||!edit||!isPhysicalScene(scene()))return;
    PopupMenu menu, modeled, recorded, hybridMenu;
    const SafePointer<SpatialWorkspace> safe(this);
    auto* project=edit;
    const auto applyModeled=[safe,project](Room room,String name){
        if(!safe||safe->edit!=project||!safe->editable)return;
        if(convolution::selected(safe->scene())){
            const auto status=setStageConvolution(*project,{});
            if(status.failed()){safe->setStatus(status.getErrorMessage());return;}
        }
        safe->apply(room,name);
    };
    for(const auto& p:factoryRooms)
        modeled.addItem(p.name,[applyModeled,p]{applyModeled(p.room,p.name);});
    for(const auto& item:library()){
        const auto room=readRoom(item);const auto name=nameOf(item);
        modeled.addItem(name+" (user)",[applyModeled,room,name]{applyModeled(room,name);});
    }
    convolution::lib::Registry registry;
    const auto status=convolution::lib::readRegistry(convolution::registryLocation(),registry);
    convolution::Selection active;
    convolution::decode(scene()[convolution::selectionProperty].toString(),active);
    if(status.wasOk()){
        for(const auto& item:convolution::lib::browse(registry,{},{},{},false)){
            const bool isHybrid=acoustic::preferredMode(item.preset)==acoustic::Mode::hybrid;
            auto action=[safe,project,item,isHybrid,active]{
                if(!safe||safe->edit!=project||!safe->editable)return;
                convolution::Selection selection{item.ref,item.preset};
                selection.hybrid=isHybrid;selection.splitMs=active.splitMs;
                const auto result=setStageConvolution(*project,convolution::encode(selection));
                safe->setStatus(result.getErrorMessage());safe->finish();
            };
            auto& target=isHybrid?hybridMenu:recorded;
            target.addItem(item.preset.name,true,item.ref.libraryId==active.ref.libraryId&&item.ref.presetId==active.ref.presetId,action);
        }
    }
    menu.addSubMenu("Algorithmic spaces",modeled);
    menu.addSubMenu("Convolution spaces",recorded,recorded.getNumItems()>0);
    menu.addSubMenu("Hybrid spaces",hybridMenu,hybridMenu.getNumItems()>0);
    if(status.failed())menu.addItem(1,"Recorded library unavailable",false);
    menu.addSeparator();
    menu.addItem("Browse spaces / Library / IR Workshop...",[safe,project]{if(safe&&safe->edit==project)safe->showAcousticSpaces();});
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&acousticSpaces));
}

void SpatialWorkspace::showAcousticSpaces (std::optional<bool> hybridOverride)
{
    const bool useHybrid=hybridOverride.value_or(convolution::hybridMode(scene()));
    if (! editable || edit == nullptr || ! isPhysicalScene (scene())) return;
    auto* panel = new StagePanel;
    auto& browser = panel->make<AcousticSpaceBrowser>();
    auto* split = useHybrid && roomView != RoomView::composer
        ? &panel->make<SpatialField> ("Hybrid handoff", 40, 180, 1, " ms") : nullptr;
    if (split) split->set (hybrid::defaultSplitMs);
    auto& use = panel->make<TextButton> ("Use selected space");
    use.setEnabled (false);
    convolution::Selection active;
    if (convolution::decode (scene()[convolution::selectionProperty].toString(), active))
    {
        browser.setActive (active.ref);
        if (split) split->set (active.splitMs);
        use.setEnabled (browser.selected() != nullptr && active.hybrid != useHybrid);
    }
    std::vector<convolution::lib::LocatedPreset> modeled;
    const auto addSpace=[&](String name, String category, String description, bool custom)
    {
        convolution::lib::Preset preset;
        preset.name=name;
        preset.category=category;
        preset.description=description;
        preset.collection=custom ? convolution::lib::Collection::user : convolution::lib::Collection::factory;
        modeled.push_back({{acoustic::modeledLibrary,(custom ? "user:" : "factory:")+name},{},std::move(preset)});
    };
    for(const auto& preset : factoryRooms) addSpace(preset.name,preset.category,preset.description,false);
    for(const auto& preset : library()) addSpace(nameOf(preset),"User","Saved Stage geometry",true);
    browser.setModeled(std::move(modeled));
    if (active.ref.presetId.isEmpty())
    {
        const auto current = activeRoom().isValid() ? nameOf(activeRoom()) : String("Chamber Hall");
        const bool factory = std::any_of(factoryRooms.begin(),factoryRooms.end(),[&](const auto& p){return current==p.name;});
        browser.setActive({acoustic::modeledLibrary,(factory ? "factory:" : "user:")+current});
    }
    use.setEnabled (browser.selected() != nullptr);
    auto& options = panel->make<TextButton> ("Library options");
    browser.onChoose = [&use] (const auto&) { use.setEnabled (true); };
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    use.onClick = [safe, project, panel, &browser, split, active, hybridOverride]
    {
        if (!safe || safe->edit != project || !safe->editable) return;
        const auto* item = browser.selected();
        if (item == nullptr) return;
        if (item->ref.libraryId == acoustic::modeledLibrary)
        {
            std::optional<Room> modeledRoom;
            if (item->ref.presetId.startsWith("factory:"))
            {
                for (const auto& p : factoryRooms) if (item->preset.name==p.name) {modeledRoom=p.room; break;}
            }
            else
            {
                const auto preset=namedChild(safe->library(),item->preset.name);
                if (preset.isValid()) modeledRoom=readRoom(preset);
            }
            if (!modeledRoom) return;
            if (convolution::selected(safe->scene()))
            {
                const auto result=setStageConvolution(*project,{});
                if (result.failed()) {safe->setStatus(result.getErrorMessage()); return;}
            }
            safe->apply(*modeledRoom,item->preset.name);
            panel->dismiss();
            return;
        }
        convolution::Selection selection {item->ref, item->preset};
        selection.hybrid = hybridOverride.value_or(acoustic::preferredMode(item->preset)==acoustic::Mode::hybrid);
        selection.splitMs = split ? split->get() : active.splitMs;
        const auto result = setStageConvolution (*project, convolution::encode (selection));
        safe->setStatus (result.getErrorMessage());
        safe->finish();
        if (result.wasOk()) panel->dismiss();
    };
    options.onClick = [safe, project, panel, useHybrid]
    {
        if (!safe || safe->edit != project) return;
        panel->dismiss();
        safe->showAcousticLibraryOptions (useHybrid);
    };
    panel->open (acousticSpaces.isShowing() ? acousticSpaces : useHybrid ? hybridMode : convolutionMode, 460);
}

void SpatialWorkspace::showAcousticLibraryOptions (bool useHybrid)
{
    if (!editable || edit == nullptr || !isPhysicalScene (scene())) return;
    namespace lib = acoustics::library;
    auto* panel = new StagePanel;
    auto& details = panel->make<Label>();
    details.setText ("Stage acoustic libraries", dontSendNotification);
    auto& browse = panel->make<TextButton> ("Browse recorded spaces");
    auto& factoryPack = panel->make<TextButton> ("Install / repair 16 Studio Original Spaces");
    auto& demo = panel->make<TextButton> ("Create synthetic true-stereo demo");
    auto& import = panel->make<TextButton> ("Import wet-only WAV");
    auto& workshop = panel->make<TextButton> ("Open Impulse Response Workshop");
    auto& measuredImport = panel->make<TextButton> ("Prepare measured acoustic WAV");
    auto& measuredSources = panel->make<TextButton> ("Measured sources / Detmold dataset");
    auto& registerFolder = panel->make<TextButton> ("Register / relocate library folder");
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    browse.onClick = [safe, project, panel, useHybrid]
    {
        if (safe == nullptr || safe->edit != project) return;
        panel->dismiss();
        safe->showAcousticSpaces (useHybrid);
    };
    factoryPack.onClick = [safe, project, &details]
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        if (project->getTransport().isPlaying() || project->getTransport().isRecording())
        { details.setText ("Stop transport before installing factory spaces.", dontSendNotification); return; }
        acoustics::factory::InstallReport report;
        const auto r = acoustics::factory::install (acoustics::factory::root(), lib::defaultRegistry(), report);
        const auto status = r.failed() ? r.getErrorMessage() : String (report.added) + " added, "
            + String (report.retained) + " retained, " + String (report.repaired) + " repaired";
        details.setText (status, dontSendNotification);
        safe->setStatus (status);
    };
    demo.onClick = [safe, project]
    {
        if (safe == nullptr || safe->edit != project) return;
        if (project->getTransport().isPlaying() || project->getTransport().isRecording())
        {safe->setStatus ("Stop transport before preparing a room.");return;}
        lib::Catalog c;String id;
        auto r = convolution::ensureDefault (c);
        if (r.wasOk()) r = convolution::makeDemo (lib::defaultRoot(), c, id);
        safe->setStatus (r.failed() ? r.getErrorMessage() : String ("Synthetic demo created; select it from Acoustic Spaces."));
    };
    // File operations occur on the settings thread, never in the render callback.
    // The chooser and modal dialog have independent safe workspace lifetime guards.
    import.onClick = [safe, project, panel]
    {
        if (safe == nullptr || safe->edit != project) return;
        if (project->getTransport().isPlaying() || project->getTransport().isRecording())
        {safe->setStatus ("Stop transport before importing a room.");return;}
        panel->dismiss();
        auto chooser = std::make_shared<FileChooser> ("Choose a wet-only standard WAV impulse", File(), "*.wav");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [safe, project, chooser] (const FileChooser& fc)
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            const auto file = fc.getResult();if (! file.existsAsFile()) return;
            acoustics::Impulse ir;
            if (auto r = acoustics::readWave (file, ir); r.failed()) {safe->setStatus (r.getErrorMessage());return;}
            const int channels = ir.samples.getNumChannels();
            auto* dialog = new AlertWindow ("Import Acoustic Space",
                "Use a wet-only IR without a direct impulse. Confirm the mapping from its documentation.", MessageBoxIconType::NoIcon);
            dialog->addTextEditor ("name", file.getFileNameWithoutExtension(), "Name");
            dialog->addComboBox ("category", lib::categories(), "Category");
            dialog->getComboBoxComponent ("category")->setSelectedId (lib::categories().size(), dontSendNotification);
            if (channels == 2) dialog->addComboBox ("layout", {"Stereo independent channels","Mono to stereo"}, "Layout");
            if (channels == 4)
                for (const auto* path : {"LL","LR","RL","RR"})
                    dialog->addComboBox (path, {"Choose source channel","Channel 1","Channel 2","Channel 3","Channel 4"}, path);
            dialog->addButton ("Import wet-only IR", 1);
            dialog->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            dialog->enterModalState (true, ModalCallbackFunction::create ([safe, project, dialog, file, channels] (int result)
            {
                if (result != 1 || safe == nullptr || safe->edit != project || ! safe->editable) return;
                if (project->getTransport().isPlaying() || project->getTransport().isRecording())
                {safe->setStatus ("Stop transport before importing a room.");return;}
                lib::Preset p;p.name = dialog->getTextEditorContents ("name").trim();
                p.category = dialog->getComboBoxComponent ("category")->getText();
                if (channels == 1) p.room.layout = acoustics::Layout::dualMono;
                else if (channels == 2) p.room.layout = dialog->getComboBoxComponent ("layout")->getSelectedId() == 2
                    ? acoustics::Layout::monoToStereo : acoustics::Layout::stereo;
                else
                {
                    p.room.layout = acoustics::Layout::trueStereo;
                    const std::array<const char*,4> paths {"LL","LR","RL","RR"};
                    for (int i = 0; i < 4; ++i) p.room.mapping[size_t (i)] =
                        dialog->getComboBoxComponent (paths[size_t (i)])->getSelectedId() - 2;
                }
                lib::Catalog c;String id;
                auto r = convolution::ensureDefault (c);
                if (r.wasOk()) r = lib::importWave (lib::defaultRoot(), file, p, c, id);
                safe->setStatus (r.failed() ? r.getErrorMessage() : String ("Imported; reopen Acoustic Spaces to select the room."));
            }), true);
        });
    };
    workshop.onClick = [safe, project, panel]
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        panel->dismiss();
        safe->workshopWindow = std::make_unique<WorkshopWindow> ([safe,project]() -> te::Edit*
        { return safe != nullptr && safe->edit == project && safe->editable ? project : nullptr; });
    };
    measuredSources.onClick = [] { URL ("https://zenodo.org/records/4116247").launchInDefaultBrowser(); };
    measuredImport.onClick = [safe, project, panel]
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        if (project->getTransport().isPlaying() || project->getTransport().isRecording())
        {safe->setStatus ("Stop transport before preparing measured audio.");return;}
        panel->dismiss();
        auto chooser = std::make_shared<FileChooser> ("Choose original measured standard WAV", File(), "*.wav");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [safe, project, chooser] (const FileChooser& fc)
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            const auto file=fc.getResult();if (! file.existsAsFile()) return;
            acoustics::Impulse ir;
            if (auto r=acoustics::readWave(file,ir);r.failed()) {safe->setStatus(r.getErrorMessage());return;}
            const auto analysis=acoustics::measured::analyse(ir);
            const int channels=ir.samples.getNumChannels();
            auto* dialog=new AlertWindow ("Prepare Measured Space",
                String (channels)+" channels | "+String(analysis.seconds,3)+" s | strongest sample at "
                +String(analysis.strongestMs,2)+" ms (not a verified direct arrival). Use measurement documentation. "
                "One shared origin and direct-removal end for all paths. Do not import B-format as true stereo.",
                MessageBoxIconType::NoIcon);
            dialog->addTextEditor("name",file.getFileNameWithoutExtension(),"Space / position");
            dialog->addTextEditor("author",{},"Measurement authors");
            dialog->addTextEditor("url",{},"HTTPS source documentation");
            dialog->addTextEditor("capture",{},"Capture / receiver / source ID");
            dialog->addComboBox("category",lib::categories(),"Category");
            dialog->getComboBoxComponent("category")->setSelectedId(1,dontSendNotification);
            dialog->addComboBox("rights",{"Unverified - do not import","CC BY 4.0","CC0 1.0"},"Verified reuse license");
            dialog->addComboBox("kind",{"Select source preparation","Raw - remove direct sound","Already wet-only"},"Source type");
            dialog->addTextEditor("origin","0","Common time origin (ms)");
            dialog->addTextEditor("end","0","Direct sound end (ms)");
            if(channels==2)dialog->addComboBox("layout",{"Select documented layout","Single source / stereo receiver","Independent stereo paths"},"Channel layout");
            if(channels==4)
                for(const auto* path:{"LL","LR","RL","RR"})
                    dialog->addComboBox(path,{"Choose documented matrix channel","Channel 1","Channel 2","Channel 3","Channel 4"},path);
            dialog->addButton("Confirm rights and prepare",1);
            dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
            dialog->enterModalState(true,ModalCallbackFunction::create([safe,project,dialog,file,channels](int result)
            {
                if(result!=1||safe==nullptr||safe->edit!=project||!safe->editable)return;
                if(project->getTransport().isPlaying()||project->getTransport().isRecording())
                {safe->setStatus("Stop transport before preparing measured audio.");return;}
                namespace measured=acoustics::measured;
                measured::Credit credit;
                credit.name=dialog->getTextEditorContents("name").trim();
                credit.author=dialog->getTextEditorContents("author").trim();
                credit.url=dialog->getTextEditorContents("url").trim();
                credit.measurement=dialog->getTextEditorContents("capture").trim();
                credit.category=dialog->getComboBoxComponent("category")->getText();
                credit.license=dialog->getComboBoxComponent("rights")->getText();
                credit.verified=dialog->getComboBoxComponent("rights")->getSelectedId()>1;
                const int kind=dialog->getComboBoxComponent("kind")->getSelectedId();
                measured::Preparation preparation;
                const auto origin=dialog->getTextEditorContents("origin").trim(),end=dialog->getTextEditorContents("end").trim();
                if(kind<2||origin.isEmpty()||end.isEmpty()||!origin.containsOnly("0123456789.")||!end.containsOnly("0123456789.")
                   ||origin.indexOf(".")!=origin.lastIndexOf(".")||end.indexOf(".")!=end.lastIndexOf("."))
                {safe->setStatus("Choose source type and valid millisecond values.");return;}
                preparation.alreadyWet=kind==3;
                preparation.originMs=origin.getDoubleValue();preparation.directEndMs=end.getDoubleValue();
                if(channels==1)preparation.layout=acoustics::Layout::dualMono;
                else if(channels==2)
                {
                    const auto layout=dialog->getComboBoxComponent("layout")->getSelectedId();
                    if(layout<2){safe->setStatus("Choose the documented stereo layout.");return;}
                    preparation.layout=layout==2?acoustics::Layout::monoToStereo:acoustics::Layout::stereo;
                }
                else
                {
                    preparation.layout=acoustics::Layout::trueStereo;
                    const std::array<const char*,4> paths{"LL","LR","RL","RR"};
                    for(int i=0;i<4;++i)preparation.mapping[size_t(i)]=dialog->getComboBoxComponent(paths[size_t(i)])->getSelectedId()-2;
                }
                lib::Catalog catalog;String id;
                const auto r=measured::import(measured::root(),lib::defaultRegistry(),file,credit,preparation,catalog,id);
                safe->setStatus(r.failed()?r.getErrorMessage():String("Measured space prepared; original archived. Reopen Acoustic Spaces."));
            }),true);
        });
    };
    registerFolder.onClick = [safe, project, panel]
    {
        if (safe == nullptr || safe->edit != project) return;
        panel->dismiss();
        auto chooser = std::make_shared<FileChooser> ("Register or relocate an acoustic library", File());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
            [safe, project, chooser] (const FileChooser& fc)
        {
            if (safe == nullptr || safe->edit != project || ! safe->editable) return;
            const auto root = fc.getResult();if (! root.isDirectory()) return;
            lib::Registry roots;auto r = lib::registerRoot (lib::defaultRegistry(), root, roots, true);
            safe->setStatus (r.failed() ? r.getErrorMessage() : String ("Library registered; reopen Acoustic Spaces."));
        });
    };
    panel->open (libraryOptions.isShowing() ? libraryOptions : acousticSpaces, 460);
}

void SpatialWorkspace::showRoomOptions()
{
    if (! editable || ! isPhysicalScene (scene())) return;
    auto* panel = new StagePanel;
    auto& controls = panel->make<ReverbControls> (false, true);
    controls.setRoom (readDraft());
    auto& applySettings = panel->make<TextButton> ("Apply reverb settings");
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    applySettings.onClick = [safe, project, panel, &controls]
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        auto room = safe->readDraft();
        room.shape = controls.readRoom().shape;
        safe->apply (room, safe->roomName.getText().trim());
        panel->dismiss();
    };
    panel->open (roomOptions, 460);
}

void SpatialWorkspace::showAtlas()
{
    if (! editable) return;
    using studio::seating::atlas::Catalog;
    using studio::seating::atlas::Layout;
    static const auto catalog = []
    {
        Catalog result;
        result.load (String::fromUTF8 (StudioStageData::Studio_Atlas_Master_IXL_json,
                                      StudioStageData::Studio_Atlas_Master_IXL_jsonSize));
        return result;
    }();
    auto* panel = new StagePanel;
    auto& search = panel->make<TextEditor>();
    auto& layouts = panel->make<ComboBox>();
    auto& roles = panel->make<ComboBox>();
    auto& target = panel->make<Label>();
    auto& place = panel->make<TextButton> ("Place track at selected role");
    auto& sourcePlace = panel->make<TextButton> ("Use source instrument position");
    sourcePlace.setTooltip("Use imported pan/depth as a suggested native seat. Room and microphones are unchanged; Stage audio remains in its existing state.");
    auto& save = panel->make<TextButton> ("Save a copy of this layout");
    auto& recall = panel->make<TextButton> ("Load a saved layout");
    auto& clear = panel->make<TextButton> ("Clear selected track placement");
    auto& zoom = panel->make<TextButton> (stageMap.isZoomed() ? "Fit Stage" : "Zoom Stage");
    auto matches = std::make_shared<std::vector<const Layout*>>();
    search.setTextToShowWhenEmpty ("Search Atlas seating layouts", colours::secondary);
    layouts.setTitle ("Seating chart");
    roles.setTitle ("Orchestral role");
    const auto& rows = tracks;
    const auto id = selectedTrack;
    const auto row = std::find_if (rows.begin(), rows.end(), [id] (const auto& item) { return item.id == id; });
    target.setText (row == rows.end() ? "Select a project track from the roster first."
                                     : "Assign to " + row->name, dontSendNotification);
    zoom.onClick = [safe = SafePointer<SpatialWorkspace> (this), panel]
    {
        if (safe == nullptr) return;
        safe->stageMap.setZoomed (! safe->stageMap.isZoomed());
        panel->dismiss();
    };
    layouts.onChange = [matches, &layouts, &roles, &place, id]
    {
        roles.clear (dontSendNotification);
        const auto index = layouts.getSelectedId() - 1;
        if (! isPositiveAndBelow (index, (int) matches->size())) return;
        const auto* layout = (*matches)[(size_t) index];
        roles.setTextWhenNothingSelected (layout->singleStage() ? "Choose an orchestral role" : "Reference chart");
        if (layout->singleStage())
        {
            const auto options = Catalog::reviewRoles (*layout);
            for (size_t i = 0; i < options.size(); ++i)
                if (const auto found = catalog.instruments().find (options[i].instrumentId); found != catalog.instruments().end())
                    roles.addItem (found->second.name + (options[i].zone.isNotEmpty() ? " / " + options[i].zone : String()), (int) i + 1);
        }
        place.setEnabled (id.isValid() && roles.getSelectedId() > 0);
    };
    roles.onChange = [&roles, &place, id] { place.setEnabled (id.isValid() && roles.getSelectedId() > 0); };
    search.onTextChange = [matches, &search, &layouts]
    {
        matches->clear();
        layouts.clear (dontSendNotification);
        const auto query = search.getText().trim();
        for (const auto& layout : catalog.layouts())
            if (layout.title.containsIgnoreCase (query) || layout.plate.containsIgnoreCase (query))
            {
                matches->push_back (&layout);
                layouts.addItem (layout.plate + "  " + layout.title + (layout.singleStage() ? "" : " (reference)"), (int) matches->size());
            }
        layouts.setTextWhenNothingSelected (matches->empty() ? "No matching charts" : "Choose an Atlas chart");
        layouts.onChange();
    };
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    auto* sourceTrack=lookup(id);
    sourcePlace.setEnabled(sourceTrack&&!sourceTrack->isFrozen(te::Track::anyFreeze)&&sourceStagePosition(*sourceTrack).has_value());
    sourcePlace.onClick=[safe,project,panel,id]{
        if(safe==nullptr||safe->edit!=project||!safe->editable)return;
        auto* track=safe->lookup(id);
        if(!track||track->isFrozen(te::Track::anyFreeze))return;
        const auto hint=sourceStagePosition(*track);if(!hint)return;
        auto seat=readSeat(track->state.getChildWithName(seatType),inferSection(*track));
        seat.position=validPosition({(*hint)[0],(*hint)[1]});
        safe->begin("Apply source instrument Stage position");
        safe->setSeat(*track,seat);
        safe->finish();panel->dismiss();
    };
    place.onClick = [safe, project, panel, matches, &layouts, &roles, id]
    {
        if (safe == nullptr || safe->edit != project || ! safe->editable) return;
        auto* track = safe->lookup (id);
        const auto index = layouts.getSelectedId() - 1;
        if (track == nullptr || track->isFrozen (te::Track::anyFreeze) || ! isPositiveAndBelow (index, (int) matches->size())) return;
        const auto& layout = *(*matches)[(size_t) index];
        const auto options = Catalog::reviewRoles (layout);
        const auto chosen = roles.getSelectedId() - 1;
        if (! layout.singleStage() || ! isPositiveAndBelow (chosen, (int) options.size())) return;
        const auto& role = options[(size_t) chosen];
        auto seat = readSeat (track->state.getChildWithName (seatType), inferSection (*track));
        seat.position = stage::atlasToSeat (role.chartX, role.chartY);
        safe->begin ("Assign Atlas role to project track");
        safe->setSeat (*track, seat);
        auto node = track->state.getChildWithName (seatType);
        StringArray markers;
        for (const auto& marker : role.markerIds) markers.add (marker);
        node.setProperty ("atlasLayout", layout.id, &project->getUndoManager())
            .setProperty ("atlasRole", role.instrumentId, &project->getUndoManager())
            .setProperty ("atlasMarkers", markers.joinIntoString (" "), &project->getUndoManager());
        safe->finish();
        panel->dismiss();
    };
    save.onClick = [safe, panel] { if (safe != nullptr) safe->manageLayout (false); panel->dismiss(); };
    recall.onClick = [safe, panel] { if (safe != nullptr) safe->manageLayout (true); panel->dismiss(); };
    clear.setEnabled (row != rows.end() && row->placed && routable);
    clear.onClick = [safe, project, panel, id]
    {
        if (safe == nullptr || safe->edit != project || ! safe->routable) return;
        if (auto* track = safe->lookup (id); track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
        {
            safe->begin ("Clear Stage placement");
            const auto result = setRoomSend (*track, false, {}, -14, {});
            if (result.wasOk()) track->state.removeChild (track->state.getChildWithName (seatType), &project->getUndoManager());
            else safe->statusMessage = result.getErrorMessage();
            safe->finish();
        }
        panel->dismiss();
    };
    search.onTextChange();
    panel->open (atlasButton, 408);
}

void SpatialWorkspace::manageLayout (bool recall)
{
    static const Identifier layoutsType { "STAGE_LAYOUTS" }, layoutType { "STAGE_LAYOUT" };
    if (! editable) return;
    auto root = scene();
    auto saved = root.getChildWithName (layoutsType);
    const SafePointer<SpatialWorkspace> safe (this);
    auto* project = edit;
    if (recall)
    {
        PopupMenu menu;
        for (const auto layout : saved)
            menu.addItem (nameOf (layout), [safe, project, layout]
            {
                if (safe == nullptr || safe->edit != project || ! safe->editable) return;
                safe->begin ("Recall Stage layout");
                for (const auto entry : layout)
                    if (auto* track = safe->lookup (te::EditItemID::fromString (entry["trackKey"].toString()));
                        track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
                    {
                        auto node = entry.createCopy();
                        replaceChild (track->state, track->state.getChildWithName (seatType), node, project->getUndoManager());
                        const auto seat = readPhysicalSeat (node, readRoom (safe->activeRoom()));
                        updateRoomSend (*track, seat.position, seat.sendTrim);
                    }
                safe->finish();
            });
        if (menu.getNumItems() == 0) { setStatus ("Save a layout before recalling it."); return; }
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&atlasButton));
        return;
    }
    auto* dialog = new AlertWindow ("Save a Stage layout", {}, MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name", "Layout " + String (saved.getNumChildren() + 1), "Name");
    dialog->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    dialog->enterModalState (true, ModalCallbackFunction::create ([safe, project, dialog] (int result)
    {
        if (result != 1 || safe == nullptr || safe->edit != project || ! safe->editable) return;
        auto name = dialog->getTextEditorContents ("name").trim().substring (0, 64);
        if (name.isEmpty()) return;
        safe->begin ("Save Stage layout copy");
        auto layouts = safe->ensureChild (safe->requireScene(), layoutsType);
        if (layouts.getChildWithProperty ("name", name).isValid())
            name += " (" + String (layouts.getNumChildren() + 1) + ")";
        ValueTree layout (layoutType);
        layout.setProperty ("name", name, nullptr);
        for (auto* track : te::getAudioTracks (*project))
            if (auto node = track->state.getChildWithName (seatType); node.isValid())
                layout.addChild (node.createCopy(), -1, nullptr);
        layouts.addChild (layout, -1, &project->getUndoManager());
        safe->finish();
    }), true);
}

#if STUDIO_SPATIAL_TESTS
void SpatialWorkspace::arrangeForInterfaceReview (Seating layout)
{
    seating.setSelectedId ((int) layout + 1, dontSendNotification);
    arrangeTracks();
}

bool SpatialWorkspace::verifyDropForInterfaceReview (te::AudioTrack& track, Position position)
{
    const auto index = std::find_if (trackListRows.begin(), trackListRows.end(), [&] (const auto& row)
    {
        return row.trackIndex >= 0 && tracks[(size_t) row.trackIndex].id == track.itemID;
    });
    if (index == trackListRows.end()) return false;
    const int row = (int) (index - trackListRows.begin());
    if (! getNameForRow (row).contains ("unplaced")) return false;
    SparseSet<int> selectedRows;
    selectedRows.addRange ({ row, row + 1 });
    const auto data = getDragSourceDescription (selectedRows);
    stageMap.itemDropped ({ data, &trackList, { 0, 0 } });
    if (track.state.getChildWithName (seatType).isValid()) return false;
    const DragAndDropTarget::SourceDetails details { data, &trackList, stageMap.screen (position).roundToInt() };
    if (! stageMap.isInterestedInDragSource (details)) return false;
    stageMap.itemDropped (details);
    const auto stored = track.state.getChildWithName (seatType);
    const auto placed = readSeat (stored).position;
    return stored.isValid() && stored["trackKey"].toString() == track.itemID.toString() && ! hasRoomSend (track)
        && selectedTrack == track.itemID && std::abs (placed.x - position.x) < 0.015f
        && std::abs (placed.depth - position.depth) < 0.015f;
}

void SpatialWorkspace::setAcousticPanelForReview(int panel)
{
    auto& button = panel == 0 ? composerView : panel == 1 ? engineerView : designerView;
    button.onClick();
}
bool SpatialWorkspace::verifyAcousticComposerForReview()
{
    if (!editable || view != View::rooms || roomView != RoomView::composer) return false;
    spaceSearch.setText ("Stone Cathedral", false);
    filterSpaces();
    if (spaceList.getNumItems() != 1 || widthField.isVisible() || algorithmicMode.isVisible()) return false;
    spaceList.setSelectedItemIndex (0, dontSendNotification);
    spaceList.onChange();
    if (nameOf (activeRoom()) != "Stone Cathedral") return false;
    amount.set (38);
    amount.onChange();
    const auto wet = readRoom (activeRoom()).late;
    spaceSearch.clear();
    filterSpaces();
    return std::abs (wet - .38f) < .0001f && amount.isVisible() && roomCheck.isVisible();
}

bool SpatialWorkspace::verifyDeletedTrackForInterfaceReview (te::EditItemID id)
{
    const auto key = id.toString();
    const DragAndDropTarget::SourceDetails stale { dragSession + "|" + key, &trackList, stageMap.screen ({}).roundToInt() };
    return selectedTrack != id && ! stageMap.isInterestedInDragSource (stale)
        && std::none_of (tracks.begin(), tracks.end(), [&] (const auto& row) { return row.id == id; })
        && std::none_of (stageMap.markers.begin(), stageMap.markers.end(), [&] (const auto& marker) { return marker.key == key; });
}

bool SpatialWorkspace::verifyInspectorForInterfaceReview (te::AudioTrack& track)
{
    const auto before = readSeat (track.state.getChildWithName (seatType));
    stageMap.onSelect (track.itemID.toString());
    trim.set (-21.0f);
    trim.onChange();
    const auto after = readSeat (track.state.getChildWithName (seatType));
    const auto send = activeRoomSendDb (track);
    return before.position == after.position && before.section == after.section && after.sendTrim == -21.0f
        && send && std::abs (*send - sendDb (after.position, after.sendTrim)) < 0.0001f;
}

bool SpatialWorkspace::verifyMoveForInterfaceReview (te::AudioTrack& track)
{
    const auto read = [&] { return readSeat (track.state.getChildWithName (seatType)); };
    const auto before = read();
    const auto beforeSend = activeRoomSendDb (track);
    const auto target = validPosition ({ before.position.x + 0.13f, before.position.depth + 0.09f });
    const auto start = stageMap.screen (before.position);
    const auto end = stageMap.screen (target);
    const auto time = Time::getCurrentTime();
    const auto source = Desktop::getInstance().getMainMouseSource();
    const auto event = [&] (Point<float> point, int flags, bool moved)
    {
        return MouseEvent (source, point, ModifierKeys (flags), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                           &stageMap, &stageMap, time, start, time, 1, moved);
    };
    stageMap.mouseDown (event (start, ModifierKeys::leftButtonModifier, false));
    stageMap.mouseDrag (event (end, ModifierKeys::leftButtonModifier, true));
    stageMap.mouseUp (event (end, 0, true));
    const auto after = read();
    const auto routed = [&] (Seat value)
    {
        if (! beforeSend) return ! hasRoomSend (track);
        const auto send = activeRoomSendDb (track);
        const auto panner = std::find_if (track.pluginList.begin(), track.pluginList.end(), [] (auto* plugin)
        {
            return plugin->state.hasProperty ("studioStagePan");
        });
        return send && std::abs (*send - sendDb (value.position, value.sendTrim)) < 0.0001f
            && panner != track.pluginList.end() && std::abs ((float) (*panner)->state["studioStagePan"] - value.position.x) < 0.0001f;
    };
    const auto moved = std::abs (after.position.x - target.x) < 0.0001f
        && std::abs (after.position.depth - target.depth) < 0.0001f && before != after && routed (after);
    const bool undone = edit->getUndoManager().undo() && read() == before && routed (before);
    const bool redone = edit->getUndoManager().redo() && read() == after && routed (after);
    if (! (moved && undone && redone))
        std::fprintf (stderr, "Stage drag expected %.4f, %.4f and reached %.4f, %.4f (undo %d, redo %d).\n",
                      (double) target.x, (double) target.depth, (double) after.position.x, (double) after.position.depth,
                      (int) undone, (int) redone);
    return moved && undone && redone;
}
#endif

ValueTree SpatialWorkspace::library() const { return scene().getChildWithName (libraryType); }
ValueTree SpatialWorkspace::presets() const { return scene().getChildWithName (setupsType); }
ValueTree SpatialWorkspace::microphones() const { return scene().getChildWithName (microphonesType); }
ValueTree SpatialWorkspace::activeRoom() const { return scene().getChildWithName (roomType); }
ValueTree SpatialWorkspace::selectedMicState() const { return microphones().getChildWithProperty ("key", selectedMic); }

void SpatialWorkspace::setDraft (Room next, const String& name)
{
    draft = validate (next);
    widthField.set (draft.width); lengthField.set (draft.length); heightField.set (draft.height);
    treatment.set (100 * draft.treatment); early.set (100 * draft.early); late.set (100 * draft.late); roomGain.set (draft.gain);
    preDelay.set (draft.preDelayMs);
    wall.setSelectedId ((int) draft.wall + 1, dontSendNotification);
    floor.setSelectedId ((int) draft.floor + 1, dontSendNotification);
    ceiling.setSelectedId ((int) draft.ceiling + 1, dontSendNotification);
    for (size_t i = 0; i < decay.size(); ++i) decay[i].set (draft.decayTrim[i]);
    roomName.setText (name, false);
    draftBypass = draft.bypass;
    roomGraphic.setRoom (draft);
}

Room SpatialWorkspace::readDraft() const
{
    auto next = draft;
    next.width = widthField.get(); next.length = lengthField.get(); next.height = heightField.get();
    next.treatment = treatment.get() / 100; next.early = early.get() / 100; next.late = late.get() / 100; next.gain = roomGain.get();
    next.preDelayMs = preDelay.get();
    next.wall = (Surface) (wall.getSelectedId() - 1); next.floor = (Surface) (floor.getSelectedId() - 1);
    next.ceiling = (Surface) (ceiling.getSelectedId() - 1);
    for (size_t i = 0; i < decay.size(); ++i) next.decayTrim[i] = decay[i].get();
    next.bypass = draftBypass;
    return validate (next);
}

void SpatialWorkspace::filterSpaces()
{
    const auto query = spaceSearch.getText().trim();
    const auto current = activeRoom().isValid() ? nameOf (activeRoom()) : String ("Chamber Hall");
    const auto match = [&] (const String& name, const String& category, const String& description)
    {
        return query.isEmpty() || (name + " " + category + " " + description).containsIgnoreCase (query);
    };
    spaceList.clear (dontSendNotification);
    spaceList.setTextWhenNothingSelected ("Choose a modeled space");
    for (size_t i = 0; i < factoryRooms.size(); ++i)
    {
        const auto& preset = factoryRooms[i];
        if (!match (preset.name, preset.category, preset.description)) continue;
        const auto id = int(i + 1);
        spaceList.addItem (preset.name, id);
        if (current == preset.name) spaceList.setSelectedId (id, dontSendNotification);
    }
    int i = 0;
    for (const auto& child : library())
    {
        const auto name = nameOf (child);
        const auto id = firstCustomRoom + i++;
        if (!match (name, "Custom", {})) continue;
        spaceList.addItem (name, id);
        if (current == name) spaceList.setSelectedId (id, dontSendNotification);
    }
    if (spaceList.getNumItems() == 0) spaceList.setTextWhenNothingSelected ("No matching modeled spaces");
}

void SpatialWorkspace::setImpulseDelay()
{
    if (!editable || edit == nullptr || edit->getTransport().isPlaying() || edit->getTransport().isRecording()) return;
    convolution::Selection selected;
    if (!convolution::decode (scene()[convolution::selectionProperty].toString(), selected)) return;
    selected.preset.room.preSeconds = impulseDelay.get() * .001f;
    const auto result = setStageConvolution (*edit, convolution::encode (selected));
    setStatus (result.getErrorMessage());
    finish();
}

void SpatialWorkspace::syncRooms()
{
    auto active = activeRoom();
    if (currentRoomSnapshot != active)
    {
        currentRoomSnapshot = active;
        if (! roomDraftDirty) setDraft (readRoom (active), active.isValid() ? nameOf (active) : String ("Chamber Hall"));
    }
    StringArray names;
    for (const auto child : library()) names.add (nameOf (child));
    const String signature = names.joinIntoString ("\n");
    if (roomList.getNumItems() == 0 || signature != lastRoomStamp)
    {
        const auto previous = roomList.getText();
        lastRoomStamp = signature;
        roomList.clear (dontSendNotification);
        int id = 1;
        for (const auto& preset : factoryRooms)
        {
            roomList.addSectionHeading (preset.category);
            roomList.addItem (preset.name, id++);
        }
        if (! names.isEmpty()) roomList.addSectionHeading ("Custom rooms");
        for (int i = 0; i < names.size(); ++i) roomList.addItem (names[i], firstCustomRoom + i);
        roomList.setText (previous.isNotEmpty() ? previous : roomName.getText(), dontSendNotification);
    }
    const bool custom = roomList.getSelectedId() >= firstCustomRoom;
    renameRoom.setEnabled (editable && custom);
    deleteRoom.setEnabled (editable && custom);
    saveRoom.setEnabled (editable);
    applyRoom.setEnabled (editable);
    const bool irMode = convolution::selected (scene());
    const bool hybridActive = irMode && convolution::hybridMode (scene());
    const bool canIR = editable && isPhysicalScene (scene());
    for (auto* button : { &algorithmicMode, &convolutionMode, &hybridMode }) button->setEnabled (canIR);
    algorithmicMode.setToggleState (! irMode, dontSendNotification);
    convolutionMode.setToggleState (irMode && ! hybridActive, dontSendNotification);
    hybridMode.setToggleState (hybridActive, dontSendNotification);
    roomOptions.setEnabled (canIR && ! irMode);
    roomOptions.setButtonText ("Width, tone and quality");
    acousticSpaces.setEnabled (canIR);
    acousticSpaces.setButtonText ("Select Acoustic Space...");
    applyRoom.setButtonText (irMode ? "Apply geometry / level" : "Apply Room");
    preDelay.setEnabled (! irMode);
    early.setEnabled (! irMode || hybridActive);
    for (auto& band : decay) band.setEnabled (! irMode);
    roomGraphic.setImpulse (irMode ? scene()[convolution::selectionProperty].toString() : String());
    const int acousticLayout = hybridActive ? 2 : irMode ? 1 : 0;
    if (lastAcousticLayout != acousticLayout)
    {
        lastAcousticLayout = acousticLayout;
        if (view == View::rooms)
        {
            resized();
            if (onLayoutChange) onLayoutChange();
        }
    }
    const auto current = active.isValid() ? nameOf (active) : String ("Chamber Hall");
    const auto stamp = current + "\n" + signature;
    if (lastSpaceListStamp != stamp) { lastSpaceListStamp = stamp; filterSpaces(); }
    roomStatus.setFont (uiFont (roomView == RoomView::composer ? 18.f : 12.f));
    const auto settings = readRoom (active);
    amount.set (100 * settings.late);
    musicalDecay.set (settings.shape.decay);
    warmth.set (-settings.shape.highEq);
    musicalDelay.set (settings.preDelayMs);
    for (auto* field : { &amount, &musicalDecay, &warmth, &musicalDelay }) field->setEnabled (editable);
    spaceList.setEnabled (editable);
    libraryOptions.setEnabled (canIR);
    composerView.setToggleState (roomView == RoomView::composer, dontSendNotification);
    engineerView.setToggleState (roomView == RoomView::engineer, dontSendNotification);
    designerView.setToggleState (roomView == RoomView::designer, dontSendNotification);
    modeDescription.setText (hybridActive ? "Hybrid combines modeled early reflections with a recorded tail."
        : irMode ? "Convolution uses the recorded response of a space."
                 : "Algorithmic models a room and lets you shape its reflections and decay.", dontSendNotification);

    geometryLabel.setText ("Stage geometry: " + current, dontSendNotification);
    roomStatus.setText (edit == nullptr ? "Open or create a project to choose a space." : ! supported()
        ? "This project uses a newer spatial state version." : current, dontSendNotification);
    String description;
    const auto modeled = std::find_if (factoryRooms.begin(), factoryRooms.end(), [&] (const auto& preset)
        { return current == preset.name; });
    if (modeled != factoryRooms.end())
        description = String(modeled->category) + (String(modeled->description).isNotEmpty() ? " / " + String(modeled->description) : String());
    else description = "Custom modeled room";
    const auto raw = scene()[convolution::selectionProperty].toString();
    convolution::Selection selection;
    if (edit != nullptr && convolution::decode (raw, selection))
    {
        roomStatus.setText (convolution::displayName (selection.preset) + " / " + stageConvolutionStatus (*edit), dontSendNotification);
        description = selection.preset.description;
        if (description.isEmpty()) description = convolution::lib::layoutName(selection.preset.room.layout);
        if (lastImpulseDelay != raw)
        {
            impulseDelay.set (selection.preset.room.preSeconds * 1000);
            convolution::lib::Registry roots;
            File root;
            if (selection.preset.artworkHash.isNotEmpty()
                && convolution::lib::readRegistry (convolution::registryLocation(), roots).wasOk()
                && convolution::lib::resolve (roots, selection.ref, root).wasOk())
            {
                const convolution::lib::LocatedPreset artwork {selection.ref, root, selection.preset};
                modeledArtwork.show (&artwork);
            }
            else modeledArtwork.show (nullptr);
        }
    }
    if (raw.isEmpty() && !lastImpulseDelay.isEmpty()) modeledArtwork.show (nullptr);
    lastImpulseDelay = raw;
    const bool canSetDelay = editable && irMode && edit != nullptr && !edit->getTransport().isPlaying() && !edit->getTransport().isRecording();
    impulseDelay.setEnabled (canSetDelay);
    setIRDelay.setEnabled (canSetDelay);
    spaceDescription.setText (description, dontSendNotification);
    spaceDescription.setTooltip (description);
    roomStatus.setTooltip (roomStatus.getText());
    roomDraftStatus.setText (statusMessage.isNotEmpty() ? statusMessage
        : roomDraftDirty ? (irMode ? "Geometry / return draft - Apply to hear changes" : "Draft room  |  Apply Room to hear these changes") : String(), dontSendNotification);
    roomDraftStatus.setColour (Label::textColourId, colours::warning);
    roomDraftStatus.setTooltip (roomDraftStatus.getText());
    applyRoom.setToggleState (roomDraftDirty, dontSendNotification);
    syncRoomAudioControls();
}

void SpatialWorkspace::syncRoomAudioControls()
{
    const auto signal = edit != nullptr ? roomSignal (*edit) : std::nullopt;
    const bool checking = signal && signal->checkEnabled;
    for (auto* button : { &stageCheck, &roomCheck })
    {
        button->setEnabled (signal && (checking || (editable && ! signal->bypassed && signal->reachesMaster)));
        button->setToggleState (checking, dontSendNotification);
        button->setButtonText (checking ? "Stop audition" : button == &roomCheck ? "Audition (+12 dB)" : "Room Check +12 dB");
    }
    bypassRoom.setEnabled (editable && signal.has_value());
    micRoomBypass.setEnabled (editable && signal.has_value());
    const bool bypassed = signal && signal->bypassed;
    bypassRoom.setButtonText (bypassed ? "Enable return" : "Bypass return");
    micRoomBypass.setButtonText (bypassed ? "Enable shared room" : "Bypass shared room");
    roomMixer.setEnabled (signal.has_value());

    const auto levelText = [] (float peak)
    {
        return peak > 1.0e-4f ? String (Decibels::gainToDecibels (peak), 0) + " dBFS" : String ("silent");
    };
    String text = "Enable stage audio on a track to create the room return.";
    if (signal)
    {
        text = "Room DSP input " + levelText (signal->inputPeak) + " | Wet output " + levelText (signal->wetPeak);
        if (bypassed) text << " | Return bypassed";
        if (checking) text << " | Temporary +12 dB";
        if (! signal->reachesMaster) text << " | Return muted or off Master";
    }
    for (auto* label : { &stageSignal, &roomSignalLabel })
    {
        label->setText (text, dontSendNotification);
        label->setTooltip (text + " | Levels are measured before the return fader.");
    }
}

void SpatialWorkspace::toggleRoomCheck()
{
    if (edit == nullptr) return;
    if (auto signal = roomSignal (*edit); signal && (signal->checkEnabled || (editable && signal->reachesMaster)))
        setRoomCheck (*edit, ! signal->checkEnabled);
    syncRoomAudioControls();
}

void SpatialWorkspace::toggleRoomBypass()
{
    if (! editable || edit == nullptr) return;
    const auto signal = roomSignal (*edit);
    if (! signal) return;
    const auto active = activeRoom();
    auto settings = readRoom (active);
    settings.bypass = ! signal->bypassed;
    begin (settings.bypass ? "Bypass room return" : "Enable room return");
    auto root = requireScene();
    replaceChild (root, active, writeRoom (settings, active.isValid() ? nameOf (active) : String ("Chamber Hall")),
                  edit->getUndoManager());
    updateReturn (*edit, settings);
    draftBypass = settings.bypass;
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::apply (Room settings, const String& name)
{
    if (! editable) return;
    begin ("Apply studio room");
    auto root = requireScene();
    const auto room = name.isNotEmpty() ? name : String ("Custom room");
    replaceChild (root, activeRoom(), writeRoom (settings, room), edit->getUndoManager());
    updateReturn (*edit, settings);
    roomDraftDirty = false;
    setDraft (settings, room);
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::writeRoomPreset (bool rename, bool remove)
{
    if (! editable) return;
    const auto name = roomName.getText().trim();
    auto old = rename || remove ? library().getChild (roomList.getSelectedId() - firstCustomRoom) : ValueTree();
    if ((rename || remove) && ! old.isValid()) return;
    if (! remove && (name.isEmpty() || (namedChild (library(), name).isValid() && namedChild (library(), name) != old)))
    {
        setStatus ("Enter a unique name for the custom room.");
        return;
    }
    if (! remove && std::any_of (factoryRooms.begin(), factoryRooms.end(), [&] (const auto& r) { return name == r.name; }))
    {
        setStatus ("Enter a new name for the custom room copy.");
        return;
    }
    begin (remove ? "Delete room preset" : rename ? "Rename room preset" : "Save room preset");
    auto parent = ensureChild (requireScene(), libraryType);
    if (remove) parent.removeChild (old, &edit->getUndoManager());
    else if (rename) old.setProperty ("name", name, &edit->getUndoManager());
    else parent.addChild (writeRoom (readDraft(), name), -1, &edit->getUndoManager());
    statusMessage.clear();
    finish();
    if (! remove) roomList.setText (name, dontSendNotification);
    syncRooms();
}

void SpatialWorkspace::syncMicrophones()
{
    auto current = microphones();
    auto selected = selectedMicState();
    if (! selected.isValid())
    {
        selected = current.getChild (0);
        selectedMic = keyOf (selected);
        micName.setText (nameOf (selected), false);
    }
    StringArray signature;
    for (const auto child : current) signature.add (keyOf (child) + "|" + nameOf (child));
    for (const auto setup : presets()) signature.add ("setup|" + nameOf (setup));
    const auto next = signature.joinIntoString ("\n");
    if (next != lastMicStamp)
    {
        lastMicStamp = next;
        micList.clear (dontSendNotification);
        const auto lastSetup = setups.getText();
        setups.clear (dontSendNotification);
        micStrips.clear();
        int index = 1;
        for (const auto child : current)
        {
            micList.addItem (nameOf (child), index++);
            auto strip = std::make_unique<MicStrip> (keyOf (child));
            strip->onChange = [this] (const String& key, Mic data) { updateMic (key, data); };
            micBank.addAndMakeVisible (*strip);
            micStrips.push_back (std::move (strip));
        }
        index = 1;
        for (const auto setup : presets()) setups.addItem (nameOf (setup), index++);
        if (lastSetup.isNotEmpty()) setups.setText (lastSetup, dontSendNotification);
        resized();
    }
    if (selected.isValid())
    {
        micList.setSelectedItemIndex (current.indexOf (selected), dontSendNotification);
        const auto mic = readMic (selected);
        micX.set (mic.position.x); micDepth.set (mic.position.depth);
        micHeight.set (mic.height); azimuth.set (mic.azimuth); elevation.set (mic.elevation);
        patterns.setSelectedId ((int) mic.pattern + 1, dontSendNotification);
    }
    const bool physical = isPhysicalScene (scene());
    const bool playableBank = current.getNumChildren() > 0 && current.getNumChildren() <= maximumMics;
    const bool monitoring = physical && (bool) scene().getProperty ("microphoneMix", false) && playableBank;
    const auto levels = monitoring && mixer ? stageMicrophonePeaks (*edit) : std::array<float, stage::microphoneLimit> {};
    for (size_t i = 0; mixer && i < micStrips.size(); ++i)
    {
        micStrips[i]->display (current.getChild ((int) i), editable);
        micStrips[i]->setPeak (i < levels.size() ? levels[i] : 0.f);
    }
    monitorMics.setEnabled (editable && physical && playableBank);
    monitorMics.setToggleState (monitoring, dontSendNotification);
    monitorMics.setButtonText (monitoring ? "Monitor listener" : "Monitor microphones");
    for (Component* control : std::initializer_list<Component*> { &micX, &micDepth, &micHeight, &azimuth,
          &elevation, &patterns, &renameMic, &removeMic })
        control->setEnabled (editable && selected.isValid());
    addMic.setEnabled (editable && current.getNumChildren() < maximumMics);
    const auto preset = stereoPairs[(size_t) jlimit (0, (int) stereoPairs.size() - 1, stereo.getSelectedItemIndex())];
    addStereo.setEnabled (editable && current.getNumChildren() <= maximumMics - preset.capsules);
    addStereo.setButtonText (preset.capsules == 1 ? "Place spot mic" : "Place microphone array");
    recallSetup.setEnabled (editable && presets().getNumChildren() > 0);
    removeSetup.setEnabled (editable && presets().getNumChildren() > 0);
    saveSetup.setEnabled (editable && current.getNumChildren() > 0);
    if (view == View::microphones && mixer) syncRoomAudioControls();
    micStatus.setText (! supported() ? "This project uses a newer spatial state version."
        : statusMessage.isNotEmpty() ? statusMessage
        : ! physical ? "Adopt the physical Stage to hear virtual microphones."
        : current.getNumChildren() > maximumMics ? "Keep up to six capsules in the active setup to monitor it."
        : monitoring ? "Monitoring virtual microphones and the shared late field." : "Monitoring the Stage listener.",
        dontSendNotification);
    micStatus.setTooltip (micStatus.getText());
}

void SpatialWorkspace::updateMic (const String& key, Mic data)
{
    if (! editable) return;
    auto list = microphones();
    auto old = list.getChildWithProperty ("key", key);
    if (! old.isValid() || readMic (old) == validate (data)) return;
    begin ("Edit virtual microphone");
    replaceChild (list, old, writeMic (key, nameOf (old), data), edit->getUndoManager());
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::editMic()
{
    auto state = selectedMicState();
    if (! state.isValid()) return;
    auto value = readMic (state);
    value.position = { micX.get(), micDepth.get() };
    value.height = micHeight.get(); value.azimuth = azimuth.get(); value.elevation = elevation.get();
    value.pattern = (Pattern) (patterns.getSelectedId() - 1);
    updateMic (selectedMic, value);
}

void SpatialWorkspace::createMics (bool pair)
{
    const auto configuration = stereoPairs[(size_t) jlimit (0, (int) stereoPairs.size() - 1, stereo.getSelectedItemIndex())];
    const int added = pair ? configuration.capsules : 1;
    if (! editable || microphones().getNumChildren() > maximumMics - added) return;
    begin (pair ? "Place virtual microphone array" : "Add virtual microphone");
    auto list = ensureChild (requireScene(), microphonesType);
    const auto count = list.getNumChildren();
    for (int i = 0; i < added; ++i)
    {
        const auto key = Uuid().toString();
        Mic m;
        String name = "Mic " + String (count + i + 1);
        if (pair)
        {
            const int side = added == 1 || i == 2 ? 0 : i == 0 ? -1 : 1;
            const auto acousticRoom = readRoom (activeRoom());
            m.pattern = configuration.pattern;
            m.position.x = (float) side * spacing.get() / (.92f * acousticRoom.width);
            m.position.depth = configuration.depth + (i == 2 ? 1.f / (.79f * acousticRoom.length) : 0.f);
            m.height = configuration.height;
            m.azimuth = (float) side * pairAngle.get() * 0.5f;
            m.pan = .85f * (float) side;
            name += side < 0 ? " L" : side > 0 ? " R" : " C";
        }
        list.addChild (writeMic (key, name, m), -1, &edit->getUndoManager());
        if (i == 0) selectedMic = key;
    }
    micName.setText (nameOf (selectedMicState()), false);
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::renameSelectedMic (bool remove)
{
    auto old = selectedMicState();
    if (! editable || ! old.isValid()) return;
    const auto name = micName.getText().trim();
    if (! remove && name.isEmpty()) return;
    begin (remove ? "Remove virtual microphone" : "Rename virtual microphone");
    if (remove) microphones().removeChild (old, &edit->getUndoManager());
    else old.setProperty ("name", name, &edit->getUndoManager());
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::manageSetup (bool recall, bool remove)
{
    if (! editable) return;
    auto stored = presets().getChild (setups.getSelectedItemIndex());
    if (recall || remove)
    {
        if (! stored.isValid()) { setStatus ("Select a saved microphone setup."); return; }
        begin (recall ? "Recall mic setup" : "Delete mic setup");
        if (recall)
        {
            auto copy = stored.getChildWithName (microphonesType).createCopy();
            if (copy.isValid()) replaceChild (requireScene(), microphones(), copy, edit->getUndoManager());
        }
        else presets().removeChild (stored, &edit->getUndoManager());
    }
    else
    {
        const auto name = setupName.getText().trim();
        if (name.isEmpty() || namedChild (presets(), name).isValid())
        { setStatus ("Enter a unique name for the microphone setup."); return; }
        if (! microphones().isValid()) return;
        begin ("Save mic setup");
        auto setup = ValueTree (setupType).setProperty ("name", name, nullptr);
        setup.addChild (microphones().createCopy(), -1, nullptr);
        ensureChild (requireScene(), setupsType).addChild (setup, -1, &edit->getUndoManager());
    }
    statusMessage.clear();
    finish();
}

void SpatialWorkspace::layoutChanged()
{
    syncMicrophones();
    resized();
    if (onLayoutChange) onLayoutChange();
}

void SpatialWorkspace::appearanceChanged()
{
    trackList.setRowHeight (appearance.line (12, 3) + appearance.line (10, 3));
    rosterTitle.setFont (FontOptions (13.0f, Font::bold));
    selectedName.setFont (FontOptions (13.0f, Font::bold));
    for (auto* editBox : { &roomName, &micName, &setupName, &spaceSearch })
    {
        editBox->setFont (uiFont (13.0f));
        editBox->applyFontToAllText (uiFont (13.0f));
    }
    micBankViewport.setScrollBarThickness (appearance.scrollbar());
    resized();
    repaint();
}

int SpatialWorkspace::minimumContentHeight (int width)
{
    return layoutWorkspace (width, false, 0);
}

void SpatialWorkspace::paint (Graphics& g)
{
    if (view != View::stage || compactStage) return;
    for (auto* panel : { &stageRoster, &stageInspector })
    {
        const auto bounds = panel->getBounds().toFloat();
        g.setColour (colours::canvas);
        g.fillRoundedRectangle (bounds, (float) appearance.px (6));
        g.setColour (colours::divider);
        g.drawRoundedRectangle (bounds.reduced (0.5f), (float) appearance.px (6), 1.0f);
    }
}

void SpatialWorkspace::resized()
{
    const auto bounds = getLocalBounds();
    for (auto* page : std::array<Component*, 3> { &stagePage, &roomPage, &micPage }) page->setBounds (bounds);
    const int extra = jmax (0, bounds.getHeight() - minimumContentHeight (bounds.getWidth()));
    layoutWorkspace (bounds.getWidth(), true, extra);
}

int SpatialWorkspace::layoutWorkspace (int width, bool bounds, int extra)
{
    const auto& m = appearance;
    Rectangle<int> area (m.px (6), m.px (5), jmax (1, width - m.px (12)), 32768);
    const int start = area.getY();
    const auto toolbar = [&] (Rectangle<int>& region, std::initializer_list<ToolbarItem> items)
    {
        if (bounds) layoutToolbar (region, items);
        else region.removeFromTop (toolbarHeight (region.getWidth(), items));
    };
    const auto place = [&] (Rectangle<int>& region, Component& item, int height)
    {
        auto itemBounds = region.removeFromTop (height);
        if (bounds) item.setBounds (itemBounds);
    };
    const auto fields = [&] (Rectangle<int>& region, std::initializer_list<SpatialField*> values)
    {
        if (bounds) layoutFields (region, values);
        else region.removeFromTop (fieldRows (region.getWidth(), (int) values.size()) * fieldHeight());
    };
    const auto mapAndInspector = [&] (SpatialMap& map, const auto& inspector)
    {
        if (sideBySide (area.getWidth()))
        {
            const int sidebar = m.span (292);
            auto dummy = area.withWidth (sidebar - m.px (5));
            inspector (dummy, false);
            const int inspectorHeight = dummy.getY() - area.getY();
            auto row = area.removeFromTop (jmax (mapHeight(), inspectorHeight) + extra);
            auto column = row.removeFromRight (sidebar).withTrimmedLeft (m.px (5));
            if (bounds) map.setBounds (row);
            inspector (column, bounds);
        }
        else
        {
            place (area, map, mapHeight() + extra);
            area.removeFromTop (m.px (5));
            inspector (area, bounds);
        }
    };
    if (view == View::stage)
    {
        if (compactStage)
        {
            if (bounds)
            {
                auto row = getLocalBounds().reduced (m.px (8), 1);
                stageMap.setBounds (row.removeFromLeft (jmin (row.getWidth() / 4, m.px (130))));
                openStage.setBounds (row.removeFromRight (m.span (116)).reduced (m.px (2), 0));
                stageSummary.setBounds (row.withTrimmedLeft (m.px (7)));
            }
            return 1;
        }
        const auto controls = { ToolbarItem { &seating, 163 }, ToolbarItem { &arrangeScope, 137 },
                                ToolbarItem { &arrange, 110 }, ToolbarItem { &stageOptions, 132 },
                                ToolbarItem { &atlasButton, 126 }, ToolbarItem { &stageCheck, 140 }, ToolbarItem { &floatStage, 116 }
                               #if JUCE_MAC
                                , ToolbarItem { &seatingDesigner, 174 }
                               #endif
                              };
        // Floating control shares the toolbar where available.
        const bool showMapFirst = isPhysicalScene (scene()) && area.getWidth() < m.span (650);
        const auto priorityMap = showMapFirst ? area.removeFromTop (mapHeight() + extra) : Rectangle<int>();
        const auto top = area.removeFromTop (toolbarHeight (area.getWidth(), controls));
        if (bounds)
        {
            stageToolbar.setBounds (top);
            auto row = stageToolbar.getLocalBounds();
            layoutToolbar (row, controls);
        }
        const int gap = m.px (6);
        area.removeFromTop (gap);
        const int inspectorWidth = m.span (246);
        const int rosterWidth = m.span (196);
        const bool columns = area.getWidth() >= m.span (804);
        const bool withRoster = columns || area.getWidth() >= m.span (510);
        const auto layoutInspector = [&] (Rectangle<int> region, bool assign)
        {
            const int startY = region.getY();
            region = region.withTrimmedTop (gap).reduced (gap, 0);
            const auto put = [&] (Component& item, int h)
            {
                auto field = region.removeFromTop (h);
                if (assign) item.setBounds (field);
            };
            put (selectedName, m.line (13, 6));
            put (sections, m.control (26));
            region.removeFromTop (gap);
            auto axes = region.removeFromTop (fieldHeight());
            if (assign)
            {
                pan.setBounds (axes.removeFromLeft (axes.getWidth() / 2));
                depth.setBounds (axes);
            }
            put (trim, fieldHeight());
            auto buttons = region.removeFromTop (m.control (26));
            if (assign)
            {
                placeSelected.setBounds (buttons.removeFromLeft (buttons.getWidth() * 57 / 100).withTrimmedRight (m.px (2)));
                resetSeat.setBounds (buttons);
            }
            region.removeFromTop (m.px (3));
            put (toggleSend, m.control (26));
            auto directRow = region.removeFromTop (fieldHeight());
            if (assign)
            {
                directLevel.setBounds (directRow.removeFromLeft (directRow.getWidth() / 2));
                sourceWidth.setBounds (directRow);
            }
            put (sourceEarly, fieldHeight());
            put (distanceInfo, 2 * m.line (11, 1));
            put (sourceOptions, m.control (26));
            put (stageStatus, 2 * m.line (11, 1));
            put (stageSignal, 2 * m.line (11, 1));
            return region.getY() - startY + gap;
        };
        const int inspectionHeight = layoutInspector (area.withWidth (columns ? inspectorWidth : area.getWidth()), false);
        auto row = showMapFirst ? priorityMap
            : area.removeFromTop ((columns ? jmax (mapHeight(), inspectionHeight) : mapHeight()) + extra);
        const auto layoutRoster = [&] (Rectangle<int> sidebar)
        {
            if (! bounds) return;
            stageRoster.setBounds (sidebar);
            auto inside = stageRoster.getLocalBounds().reduced (gap);
            rosterTitle.setBounds (inside.removeFromTop (m.line (13, 5)));
            trackList.setBounds (inside);
        };
        if (withRoster) layoutRoster (row.removeFromLeft (rosterWidth + gap).withTrimmedRight (gap));
        if (columns)
        {
            const auto sidebar = row.removeFromRight (inspectorWidth + gap).withTrimmedLeft (gap);
            if (bounds) { stageInspector.setBounds (sidebar); layoutInspector (stageInspector.getLocalBounds(), true); }
        }
        if (bounds) stageMap.setBounds (row);
        if (! withRoster)
        {
            area.removeFromTop (gap);
            layoutRoster (area.removeFromTop (m.px (132)));
        }
        if (! columns)
        {
            area.removeFromTop (gap);
            auto sidebar = area.removeFromTop (inspectionHeight);
            if (bounds) { stageInspector.setBounds (sidebar); layoutInspector (stageInspector.getLocalBounds(), true); }
        }
    }
    else if (view == View::rooms)
    {
        const bool irMode = convolution::selected (scene());
        const bool hybridActive = irMode && convolution::hybridMode (scene());
        const bool physical = isPhysicalScene (scene());
        std::vector<Component*> shown;
        const auto keep = [&] (Component* c) { if (bounds) shown.push_back (c); };
        const auto row = [&] (std::initializer_list<ToolbarItem> items)
        {
            for (const auto& item : items) keep (item.component);
            toolbar (area, items);
        };
        const auto one = [&] (Component& item, int height) { keep (&item); place (area, item, height); };
        const auto controls = [&] (std::initializer_list<SpatialField*> items)
        {
            for (auto* item : items) keep (item);
            fields (area, items);
        };
        row ({ { &composerView, 110 }, { &engineerView, 110 }, { &designerView, 110 } });
        one (spaceIntro, m.line (12, 4));
        if (roomView == RoomView::composer)
        {
            const auto card = area.removeFromTop (m.control (76));
            auto text = card;
            const auto drawing = text.removeFromLeft (jmin (m.px (135), card.getWidth() / 3)).reduced (m.px (4));
            keep (&modeledArtwork); keep (&roomStatus); keep (&spaceDescription);
            if (bounds)
            {
                modeledArtwork.setBounds (drawing);
                roomStatus.setBounds (text.removeFromTop (m.control (31)));
                spaceDescription.setBounds (text);
            }
            if (!irMode) row ({ { &spaceSearch, 184 }, { &spaceList, 240 }, { &acousticSpaces, 190 } });
            else row ({ { &acousticSpaces, 190 } });
            if (irMode)
            {
                controls ({ &amount, &impulseDelay });
                row ({ { &setIRDelay, 138 }, { &bypassRoom, 150 }, { &roomCheck, 152 } });
            }
            else
            {
                if (physical) controls ({ &amount, &musicalDecay, &warmth, &musicalDelay });
                else controls ({ &amount, &musicalDelay });
                row ({ { &bypassRoom, 150 }, { &roomCheck, 152 } });
            }
            one (roomSignalLabel, m.control (30));
            one (roomDraftStatus, m.control (30));
        }
        else
        {
            row ({ { &algorithmicMode, 138 }, { &convolutionMode, 138 }, { &hybridMode, 116 } });
            one (modeDescription, m.line (12, 6));
            one (roomStatus, m.line (12, 4));
            row ({ { &acousticSpaces, 198 }, { &bypassRoom, 150 }, { &roomCheck, 152 }, { &roomMixer, 174 } });
            one (roomSignalLabel, m.control (32));
            if (roomView == RoomView::engineer)
            {
                if (!irMode) controls ({ &early, &late, &preDelay, &roomGain });
                else if (hybridActive) controls ({ &early, &late, &roomGain });
                else controls ({ &late, &roomGain });
                if (irMode)
                {
                    controls ({ &impulseDelay });
                    row ({ { &setIRDelay, 138 } });
                }
                if (!irMode && physical) row ({ { &roomOptions, 204 }, { &libraryOptions, 145 } });
                else if (physical) row ({ { &libraryOptions, 145 } });
            }
            else
            {
                one (roomGraphic, m.px (110) + extra);
                if (irMode) one (geometryLabel, m.line (12, 4));
                if (irMode && !hybridActive) controls ({ &widthField, &lengthField, &heightField });
                else
                {
                    controls ({ &widthField, &lengthField, &heightField, &treatment });
                    row ({ { &wall, 150 }, { &floor, 150 }, { &ceiling, 153 } });
                }
                if (!irMode)
                {
                    controls ({ &decay[0], &decay[1], &decay[2], &decay[3], &decay[4], &decay[5] });
                    row ({ { &roomList, 188 }, { &roomName, 162 }, { &saveRoom, 100 },
                           { &renameRoom, 85 }, { &deleteRoom, 114 } });
                }
                row ({ { &libraryOptions, 145 } });
            }
            row ({ { &applyRoom, 190 }, { &resetRoom, 130 } });
            one (roomDraftStatus, m.control (32));
        }
        if (bounds)
            for (auto* child : roomPage.getChildren())
                child->setVisible (std::find (shown.begin(), shown.end(), child) != shown.end());
    }
    else
    {
        toolbar (area, { { &placement, 106 }, { &micMixer, 106 }, { &monitorMics, 192 } });
        place (area, micStatus, 2 * m.line (12, 1));
        if (mixer)
        {
            toolbar (area, { { &micRoomBypass, 177 } });
            place (area, micBankViewport, MicStrip::height() + m.scrollbar() + extra);
            if (bounds)
            {
                const int strip = m.span (116);
                micBank.setSize (jmax (1, (int) micStrips.size() * strip), MicStrip::height());
                for (size_t i = 0; i < micStrips.size(); ++i)
                    micStrips[i]->setBounds ((int) i * strip, 0, strip, MicStrip::height());
            }
        }
        else
        {
            toolbar (area, { { &stereo, 184 }, { &addStereo, 205 } });
            fields (area, { &spacing, &pairAngle });
            mapAndInspector (micMap, [&] (Rectangle<int>& region, bool assign)
            {
                const auto items = { ToolbarItem { &micList, 142 }, ToolbarItem { &micName, 133 }, ToolbarItem { &addMic, 76 },
                    ToolbarItem { &renameMic, 75 }, ToolbarItem { &removeMic, 104 }, ToolbarItem { &patterns, 145 } };
                if (assign) layoutToolbar (region, items);
                else region.removeFromTop (toolbarHeight (region.getWidth(), items));
                if (assign) layoutFields (region, { &micX, &micDepth, &micHeight, &azimuth, &elevation });
                else region.removeFromTop (fieldRows (region.getWidth(), 5) * fieldHeight());
            });
        }
        toolbar (area, { { &setups, 137 }, { &setupName, 140 }, { &saveSetup, 105 }, { &recallSetup, 112 }, { &removeSetup, 108 } });
        if (bounds)
        {
            placement.setToggleState (! mixer, dontSendNotification);
            micMixer.setToggleState (mixer, dontSendNotification);
            for (Component* item : std::initializer_list<Component*> { &micMap, &micList, &micName, &addMic,
                 &renameMic, &removeMic, &patterns, &micX, &micDepth, &micHeight, &azimuth, &elevation, &stereo,
                 &addStereo, &spacing, &pairAngle })
                item->setVisible (! mixer);
            for (Component* item : std::initializer_list<Component*> { &micRoomBypass, &micBankViewport })
                item->setVisible (mixer);
        }
    }

    return area.getY() - start + m.px (10);
}

class StageWindow::Content final : public Component
{
public:
    Content()
    {
        add (*this, viewport, stage, rooms, microphones);
        viewport.setViewedComponent (&workspace, false);
        viewport.setScrollBarsShown (true, false);
        const auto show = [this] (SpatialWorkspace::View view)
        {
            workspace.setView (view);
            stage.setToggleState (view == SpatialWorkspace::View::stage, dontSendNotification);
            rooms.setToggleState (view == SpatialWorkspace::View::rooms, dontSendNotification);
            microphones.setToggleState (view == SpatialWorkspace::View::microphones, dontSendNotification);
            viewport.setViewPosition (0, 0);
            resized();
        };
        stage.onClick = [show] { show (SpatialWorkspace::View::stage); };
        rooms.onClick = [show] { show (SpatialWorkspace::View::rooms); };
        microphones.onClick = [show] { show (SpatialWorkspace::View::microphones); };
        workspace.onLayoutChange = [this] { resized(); };
        show (SpatialWorkspace::View::stage);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (appearance.px (6));
        auto row = area.removeFromTop (appearance.control (31));
        stage.setBounds (row.removeFromLeft (row.getWidth() / 3));
        rooms.setBounds (row.removeFromLeft (row.getWidth() / 2));
        microphones.setBounds (row);
        viewport.setBounds (area);
        const auto width = jmax (1, area.getWidth() - appearance.scrollbar());
        workspace.setSize (width, jmax (area.getHeight(), workspace.minimumContentHeight (width)));
    }

    SpatialWorkspace workspace;
private:
    Viewport viewport;
    TextButton stage { "Stage" }, rooms { "Acoustic Space" }, microphones { "Microphones" };
};

StageWindow::StageWindow() : DocumentWindow ("Studio Stage", colours::canvas, DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content, true);
    setResizable (true, false);
    setResizeLimits (575, 390, 1800, 1200);
    const auto screen = Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto fit = screen != nullptr ? screen->userArea.reduced (14) : Rectangle<int> (960, 625);
    centreWithSize (jmin (960, fit.getWidth()), jmin (625, fit.getHeight()));
}

SpatialWorkspace& StageWindow::workspace() { return static_cast<Content*> (getContentComponent())->workspace; }

void StageWindow::appearanceChanged()
{
    setBackgroundColour (colours::canvas);
    workspace().appearanceChanged();
    getContentComponent()->resized();
}

}
