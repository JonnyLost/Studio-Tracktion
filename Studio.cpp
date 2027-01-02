// SPDX-License-Identifier: GPL-3.0-or-later
#include <JuceHeader.h>
#include <array>
#include <vector>
#include <functional>
#include <map>
#include <limits>
#include <optional>
#include <thread>
#if JUCE_MAC || JUCE_LINUX
 #include <sys/resource.h>
#endif
using namespace juce;
using namespace tracktion::literals;

#include "Utilities.h"
#include "Components.h"
#include "PluginWindow.h"
#include "MidiMonitor.h"
#include "PianoRoll.h"
#include "AudioEditor.h"
#include "StudioTrackAutomation.h"
#include "StudioAutomationLane.h"
#include "MusicalRuler.h"
#include "MusicalTransport.h"
#include "ComposerMidi.h"
#include "ComposerTracks.h"
#include "ComposerBounceUI.h"
#include "StudioUI.h"
#include "OstinatoMatrix.h"
#include "OstinatoAudition.h"
#include "OstinatoPrint.h"
#include "OstinatoConductingInput.h"
#include "StudioInstrumentIcons.h"
#include "InstrumentDesigner.h"
#include "UniversalInstrumentView.h"
#include "InstrumentTranslationPlan.h"
#include "InstrumentTranslationReview.h"
#include "InstrumentLearnInput.h"
#include "StudioActivities.h"
#include "WorkflowCommands.h"
#include "MidiPerformanceFocus.h"
#include "InstrumentBrowser.h"
#include "StudioMixing.h"
#include "StudioFxEffects.h"
#include "StudioResources.h"
#include "ArticulationPalette.h"
#include "NoteArticulations.h"
#include "SpatialWorkspace.h"
#include "SpatialRouting.h"
#include "StudioSpatialEffect.h"
#include "StudioReverbEffect.h"
#include "StudioConvolutionEffect.h"
#include "StudioImpulseWorkshop.h"
#include "SpatialState.h"
#include "StudioEnvironments.h"
#include "StudioProjectPackage.h"
#include "StudioProjectTemplates.h"
#include "StudioDocumentRequests.h"
#include "StudioAudioStartup.h"
#if JUCE_MAC
extern "C" void studioNoteRecentDocument (const char* path, bool directory);
#endif
#include "SamplerEditor.h"
#include "SamplerInstrumentView.h"
#include "SamplerAuthoring.h"
#include "SamplerReviewCapture.h"
#include "StudioSynth.h"
#include "StudioSoundFont.h"
#include "StudioObsidian.h"
#include "StudioGeneralMidi.h"
#include <cstdint>
#include "InstrumentWorkspace.h"
#include "AtelierInstrumentEditor.h"
#include "InstrumentPerformance.h"
#include "StudioAuditionKeyboard.h"
#include "SharedInstrumentControls.h"
#include "StudioKeyboardActivity.h"
#include "Seating/SeatingWorkspace.h"
#include "FilmScoringWorkspace.h"

// Local lifecycle timings contain only stage names, counts and elapsed
// times, not serialized plug-in data or sample paths.
static void workflowDuration(const String& stage,double elapsed)
{
    const auto folder=File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("Studio");
    if(folder.createDirectory().failed())return;
    const auto file=folder.getChildFile("workflow-timing.log");
    if(file.getSize()>256*1024)file.deleteFile();
    file.appendText(Time::getCurrentTime().toISO8601(true)+" | "+stage+" | "
        +String(elapsed,1)+" ms\n");
}
static void workflowTiming(const String& stage,double started)
{
    workflowDuration(stage,Time::getMillisecondCounterHiRes()-started);
}
#if STUDIO_LIFECYCLE_PROBES
namespace tracktion::inline engine
{
using StudioLifecycleCallback=void(*)(const juce::String&,double);
StudioLifecycleCallback setStudioLifecycleCallback(StudioLifecycleCallback);
}
struct StudioLifecycleScope
{
    tracktion::engine::StudioLifecycleCallback previous=tracktion::engine::setStudioLifecycleCallback(&workflowTiming);
    ~StudioLifecycleScope(){tracktion::engine::setStudioLifecycleCallback(previous);}
};
#else
struct StudioLifecycleScope {};
#endif

namespace
{
namespace projectPackage = studio::project;

std::filesystem::path projectPath (const File& file)
{
    return std::filesystem::u8path (file.getFullPathName().toRawUTF8());
}

String cleanProjectName (const File& file)
{
    const auto name = projectPackage::projectName (file.getFileName().toStdString());
    return String::fromUTF8 (name.c_str()).trim();
}

File nativeProjectDestination (const File& requested)
{
    if (requested == File()) return {};
    const auto name = cleanProjectName (requested);
    if (name.isEmpty() || name == "." || name == "..") return {};
    return requested.getSiblingFile (name + ".studio");
}

File defaultStudioProjectsDirectory()
{
    const auto folder = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Studio Projects");
    return folder.createDirectory().wasOk() && folder.isDirectory() ? folder : File();
}

File packageEditRoot (const File& internalEdit)
{
    if (internalEdit.getFileName() != "Session.tracktionedit") return {};
    const auto directory = internalEdit.getParentDirectory();
    const auto root = directory.getParentDirectory();
    return directory.getFileName() == "Project" && root.hasFileExtension ("studio") ? root : File();
}


// Copy the serialized state without rebasing the live Edit. Audio sources and
// alternate takes are the engine's documented source-bearing nodes. All other
// serialized values are preserved, not heuristically rewritten.
projectPackage::Result createProjectCopy (te::Edit& edit, const File& original,
                                         const File& target, bool collectExternal)
{
    const bool packaged = original.hasFileExtension ("studio");
    if (target == original || target.isAChildOf (original) || target.exists())
        return projectPackage::fail ("Choose a new destination outside the original project.");
    for (auto parent = target.getParentDirectory(); parent != parent.getParentDirectory(); parent = parent.getParentDirectory())
        if (parent.hasFileExtension ("studio"))
            return projectPackage::fail ("A Studio package cannot contain another project.");
    if (edit.isSaveInhibited()) return projectPackage::fail ("Finish the active edit operation before copying.");
    edit.getParameterControlMappings().saveToEdit();
    edit.flushState();
    auto snapshot = edit.state.createCopy();
    return projectPackage::create (projectPath (target), [&] (const auto& destination)
    {
        const auto staged = destination.parent_path().parent_path();
        const auto stageFile = File (String::fromUTF8 (destination.string().c_str()));
        const auto finalEditDirectory = target.getChildFile ("Project"); // Explicit directory: final edit does not exist yet.
        if (packaged) projectPackage::copyOwnedAssets (projectPath (original), staged);
        std::map<String, String> mapped;
        const auto fail = [] (String detail) { throw std::runtime_error (detail.toStdString()); };
        const auto rebaseAudio = [&] (const String& source) -> String
        {
            if (source.isEmpty()) { fail ("An audio clip or take has no source. Relink it before copying."); return {}; }
            if (auto existing = mapped.find (source); existing != mapped.end()) return existing->second;
            const auto media = te::SourceFileReference::findFileFromString (edit, source);
            if (! media.existsAsFile()) { fail ("Missing audio: " + source + ". Restore or relink it before copying."); return {}; }
            String newPath;
            if (packaged && media.isAChildOf (original))
            {
                const auto relative = media.getRelativePathFrom (original);
                const auto stagedMedia = staged / std::filesystem::u8path (relative.toRawUTF8());
                if (! projectPackage::ordinaryFile (stagedMedia))
                    fail ("Audio refers to an unsupported internal location: " + media.getFullPathName());
                newPath = target.getChildFile (relative).getRelativePathFrom (finalEditDirectory);
            }
            else if (collectExternal || ! packaged)
            {
                const auto name = Uuid().toString() + "-" + media.getFileName();
                projectPackage::copyMediaFile (projectPath (media), staged / "Audio" / std::filesystem::u8path (name.toRawUTF8()));
                newPath = target.getChildFile ("Audio").getChildFile (name).getRelativePathFrom (finalEditDirectory);
            }
            else newPath = media.getFullPathName();
            mapped.emplace (source, newPath);
            // Different stored references to the same file are harmless; they
            // may be copied twice, never shared by hard link with the original.
            return newPath;
        };
        std::function<void(ValueTree, bool)> visit;
        visit = [&] (ValueTree node, bool inAudio)
        {
            if (node.hasType (te::IDs::EDITCLIP))
                fail ("Nested edit clips need dependency-aware copying. Flatten or remove them before copying.");
            const bool audio = node.hasType (te::IDs::AUDIOCLIP);
            const bool take = inAudio && node.hasType (te::IDs::TAKE);
            if (audio || (take && node.hasProperty (te::IDs::source)))
                node.setProperty (te::IDs::source, rebaseAudio (node.getProperty (te::IDs::source).toString()), nullptr);
            for (int i = 0; i < node.getNumProperties(); ++i)
            {
                const auto key = node.getPropertyName (i);
                if ((audio || take) && key == te::IDs::source) continue;
                const auto value = node.getProperty (key).toString();
                // Current sampler/SoundFont/synth and film readers may store
                // absolute paths in XML/JSON strings. Do not make a copy
                // that silently depends on its source package.
                if (packaged && value.contains (original.getFullPathName() + "/"))
                    fail ("Project-owned asset in unsupported serialized state (" + key.toString() + "). Copy cancelled to protect its reference.");
                if (key.toString() == "picturePath" && value.isNotEmpty()
                    && (! File::isAbsolutePath (value) || ! File (value).existsAsFile()))
                    fail ("Missing or relative scoring video: " + value + ". Relink the picture before copying.");
            }
            for (int i = 0; i < node.getNumChildren(); ++i) visit (node.getChild (i), inAudio || audio);
        };
        visit (snapshot, false);
        if (auto xml = snapshot.createXml()) return xml->writeTo (stageFile);
        return false;
    });
}

// Tracktion normally opens audio inputs during engine construction. Its
// saved JUCE device XML can override the default input-channel count, so
// both the default and restored state must respect macOS authorization.
class StudioPropertyStorage final : public te::PropertyStorage
{
public:
    explicit StudioPropertyStorage (const String& appName) : te::PropertyStorage (appName) {}
    std::unique_ptr<XmlElement> getXmlProperty (te::SettingID setting) override
    {
        auto xml = te::PropertyStorage::getXmlProperty (setting);
       #if JUCE_MAC
        if (setting == te::SettingID::audio_device_setup && xml != nullptr
            && xml->hasTagName ("DEVICESETUP") && ! studio::audioStartup::inputAuthorized())
        {
            if (studio::audioStartup::hasInput (*xml))
                getPropertiesFile().setValue (studio::audioStartup::rememberedInputKey, xml->toString());
            studio::audioStartup::suppressInput (*xml);
        }
       #endif
        return xml;
    }
};

class StudioRecordingBehaviour final : public te::EngineBehaviour
{
public:
    bool shouldOpenAudioInputByDefault() override
    {
       #if JUCE_MAC
        // Never activate a protected input without an existing OS grant.
        // An authorized configuration retains Tracktion's normal default
        // channel counts, including legacy XML with implicit input masks.
        return studio::audioStartup::inputAuthorized();
       #else
        return true;
       #endif
    }

    File getFileForNewAudioRecording (te::Track& track, const String& extension) override
    {
        if (! track.edit.editFileRetriever) return {};
        const auto root = packageEditRoot (track.edit.editFileRetriever());
        if (root == File()) return {}; // Preserve legacy engine naming and location.
        // The transport's start path verifies the package and its directories.
        // Never silently fall back to a recording outside a recognized package.
        return root.getChildFile ("Audio").getChildFile ("Take-" + Uuid().toString())
                   .withFileExtension (extension);
    }
};
}

class StudioPluginWindows final : public ExtendedUIBehaviour
{
public:
    std::function<bool(te::Plugin&)> openNative;

    std::unique_ptr<Component> createPluginWindow (te::PluginWindowState& state) override
    {
        if (auto* request = dynamic_cast<te::Plugin::WindowState*> (&state))
            if (openNative && openNative (request->plugin)) return {};
        return ExtendedUIBehaviour::createPluginWindow (state);
    }
};

static Rectangle<int> displayClientArea (const Component& window, const Displays::Display& display)
{
    auto area = display.userBounds.toNearestInt();
    if (auto* peer = window.getPeer())
        if (const auto frame = peer->getFrameSizeIfPresent())
            frame->subtractFrom (area);
    return area;
}

class MidiMonitorWindow final : public DocumentWindow
{
public:
    MidiMonitorWindow()
        : DocumentWindow ("Studio - MIDI Monitor", studio::colours::canvas, closeButton)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (770, 200, 2200, 1000);
    }

    std::function<void()> onClose;
    std::function<bool(const KeyPress&)> onAppearanceKey;
    bool keyPressed (const KeyPress& key) override
    {
        return (onAppearanceKey && onAppearanceKey (key)) || DocumentWindow::keyPressed (key);
    }
    void closeButtonPressed() override { if (onClose) onClose(); }
};

class ArticulationWindow final : public DocumentWindow
{
public:
    explicit ArticulationWindow (studio::ArticulationPalette& paletteToShow)
        : DocumentWindow ("Studio - Articulations", studio::colours::canvas, closeButton),
          palette (paletteToShow)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (280, 210, 1800, 1200);
        viewport.setScrollBarsShown (true, false);
        viewport.setViewedComponent (&palette, false);
        setContentNonOwned (&viewport, false);
    }

    ~ArticulationWindow() override
    {
        viewport.setViewedComponent (nullptr);
        clearContentComponent();
    }

    void resized() override
    {
        DocumentWindow::resized();
        fitPalette();
    }

    void fitPalette()
    {
        const auto thickness = studio::appearance.scrollbar();
        viewport.setScrollBarThickness (thickness);
        auto width = viewport.getWidth();
        auto height = palette.minimumContentHeight (width);
        if (height > viewport.getHeight())
        {
            width = jmax (1, width - thickness);
            height = palette.minimumContentHeight (width);
        }
        palette.setSize (width, jmax (height, viewport.getHeight()));
    }

    std::function<void()> onClose;
    std::function<bool(const KeyPress&)> onAppearanceKey;
    bool keyPressed (const KeyPress& key) override
    {
        return (onAppearanceKey && onAppearanceKey (key)) || palette.keyPressed (key) || DocumentWindow::keyPressed (key);
    }
    void closeButtonPressed() override { if (onClose) onClose(); }

private:
    studio::ArticulationPalette& palette;
    Viewport viewport;
};

class WorkspaceDivider final : public Component
{
public:
    WorkspaceDivider()
    {
        setMouseCursor (MouseCursor::UpDownResizeCursor);
        setWantsKeyboardFocus (true);
        setTitle ("Resize lower workspace");
        setDescription ("Press Up or Down to resize the lower workspace.");
    }

    std::function<int()> getSize;
    std::function<void(int)> resizePane;

    // The Instrument Editor has a deliberate, fixed Split height. Other
    // lower workspaces continue to use the same draggable/keyboard divider.
    void setResizeLocked (bool shouldLock)
    {
        if (locked == shouldLock) return;
        locked = shouldLock;
        setMouseCursor (locked ? MouseCursor::NormalCursor : MouseCursor::UpDownResizeCursor);
        setWantsKeyboardFocus (! locked);
        if (locked) giveAwayKeyboardFocus();
        setTitle (locked ? "Instrument workspace divider" : "Resize lower workspace");
        setDescription (locked ? "Instrument workspace height is fixed."
                               : "Press Up or Down to resize the lower workspace.");
        repaint();
    }
    bool isResizeLocked() const { return locked; }

    void paint (Graphics& g) override
    {
        g.fillAll (studio::colours::divider);
        if (locked) return; // A divider line, not a misleading drag handle.
        g.setColour (hasKeyboardFocus (false) || isMouseOverOrDragging()
                         ? studio::colours::focus : studio::colours::secondary);
        for (int offset : { -10, -5, 0, 5, 10 })
            g.fillEllipse ((float) (getWidth() / 2 + offset - 1), (float) (getHeight() / 2 - 1), 2.0f, 2.0f);
    }

    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent&) override
    {
        if (! locked) initialSize = getSize();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (! locked) resizePane (initialSize - e.getDistanceFromDragStartY());
    }

    bool keyPressed (const KeyPress& key) override
    {
        if (locked || (key != KeyPress::upKey && key != KeyPress::downKey))
            return false;
        resizePane (getSize() + studio::appearance.px (key == KeyPress::upKey ? 16 : -16));
        return true;
    }

private:
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    int initialSize = 0;
    bool locked = false;
};

class AudioSettingsView final : public Viewport
{
public:
    explicit AudioSettingsView (AudioDeviceManager& manager, bool allowInputs = true)
        : selector (manager, 0, allowInputs ? 512 : 0, 2, 512, false, false, true, true)
    {
        selector.setItemHeight (studio::appearance.control (24));
        setScrollBarThickness (studio::appearance.scrollbar());
        setScrollBarsShown (true, false);
        setViewedComponent (&selector, false);
    }

    ~AudioSettingsView() override { setViewedComponent (nullptr); }

    void resized() override
    {
        Viewport::resized();
        // AudioDeviceSelectorComponent lays out its controls and updates its
        // own height, including when the device or visible tabs change.
        selector.setSize (jmax (1, getWidth() - getScrollBarThickness()), selector.getHeight());
    }

private:
    AudioDeviceSelectorComponent selector;
};

// Searchable reference for controls already implemented in Studio.
// This is display-only: it does not register or alter keyboard commands.
class StudioCommandReference final : public Component
{
public:
    std::function<void(studio::WorkflowCommand)> onRun;
    std::function<bool(studio::WorkflowCommand)> canRun;
    StudioCommandReference()
    {
        addAndMakeVisible (search);
        addAndMakeVisible (results);
        addAndMakeVisible (commands);
        addAndMakeVisible (run);
        commands.setTitle ("Matching Studio commands");
        run.setTooltip ("Run the selected command and close this window.");
        commands.onChange = [this] { updateRun(); };
        run.onClick = [this] { runSelected(); };
        search.onReturnKey = [this] { runSelected(); };
        search.setTextToShowWhenEmpty ("Search commands and shortcuts", studio::colours::secondary);
        search.setColour (TextEditor::backgroundColourId, studio::colours::panel);
        search.onTextChange = [this] { refreshList(); };
        results.setMultiLine (true);
        results.setReadOnly (true);
        results.setScrollbarsShown (true);
        results.setColour (TextEditor::backgroundColourId, studio::colours::canvas);
        refreshList();
    }

    void resized() override
    {
        const auto& m = studio::appearance;
        auto area = getLocalBounds().reduced (m.px (8));
        search.setBounds (area.removeFromTop (m.control (32)));
        area.removeFromTop (m.px (4));
        auto row = area.removeFromTop (m.control (32));
        run.setBounds (row.removeFromRight (jmin (m.span (75), row.getWidth() / 3)).reduced (m.px (2), 0));
        commands.setBounds (row);
        area.removeFromTop (m.px (4));
        results.setBounds (area);
    }

private:
    TextEditor search, results;
    ComboBox commands;
    TextButton run { "Run" };
    void updateRun()
    {
        const int index = commands.getSelectedId() - 1;
        run.setEnabled (onRun != nullptr && isPositiveAndBelow (index, (int) studio::workflowCommands.size())
            && (! canRun || canRun (studio::workflowCommands[(size_t) index].command)));
    }
    void runSelected()
    {
        updateRun();
        if (! run.isEnabled()) return;
        const auto command = studio::workflowCommands[(size_t) (commands.getSelectedId() - 1)].command;
        auto callback = onRun;
        if (auto* dialog = findParentComponentOfClass<DialogWindow>())
            dialog->exitModalState (0);
        // Dispatch after the modal is dismissed, never while it owns focus.
        MessageManager::callAsync ([callback = std::move (callback), command]
        {
            if (callback) callback (command);
        });
    }
public:
    void refreshList()
    {
        const auto query = search.getText().trim();
        const int previous = commands.getSelectedId();
        commands.clear (dontSendNotification);
        int first = 0;
        bool retained = false;
        for (size_t i = 0; i < studio::workflowCommands.size(); ++i)
        {
            const auto& entry = studio::workflowCommands[i];
            if (query.isNotEmpty() && ! (String (entry.label) + " " + entry.keywords).containsIgnoreCase (query))
                continue;
            const int id = (int) i + 1;
            commands.addItem (entry.label, id);
            if (first == 0) first = id;
            retained = retained || previous == id;
            if (canRun) commands.setItemEnabled (id, canRun (entry.command));
        }
        commands.setSelectedId (retained ? previous : first, dontSendNotification);
        commands.setTextWhenNothingSelected ("No matching commands");
        updateRun();
        StringArray lines;
        // Only claim shortcuts implemented in StudioView::keyPressed or
        // enabled by the Piano Roll. Other commands are listed without keys.
        for (const auto& item : std::initializer_list<const char*> {
            "Transport  |  Space  |  Play / Stop",
            "File  |  Command-S  |  Save Project",
            "File  |  Shift-Command-S  |  Save As",
            "Edit  |  Command-Z  |  Undo",
            "Edit  |  Shift-Command-Z  |  Redo",
            "MIDI  |  Command-J  |  Join Selected MIDI Regions",
            "Keyboard  |  Shift-Command-K  |  On-Screen MIDI Keyboard",
            "Track  |  Shift-Command-G  |  Group Selected Tracks",
            "Workspace  |  Command-1  |  Piano Roll",
            "Workspace  |  Command-2  |  Full Mixer",
            "Workspace  |  Command-3  |  Orchestral Stage",
            "Workspace  |  Command-4  |  Film Scoring",
            "Workspace  |  Command-5  |  Instrument Browser",
            "Instrument  |  Command-6  |  Open Selected Instrument",
            "Help  |  Shift-Command-P  |  Find and Run Commands",
            "Inspector  |  Command-I  |  Show / Hide Selected Track Inspector",
            "Piano Roll  |  Delete  |  Delete Selected Notes",
            "Piano Roll  |  Escape  |  Clear Note Selection",
            "Transport  |  Return to Start",
            "Record  |  Capture Recent MIDI",
            "Track  |  Add Instrument / Synth / Sampler / Audio",
            "Mix  |  Selected Track Inspector",
            "View  |  Transport Layout, Size, and Interface Scale",
            "Transport  |  Right-click button or readout  |  Customize Transport",
            "Arrangement  |  Right-click track header  |  Track / Group Actions",
            "Arrangement  |  Right-click MIDI or audio region  |  Region Actions",
            "Window  |  Mixer / Stage / Piano Roll",
            "Instruments  |  Apple Sounds / Apple Effects  |  Browser collection selector",
            "Apple Sounds  |  Apple Sound Bank  |  Host-reported programs after loading AU",
            "Apple Effects  |  Insert Effect  |  Selected audio or instrument track"
        })
            if (query.isEmpty() || String (item).containsIgnoreCase (query))
                lines.add (item);
        results.setText (lines.isEmpty() ? "No matching commands." : lines.joinIntoString ("\n\n"),
                         dontSendNotification);
    }
};

// A compact landing window for existing Studio settings; it does not replace
// or reconfigure the established audio and plug-in systems.
class StudioSettingsHub final : public Component
{
public:
    std::function<void()> openAudio, openPlugins, openMidi, restoreAppearance;
    StudioSettingsHub()
    {
        for (auto* item : { &heading, &detail, &audioInfo, &pluginInfo, &midiInfo, &visualInfo })
            addAndMakeVisible (*item);
        for (auto* button : { &audio, &plugins, &midi, &appearance })
            addAndMakeVisible (*button);
        heading.setText ("Studio Settings", dontSendNotification);
        heading.setFont (FontOptions (18.0f, Font::bold));
        detail.setText ("Existing preferences and diagnostics", dontSendNotification);
        audioInfo.setText ("Audio output, input and stereo channels", dontSendNotification);
        pluginInfo.setText ("Audio Unit inventory and scanning", dontSendNotification);
        midiInfo.setText ("MIDI devices and activity", dontSendNotification);
        visualInfo.setText ("Restore interface and text sizing", dontSendNotification);
        for (auto* label : { &detail, &audioInfo, &pluginInfo, &midiInfo, &visualInfo })
            label->setColour (Label::textColourId, studio::colours::secondary);
        audio.onClick = [this] { if (openAudio) openAudio(); };
        plugins.onClick = [this] { if (openPlugins) openPlugins(); };
        midi.onClick = [this] { if (openMidi) openMidi(); };
        appearance.onClick = [this] { if (restoreAppearance) restoreAppearance(); };
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        heading.setBounds (area.removeFromTop (32));
        detail.setBounds (area.removeFromTop (34));
        area.removeFromTop (8);
        const auto place = [&] (TextButton& button, Label& label)
        {
            auto row = area.removeFromTop (54);
            button.setBounds (row.removeFromLeft (152).reduced (2, 8));
            label.setBounds (row.reduced (10, 6));
        };
        place (audio, audioInfo);
        place (plugins, pluginInfo);
        place (midi, midiInfo);
        place (appearance, visualInfo);
    }
private:
    Label heading, detail, audioInfo, pluginInfo, midiInfo, visualInfo;
    TextButton audio { "Audio..." }, plugins { "Plug-ins..." },
               midi { "MIDI Monitor..." }, appearance { "Reset Appearance" };
};

class StudioView final : public Component, public FileDragAndDropTarget, private Timer
{
public:
   #if STUDIO_SPATIAL_TESTS
    int runInterfaceReview (const File& output);
    int runNativeProjectReview();
    int runInstrumentWorkspaceReview (const File& output);
    int runAdaptiveWorkspaceReview (const File& output);
    int runSeatingProjectReview (const File& output);
    int runTrackAutomationReview();
    int runUnifiedStageReview (const File& output);
    int runFilmScoringReview (const File& output);
   #if JUCE_MAC
    int runDlsPlaybackReview();
   #endif
   #endif

    explicit StudioView (bool showWelcome = true)
    {
        setLookAndFeel (&style);
        LookAndFeel::setDefaultLookAndFeel (&style);
        studio::spatial::registerPlugins (engine);
        studio::fx::registerPlugins (engine);
        studio::sampler::registerPlugin (engine);
        studio::synth::registerPlugin (engine);
        studio::soundfont::registerPlugin (engine);
        studio::obsidian::registerPlugin(engine);
        auto& prefs = engine.getPropertyStorage().getPropertiesFile();
        recoveryMinutes = jlimit (0, 60, prefs.getIntValue ("studio.recovery.minutes", 5));
        recoveryRetention = jlimit (1, 50, prefs.getIntValue ("studio.recovery.versions", 10));
        studio::appearance.set (prefs.getIntValue ("studio.interfaceScale", 100),
                                prefs.getIntValue ("studio.textScale", 100));
        followSelectedMidi = prefs.getBoolValue ("studio.midiFollowSelection", true);
        inspectorOpen = prefs.getBoolValue ("studio.inspectorOpen", false);
        showRoomReturnTrack = prefs.getBoolValue ("studio.showRoomReturnTrack", false);
        inspectorWidth = jlimit(205,510,prefs.getIntValue ("studio.inspectorWidth", 375));
        libraryWidth = jlimit(180,520,prefs.getIntValue("studio.libraryWidth",320));
        keyboardPreferredHeight = prefs.getIntValue("studio.keyboardHeight",0);
        if(keyboardPreferredHeight!=0)keyboardPreferredHeight=jlimit(100,300,keyboardPreferredHeight);
        autoInterfaceScale = prefs.getBoolValue("studio.autoInterfaceScale", !prefs.containsKey("studio.interfaceScale"));
        workspaceProfileOverride = static_cast<studio::WorkspaceProfile>(jlimit(0,4,prefs.getIntValue("studio.workspaceProfile",0)));
        showTransportCycle = prefs.getBoolValue ("studio.transportCycle", true);
        showTransportClick = prefs.getBoolValue ("studio.transportClick", true);
        showTransportElapsed = prefs.getBoolValue ("studio.transportElapsed", true);
        showTransportTempo = prefs.getBoolValue ("studio.transportTempo", true);
        showTransportMeter = prefs.getBoolValue ("studio.transportMeter", true);
        showTransportCapture = prefs.getBoolValue ("studio.transportCapture", true);
        keyboardDocked = prefs.getBoolValue ("studio.keyboardDocked", false);
        keyboardPreferredDocked = prefs.getBoolValue ("studio.keyboardPreferredDocked",
                                                     prefs.getBoolValue ("studio.keyboardDocked", true));
        transportSize = jlimit (0, 2, prefs.getIntValue ("studio.transportSize", 1));
        workspaceHeight = studio::appearance.px (workspaceHeight);
        railViewport.setViewedComponent (&railContent, false);
        railViewport.setScrollBarsShown (true, false);
        addAndMakeVisible (railViewport);
        workspaceViewport.setViewedComponent (&workspaceBody, false);
        workspaceViewport.setScrollBarsShown (true, false);
        addChildComponent (workspaceViewport);
        addAndMakeVisible (viewButton);
        addAndMakeVisible (inspectorButton);
        for (size_t i = 0; i < studio::activities.size(); ++i)
        {
            auto& button = activityButtons[i];
            const auto entry = studio::activities[i];
            addChildComponent (button);
            button.setButtonText (entry.label);
            button.setTitle (String ("Workspace: ") + entry.label);
            button.setTooltip (entry.help);
            button.onClick = [this, entry] { selectActivity (entry.activity); };
        }
        addChildComponent (activityMenuButton);
        activityMenuButton.setTitle ("Musical workspaces");
        activityMenuButton.setTooltip ("Choose Compose, Perform, Record, Design, Mix or Score.");
        activityMenuButton.onClick = [this]
        {
            PopupMenu menu;
            populateActivityMenu (menu);
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&activityMenuButton));
        };
        updateActivityControls();
        inspectorButton.setTooltip ("Toggle the selected-track Inspector on the right");
        inspectorButton.setTitle ("Selected-track Inspector");
        inspectorButton.onClick = [this] { setInspectorOpen (! inspectorOpen); };
        addChildComponent (inspectorDrawer);
        inspectorDrawer.onClose = [this] { setInspectorOpen (false); };
        inspectorDrawer.onWidthChanged = [this] (int width)
        {
            inspectorWidth = jlimit(205,510,roundToInt(width*100.0/studio::appearance.interfacePercent()));
            engine.getPropertyStorage().getPropertiesFile().setValue ("studio.inspectorWidth", inspectorWidth);
            resized();
        };
        addChildComponent (projectMenu);
        addChildComponent (trackMenu);
        addChildComponent (dockMenu);
        addAndMakeVisible (performanceMode);
        performanceMode.addItemList ({ "Performance", "Articulations only", "Workspace hidden" }, 1);
        performanceMode.setTitle ("Lower workspace presentation");
        performanceMode.setSelectedId (jlimit (1, 3, prefs.getIntValue ("studio.performanceMode", 1)), dontSendNotification);
        performanceMode.onChange = [this] { applyPerformanceMode(); };
        viewButton.onClick = [this] { showViewOptions(); };
        projectMenu.onClick = [this]
        {
            showCommandMenu (projectMenu, { &newProject, &openProject, &saveProject, &saveAsProject,
                                           &audioSettings, &plugins, &importMidi, &exportMidi, &exportWav });
        };
        trackMenu.onClick = [this]
        {
            showCommandMenu (trackMenu, { &addMidi, &addSynthTrack, &addSamplerTrack, &addAudio, &addMidiClip, &importAudio, &regionActions });
        };
        dockMenu.onClick = [this]
        {
            if (collapsedDockLinks && contextLinks()[2].destination != Workspace::closed)
                showCommandMenu (dockMenu, { &workspaceLinks[0], &workspaceLinks[1], &workspaceLinks[2],
                                             &compactButton, &splitButton, &expandedButton, &closeWorkspace });
            else if (collapsedDockLinks)
                showCommandMenu (dockMenu, { &compactButton, &splitButton, &expandedButton, &closeWorkspace,
                                             &workspaceLinks[0], &workspaceLinks[1] });
            else
                showCommandMenu (dockMenu, { &compactButton, &splitButton, &expandedButton, &closeWorkspace });
        };
        setWantsKeyboardFocus (true);
        for (auto* control : { &newProject, &openProject, &saveProject, &saveAsProject,
                               &audioSettings, &plugins, &addMidi, &addAudio, &importAudio })
            addAndMakeVisible (*control);
        for (auto* button : { &rewind, &play, &stop, &record, &cycleButton, &clickButton })
        {
            addAndMakeVisible (*button);
            button->onContextMenu = [this] { showTransportOptions(); };
        }
        for (auto* readout : { &bars, &position, &tempo, &meter })
            readout->onContextMenu = [this] { showTransportOptions(); };
        addChildComponent (performance);
        addChildComponent (universalStrip);
        configureUniversalSurface(universalStrip);
        addChildComponent (articulationStrip);
        performance.onOpenEditor = [this] (te::Plugin& plugin)
        {
            // A repeated Detailed Editor click closes the same native editor.
            // Keep the instrument and playback running; this is only a view toggle.
            if (studio::isNativeInstrument (plugin) && instrumentWorkspace.getPlugin() == &plugin)
            {
                if (instrumentWorkspace.isFloating())
                {
                    instrumentWorkspace.setFloating (false);
                    showWorkspace (Workspace::closed);
                    return;
                }
                if (workspace == Workspace::instrumentEditor)
                {
                    showWorkspace (Workspace::closed);
                    return;
                }
            }
            if (! showNativeInstrument (plugin) && ! showAtelierInstrument (plugin))
                plugin.showWindowExplicitly();
        };
        articulationStrip.onManage = [this]
        {
            if (auto* native = articulation.nativeGroupInstrument(); native != nullptr && showNativeInstrument (*native))
            { if (auto* editor = instrumentWorkspace.getEditor()) editor->restoreView ("4"); return; }
            if (articulationWindow != nullptr) articulationWindow->toFront (true);
            else
            {
                if (dockMode == DockMode::compact) setDockMode (DockMode::split);
                showWorkspace (Workspace::articulations);
            }
        };
        cycleButton.onClick = [this] { music.toggleCycle(); timerCallback(); };
        clickButton.onClick = [this] { music.toggleClick(); timerCallback(); };
        clickButton.onContextMenu = [this] { music.promptClickSettings(); };
        clickButton.setTooltip ("Toggle metronome; right-click for sound settings");
        tempo.onClick = [this] { music.promptTempoAtPlayhead(); };
        meter.onClick = [this] { music.promptMeterAtPlayhead(); };
        tempo.setTooltip ("Edit the tempo event at the playhead while stopped");
        meter.setTooltip ("Edit the time signature at the current bar while stopped");
        addAndMakeVisible (music);
        addAndMakeVisible (transportOptions);
        addChildComponent (samplerTransportOpen);
        samplerTransportOpen.setTooltip ("Open the selected sampler instrument");
        samplerTransportOpen.onClick = [this]
        {
            auto* track = workflowTrack();
            if (track != nullptr && samplerTransportPlugin.get() == studio::findInstrument (*track)
                && samplerTransportPlugin != nullptr)
                if (showNativeInstrument (*samplerTransportPlugin))
                    if (auto* editor = instrumentWorkspace.getEditor()) editor->restoreView ({});
        };
        addAndMakeVisible (flashbackButton);
        addAndMakeVisible (keyboardButton);
        keyboardButton.setTooltip ("Show or hide the MIDI keyboard (Shift-Command-K); Dock/Float in View menu");
        keyboardButton.onClick = [this] { toggleAuditionKeyboard(); };
        flashbackButton.setTooltip ("Capture MIDI - recover recent unrecorded MIDI on the selected track");
        flashbackButton.onClick = [this] { captureFlashbackMidi(); };
        transportOptions.setTooltip ("Customize the visible transport controls and LCD readouts");
        transportOptions.onClick = [this] { showTransportOptions(); };
        music.onTimelineChanged = [this] { repaint (rulerRow); };
        addAndMakeVisible (regionActions);
        regionActions.setTooltip ("Split, duplicate, copy or paste selected arrangement regions");
        regionActions.onClick = [this] { showRegionActions(); };

        addAndMakeVisible (automationButton);
        automationButton.setTooltip ("Show automation (A). Shift-drag to draw, Alt for free positioning.");
        automationButton.setTitle ("Show automation");
        automationButton.onClick = [this] { showAutomation (! automationButton.getToggleState()); };
        addAndMakeVisible (arrangementZoomOut);
        addAndMakeVisible (arrangementZoomIn);
        arrangementZoomOut.setTooltip ("Zoom out in the arrangement timeline");
        arrangementZoomIn.setTooltip ("Zoom in on the arrangement playhead");
        arrangementZoomOut.onClick = [this] { zoomArrangement (1.25); };
        arrangementZoomIn.onClick = [this] { zoomArrangement (1.0 / 1.25); };

        addAndMakeVisible (monitorButton);
        for (auto* indicator : { &resources.audio, &resources.ram, &resources.dropouts })
            addAndMakeVisible (*indicator);
        workspaceBody.addChildComponent (resources);
        workspaceBody.addChildComponent (filmWorkspace);
        workspaceViewport.onScroll = [this] { fitDockedPicture(); };
        filmWorkspace.canRenderAudio = [this] { return canStartAudioExport() && bounce == nullptr; };
        workspaceBody.addChildComponent (instrumentWorkspace);
        static_cast<StudioPluginWindows&> (engine.getUIBehaviour()).openNative = [this] (te::Plugin& plug)
        {
            return showSpatialEffect (plug) || showNativeInstrument (plug);
        };
        instrumentWorkspace.onLayout = [this] { resized(); };
        instrumentWorkspace.onExpand = [this] { setDockMode (DockMode::expanded); };
        instrumentWorkspace.onDock = [this]
        {
            if (instrumentWorkspace.isAtelier())
            {
                // The full Audio Unit window returns to the performance
                // Inspector, never steals the lower production workspace.
                if (workspace == Workspace::instrumentEditor)
                    showWorkspace (Workspace::closed);
                setInspectorOpen (true);
                return;
            }
            if (dockMode == DockMode::compact) setDockMode (DockMode::split);
            showWorkspace (Workspace::instrumentEditor);
        };
        instrumentWorkspace.onPreferenceChange = [this] { rememberInstrumentWorkspace(); };
        instrumentWorkspace.onArticulations = [this] (te::EditItemID id)
        {
            if (auto* target = trackById (id))
            {
                selection.selectOnly (target);
                if (dockMode == DockMode::compact) setDockMode (DockMode::split);
                showWorkspace (Workspace::articulations);
            }
        };
        instrumentWorkspace.onStage = [this] (te::EditItemID id)
        {
            if (auto* target = trackById (id))
            {
                selection.selectOnly (target);
                if (dockMode == DockMode::compact) setDockMode (DockMode::split);
                showWorkspace (Workspace::stage);
            }
        };
        workspaceBody.addChildComponent (articulation);
        workspaceBody.addChildComponent (spatialWorkspace);
        spatialWorkspace.onExpandStage = [this] { setDockMode (DockMode::split); };
        spatialWorkspace.setFloatAction ([this] { showFloatingStage(); });
       #if JUCE_MAC
        addChildComponent (seatingWorkspace);
        spatialWorkspace.onOpenSeating = [this]
        {
            showWorkspace (Workspace::orchestraSeating);
            setDockMode (DockMode::expanded);
        };
       #endif
        spatialWorkspace.onLayoutChange = [this] { resized(); };
        spatialWorkspace.onSelectTrack = [this] (te::EditItemID id)
        {
            if (auto* track = trackById (id)) selection.selectOnly (track);
        };
        articulation.onToggleDock = [this] { toggleArticulationDock(); };
        articulation.onStatus = [this] (const String& status) { message.setText (status, dontSendNotification); };
        articulation.onLayoutChange = [this]
        {
            if (articulationWindow != nullptr)
                articulationWindow->fitPalette();
            else
                resized();
        };
        spatialWorkspace.onOpenRoomMixer = [this] (te::EditItemID id)
        {
            if (auto* track = trackById (id))
            {
                selection.selectOnly (track);
                if (dockMode == DockMode::compact) dockMode = DockMode::split;
                showWorkspace (Workspace::mix);
            }
        };
        resources.onOpen = [this]
        {
            if (dockMode == DockMode::compact) dockMode = DockMode::split;
            showWorkspace (Workspace::resources);
        };
        addAndMakeVisible (retryAriaButton);
        addAndMakeVisible (confirmAriaButton);
        addChildComponent (ariaReviewNotice);
        ariaReviewNotice.setText ("ARIA CHECK  |  Play the restored instrument, then confirm to save.",
                                 dontSendNotification);
        ariaReviewNotice.setFont (FontOptions (12.0f, Font::bold));
        ariaReviewNotice.setColour (Label::textColourId, studio::colours::warning);
        ariaReviewNotice.setJustificationType (Justification::centredLeft);
        ariaReviewNotice.setTooltip ("When reopening an ARIA project, play the instrument to check its samples, "
                                     "then click Confirm ARIA to unlock saving. Retry ARIA reloads the original AU state.");
        retryAriaButton.onClick = [this] { retryAriaRestoration(); };
        confirmAriaButton.onClick = [this]
        {
            if (! ariaReviewPending)
                return;
            ariaReviewPending = false;
            autoAriaRetryPending = false;
            writeRestoreLog ("User confirmed instrument state; project may now be saved.");
            message.setText ("ARIA state confirmed. Save is enabled.", dontSendNotification);
            resized();
        };
        workspaceBody.addChildComponent (monitor);
        monitorButton.onClick = [this]
        {
            if (monitorWindow != nullptr && monitorWindow->isVisible())
            {
                monitorWindow->toFront (true);
                return;
            }
            showWorkspace (workspace == Workspace::midi ? Workspace::closed : Workspace::midi);
        };
        for (const auto& item : railItems())
        {
            railContent.addAndMakeVisible (*item.button);
            item.button->onClick = [this, destination = item.destination] { toggleWorkspace (destination); };
        }
        articulationsButton.onClick = [this]
        {
            if (articulationWindow != nullptr)
                articulationWindow->toFront (true);
            else
            {
                if (dockMode == DockMode::compact) dockMode = DockMode::split;
                toggleWorkspace (Workspace::articulations);
            }
        };
        // Personal navigation is separate from production workspaces.
        railContent.addAndMakeVisible (deskButton);
        railContent.addAndMakeVisible (journalButton);
        railContent.addAndMakeVisible (ostinatoButton);
        ostinatoButton.setTooltip ("Open Ostinato Engine");
        ostinatoButton.onClick = [this] { showOstinato(); };
        deskButton.setTooltip ("Return to the Composer's Desk without closing your project");
        journalButton.setTooltip ("Open the Composer's Journal without leaving your project");
        deskButton.onClick = [this] { openComposerDesk(); };
        journalButton.onClick = [this] { openComposerJournal(); };
        stageButton.setTooltip ("Orchestral Stage | Acoustic Space, Microphones and Arrangement Reference");
        instrumentsButton.setTooltip ("Instrument browser | Open the selected instrument from its own editor");
        addAndMakeVisible (closeWorkspace);
        closeWorkspace.onClick = [this]
        {
            performanceMode.setSelectedId ((int) studio::PerformanceMode::hidden, dontSendNotification);
            applyPerformanceMode();
        };
        for (const auto& item : dockItems())
        {
            addAndMakeVisible (*item.button);
            item.button->onClick = [this, mode = item.mode] { setDockMode (mode); };
        }
        addChildComponent (workspaceSummary);
        addChildComponent (browser);
        browser.onClose = [this] { setLibraryOpen (false); };
        browser.onWidthChanged = [this] (int width)
        {
            libraryWidth=jlimit(180,520,roundToInt(width*100.0/studio::appearance.interfacePercent()));
            engine.getPropertyStorage().getPropertiesFile().setValue("studio.libraryWidth",libraryWidth);
            resized();
        };
        workspaceBody.addChildComponent (channelInspector);
        workspaceBody.addChildComponent (mixer);
        configureInstrumentWorkflow();
        for (size_t index = 0; index < workspaceLinks.size(); ++index)
        {
            auto& link = workspaceLinks[index];
            addChildComponent (link);
            link.onClick = [this, index]
            {
                if (contextLinks()[index].destination == Workspace::channel)
                {
                    setInspectorOpen (true);
                    return;
                }
                const auto destination = contextLinks()[index].destination;
                if (dockMode == DockMode::compact && (destination == Workspace::rooms || destination == Workspace::microphones))
                    setDockMode (DockMode::split);
                showWorkspace (destination);
                if (workspaceLinks[index].isVisible())
                    workspaceLinks[index].grabKeyboardFocus();
                else
                    viewButton.grabKeyboardFocus();
            };
        }
        workspaceSummary.setColour (Label::textColourId, studio::colours::secondary);
        addAndMakeVisible (workspaceDivider);
        workspaceDivider.getSize = [this] { return workspacePanel.getHeight(); };
        workspaceDivider.resizePane = [this] (int size)
        {
            if (isWorkspaceDividerLocked())
                return;
            const int nextHeight = jlimit (jmin (studio::appearance.px (minimumSplitHeight), splitLimit), splitLimit, size);
            if (dockMode != DockMode::split)
            {
                workspaceHeight = nextHeight;
                setDockMode (DockMode::split);
            }
            else if (workspaceHeight != nextHeight)
            {
                workspaceHeight = nextHeight;
                // Split is already selected: setDockMode intentionally skips
                // re-layout in that case, but every pointer drag must relayout.
                resized();
            }
        };
        addAndMakeVisible (addTrackButton);
        addAndMakeVisible (removeTrackButton);
        addTrackButton.setTooltip ("Add instrument, sampler, synth or audio track");
        removeTrackButton.setTooltip ("Track actions, including Delete (protected tracks cannot be removed)");
        addTrackButton.onClick = [this] { showAddTrackMenu(); };
        removeTrackButton.onClick = [this]
        {
            if (! canEditRegions()) return;
            if (auto* track = workflowTrack())
            {
                PopupMenu menu;
                populateTrackEditMenu (menu, *track, false);
                menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&removeTrackButton));
            }
        };
        addAndMakeVisible (trackOptions);
        trackOptions.setTooltip ("Rename, duplicate, move or delete the selected track");
        trackOptions.onClick = [this]
        {
            PopupMenu menu;
            if (auto* folder = selectedFolder())
                populateFolderEditMenu (menu, *folder);
            else if (auto* track = workflowTrack())
                populateTrackEditMenu (menu, *track);
            else
                menu.addSectionHeader ("Select a track or folder in the arrangement first");
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&trackOptions));
        };
        monitor.onToggleDock = [this] { toggleMonitorDock(); };

        addChildComponent (keyboardDivider);
        keyboardDivider.setTitle("Resize docked keyboard");
        keyboardDivider.setDescription("Drag or press Up or Down to resize the keyboard.");
        keyboardDivider.getSize=[this]{return keyboardDockSurround.getHeight();};
        keyboardDivider.resizePane=[this](int height)
        {
            keyboardPreferredHeight=jlimit(100,300,roundToInt(height*100.0/studio::appearance.interfacePercent()));
            engine.getPropertyStorage().getPropertiesFile().setValue("studio.keyboardHeight",keyboardPreferredHeight);
            resized();
        };
        addChildComponent (keyboardDockSurround);
        addChildComponent (dockedKeyboard);
        dockedKeyboard.setDocked (true);
        const SafePointer<StudioView> keyboardHost (this);
        dockedKeyboard.onToggleDock = [keyboardHost]
        {
            // Defer changing the component hierarchy until after the click.
            MessageManager::callAsync ([keyboardHost]
            {
                if (keyboardHost != nullptr) keyboardHost->setKeyboardDocked (false);
            });
        };
        dockedKeyboard.onHide = [keyboardHost]
        {
            MessageManager::callAsync ([keyboardHost]
            {
                if (keyboardHost != nullptr) keyboardHost->hideAuditionKeyboard();
            });
        };
        if (keyboardDocked)
        {
            // Restore the persisted dock with the same live-MIDI routing as a manual dock.
            keyboardDocked = false;
            setKeyboardDocked (true);
        }
        addAndMakeVisible (timeline);
        timeline.setScrollBarsShown (true, false);
        workspaceBody.addChildComponent (audioEditor);
        audioEditor.onCommand = [this] (auto command, auto id, auto range)
        {
            performAudioEditorCommand (command, id, range);
        };
        workspaceBody.addChildComponent (piano);
        piano.setVisible (false);
        piano.onMidiChanged = [this] { if (editor != nullptr) editor->repaint(); };
        piano.onArticulationStatus=[this](const String& status){message.setText(status,dontSendNotification);};
        piano.performanceProfile=[this](te::MidiClip& clip){return performanceProfileFor(clip);};
        piano.canWritePerformance=[this]{return canEditRegions()&&edit&&!edit->getTransport().isPlaying()&&!edit->getTransport().isRecording()&&!chaseStarting&&!performanceWrite;};
        piano.onNoteDrawn = [this] (te::MidiClip& clip, te::BeatPosition beat, int pitch)
        {
            if (! articulation.isShowing() && ! articulationStrip.isShowing()) return;
            articulation.refresh (workflowTrack(), &clip, canEditRegions());
            articulation.writeForDrawnNote (clip, beat, pitch);
            articulationStrip.refresh();
        };
        piano.onControllerLayout = [this] { resized(); };
        for (auto* label : { &title, &message, &trackDetails, &workspaceTitle })
            addAndMakeVisible (*label);
        for (auto* readout : { &bars, &position, &tempo, &meter })
        {
            addAndMakeVisible (*readout);
            readout->setValue ("-");
        }
        title.setFont (FontOptions (15.0f, Font::bold));
        for (auto* label : { &message, &trackDetails, &workspaceSummary })
        {
            label->setFont (FontOptions (13.0f));
            label->setMinimumHorizontalScale (1.0f);
        }
        title.setText ("Studio 0.2", dontSendNotification);
        workspaceTitle.setFont (FontOptions (15.0f, Font::bold));
        message.setColour (Label::textColourId, studio::colours::secondary);
        trackDetails.setColour (Label::textColourId, studio::colours::secondary);
        rewind.setTooltip ("Return to project start");
        zoom.setTitle ("Timeline zoom");
        addAndMakeVisible (zoom);
        zoom.addItem ("10 seconds", 1);
        zoom.addItem ("30 seconds", 2);
        zoom.addItem ("60 seconds", 3);
        zoom.addItem ("180 seconds", 4);
        zoom.addItem ("Fit project", 5);
        zoom.addItem ("Custom zoom", 6);
        zoom.setSelectedId (2);
        zoom.onChange = [this]
        {
            if (editor != nullptr)
            {
                if (zoom.getSelectedId() == 6)
                    return;
                constexpr double spans[] { 10, 30, 60, 180 };
                auto& view = editor->getEditViewState();
                view.viewX1 = 0s;
                const double seconds = zoom.getSelectedId() == 5
                    ? jmax (10.0, edit->getLength().inSeconds() * 1.05)
                    : spans[jlimit (1, 4, zoom.getSelectedId()) - 1];
                view.viewX2 = te::TimePosition::fromSeconds (seconds);
                repaint();
            }
        };

        newProject.onClick = [this] { chooseProject (true); };
        openProject.onClick = [this] { chooseProject (false); };
        saveProject.onClick = [this] { saveWithFeedback(false); };
        saveAsProject.onClick = [this] { chooseSaveAs(); };
        audioSettings.onClick = [this] { showAudioSettings(); };
        plugins.onClick = [this] { showPlugins(); };
        rewind.onClick = [this]
        {
            if (edit != nullptr && ! busy && studio::transportSettled (*edit))
            {
                piano.silencePreview();
                edit->getTransport().setPosition (0s);
            }
        };
        play.onClick = [this]
        {
            stopOstinato("Audition stopped for arrangement playback.");
            piano.silencePreview();
            if (edit != nullptr && ! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording())
                startWithPerformanceChase();
        };
        stop.setTooltip ("Stop playback or keep the current recording");
        stop.onClick = [this]
        {
            spatialEffectWindow.reset();
            reverbWindow.reset();
        convolutionWindow.reset();
        stopOstinato("Audition stopped.");
            if (edit == nullptr) return;
            if(chaseStarting){cancelPerformanceChase();return;}
            if (edit->getTransport().isRecording())
                toggleRecordKeepingTake();
            else if (edit->getTransport().isPlaying())
            {
                piano.silencePreview();
                EngineHelpers::togglePlay (*edit);
            }
        };
        record.onClick = [this] { toggleRecordKeepingTake(); };
        addMidi.onClick = [this]
        {
            PopupMenu menu;
            const Component::SafePointer<StudioView> safe (this);
            menu.addItem ("Add Instrument", [safe] { if (safe != nullptr) safe->addTrack ("Instrument"); });
            menu.addItem ("Add Synth", canInsertPlugin(), false, [safe]
            {
                if (safe != nullptr && safe->browser.loadSynth) safe->browser.loadSynth ("analog", true);
            });
            menu.addItem ("Add Sampler", canInsertPlugin(), false, [safe]
            {
                if (safe != nullptr && safe->browser.loadSampler) safe->browser.loadSampler (true);
            });
            menu.addSeparator();
            menu.addItem ("New Submix Group...", [safe]
            {
                if (safe != nullptr) safe->createGroupDialog (false);
            });
            menu.addItem ("Group Selected Tracks...", [safe]
            {
                if (safe != nullptr) safe->createGroupDialog (true);
            });
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (addMidi.isVisible() ? &addMidi : &trackMenu));
        };
        addSynthTrack.onClick = [this] { if (browser.loadSynth) browser.loadSynth ("analog", true); };
        addSamplerTrack.onClick = [this] { if (browser.loadSampler) browser.loadSampler (true); };
        addAndMakeVisible (addMidiClip);
        addMidiClip.onClick = [this] { createMidiClip(); };
        addAudio.onClick = [this] { createTrackFromMenu (4); };
        importAudio.onClick = [this] { chooseAudio(); };
        importMidi.onClick = [this] { chooseMidiImport(); };
        exportMidi.onClick = [this] { chooseMidiExport(); };
        exportWav.onClick = [this] { chooseWavExport(); };

        message.setText ("Create or open a project to begin.", dontSendNotification);
        addChildComponent (environmentWelcome);
        environmentWelcome.onNewProject = [this] (studio::environments::TemplateId id) { chooseProject (true, id); };
        environmentWelcome.onOpenProject = [this] { chooseProject (false); };
        environmentWelcome.onContinue = [this] { grabKeyboardFocus(); };
        environmentWelcome.onOpenRecent = [this] (const File& file) { queueDocumentOpen (file); };
        environmentWelcome.onCustomTemplate = [this] (const File& file) { createFromCustomTemplate (file); };
        setSize (1024, 640);
        applyTheme (prefs.getIntValue ("studio.theme", 0), false);
        applyAppearance (studio::appearance.interfacePercent(), studio::appearance.textPercent(), false);
        showWorkspace (Workspace::closed);
        setInspectorOpen (inspectorOpen, false);
        ensureStereoOutputGroup();
        timerCallback();
        startTimerHz (24);
        if (showWelcome && environmentWelcome.showAtLaunch()) environmentWelcome.open (true);
    }

    ~StudioView() override
    {
        const auto shutdownStarted=Time::getMillisecondCounterHiRes();
        stopOstinato("Audition stopped.");
        if(ostinatoWindow)ostinatoWindow->setLookAndFeel(nullptr);
        ostinatoWindow.reset();
        cancelPerformanceChase();
        releaseUniversalNote();
        universalWindow.reset();
        designerWindow.reset();
        designerLearnInput.detach();
        if (monitorWindow != nullptr)
        {
            monitorWindow->clearContentComponent();
            monitorWindow->setLookAndFeel (nullptr);
        }
        monitor.setCaptureOpen (false);
        audioEditor.setClip (nullptr);
        piano.setClip (nullptr);
        timeline.setViewedComponent (nullptr);
        stopTimer();
        clearSamplerTransport();
        if(projectLoadingWindow!=nullptr)projectLoadingWindow.deleteAndZero();
        if(projectSavingWindow!=nullptr)projectSavingWindow.deleteAndZero();
        projectLoad.reset();
        if (bounceWindow != nullptr)
            bounceWindow.deleteAndZero();
        bounce.reset();
        pendingPlugin.reset();
        keyboardInputActivity.detach();
        dockedKeyboard.releaseNotes();
        dockedKeyboard.clearActivity();
        if (midiKeyboardWindow != nullptr)
        {
            midiKeyboardWindow->panel.releaseNotes();
            midiKeyboardWindow->panel.clearActivity();
            midiKeyboardWindow->panel.send = {};
            midiKeyboardWindow->setLookAndFeel (nullptr);
            midiKeyboardWindow.reset();
        }
        if (edit != nullptr) midiFocus.release (edit.get());
        rememberInstrumentWorkspace();
        performance.clear();
        instrumentWorkspace.clear();
        static_cast<StudioPluginWindows&> (engine.getUIBehaviour()).openNative = {};
        channelInspector.setEdit (nullptr);
        inspectorDrawer.setEdit (nullptr);
        mixer.setEdit (nullptr);
        resources.setEdit (nullptr);
        stageWindow.reset();
        spatialWorkspace.setEdit (nullptr);
        filmWorkspace.setEdit (nullptr);
       #if JUCE_MAC
        seatingWorkspace.setEdit (nullptr);
       #endif
        articulation.setContext (nullptr);
        if (articulationWindow != nullptr)
        {
            rememberArticulationWindow();
            articulationWindow->setLookAndFeel (nullptr);
        }
        articulationWindow.reset();
        // Release selection and row-held EditItem references while the Edit
        // is still alive, rather than relying on reverse member destruction.
        selection.deselectAll();
        editor.reset();
        music.setEdit (nullptr);
        workspaceViewport.onScroll = {};
        workspaceViewport.setViewedComponent (nullptr);
        railViewport.setViewedComponent (nullptr);
        LookAndFeel::setDefaultLookAndFeel (nullptr);
        setLookAndFeel (nullptr);
        workflowTiming("Close: detach Studio views and workers",shutdownStarted);
    }

    void setWelcomeWindowHandler (std::function<void(bool)> handler)
    {
        environmentWelcome.onWelcomeVisibility = std::move (handler);
        if (environmentWelcome.isVisible() && environmentWelcome.onWelcomeVisibility)
            environmentWelcome.onWelcomeVisibility (true);
    }

    void openComposerDesk()
    {
        if (busy || (edit && edit->getTransport().isRecording())) return;
        if (! environmentWelcome.closeStudioJournal()) return;
        environmentWelcome.open (false);
    }

    void openComposerJournal()
    {
        if (busy || (edit && edit->getTransport().isRecording())) return;
        environmentWelcome.openJournalInStudio (*this);
    }

    void showStartupWelcome()
    {
        if (! directDocumentRequested && edit == nullptr && pendingDocument == File()
            && ! externalOpenInProgress && environmentWelcome.showAtLaunch())
            environmentWelcome.open (true);
    }

    void queueDocumentOpen (const File& file)
    {
        if (! studio::documents::supported (file)) return;
        directDocumentRequested = true;
        if (edit && projectDocument == file && ! externalOpenInProgress)
        {
            environmentWelcome.dismiss();
            return;
        }
        if (file == pendingDocument || file == openingDocument) return;
        // A single-edit DAW must not cycle through several Finder selections
        // or replace the first queued request without the user's knowledge.
        if (pendingDocument != File() || externalOpenInProgress)
        {
            message.setText ("Another project open is pending. Open the additional project again when ready.", dontSendNotification);
            return;
        }
        pendingDocument = file;
        message.setText ("Open requested: " + file.getFileName(), dontSendNotification);
    }

    bool isInterestedInFileDrag (const StringArray& files) override
    {
        for (const auto& path : files)
            if (File::isAbsolutePath (path) && studio::documents::supported (File (path))) return true;
        return false;
    }

    void filesDropped (const StringArray& files, int, int) override
    {
        for (const auto& path : files)
            if (File::isAbsolutePath (path) && studio::documents::supported (File (path))) queueDocumentOpen (File (path));
    }

    void requestQuit()
    {
        if (busy || externalOpenInProgress || recoveryPromptActive)
            return;
        if (ariaReviewPending)
        {
            AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon,
                "Unverified ARIA restoration",
                "The saved project contains ARIA state that has not been confirmed as restored. "
                "Quit without saving? The original project and its recovery copy are preserved.",
                "Quit without saving", "Keep working", nullptr,
                ModalCallbackFunction::create ([] (int result)
                {
                    if (result != 0)
                        JUCEApplicationBase::quit();
                }));
            return;
        }
        confirmProjectTransition ([safe=SafePointer<StudioView>(this)] (bool ok) { if(ok&&safe){safe->message.setText("Closing instruments and audio engine...",dontSendNotification);safe->busy=true;Timer::callAfterDelay(100,[safe]{if(safe)JUCEApplicationBase::quit();});} });
    }

    void paint (Graphics& graphics) override
    {
        using namespace studio::colours;
        graphics.fillAll (canvas);
        graphics.setColour (panel);
        graphics.fillRect (topBar);
        graphics.setColour (well);
        graphics.fillRoundedRectangle (musicalDisplay.toFloat(), (float) studio::appearance.px (6));
        graphics.setColour (divider);
        graphics.drawRoundedRectangle (musicalDisplay.toFloat().reduced (.5f), (float) studio::appearance.px (6), 1.0f);
        graphics.setColour (panel);
        graphics.fillRect (workspacePanel);
        graphics.fillRect (arrangementTools);
        graphics.setColour (rail);
        graphics.fillRect (railBounds);
        graphics.setColour (studio::colours::timeline);
        graphics.fillRect (timeline.getBounds());
        graphics.setColour (control);
        graphics.fillRect (rulerRow);
        const bool creamRuler = studio::themes::creamRuler (studio::activeTheme);
        if (creamRuler)
        {
            graphics.setColour (Colour (studio::themes::rulerCream));
            graphics.fillRect (ruler);
        }
        if (ariaReviewPending)
        {
            graphics.setColour (Colour (0xff332b20));
            graphics.fillRect (ariaBanner);
        }
        graphics.setColour (divider);
        graphics.drawHorizontalLine (topBar.getBottom() - 1, 0.0f, (float) getWidth());
        graphics.drawVerticalLine (railBounds.getRight() - 1, (float) railBounds.getY(), (float) railBounds.getBottom());
        graphics.setColour (secondary);
        const auto& m = studio::appearance;
        graphics.setFont (studio::uiFont (11.0f, Font::bold));
        graphics.drawText ("Tracks", rulerTrackLabel.reduced (m.px (5), 0),
                           Justification::centredLeft);
        auto area = ruler;
        if (editor == nullptr)
        {
            graphics.setColour (secondary);
            graphics.drawText ("Create or open a project to start arranging.", timeline.getBounds(),
                               Justification::centred);
        }
        if (editor == nullptr || area.isEmpty())
            return;

        auto& view = editor->getEditViewState();
        auto cycleLane = area.removeFromTop (m.control (18));
        graphics.setColour (creamRuler ? Colour (studio::themes::rulerCycleCream) : studio::colours::panel);
        graphics.fillRect (cycleLane);
        graphics.saveState();
        graphics.reduceClipRegion (cycleLane);
        auto& transport = edit->getTransport();
        const auto range = cycleAnchor.has_value() ? cyclePreview : transport.getLoopRange();
        auto xAt = [&] (te::TimePosition time)
        {
            return cycleLane.getX() + view.timeToX (time, cycleLane.getWidth());
        };
        if (! range.isEmpty() && (transport.looping.get() || cycleAnchor.has_value()))
        {
            const int left = xAt (range.getStart()), right = xAt (range.getEnd());
            graphics.setColour (creamRuler ? Colour (studio::themes::rulerLoopFill) : action.withAlpha (0.48f));
            graphics.fillRect (cycleLane.withLeft (left).withRight (right));
            graphics.setColour (creamRuler ? Colour (studio::themes::rulerRed) : action);
            graphics.drawVerticalLine (left, (float) cycleLane.getY(), (float) cycleLane.getBottom());
            graphics.drawVerticalLine (right, (float) cycleLane.getY(), (float) cycleLane.getBottom());
        }
        int markerLabelRight = cycleLane.getX();
        for (const auto* cue : edit->getMarkerManager().getMarkers())
        {
            const int x = xAt (cue->getPosition().getStart());
            if (x < cycleLane.getX() || x >= cycleLane.getRight())
                continue;
            graphics.setColour (creamRuler ? Colour (studio::themes::rulerMarker) : warning);
            graphics.fillRect (x, cycleLane.getY(), m.px (2), cycleLane.getHeight());
            if (x >= markerLabelRight)
            {
                const auto label = cue->getName();
                const int width = m.span (95);
                graphics.drawText (label, x + m.px (4), cycleLane.getY(), width,
                                   cycleLane.getHeight(), Justification::centredLeft, true);
                markerLabelRight = x + width;
            }
        }
        graphics.restoreState();
        int lastLabelRight = area.getX() - m.span (50);
        studio::forEachMusicalTick (edit->tempoSequence, view.viewX1.get(), view.viewX2.get(),
            [&] (const studio::MusicalTick& tick)
            {
                const int x = area.getX() + view.timeToX (tick.time, area.getWidth());
                if (x < area.getX() || x >= area.getRight())
                    return;
                const bool bar = tick.beatIndex == 0;
                graphics.setColour (creamRuler ? Colour (bar ? studio::themes::rulerInk : studio::themes::rulerTick)
                                                : bar ? action : secondary.withAlpha (0.5f));
                graphics.drawVerticalLine (x, (float) (area.getBottom() - m.px (bar ? 13 : 7)),
                                            (float) area.getBottom());
                if (bar && x >= lastLabelRight)
                {
                    graphics.drawText (String (tick.barIndex + 1), x + m.px (4), area.getY(), m.span (44),
                                       area.getHeight() - m.px (5), Justification::centredLeft);
                    lastLabelRight = x + m.span (42);
                }
            });
        graphics.saveState();
        graphics.reduceClipRegion (area);
        graphics.setColour (creamRuler ? Colour (studio::themes::rulerInk) : secondary);
        for (const auto* event : edit->tempoSequence.getTempos())
        {
            const auto time = event->getStartTime();
            if (time <= te::TimePosition() || time < view.viewX1.get() || time >= view.viewX2.get())
                continue;
            const int x = xAt (time);
            graphics.drawVerticalLine (x, (float) area.getY(), (float) area.getY() + m.px (5));
            graphics.drawText (String (event->getBpm(), 0) + " BPM", x + m.px (19), area.getY(),
                               m.span (56), area.getHeight() - m.px (5), Justification::centredLeft, true);
        }
        for (const auto* event : edit->tempoSequence.getTimeSigs())
        {
            const auto time = event->getPosition().getStart();
            if (time <= te::TimePosition() || time < view.viewX1.get() || time >= view.viewX2.get())
                continue;
            const int x = xAt (time);
            const bool hasTempo = edit->tempoSequence.getTempoAt (event->getStartBeat()).getStartBeat() == event->getStartBeat();
            graphics.drawVerticalLine (x, (float) area.getY(), (float) area.getY() + m.px (5));
            graphics.drawText (event->getStringTimeSig(), x + m.px (hasTempo ? 75 : 19), area.getY(),
                               m.span (42), area.getHeight() - m.px (5), Justification::centredLeft, true);
        }
        graphics.restoreState();
    }

    void paintOverChildren (Graphics& g) override
    {
        // The Desk is an opaque foreground view; parent overlays must not paint across it.
        if (environmentWelcome.isVisible() || environmentWelcome.journalOpenInStudio()
            || edit == nullptr || editor == nullptr || ruler.isEmpty())
            return;
        const auto area = Rectangle<int> (ruler.getX(), timeline.getY(),
                                          ruler.getWidth(), timeline.getHeight());
        if (area.isEmpty())
            return;
        g.saveState();
        g.reduceClipRegion (area);
        // The musical guide grid is a paint-over-children layer. Exclude the
        // right Inspector or it visibly draws through its fully opaque panel.
        if (inspectorOpen && inspectorDrawer.isVisible())
            g.excludeClipRegion (inspectorDrawer.getBounds());
        auto& view = editor->getEditViewState();
        studio::forEachMusicalTick (edit->tempoSequence, view.viewX1.get(), view.viewX2.get(),
            [&] (const studio::MusicalTick& tick)
            {
                const int x = area.getX() + view.timeToX (tick.time, area.getWidth());
                if (x < area.getX() || x >= area.getRight())
                    return;
                g.setColour (studio::colours::grid.withAlpha (tick.beatIndex == 0 ? 0.66f : 0.24f));
                g.drawVerticalLine (x, (float) area.getY(), (float) area.getBottom());
            });
        g.restoreState();
    }

    te::TimePosition rulerTime (int x, bool snap) const
    {
        auto& view = editor->getEditViewState();
        const auto time = view.xToTime (jlimit (0, ruler.getWidth(), x - ruler.getX()), ruler.getWidth());
        return snap ? studio::snapMusicalTime (edit->tempoSequence, time, studio::regionSnapStep (*edit)) : time;
    }

    void mouseDown (const MouseEvent& event) override
    {
        if (editor == nullptr || ! canEditRegions() || ! ruler.contains (event.getPosition()))
            return;
        if (event.mods.isPopupMenu())
        {
            music.showTimelineMenu (rulerTime (event.x, false));
            return;
        }
        if (! event.mods.isLeftButtonDown())
            return;

        if (event.y < ruler.getY() + studio::appearance.control (18))
        {
            const auto range = edit->getTransport().getLoopRange();
            auto& view = editor->getEditViewState();
            const auto near = [&] (te::TimePosition time)
            {
                return std::abs (event.x - ruler.getX() - view.timeToX (time, ruler.getWidth())) <= studio::appearance.px (6);
            };
            if (edit->getTransport().looping && ! range.isEmpty() && near (range.getStart()))
                cycleAnchor = range.getEnd();
            else if (edit->getTransport().looping && ! range.isEmpty() && near (range.getEnd()))
                cycleAnchor = range.getStart();
            else
                cycleAnchor = rulerTime (event.x, ! event.mods.isAltDown());
            cyclePreview = edit->getTransport().looping ? range : te::TimeRange::between (*cycleAnchor, *cycleAnchor);
            return;
        }
        piano.silencePreview();
        edit->getTransport().setPosition (rulerTime (event.x, ! event.mods.isAltDown()));
    }

    void mouseDrag (const MouseEvent& event) override
    {
        if (cycleAnchor && ! busy && studio::transportSettled (*edit))
        {
            cyclePreview = te::TimeRange::between (*cycleAnchor, rulerTime (event.x, ! event.mods.isAltDown()));
            repaint (ruler);
        }
    }

    void mouseUp (const MouseEvent& event) override
    {
        if (! cycleAnchor)
            return;
        cycleAnchor.reset();
        if (event.mouseWasDraggedSinceMouseDown() && ! busy && ! studio::setCycle (*edit, cyclePreview))
            message.setText ("Drag a cycle at least 0.12 seconds long.", dontSendNotification);
        repaint (ruler);
    }

    bool keyPressed (const KeyPress& key) override
    {
        if (environmentWelcome.isVisible())
        {
            const auto modifiers = key.getModifiers();
            if (modifiers.isCommandDown() && ! modifiers.isShiftDown() && ! modifiers.isAltDown())
            {
                if (key.getKeyCode() == 'n' || key.getKeyCode() == 'N') { chooseProject (true); return true; }
                if (key.getKeyCode() == 'o' || key.getKeyCode() == 'O') { chooseProject (false); return true; }
            }
            return environmentWelcome.keyPressed (key);
        }
        if (environmentWelcome.journalOpenInStudio())
        {
            if (key == KeyPress::escapeKey) { environmentWelcome.closeStudioJournal(); return true; }
            return false; // Do not route journal typing to arrangement shortcuts.
        }
        if (handleAppearanceKey (key)
            || ((articulation.isShowing() || articulationStrip.isShowing()) && articulation.keyPressed (key))) return true;
        if (key == KeyPress::spaceKey && (play.isEnabled()||chaseStarting))
        {
            if (chaseStarting || (edit != nullptr && (edit->getTransport().isPlaying() || edit->getTransport().isRecording())))
                stop.onClick();
            else play.onClick();
            return true;
        }
        if (key.getModifiers().getRawFlags() == 0 && (key.getKeyCode() == 'A' || key.getKeyCode() == 'a')
            && automationButton.isEnabled())
        {
            auto* focus = Component::getCurrentlyFocusedComponent();
            if (focus && (dynamic_cast<TextEditor*> (focus) || focus->findParentComponentOfClass<TextEditor>()))
                return false;
            automationButton.onClick();
            return true;
        }
        // Dedicated composition shortcuts, independent of fragile button order.
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() && mods.isShiftDown() && ! mods.isAltDown()
            && (key.getKeyCode() == 'P' || key.getKeyCode() == 'p'))
        {
            applicationMenuSelected (mKeyboardHelp);
            return true;
        }
        if (mods.isCommandDown() && mods.isShiftDown()
            && (key.getKeyCode() == 'K' || key.getKeyCode() == 'k'))
        {
            toggleAuditionKeyboard();
            return true;
        }
        if (mods.isCommandDown() && mods.isShiftDown()
            && (key.getKeyCode() == 'G' || key.getKeyCode() == 'g'))
        {
            createGroupDialog (true);
            return true;
        }
        if (! mods.isCommandDown() && ! mods.isAltDown() && ! mods.isCtrlDown()
            && (key.getKeyCode() == KeyPress::deleteKey || key.getKeyCode() == KeyPress::backspaceKey)
            && canEditRegions() && ! selection.getItemsOfType<te::Clip>().isEmpty())
        {
            performRegionAction (6);
            repaint (rulerRow);
            return true;
        }
        if (mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown())
        {
            switch (key.getKeyCode())
            {
                case 'n': case 'N': chooseProject (true); return true;
                case 'o': case 'O': chooseProject (false); return true;
                case 'w': case 'W': closeProject(); return true;
                case '1': showWorkspace (Workspace::piano); return true;
                case '2': showWorkspace (Workspace::mix); return true;
                case '3': showWorkspace (Workspace::stage); return true;
                case '4': showWorkspace (Workspace::filmScoring); return true;
                case '5': runWorkflowCommand (studio::WorkflowCommand::browser); return true;
                case '6': runWorkflowCommand (studio::WorkflowCommand::instrument); return true;
                case 'i': case 'I': setInspectorOpen (! inspectorOpen); return true;
                default: break;
            }
        }
        if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'J' || key.getKeyCode() == 'j')
            && canEditRegions())
        {
            joinSelectedMidi();
            return true;
        }
        if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')
            && canEditRegions())
        {
            if (key.getModifiers().isShiftDown())
                edit->redo();
            else
                edit->undo();
            repaint (rulerRow);
            return true;
        }
        if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'S' || key.getKeyCode() == 's')
            && saveProject.isEnabled())
        {
            if (key.getModifiers().isShiftDown())
                chooseSaveAs();
            else
                saveWithFeedback(false);
            return true;
        }
        return false;
    }

    void resized() override
    {
        const auto& m = studio::appearance;
        auto area = getLocalBounds();
        const auto profile = currentWorkspaceProfile();
        scheduleAutomaticAppearance();
        const int projectHeight = m.control (31, 12);
        const int effectiveTransport = profile==studio::WorkspaceProfile::compact && transportSize==1 ? 0 : transportSize;
        const int transportHeight = std::max ({ m.control (44, 12),
            m.px (effectiveTransport == 0 ? 47 : (effectiveTransport == 2 ? 78 : 64)),
            m.interfacePercent()<100 ? m.transportRowHeight()+2*m.px(5) : 0 });
        refreshSamplerTransport();
        // Separate shallow authored performance strip. It never consumes
        // space inside the lower Sampler editor or overlays playback controls.
        const int instrumentRowHeight = samplerTransportView != nullptr ? m.control (80, 20) : 0;
        topBar = area.removeFromTop (projectHeight + transportHeight + m.px (6) + instrumentRowHeight);
        auto commands = topBar.withHeight (projectHeight).reduced (m.px (10), m.px (2));
       #if JUCE_MAC
        performanceMode.setVisible (false);
        viewButton.setVisible (false);
        projectMenu.setVisible (false);
       #else
        performanceMode.setVisible (true);
        viewButton.setVisible (true);
        performanceMode.setBounds (commands.removeFromRight (m.span (163)).reduced (m.px (2), 0));
       #endif
        inspectorButton.setBounds (commands.removeFromRight (m.span (88)).reduced (m.px (2), 0));
       #if ! JUCE_MAC
        viewButton.setBounds (commands.removeFromRight (m.span (63)).reduced (m.px (2), 0));
       #endif
        const bool showCPU = commands.getWidth() > m.span (325);
        resources.audio.setVisible (showCPU);
        resources.ram.setVisible (false);
        resources.dropouts.setVisible (false);
        if (showCPU) resources.audio.setBounds (commands.removeFromRight (m.span (68)).reduced (m.px (2), 0));
       #if ! JUCE_MAC
        projectMenu.setVisible (true);
        projectMenu.setBounds (commands.removeFromRight (m.span (81)).reduced (m.px (2), 0));
       #endif
       #if JUCE_MAC
        const bool showFiles = false; // New/Open live in the native File menu.
       #else
        const bool showFiles = commands.getWidth() >= m.span (340);
       #endif
        for (auto* button : { &newProject, &openProject })
        {
            button->setVisible (showFiles);
            if (showFiles) button->setBounds (commands.removeFromLeft (m.span (93)).reduced (m.px (2), 0));
        }
        for (auto* button : { &plugins, &audioSettings, &saveAsProject, &saveProject, &monitorButton })
            button->setVisible (false);
        layoutActivityControls (commands);
        title.setBounds (commands.reduced (m.px (8), 0));

        auto strip = topBar.withTrimmedTop (projectHeight + m.px (3)).reduced (m.px (10), m.px (2));
        if (samplerTransportView)
        {
            auto authored = strip.removeFromBottom (instrumentRowHeight).reduced (m.px (3), m.px (3));
            samplerTransportOpen.setBounds (authored.removeFromRight (m.span (112)).reduced (m.px (2), m.px (4)));
            samplerTransportView->setBounds (authored);
        }
        const int gap = m.px (6);
        const bool roomyTransport = effectiveTransport != 0;
        const int barW = m.span (effectiveTransport == 2 ? 126 : (roomyTransport ? 112 : 91));
        const int bpmW = m.span (effectiveTransport == 2 ? 80 : (roomyTransport ? 69 : 58));
        const int meterW = m.span (effectiveTransport == 2 ? 72 : (roomyTransport ? 62 : 53));
        const int menuW = m.span (76), flashbackW = m.px (effectiveTransport == 2 ? 58 : (effectiveTransport == 0 ? 38 : 48)),
                  keyboardW = m.span (86);
        const int elapsedW = m.span (effectiveTransport == 2 ? 132 : (roomyTransport ? 112 : 97));
       #if JUCE_MAC
        const int customizeW = 0; // View menu owns transport customization.
       #else
        const int customizeW = m.span (95);
       #endif
        // Responsive transport: playback and record remain reachable at
        // 1024-wide MacBook sizes even with large accessibility text. Hidden
        // controls retain their persisted preferences and native menu actions.
        const int availableWidth = strip.getWidth();
        const bool showCycle = showTransportCycle && availableWidth >= m.span (740);
        const bool showClick = showTransportClick && availableWidth >= m.span (780);
        const bool showTempo = showTransportTempo && availableWidth >= m.span (580);
        const bool showMeter = showTransportMeter && availableWidth >= m.span (670);
        const bool showMusicMenu = availableWidth >= m.span (610);
        const bool showFlashback = showTransportCapture && availableWidth >= m.span (effectiveTransport == 2 ? 760 : 650);
        const bool showKeyboard = availableWidth >= m.span (effectiveTransport == 2 ? 1330 : 1100);
        const bool showCustomize = customizeW > 0 && availableWidth >= m.span (925);
        const int optionalButtons = (showCycle ? 1 : 0) + (showClick ? 1 : 0);
        const int readoutBase = barW + (showTempo ? bpmW : 0) + (showMeter ? meterW : 0);
        const int secondaryWidth = (showMusicMenu ? menuW + gap : 0)
                                 + (showFlashback ? flashbackW : 0)
                                 + (showKeyboard ? keyboardW + gap : 0)
                                 + (showCustomize ? customizeW : 0);
        const int fixed = readoutBase + secondaryWidth + 2 * gap;
        const int buttonCount = 4 + optionalButtons;
        const int preferredKey = m.px (effectiveTransport == 0 ? 38 : (effectiveTransport == 2 ? 58 : 48));
        const int key = jlimit (m.px (30), preferredKey,
            (availableWidth - fixed - (showTransportElapsed ? elapsedW : 0)) / buttonCount);
        const bool showElapsed = showTransportElapsed
            && fixed + buttonCount * key + elapsedW <= availableWidth;
        position.setVisible (showElapsed);
        tempo.setVisible (showTempo);
        meter.setVisible (showMeter);
        cycleButton.setVisible (showCycle);
        clickButton.setVisible (showClick);
        music.setVisible (showMusicMenu);
        flashbackButton.setVisible (showFlashback);
        keyboardButton.setVisible (showKeyboard);
        keyboardButton.setToggleState (keyboardDocked || midiKeyboardWindow != nullptr,
                                       dontSendNotification);
        const int readoutWidth = readoutBase + (showElapsed ? elapsedW : 0);
        const int totalWidth = fixed + buttonCount * key + (showElapsed ? elapsedW : 0);
        auto row = strip.withSizeKeepingCentre (jmin (availableWidth, totalWidth), transportHeight);
        for (auto* button : { &rewind, &stop, &play, &record })
            button->setBounds (row.removeFromLeft (key).reduced (m.px (1), m.px (5)));
        if (showFlashback)
            flashbackButton.setBounds (row.removeFromLeft (flashbackW).reduced (m.px (1), m.px (5)));
        else flashbackButton.setBounds ({});
        row.removeFromLeft (gap);
        for (auto* button : { &cycleButton, &clickButton })
            button->setBounds (button->isVisible()
                ? row.removeFromLeft (key).reduced (m.px (1), m.px (5))
                : Rectangle<int>());
        row.removeFromLeft (gap);
        musicalDisplay = row.removeFromLeft (readoutWidth);
        auto lcd = musicalDisplay.reduced (gap / 2, m.px (2));
        bars.setBounds (lcd.removeFromLeft (barW - gap / 2));
        position.setBounds (showElapsed ? lcd.removeFromLeft (elapsedW) : Rectangle<int>());
        tempo.setBounds (showTransportTempo ? lcd.removeFromLeft (bpmW) : Rectangle<int>());
        meter.setBounds (showMeter ? lcd : Rectangle<int>());
        if (showMusicMenu)
        {
            row.removeFromLeft (gap);
            music.setBounds (row.removeFromLeft (menuW).reduced (m.px (1), m.px (5)));
        }
        else music.setBounds ({});
        if (showKeyboard)
        {
            row.removeFromLeft (gap);
            keyboardButton.setBounds (row.removeFromLeft (keyboardW).reduced (m.px (1), m.px (5)));
        }
        else keyboardButton.setBounds ({});
       #if JUCE_MAC
        transportOptions.setVisible (false);
       #else
        transportOptions.setVisible (showCustomize);
        transportOptions.setBounds (showCustomize
            ? row.removeFromLeft (customizeW).reduced (m.px (1), m.px (5))
            : Rectangle<int>());
       #endif

        message.setBounds (area.removeFromBottom (m.line (13, 5)).reduced (m.px (10), 0));
        ariaBanner = ariaReviewPending ? area.removeFromTop (m.control (34)) : Rectangle<int>();
        ariaReviewNotice.setVisible (ariaReviewPending);
        retryAriaButton.setVisible (ariaReviewPending);
        confirmAriaButton.setVisible (ariaReviewPending);
        auto bannerControls = ariaBanner.reduced (m.px (8), m.px (3));
        confirmAriaButton.setBounds (bannerControls.removeFromRight (m.span (114)).reduced (m.px (2), 0));
        retryAriaButton.setBounds (bannerControls.removeFromRight (m.span (90)).reduced (m.px (2), 0));
        ariaReviewNotice.setBounds (bannerControls);

        railBounds = area.removeFromLeft (m.span (getWidth() < m.px (1100) ? 76 : 80));
        railViewport.setBounds (railBounds);
        const int tileHeight = m.px (50) + m.line (11, 1) - m.px (14);
        railContent.setSize (railViewport.getMaximumVisibleWidth(),
                             tileHeight * ((int) railItems().size() + 3) + m.px (8));
        // Reserve the scrollbar only when the complete rail needs it.
        if (railContent.getHeight() > railBounds.getHeight())
            railContent.setSize (jmax (1, railBounds.getWidth() - railViewport.getScrollBarThickness()), railContent.getHeight());
        auto destinations = railContent.getLocalBounds().reduced (m.px (3), m.px (4));
        deskButton.setBounds (destinations.removeFromTop (tileHeight).reduced (0, m.px (1)));
        for (const auto& item : railItems())
            item.button->setBounds (destinations.removeFromTop (tileHeight).reduced (0, m.px (1)));
        ostinatoButton.setBounds (destinations.removeFromTop (tileHeight).reduced (0, m.px (1)));
        journalButton.setBounds (destinations.removeFromTop (tileHeight).reduced (0, m.px (1)));

        // The right Inspector owns an actual column, never an overlay. Both
        // arrangement and lower production workspace receive the same
        // reduced width before any layout or ruler calculations.
        const bool performanceInspector = inspectorOpen && workflowTrack() != nullptr
            && dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*workflowTrack())) != nullptr;
        const auto sides=m.sideAllocation(area.getWidth(),libraryOpen,inspectorOpen,
                                           libraryWidth,inspectorWidth,performanceInspector,profile);
        const auto inspectorRegion=inspectorOpen?area.removeFromRight(sides.inspector):Rectangle<int>();
        const auto libraryRegion=libraryOpen?area.removeFromLeft(sides.library):Rectangle<int>();
        browser.setBounds (libraryRegion);
        browser.setVisible (libraryOpen && ! libraryRegion.isEmpty());
        layoutPerformance (area);
        const auto keyboardPlan=keyboardDocked?m.keyboardAllocation(area.getHeight(),keyboardPreferredHeight,profile)
                                             :studio::KeyboardAllocation{0,0};
        // Reserve the keyboard before the lower editor consumes the available height.
        layoutDock (area,keyboardPlan.height+keyboardPlan.divider);
        if (keyboardDocked && keyboardPlan.height>0)
        {
            const int height=keyboardPlan.height;
            const auto dockArea = area.removeFromBottom (height);
            keyboardDivider.setBounds(area.removeFromBottom(keyboardPlan.divider));
            keyboardDivider.setVisible(true);
            const int width = jmin (dockArea.getWidth() - m.px (10), m.span (1340));
            const auto instrumentBounds = dockArea.withSizeKeepingCentre (
                jmax (1, width), jmax (1, height - m.px (5)));
            keyboardDockSurround.setBounds (dockArea);
            keyboardDockSurround.setKeyboardArea (instrumentBounds.translated (
                -dockArea.getX(), -dockArea.getY()));
            keyboardDockSurround.setVisible (true);
            dockedKeyboard.setBounds (instrumentBounds);
            dockedKeyboard.setVisible (height>0);
            dockedKeyboard.toFront (false);
            keyboardDivider.toFront(false);
        }
        else
        {
            if(dockedKeyboard.isVisible())dockedKeyboard.releaseNotes();
            dockedKeyboard.setVisible (false);
            keyboardDockSurround.setVisible (false);
            keyboardDivider.setVisible(false);
            keyboardDivider.setBounds({});
        }
        arrangementTools = area.removeFromTop (m.control (29));
        auto tools = arrangementTools.reduced (m.px (5), m.px (2));
       #if JUCE_MAC
        // Track creation/import commands now live in the native Track/File
        // menus. Keep only selection, region actions and zoom above the ruler.
        const bool showAllTrackTools = false;
       #else
        const bool showAllTrackTools = tools.getWidth() >= m.span (828);
       #endif
        // Per-track editing belongs to the header's existing right-click menu.
        trackOptions.setVisible (false);
        trackOptions.setBounds ({});
        zoom.setBounds (tools.removeFromRight (m.span (107)).reduced (m.px (2), 0));
        const int zoomButtonWidth = m.span (32);
        arrangementZoomIn.setBounds (tools.removeFromRight (zoomButtonWidth).reduced (m.px (1), 0));
        automationButton.setBounds (tools.removeFromRight (zoomButtonWidth).reduced (m.px (1), 0));
        arrangementZoomOut.setBounds (tools.removeFromRight (zoomButtonWidth).reduced (m.px (1), 0));
       #if JUCE_MAC
        // Native Track menu contains creation commands; right-click edits a track.
        trackMenu.setVisible (false);
       #else
        trackMenu.setVisible (! showAllTrackTools);
       #endif
        if (trackMenu.isVisible())
            trackMenu.setBounds (tools.removeFromLeft (m.span (92)).reduced (m.px (2), 0));
        for (auto* button : { &addMidi, &addAudio, &addMidiClip, &importAudio })
        {
            button->setVisible (showAllTrackTools);
            if (showAllTrackTools)
                button->setBounds (tools.removeFromLeft (m.span (button == &addAudio ? 69 : 94)).reduced (m.px (2), 0));
        }
        // Region edits now live on the clicked MIDI/audio clip and in Edit menu.
        regionActions.setVisible (false);
        regionActions.setBounds ({});
        trackDetails.setBounds (tools);


        rulerRow = area.removeFromTop (m.control (26) + m.control (18));
        timeline.setBounds (area);
        sizeEditor();
        // Right-side Tracktion plug-in initials are disabled; the musical
        // ruler must use the same content width as the arrangement clips.
        const auto footerWidth = editor != nullptr && editor->getEditViewState().showFooters
            ? m.trackFooter() : 0;
        ruler = rulerRow.withTrimmedLeft (m.trackHeader()).withTrimmedRight (footerWidth + timeline.getScrollBarThickness());
        rulerTrackLabel = rulerRow.withWidth (m.trackHeader()).reduced (m.px (3));
        auto trackButtons = rulerTrackLabel.removeFromTop (m.control (24));
        addTrackButton.setBounds (trackButtons.removeFromLeft (m.px (29)).reduced (m.px (2)));
        removeTrackButton.setBounds (trackButtons.removeFromLeft (m.px (29)).reduced (m.px (2)));
        // The Inspector starts below the transport and runs beside the full
        // arrangement and lower workspace. Nothing is painted underneath it.
        inspectorDrawer.setBounds (inspectorRegion);
        inspectorDrawer.setVisible (inspectorOpen && !inspectorRegion.isEmpty());
        if (inspectorDrawer.isVisible()) inspectorDrawer.toFront (false);
        environmentWelcome.setBounds (getLocalBounds());
        if (environmentWelcome.isVisible()) environmentWelcome.toFront (false);
        else environmentWelcome.layoutJournalInStudio (*this);
        repaint();
    }

    void applyTheme(int index, bool persist = true)
    {
        const int previous = studio::activeTheme;
        studio::installTheme(index);
        style.refreshTheme();
        studio::retintStudioComponent(*this, previous);
        if (midiKeyboardWindow) studio::retintStudioComponent(*midiKeyboardWindow, previous);
        if (spatialEffectWindow) { studio::retintStudioComponent (*spatialEffectWindow, previous); spatialEffectWindow->appearanceChanged(); }
        if (reverbWindow) { studio::retintStudioComponent (*reverbWindow, previous); reverbWindow->appearanceChanged(); }
        if (convolutionWindow) { studio::retintStudioComponent (*convolutionWindow, previous); convolutionWindow->appearanceChanged(); }
        if (stageWindow) { studio::retintStudioComponent (*stageWindow, previous); stageWindow->appearanceChanged(); }
        if (monitorWindow) studio::retintStudioComponent(*monitorWindow, previous);
        if (articulationWindow) studio::retintStudioComponent(*articulationWindow, previous);
        if(ostinatoWindow){studio::retintStudioComponent(*ostinatoWindow,previous);ostinatoWindow->setBackgroundColour(studio::colours::canvas);ostinatoWindow->editor().appearanceChanged();}
        if (designerWindow) { studio::retintStudioComponent(*designerWindow, previous); designerWindow->appearanceChanged(); }
        if (universalWindow) studio::retintStudioComponent(*universalWindow, previous);
        universalStrip.repaint();
        dockedKeyboard.refreshTheme();
        keyboardDockSurround.repaint();
        if (midiKeyboardWindow)
        {
            midiKeyboardWindow->setBackgroundColour (studio::studioKeyboardColours::base());
            midiKeyboardWindow->panel.refreshTheme();
        }
        if (persist)
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue("studio.theme",studio::activeTheme); prefs.saveIfNeeded();
        }
        repaint();
    }

    PopupMenu themeMenu()
    {
        PopupMenu menu;
        const SafePointer<StudioView> safe(this);
        for (int i=0;i<(int)studio::themes::palettes.size();++i)
            menu.addItem(studio::themes::palettes[(size_t)i].name,true,i==studio::activeTheme,
                [safe,i] { if(safe) safe->applyTheme(i); });
        return menu;
    }

    studio::WorkspaceProfile currentWorkspaceProfile() const
    {
        return workspaceProfileOverride==studio::WorkspaceProfile::automatic
            ?studio::workspaceProfile(getWidth(),getHeight()):workspaceProfileOverride;
    }
    void enableAdaptiveAppearance()
    {
        adaptiveAppearanceActive=true;
        scheduleAutomaticAppearance();
    }
    void scheduleAutomaticAppearance()
    {
        if(!adaptiveAppearanceActive||!autoInterfaceScale||appearanceUpdatePending||getWidth()<=0||getHeight()<=0)return;
        if(studio::appearance.interfacePercent()==studio::recommendedInterfaceScale(getWidth(),getHeight()))return;
        appearanceUpdatePending=true;
        const SafePointer<StudioView> safe(this);
        MessageManager::callAsync([safe]
        {
            if(!safe)return;
            safe->appearanceUpdatePending=false;
            if(!safe->autoInterfaceScale||ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())return;
            const auto target=studio::recommendedInterfaceScale(safe->getWidth(),safe->getHeight());
            if(target!=studio::appearance.interfacePercent())
                safe->applyAppearance(target,studio::appearance.textPercent(),false);
        });
    }
    void chooseAutomaticScale()
    {
        autoInterfaceScale=true;
        auto& prefs=engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue("studio.autoInterfaceScale",true);prefs.saveIfNeeded();
        scheduleAutomaticAppearance();
    }
    void chooseTextSize(int percent)
    {
        engine.getPropertyStorage().getPropertiesFile().setValue("studio.textScale",percent);
        engine.getPropertyStorage().getPropertiesFile().saveIfNeeded();
        applyAppearance(studio::appearance.interfacePercent(),percent,false);
    }
    void chooseWorkspaceProfile(studio::WorkspaceProfile profile)
    {
        workspaceProfileOverride=profile;
        auto& prefs=engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue("studio.workspaceProfile",(int)profile);prefs.saveIfNeeded();
        resized();
    }
    PopupMenu interfaceScaleMenu()
    {
        PopupMenu menu;const SafePointer<StudioView> safe(this);
        menu.addItem("Automatic",true,autoInterfaceScale,[safe]{if(safe)safe->chooseAutomaticScale();});
        for(auto percent:studio::AppearanceMetrics::interfaceOptions)
            menu.addItem(String(percent)+"%",true,!autoInterfaceScale&&studio::appearance.interfacePercent()==percent,
                         [safe,percent]{if(safe)safe->applyAppearance(percent,studio::appearance.textPercent(),true);});
        return menu;
    }
    PopupMenu keyboardHeightMenu()
    {
        PopupMenu menu;const SafePointer<StudioView> safe(this);
        const std::array<int,4> heights{0,130,185,240};
        const char* labels[]={"Automatic","Compact","Standard","Expanded"};
        for(int i=0;i<4;++i)
        {
            const auto height=heights[(size_t)i];
            menu.addItem(labels[i],true,keyboardPreferredHeight==height,[safe,height]
            {
                if(!safe)return;
                safe->keyboardPreferredHeight=height;
                auto& prefs=safe->engine.getPropertyStorage().getPropertiesFile();
                prefs.setValue("studio.keyboardHeight",height);prefs.saveIfNeeded();safe->resized();
            });
        }
        return menu;
    }
    PopupMenu workspaceProfileMenu()
    {
        PopupMenu menu;const SafePointer<StudioView> safe(this);
        const char* labels[]={"Automatic","Compact","Standard","Expanded","High Resolution"};
        for(int i=0;i<5;++i)
            menu.addItem(labels[i],true,(int)workspaceProfileOverride==i,[safe,i]{if(safe)safe->chooseWorkspaceProfile(static_cast<studio::WorkspaceProfile>(i));});
        return menu;
    }
    PopupMenu textSizeMenu()
    {
        PopupMenu menu;const SafePointer<StudioView> safe(this);
        const char* labels[]={"Standard","Large","Extra Large"};
        for(int i=0;i<3;++i)
        {
            const auto percent=studio::AppearanceMetrics::textOptions[(size_t)i];
            menu.addItem(labels[i],true,studio::appearance.textPercent()==percent,[safe,percent]{if(safe)safe->chooseTextSize(percent);});
        }
        return menu;
    }
    void resetRecommendedAppearance()
    {
        inspectorWidth=375;libraryWidth=320;keyboardPreferredHeight=0;
        auto& prefs=engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue("studio.inspectorWidth",inspectorWidth);
        prefs.setValue("studio.libraryWidth",libraryWidth);
        prefs.setValue("studio.keyboardHeight",keyboardPreferredHeight);
        chooseWorkspaceProfile(studio::WorkspaceProfile::automatic);
        chooseTextSize(100);
        chooseAutomaticScale();
    }
    void applyAppearance (int scale, int textSize, bool persist)
    {
        auto& m = studio::appearance;
        const auto oldScale = m.interfacePercent();
        m.set (scale, textSize);
        workspaceHeight = workspaceHeight * m.interfacePercent() / oldScale;
        if (persist)
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            autoInterfaceScale=false;
            prefs.setValue("studio.autoInterfaceScale",false);
            prefs.setValue ("studio.interfaceScale", m.interfacePercent());
            prefs.setValue ("studio.textScale", m.textPercent());
            prefs.saveIfNeeded();
        }
        for (Viewport* view : std::initializer_list<Viewport*> { &timeline, &railViewport, &workspaceViewport })
            view->setScrollBarThickness (m.scrollbar());
        browser.appearanceChanged();
        channelInspector.appearanceChanged();
        inspectorDrawer.appearanceChanged();
        mixer.appearanceChanged();
        piano.appearanceChanged();
        audioEditor.appearanceChanged();
        monitor.appearanceChanged();
        resources.appearanceChanged();
        spatialWorkspace.appearanceChanged();
        if (stageWindow) stageWindow->appearanceChanged();
        if (spatialEffectWindow) spatialEffectWindow->appearanceChanged();
        if (reverbWindow) reverbWindow->appearanceChanged();
        if (convolutionWindow) convolutionWindow->appearanceChanged();
       #if JUCE_MAC
        seatingWorkspace.appearanceChanged();
       #endif
        articulation.appearanceChanged();
        instrumentWorkspace.appearanceChanged();
        if (articulationWindow != nullptr) articulationWindow->fitPalette();
        if(ostinatoWindow)ostinatoWindow->editor().appearanceChanged();
        if (designerWindow) designerWindow->appearanceChanged();
        if (universalWindow) universalWindow->panel().resized();
        fitFloatingMonitor();
        if (edit != nullptr)
            for (auto* track : te::getAudioTracks (*edit))
                for (auto* plugin : track->pluginList)
                    if (auto* window = dynamic_cast<PluginWindow*> (plugin->windowState->pluginWindow.get()))
                        if (auto* sampler = dynamic_cast<studio::sampler::Editor*> (window->getEditor()))
                            sampler->appearanceChanged();
        if (editor != nullptr) editor->refreshStudioLayout();
        resized();
        environmentWelcome.resized();
        environmentWelcome.repaint();
        repaint();
    }

    bool handleAppearanceKey (const KeyPress& key)
    {
        const auto mods = key.getModifiers();
        if (! mods.isCommandDown() || ! mods.isAltDown() || mods.isShiftDown()) return false;
        const auto& m = studio::appearance;
        const auto code = key.getKeyCode();
        const bool isIncrease = code == '=' || code == '+' || code == KeyPress::numberPadAdd;
        const bool isDecrease = code == '-' || code == KeyPress::numberPadSubtract;
        const bool isReset = code == '0' || code == KeyPress::numberPad0;
        if (! (isIncrease || isDecrease || isReset)) return false;
        // Resizing during a pointer gesture would move a clip or fader under
        // the pointer. Finish the current gesture before adjusting appearance.
        if (ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return true;
        if (isIncrease)
            applyAppearance (m.adjacentInterfacePercent (1), m.textPercent(), true);
        else if (isDecrease)
            applyAppearance (m.adjacentInterfacePercent (-1), m.textPercent(), true);
        else
            applyAppearance (100, m.textPercent(), true);
        return true;
    }

    void setRoomReturnTrackVisible (bool show, bool persist = true)
    {
        showRoomReturnTrack = show;
        if (editor != nullptr)
        {
            // Only rebuild Tracktion's arrangement widgets. This never hides
            // the actual aux return, changes the Edit, or affects playback.
            editor->setStudioRoomReturnVisible (show);
            sizeEditor();
        }
        if (! show && edit != nullptr && selectedTrack() != nullptr
            && studio::spatial::isRoomReturn (*selectedTrack()))
            selection.deselectAll(); // Don't leave an invisible selected row.
        if (persist)
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.showRoomReturnTrack", show);
            prefs.saveIfNeeded();
        }
    }

    void setInspectorOpen (bool value, bool persist = true)
    {
        if (! value) inspectorDrawer.suspendAtelier();
        inspectorOpen = value;
        if (value && workspace == Workspace::channel)
            showWorkspace (Workspace::closed); // Don't display duplicate Channel controls.
        inspectorButton.setToggleState (value, dontSendNotification);
        inspectorButton.setTooltip (value ? "Hide the selected-track Inspector" : "Show the selected-track Inspector");
        if (persist)
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.inspectorOpen", value);
            prefs.saveIfNeeded();
        }
        resized();
    }

    void captureFlashbackMidi()
    {
        if (edit == nullptr || busy || ariaReviewPending || ! studio::transportSettled (*edit))
            return;
        if (edit->getTransport().isPlaying() || edit->getTransport().isRecording())
        {
            message.setText ("Stop playback before using Capture MIDI.", dontSendNotification);
            return;
        }
        auto* target = workflowTrack();
        if (target == nullptr || target->isFrozen (te::Track::anyFreeze))
        {
            message.setText ("Select an unfrozen instrument track before Capture MIDI.", dontSendNotification);
            return;
        }
        auto* context = edit->getTransport().getCurrentPlaybackContext();
        if (context == nullptr)
        {
            message.setText ("Audio/MIDI playback context isn't ready.", dontSendNotification);
            return;
        }

        // Use the input device's existing bounded retrospective MIDI buffer.
        // Do not open a competing CoreMIDI port or capture unrelated tracks.
        int assigned = 0;
        Array<te::Clip*> created;
        for (auto* input : edit->getAllInputDevices())
        {
            if (! input->getTargets().contains (target->itemID)
                || input->getInputDevice().getDeviceType() != te::InputDevice::physicalMidiDevice)
                continue;
            if (input->getTargets().size() != 1)
            {
                message.setText ("Capture MIDI requires an input assigned only to the selected track.",
                                 dontSendNotification);
                return;
            }
            ++assigned;
        }
        if (assigned == 0)
        {
            message.setText ("Assign a physical MIDI input to this track using its I button first.",
                             dontSendNotification);
            return;
        }
        edit->getUndoManager().beginNewTransaction ("Capture MIDI");
        for (auto* input : edit->getAllInputDevices())
            if (input->getTargets().contains (target->itemID)
                && input->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice)
                created.addArray (input->applyRetrospectiveRecord (false));

        if (created.isEmpty())
        {
            message.setText ("No recent MIDI notes were captured. Play the keyboard and try again.",
                             dontSendNotification);
            return;
        }
        selection.selectOnly (created.getFirst());
        sizeEditor();
        message.setText ("Captured " + String (created.size()) + " MIDI clip(s) on "
                            + target->getName() + ". Save your project or Undo to remove them.",
                         dontSendNotification);
    }

    void showTransportOptions()
    {
        PopupMenu menu;
        menu.addSectionHeader ("Transport controls");
        const auto addToggle = [this, &menu] (const String& name, bool current,
                                             bool StudioView::* member, const char* key)
        {
            const auto safe = Component::SafePointer<StudioView> (this);
            menu.addItem (name, true, current, [safe, member, key]
            {
                if (safe == nullptr) return;
                safe.getComponent()->*member = !(safe.getComponent()->*member);
                auto& prefs = safe->engine.getPropertyStorage().getPropertiesFile();
                prefs.setValue (key, safe.getComponent()->*member);
                prefs.saveIfNeeded();
                safe->resized();
            });
        };
        addToggle ("Cycle", showTransportCycle, &StudioView::showTransportCycle, "studio.transportCycle");
        addToggle ("Metronome", showTransportClick, &StudioView::showTransportClick, "studio.transportClick");
        menu.addSeparator();
        menu.addSectionHeader ("LCD readouts");
        addToggle ("Elapsed time", showTransportElapsed, &StudioView::showTransportElapsed, "studio.transportElapsed");
        addToggle ("Tempo", showTransportTempo, &StudioView::showTransportTempo, "studio.transportTempo");
        addToggle ("Time signature", showTransportMeter, &StudioView::showTransportMeter, "studio.transportMeter");
        const auto safe = Component::SafePointer<StudioView> (this);
        menu.addItem ("Capture MIDI", true, showTransportCapture, [safe]
        {
            if (safe == nullptr) return;
            safe->showTransportCapture = ! safe->showTransportCapture;
            auto& prefs = safe->engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.transportCapture", safe->showTransportCapture);
            prefs.saveIfNeeded();
            safe->resized();
        });
        menu.addSeparator();
        menu.addSectionHeader ("Transport size");
        for (const auto& option : { std::pair { "Compact", 0 },
                                    { "Comfortable", 1 }, { "Large", 2 } })
        {
            const int size = option.second;
            menu.addItem (option.first, true, transportSize == size, [safe, size]
            {
                if (safe == nullptr) return;
                safe->transportSize = size;
                auto& prefs = safe->engine.getPropertyStorage().getPropertiesFile();
                prefs.setValue ("studio.transportSize", size);
                prefs.saveIfNeeded();
                safe->resized();
            });
        }
        menu.addSeparator();
        menu.addItem ("Restore default layout", [safe]
        {
            if (safe == nullptr) return;
            safe->showTransportCycle = safe->showTransportClick = true;
            safe->showTransportElapsed = safe->showTransportTempo = safe->showTransportMeter = true;
            safe->showTransportCapture = true;
            safe->transportSize = 1;
            auto& prefs = safe->engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.transportSize", 1);
            prefs.setValue ("studio.transportCapture", true);
            for (const auto* key : { "studio.transportCycle", "studio.transportClick",
                                     "studio.transportElapsed", "studio.transportTempo", "studio.transportMeter" })
                prefs.setValue (key, true);
            prefs.saveIfNeeded();
            safe->resized();
        });
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (
            transportOptions.isShowing() ? static_cast<Component*> (&transportOptions)
                                         : static_cast<Component*> (&bars)));
    }

    void showViewOptions()
    {
        const auto& metrics = studio::appearance;
        auto safe = SafePointer<StudioView> (this);
        PopupMenu menu;
        menu.addItem ("Ostinato Engine...", edit!=nullptr, false, [safe]{if(safe!=nullptr)safe->showOstinato();});
        menu.addItem ("Composer's Desk...", [safe]
        {
            if (safe != nullptr) safe->openComposerDesk();
        });
        menu.addItem ("Composer's Journal...", [safe] { if (safe != nullptr) safe->openComposerJournal(); });
        menu.addSeparator();
        menu.addItem ("Show Selected Track Inspector", true, inspectorOpen, [safe]
        {
            if (safe != nullptr) safe->setInspectorOpen (! safe->inspectorOpen);
        });
        menu.addItem ("Show Stage Reverb Return in Arrangement", true, showRoomReturnTrack, [safe]
        {
            if (safe != nullptr) safe->setRoomReturnTrackVisible (! safe->showRoomReturnTrack);
        });
        menu.addItem ("Classic Channel Workspace (temporary)", [safe]
        {
            if (safe == nullptr) return;
            safe->setInspectorOpen (false);
            safe->showWorkspace (Workspace::channel);
        });
        menu.addSeparator();
        PopupMenu diagnostics;
        diagnostics.addItem ("MIDI Monitor", [safe]
        {
            if (safe != nullptr) safe->monitorButton.onClick();
        });
        diagnostics.addItem ("Resource Inspector", [safe]
        {
            if (safe != nullptr) safe->resources.onOpen();
        });
        menu.addSubMenu ("Diagnostics", diagnostics);
        menu.addItem ("Instrument Designer...", [safe] { if (safe != nullptr) safe->showInstrumentDesigner(); });
        menu.addItem ("Use Saved Instrument Profile...", [safe] { if (safe != nullptr) safe->chooseUniversalProfile(); });
        menu.addItem ("Universal Instrument View...", universalAvailable, false, [safe] { if (safe != nullptr) safe->showUniversalInstrument(); });
        menu.addItem ("Detach Instrument Profile", [safe] { if (safe != nullptr) safe->detachUniversalProfile(); });
        PopupMenu activities;
        populateActivityMenu (activities);
        menu.addSubMenu ("Musical Workspaces", activities);
        menu.addItem ("MIDI Keyboard Follows Selected Track", true, followSelectedMidi, [safe]
        {
            if (safe == nullptr) return;
            safe->stopOstinato("Audition stopped for MIDI focus change.");
            safe->followSelectedMidi = ! safe->followSelectedMidi;
            auto& properties = safe->engine.getPropertyStorage().getPropertiesFile();
            properties.setValue ("studio.midiFollowSelection", safe->followSelectedMidi);
            properties.saveIfNeeded();
            // The normal focus timer releases routing only after held notes
            // and sustain pedal have ended; don't cut off a note here.
        });
        menu.addSeparator();
        menu.addSubMenu ("Color Theme", themeMenu());
        menu.addSubMenu ("Interface Scale", interfaceScaleMenu());
        menu.addSubMenu ("Text Size", textSizeMenu());
        menu.addSubMenu ("Adaptive Workspace Profile",workspaceProfileMenu());
        menu.addSubMenu ("Docked Keyboard Height",keyboardHeightMenu());
        menu.addSeparator();
        menu.addItem ("Increase Interface Scale", metrics.interfacePercent() < 175, false,
            [safe] { if (safe != nullptr) safe->applyAppearance (studio::appearance.adjacentInterfacePercent (1),
                                                                studio::appearance.textPercent(), true); });
        menu.addItem ("Decrease Interface Scale", metrics.interfacePercent() > studio::AppearanceMetrics::interfaceOptions.front(), false,
            [safe] { if (safe != nullptr) safe->applyAppearance (studio::appearance.adjacentInterfacePercent (-1),
                                                                studio::appearance.textPercent(), true); });
        menu.addItem ("Reset to Recommended Appearance", [safe] { if (safe != nullptr) safe->resetRecommendedAppearance(); });
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&viewButton));
    }

    // Native macOS menus use the existing action handlers; no duplicate DAW logic.
    enum MenuAction
    {
        mPicture = 2000, mNew = 2001, mOpen, mSave, mSaveAs, mMidiImport, mAudioImport,
        mMidiExport, mAudioExport, mAudioSettings, mPluginManager, mUndo, mRedo,
        mAddInstrument, mAddSynth, mAddSampler, mAddAudio, mAddMidiClip, mNewGroup, mGroupSelected,
        mRegionActions, mRewind, mRecord, mFlashback, mCycle, mClick,
        mBrowser, mPiano, mAudioEditor, mStage, mMixer, mInspector, mEnvironments, mComposerJournal,
        mMidiMonitor, mResources, mAuditionKeyboard, mDockAuditionKeyboard, mFloatAuditionKeyboard,
        mHideAuditionKeyboard, mRoomReturnArrangement, mScaleUp, mScaleDown, mScaleReset,
        mTransportCycle, mTransportClick, mTransportElapsed, mTransportTempo,
        mTransportMeter, mTransportCapture, mTransportReset, mTransportCompact, mTransportComfortable,
        mTransportLarge, mCompact, mSplit, mExpanded,
        mPerformanceFull, mPerformanceArticulation, mPerformanceNone,
        mAboutStudio, mKeyboardHelp, mSettings, mAtelier, mOpenSelectedInstrument, mRooms, mVirtualMics, mInstrumentDesigner, mUseInstrumentProfile, mUniversalInstrument, mDetachInstrumentProfile, mArmPerformanceWrite, mCancelPerformanceWrite, mTranslateInstrumentProfile, mOstinato, mProjectBackups, mRecoverySnapshot, mCloseProject, mRevertProject, mProjectInfo,
        mRecoverySettings, mSaveTemplate, mTemplateArtwork, mCollectAudio, mMissingAudio, mEnableAudioInput
    };

    PopupMenu applicationMenu (int index)
    {
        PopupMenu menu;
        const bool project = edit != nullptr;
        const bool editable = canEditRegions();
        auto add = [&] (int id, const char* label, bool enabled = true, bool ticked = false)
        {
            menu.addItem (id, label, enabled, ticked);
        };
        switch (index)
        {
            case 0: // File
                add (mNew, "New Project..."); add (mOpen, "Open Project...");
                add (mCloseProject, "Close Project", project && ! busy);
                add (mRevertProject, "Revert to Saved...", project && ! busy);
                menu.addSeparator();
                add (mSave, "Save", saveProject.isEnabled());
                add (mSaveAs, "Save As...", saveAsProject.isEnabled());
                add (mProjectBackups, "Project Backups...", project && projectDocument.hasFileExtension ("studio") && ! busy);
                add (mRecoverySnapshot, "Create Recovery Snapshot", project && projectDocument.hasFileExtension ("studio") && ! busy);
                add (mRecoverySettings, "Recovery Settings...");
                menu.addSeparator();
                add (mSaveTemplate, "Save as Template...", project && ! busy);
                add (mTemplateArtwork, "Set Template Artwork...");
                add (mProjectInfo, "Project Information...", project && ! busy);
                add (mCollectAudio, "Create Portable Audio Copy...", project && ! busy);
                add (mMissingAudio, "Missing Arrangement Audio...", project && ! busy);
                menu.addSeparator();
                add (mMidiImport, "Import MIDI...", importMidi.isEnabled());
                add (mAudioImport, "Import Audio...", importAudio.isEnabled());
                add (mMidiExport, "Export MIDI...", exportMidi.isEnabled());
                add (mAudioExport, "Export Audio...", exportWav.isEnabled());
                menu.addSeparator();
                add (mAudioSettings, "Audio Settings...");
               #if JUCE_MAC
                add (mEnableAudioInput, "Enable Audio Input...", ! busy && (! edit || (! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording())));
               #endif
                add (mSettings, "Studio Settings...");
                break;
            case 1: // Edit
                add (mUndo, "Undo", editable && edit->getUndoManager().canUndo());
                add (mRedo, "Redo", editable && edit->getUndoManager().canRedo());
                menu.addSeparator(); add (mRegionActions, "Region Actions...", regionActions.isEnabled());
                break;
            case 2: // Track
                add (mAddInstrument, "New Instrument Track", editable);
                add (mAddSynth, "New Studio Synth Track", canInsertPlugin());
                add (mAddSampler, "New Studio Sampler Track", canInsertPlugin());
                add (mAddAudio, "New Audio Track", editable);
                menu.addSeparator();
                add (mNewGroup, "New Submix Folder...", editable);
                add (mGroupSelected, "Group Selected Tracks...", editable);
                add (mAddMidiClip, "New MIDI Clip", addMidiClip.isEnabled());
                break;
            case 3: // Navigate
                add (mRewind, "Return to Start", project);
                menu.addSeparator();
                add (mBrowser, "Instrument Browser  (Command-5)");
                add (mOpenSelectedInstrument, "Open Selected Instrument  (Command-6)", canRunWorkflowCommand (studio::WorkflowCommand::instrument));
                add (mPiano, "Piano Roll  (Command-1)");
                add (mAudioEditor, "Audio Editor");
                add (mOstinato, "Ostinato Engine...", project);
                add (mStage, "Stage  (Command-3)");
                add (mRooms, "Acoustic Space");
                add (mVirtualMics, "Virtual Microphones");
                add (mPicture, "Picture  (Command-4)");
                add (mMixer, "Mixer  (Command-2)");
                {
                    PopupMenu activities;
                    populateActivityMenu (activities);
                    menu.addSubMenu ("Musical Workspaces", activities);
                }
                break;
            case 4: // Record
                add (mRecord, "Record", record.isEnabled());
                add (mFlashback, "Capture Recent MIDI", project);
                menu.addSeparator();
                add (mCycle, "Toggle Cycle", project);
                add (mClick, "Toggle Metronome", project);
                break;
            case 5: // Mix
                add (mMixer, "Show Mixer");
                add (mInspector, "Selected Track Inspector", project, inspectorOpen);
                add (mRoomReturnArrangement, "Show Stage Reverb Return in Arrangement", project, showRoomReturnTrack);
                menu.addSeparator();
                add (mPluginManager, "Plug-in Manager...");
                add (mAudioSettings, "Audio Settings...");
               #if JUCE_MAC
                add (mEnableAudioInput, "Enable Audio Input...", ! busy && (! edit || (! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording())));
               #endif
                break;
            case 6: // View
                add (mInspector, "Selected Track Inspector", project, inspectorOpen);
                add (mRoomReturnArrangement, "Show Stage Reverb Return in Arrangement", project, showRoomReturnTrack);
                add (mEnvironments, "Composer's Desk...");
                add (mComposerJournal, "Composer's Journal...");
                add (mSettings, "Studio Settings...");
                add (mAtelier, "Cinematic Atelier Instrument...", project && workflowTrack() != nullptr);
                add (mAuditionKeyboard, "Show On-Screen MIDI Keyboard  Shift-Command-K",
                     true, keyboardDocked || midiKeyboardWindow != nullptr);
                add (mDockAuditionKeyboard, "Dock Keyboard at Bottom", true, keyboardDocked);
                add (mFloatAuditionKeyboard, "Float Keyboard", true,
                     ! keyboardDocked && midiKeyboardWindow != nullptr);
                add (mHideAuditionKeyboard, "Hide Keyboard",
                     keyboardDocked || midiKeyboardWindow != nullptr);
                menu.addSeparator();
                add (mTransportCycle, "Transport: Cycle", true, showTransportCycle);
                add (mTransportClick, "Transport: Metronome", true, showTransportClick);
                add (mTransportElapsed, "Transport: Elapsed Time", true, showTransportElapsed);
                add (mTransportTempo, "Transport: Tempo", true, showTransportTempo);
                add (mTransportMeter, "Transport: Time Signature", true, showTransportMeter);
                add (mTransportCapture, "Transport: Capture MIDI", true, showTransportCapture);
                add (mTransportReset, "Reset Transport Layout");
                menu.addSeparator();
                add (mTransportCompact, "Transport Size: Compact", true, transportSize == 0);
                add (mTransportComfortable, "Transport Size: Comfortable", true, transportSize == 1);
                add (mTransportLarge, "Transport Size: Large", true, transportSize == 2);
                menu.addSeparator();
                menu.addSubMenu ("Color Theme", themeMenu());
                menu.addSubMenu ("Interface Scale",interfaceScaleMenu());
                menu.addSubMenu ("Text Size",textSizeMenu());
                menu.addSubMenu ("Adaptive Workspace Profile",workspaceProfileMenu());
                menu.addSubMenu ("Docked Keyboard Height",keyboardHeightMenu());
                add (mScaleDown, "Decrease Interface Scale", studio::appearance.interfacePercent() > studio::AppearanceMetrics::interfaceOptions.front());
                add (mScaleUp, "Increase Interface Scale", studio::appearance.interfacePercent() < 175);
                add (mScaleReset, "Reset Appearance");
                break;
            case 7: // Window
                add (mCompact, "Compact Workspace", workspace != Workspace::filmScoring, dockMode == DockMode::compact);
                add (mSplit, "Split Workspace", true, dockMode == DockMode::split);
                add (mExpanded, "Expanded Workspace", workspace != Workspace::filmScoring, dockMode == DockMode::expanded);
                menu.addSeparator();
                add (mPerformanceFull, "Performance Panel", true, performanceMode.getSelectedId() == 1);
                add (mPerformanceArticulation, "Articulations Only", true, performanceMode.getSelectedId() == 2);
                add (mPerformanceNone, "Hide Performance Panel", true, performanceMode.getSelectedId() == 3);
                menu.addSeparator();
                add (mMidiMonitor, "MIDI Monitor");
                add (mResources, "Resource Inspector");
                break;
            case 8: // Instruments
                add (mBrowser, "Instrument Browser");
                add (mInstrumentDesigner, "Instrument Designer...");
                add (mUseInstrumentProfile, "Use Saved Instrument Profile...", workflowTrack()!=nullptr);
                add (mTranslateInstrumentProfile, "Translate Instrument Performance...", canTranslateInstrument());
                add (mUniversalInstrument, "Universal Instrument View...", universalAvailable);
                add (mArmPerformanceWrite, "Arm Performance Write on Selected MIDI Clip", performanceWrite.has_value()||canArmPerformanceWrite(), performanceWrite.has_value());
                add (mCancelPerformanceWrite, "Discard Pending Performance Write", performanceWrite.has_value());
                add (mDetachInstrumentProfile, "Detach Instrument Profile", workflowTrack()!=nullptr && workflowTrack()->state.hasProperty("studioUniversalInstrument"));
                add (mOpenSelectedInstrument, "Open Selected Instrument", canRunWorkflowCommand (studio::WorkflowCommand::instrument));
                add (mPluginManager, "Plug-in Manager...");
                break;
            case 9: // Help
                add (mAboutStudio, "About Studio...");
                add (mKeyboardHelp, "Find and Run Commands...  (Shift-Command-P)");
                break;
        }
        return menu;
    }

    bool canRunWorkflowCommand (studio::WorkflowCommand command)
    {
        if (busy || environmentWelcome.isVisible()) return false;
        using C = studio::WorkflowCommand;
        if (command == C::settings || command == C::environments) return true;
        if (edit == nullptr) return false;
        if (command == C::instrument)
        {
            auto* track = workflowTrack();
            return track != nullptr && studio::findInstrument (*track) != nullptr;
        }
        return true;
    }

    void runWorkflowCommand (studio::WorkflowCommand command)
    {
        if (! canRunWorkflowCommand (command))
        {
            if (command == studio::WorkflowCommand::instrument)
                message.setText ("Select a track with a loaded instrument first.", dontSendNotification);
            return;
        }
        using C = studio::WorkflowCommand;
        switch (command)
        {
            case C::browser: if (dockMode == DockMode::compact) setDockMode (DockMode::split); showWorkspace (Workspace::instruments); break;
            case C::piano: showWorkspace (Workspace::piano); break;
            case C::mixer: showWorkspace (Workspace::mix); break;
            case C::stage: showWorkspace (Workspace::stage); break;
            case C::rooms: if (dockMode == DockMode::compact) setDockMode (DockMode::split); showWorkspace (Workspace::rooms); break;
            case C::microphones: if (dockMode == DockMode::compact) setDockMode (DockMode::split); showWorkspace (Workspace::microphones); break;
            case C::picture: showWorkspace (Workspace::filmScoring); break;
            case C::inspector: setInspectorOpen (! inspectorOpen); break;
            case C::instrument:
                if (auto* track = workflowTrack())
                    if (auto* plugin = studio::findInstrument (*track))
                        if (! showNativeInstrument (*plugin)) plugin->showWindowExplicitly();
                break;
            case C::keyboard: toggleAuditionKeyboard(); break;
            case C::resources: if (resources.onOpen) resources.onOpen(); break;
            case C::settings: showStudioSettings(); break;
            case C::environments: openComposerDesk(); break;
        }
    }

    void applicationMenuSelected (int action)
    {
        const auto invoke = [] (TextButton& button)
        {
            if (button.isEnabled() && button.onClick) button.onClick();
        };
        switch (action)
        {
            case mNew: invoke (newProject); break;
            case mOpen: invoke (openProject); break;
            case mSave: invoke (saveProject); break;
            case mSaveAs: invoke (saveAsProject); break;
            case mProjectBackups: showProjectBackups(); break;
            case mRecoverySnapshot: createRecoverySnapshot (true); break;
            case mCloseProject: closeProject(); break;
            case mRevertProject: revertProject(); break;
            case mProjectInfo: showProjectInfo(); break;
            case mRecoverySettings: showRecoverySettings(); break;
            case mSaveTemplate: saveAsTemplate(); break;
            case mTemplateArtwork: chooseTemplateArtwork(); break;
            case mCollectAudio: choosePortableCopy(); break;
            case mMissingAudio: showMissingArrangementAudio(); break;
            case mMidiImport: invoke (importMidi); break;
            case mAudioImport: invoke (importAudio); break;
            case mMidiExport: invoke (exportMidi); break;
            case mAudioExport: invoke (exportWav); break;
            case mAudioSettings: invoke (audioSettings); break;
            case mEnableAudioInput: enableAudioInput(); break;
            case mPluginManager: invoke (plugins); break;
            case mSettings: showStudioSettings(); break;
            case mInstrumentDesigner: showInstrumentDesigner(); break;
            case mUseInstrumentProfile:
            {
                const Component::SafePointer<StudioView> safe(this);
                MessageManager::callAsync([safe]{if(safe!=nullptr)safe->chooseUniversalProfile();});
                break;
            }
            case mUniversalInstrument: showUniversalInstrument(); break;
            case mDetachInstrumentProfile: detachUniversalProfile(); break;
            case mArmPerformanceWrite: togglePerformanceWrite(); break;
            case mCancelPerformanceWrite: discardPerformanceWrite(); break;
            case mTranslateInstrumentProfile: chooseInstrumentTranslation(); break;
            case mAtelier:
                if (auto* target = workflowTrack())
                    if (auto* inst = studio::findInstrument (*target))
                        if (! showAtelierInstrument (*inst) && ! showNativeInstrument (*inst))
                            message.setText ("Choose a hosted Audio Unit instrument for Cinematic Atelier.",
                                             dontSendNotification);
                break;
            case mUndo: if (canEditRegions()) edit->undo(); break;
            case mRedo: if (canEditRegions()) edit->redo(); break;
            case mAddInstrument: if (canEditRegions()) addTrack ("Instrument"); break;
            case mAddSynth: invoke (addSynthTrack); break;
            case mAddSampler: invoke (addSamplerTrack); break;
            case mAddAudio: invoke (addAudio); break;
            case mNewGroup: createGroupDialog (false); break;
            case mGroupSelected: createGroupDialog (true); break;
            case mAddMidiClip: invoke (addMidiClip); break;
            case mRegionActions: showRegionActions(); break;
            case mRewind: invoke (rewind); break;
            case mRecord: invoke (record); break;
            case mFlashback: invoke (flashbackButton); break;
            case mCycle: invoke (cycleButton); break;
            case mClick: invoke (clickButton); break;
            case mBrowser: runWorkflowCommand (studio::WorkflowCommand::browser); break;
            case mOpenSelectedInstrument: runWorkflowCommand (studio::WorkflowCommand::instrument); break;
            case mOstinato: showOstinato(); break;
            case mRooms: runWorkflowCommand (studio::WorkflowCommand::rooms); break;
            case mVirtualMics: runWorkflowCommand (studio::WorkflowCommand::microphones); break;
            case mPiano: showWorkspace (Workspace::piano); break;
            case mAudioEditor: showWorkspace (Workspace::audioEditor); break;
            case mStage: showWorkspace (Workspace::stage); break;
            case mPicture: showWorkspace (Workspace::filmScoring); break;
            case mMixer: showWorkspace (Workspace::mix); break;
            case mInspector: setInspectorOpen (! inspectorOpen); break;
            case mRoomReturnArrangement: setRoomReturnTrackVisible (! showRoomReturnTrack); break;
            case mEnvironments: openComposerDesk(); break;
            case mComposerJournal: openComposerJournal(); break;
            case mAuditionKeyboard: toggleAuditionKeyboard(); break;
            case mDockAuditionKeyboard: setKeyboardDocked (true); break;
            case mFloatAuditionKeyboard: setKeyboardDocked (false); break;
            case mHideAuditionKeyboard: hideAuditionKeyboard(); break;
            case mMidiMonitor: invoke (monitorButton); break;
            case mResources: if (resources.onOpen) resources.onOpen(); break;
            case mAboutStudio:
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon,
                    "About Studio", "Studio 0.2 - Native macOS music production.\n"
                    "Orchestral Stage, native instruments, MIDI sequencing and mixing.", "OK");
                break;
            case mKeyboardHelp:
            {
                DialogWindow::LaunchOptions options;
                options.dialogTitle = "Studio Commands and Shortcuts";
                options.dialogBackgroundColour = studio::colours::canvas;
                options.escapeKeyTriggersCloseButton = true;
                options.useNativeTitleBar = true;
                options.resizable = true;
                auto* reference = new StudioCommandReference();
                const SafePointer<StudioView> safe (this);
                const auto generation = projectGeneration;
                reference->canRun = [safe, generation] (studio::WorkflowCommand command)
                { return safe != nullptr && safe->projectGeneration == generation && safe->canRunWorkflowCommand (command); };
                reference->onRun = [safe, generation] (studio::WorkflowCommand command)
                { if (safe != nullptr && safe->projectGeneration == generation) safe->runWorkflowCommand (command); };
                reference->refreshList();
                options.content.setOwned (reference);
                options.content->setSize (jmin (getWidth() - 30, 600), jmin (getHeight() - 60, 460));
                options.launchAsync();
                break;
            }
            case mScaleUp: applyAppearance (studio::appearance.adjacentInterfacePercent (1), studio::appearance.textPercent(), true); break;
            case mScaleDown: applyAppearance (studio::appearance.adjacentInterfacePercent (-1), studio::appearance.textPercent(), true); break;
            case mScaleReset: resetRecommendedAppearance(); break;
            case mCompact: setDockMode (DockMode::compact); break;
            case mSplit: setDockMode (DockMode::split); break;
            case mExpanded: setDockMode (DockMode::expanded); break;
            case mPerformanceFull: performanceMode.setSelectedId (1, sendNotification); break;
            case mPerformanceArticulation: performanceMode.setSelectedId (2, sendNotification); break;
            case mPerformanceNone: performanceMode.setSelectedId (3, sendNotification); break;
            case mTransportCycle: showTransportCycle = ! showTransportCycle; break;
            case mTransportClick: showTransportClick = ! showTransportClick; break;
            case mTransportElapsed: showTransportElapsed = ! showTransportElapsed; break;
            case mTransportTempo: showTransportTempo = ! showTransportTempo; break;
            case mTransportMeter: showTransportMeter = ! showTransportMeter; break;
            case mTransportReset:
                showTransportCycle = showTransportClick = showTransportElapsed = true;
                showTransportTempo = showTransportMeter = true;
                transportSize = 1;
                showTransportCapture = true;
                break;
            case mTransportCapture: showTransportCapture = ! showTransportCapture; break;
            case mTransportCompact: transportSize = 0; break;
            case mTransportComfortable: transportSize = 1; break;
            case mTransportLarge: transportSize = 2; break;
            default: break;
        }
        if (action >= mTransportCycle && action <= mTransportReset)
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.transportCycle", showTransportCycle);
            prefs.setValue ("studio.transportClick", showTransportClick);
            prefs.setValue ("studio.transportElapsed", showTransportElapsed);
            prefs.setValue ("studio.transportTempo", showTransportTempo);
            prefs.setValue ("studio.transportMeter", showTransportMeter);
            prefs.setValue ("studio.transportCapture", showTransportCapture);
            prefs.setValue ("studio.transportSize", transportSize);
            prefs.saveIfNeeded();
            resized();
        }
        if (action == mTransportCapture || (action >= mTransportCompact && action <= mTransportLarge))
        {
            auto& prefs = engine.getPropertyStorage().getPropertiesFile();
            prefs.setValue ("studio.transportSize", transportSize);
            prefs.saveIfNeeded();
            resized();
        }
    }

    void showCommandMenu (TextButton& anchor, std::initializer_list<TextButton*> commands)
    {
        PopupMenu menu;
        for (auto* button : commands)
        {
            const SafePointer<TextButton> safe (button);
            menu.addItem (button->getButtonText(), button->isEnabled(), button->getToggleState(), [safe]
            {
                if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick();
            });
        }
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
    }


private:
    using Workspace = studio::Workspace;
    using DockMode = studio::DockMode;

    studio::StudioLookAndFeel style;
    Workspace workspace = Workspace::closed;
    std::optional<studio::Activity> activeActivity { studio::Activity::compose };
    std::array<TextButton, studio::activities.size()> activityButtons;
    TextButton activityMenuButton { "Compose" };
    studio::WorkspaceScroll workspaceScroll;
    DockMode dockMode = DockMode::split;
    WorkspaceDivider workspaceDivider;
    static constexpr int minimumSplitHeight = 170;
    int workspaceHeight = 270, splitLimit = minimumSplitHeight;
    bool inspectorOpen = false;
    bool libraryOpen = false;
    int libraryWidth = 320;
    int keyboardPreferredHeight=0;
    WorkspaceDivider keyboardDivider;
    bool autoInterfaceScale=false,adaptiveAppearanceActive=false,appearanceUpdatePending=false;
    studio::WorkspaceProfile workspaceProfileOverride=studio::WorkspaceProfile::automatic;
    te::EditItemID libraryTrack;
    String librarySound;
    bool showRoomReturnTrack = false; // Visual-only arrangement preference.
    int inspectorWidth = 270;
    int stereoScanTicks = 0;
    bool showTransportCycle = true, showTransportClick = true, showTransportElapsed = true;
    bool showTransportTempo = true, showTransportMeter = true, showTransportCapture = true;
    int transportSize = 1; // 0 compact, 1 comfortable, 2 large.
    Rectangle<int> topBar, musicalDisplay, railBounds, ariaBanner, arrangementTools, workspacePanel, rulerRow, rulerTrackLabel;
    Component railContent, workspaceBody;
    TooltipWindow tooltips { this, 650 };
    class WorkspaceViewport final : public Viewport
    {
    public:
        std::function<void()> onScroll;
        void visibleAreaChanged (const Rectangle<int>&) override
        {
            if (onScroll) onScroll();
        }
    };

    Viewport railViewport;
    WorkspaceViewport workspaceViewport;
    bool collapsedDockLinks = false;
    TextButton viewButton { "View..." }, inspectorButton { "Inspector" }, projectMenu { "Project..." },
               trackMenu { "Tracks..." }, dockMenu { "Layout..." };
    te::Engine engine { std::make_unique<StudioPropertyStorage> (studio::sampler::authoring::studioPrefsName), std::make_unique<StudioPluginWindows>(), std::make_unique<StudioRecordingBehaviour>() };
    studio::StudioEnvironmentWelcome environmentWelcome { engine.getPropertyStorage().getPropertiesFile() };
    ComboBox performanceMode;
    studio::InstrumentPerformance performance;
    studio::designer::UniversalSurface universalStrip{true};
    std::unique_ptr<studio::designer::UniversalWindow> universalWindow;
    struct UniversalTrackState { String serialized; std::optional<studio::designer::Attachment> attachment; studio::designer::LiveValues values; };
    std::map<String,UniversalTrackState> universalStates;
    te::EditItemID universalTrack, universalPlugin;
    String universalSnapshot;
    bool universalAvailable=false;
    std::function<void()> universalRelease;
    unsigned universalPulse=0;
    struct CapturedPerformancePoint {String element;double beat;int value;};
    struct PerformanceWrite {
        te::EditItemID track,clip;
        String snapshot;
        std::vector<CapturedPerformancePoint> points;
        bool played=false;
    };
    std::optional<PerformanceWrite> performanceWrite;
    bool chaseStarting=false;
    unsigned chaseGeneration=0;
    std::vector<std::function<void()>> chaseReleases;
    studio::InstrumentWorkspace instrumentWorkspace { engine.getPropertyStorage().getPropertiesFile() };
    te::SelectionManager selection { engine };
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<EditComponent> editor;
    std::unique_ptr<studio::AuditionKeyboardWindow> midiKeyboardWindow;
    std::unique_ptr<studio::spatial::SourceWindow> spatialEffectWindow;
    std::unique_ptr<studio::spatial::ReverbWindow> reverbWindow;
    std::unique_ptr<studio::spatial::ConvolutionWindow> convolutionWindow;
    std::unique_ptr<studio::spatial::StageWindow> stageWindow;
    studio::designer::LearnInput designerLearnInput;
    std::unique_ptr<studio::designer::DesignerWindow> designerWindow;
    studio::AtelierKeyboardDockSurround keyboardDockSurround;
    studio::AuditionKeyboardPanel dockedKeyboard;
    bool keyboardDocked = false;
    bool keyboardPreferredDocked = true;
    te::EditItemID dockedKeyboardTarget;
    te::EditItemID displayedKeyboardTrack;
    String displayedSharedCC;
    int displayedPreviewChannel = 0;
    studio::KeyboardPerformanceValues observedInspectorValues;
    studio::KeyboardInputActivity keyboardInputActivity;
    std::optional<te::TimePosition> lastKeyboardPlaybackPosition;
    te::EditItemID keyboardSwitchInstrument;
    unsigned keyboardSwitchRevision=0;
    int keyboardSwitchChannel=0;
    std::array<String,12> keyboardSwitchLabels;
    te::EditItemID keyboardTarget;
    Viewport timeline;
    std::unique_ptr<FileChooser> chooser;
    File projectFile, projectDocument; // Engine edit path and user-facing document identity.
    File pendingDocument, openingDocument;
    uint32 lastRecoveryAttempt = 0;
    int recoveryMinutes = 5, recoveryRetention = 10;
    bool recoveryPromptActive = false, recoveryInMemory = false, keepPreviousRecovery = false;
    bool dirtyDisplay = false;
    bool externalOpenInProgress = false, directDocumentRequested = false;
    Rectangle<int> ruler;
    bool busy = false;
    bool ariaReviewPending = false;
    // One bounded, message-thread-only attempt per project load. The original AU
    // states remain immutable and Save remains locked until manual verification.
    bool autoAriaRetryPending = false;
    uint32 autoAriaRetryScheduledAt = 0;
    uint32 lastRecordingStopRequestedAt = 0;
    File restoreLogFile;

    // Immutable snapshots taken from the on-disk XML BEFORE Tracktion loads the Edit.
    // Never obtain retry data from ExternalPlugin::state after instantiation:
    // an empty AU may already have overwritten that state in memory.
    struct OriginalAriaState
    {
        String pluginId;
        String encodedState;
        String programNumber;
        size_t decodedBytes = 0;
    };
    std::vector<OriginalAriaState> originalAriaStates;

    struct ImportedPresetLoad
    {
        std::thread worker;
        std::atomic<bool> cancelled { false }, done { false };
        studio::sampler::Instrument instrument;
        String error;
        te::EditItemID target;
        uint64_t generation = 0;
        bool newTrack = false;

        ~ImportedPresetLoad()
        {
            cancelled.store (true);
            if (worker.joinable()) worker.join();
        }
    };
    std::unique_ptr<ImportedPresetLoad> importedPresetLoad;

    struct ProjectLoad
    {
        File file, document;
        studio::sampler::ProjectSamplePreparation preparation;
        std::atomic<bool> cancelled{false},done{false};
        std::thread worker;
        String error;
        bool installing=false;
        double started=Time::getMillisecondCounterHiRes();
        ~ProjectLoad(){cancelled.store(true);if(worker.joinable())worker.join();}
    };
    std::unique_ptr<ProjectLoad> projectLoad;
    Component::SafePointer<AlertWindow> projectLoadingWindow;
    double projectLoadingProgress=-1;
    Component::SafePointer<AlertWindow> projectSavingWindow;
    File lastSuccessfulSave;

    struct RegionClipboardItem
    {
        te::ClipCopy copy;
        double relativeStartSeconds = 0.0;
        int relativeTrack = 0;
    };
    std::vector<RegionClipboardItem> regionClipboard;
    int clipboardBaseTrack = 0;
    bool audioRangeClipboard = false;


    Label title, message, trackDetails, workspaceTitle,
          workspaceSummary, ariaReviewNotice;
    TextButton importMidi { "Import MIDI..." }, exportMidi { "Export MIDI..." }, exportWav { "Export WAV..." };
    std::unique_ptr<studio::bounce::Job> bounce;
    double bounceProgress = 0;
    SafePointer<AlertWindow> bounceWindow;
    studio::MusicalTransport music;

    std::optional<te::TimePosition> cycleAnchor;
    te::TimeRange cyclePreview, displayedCycle;
    bool displayedLooping = false;
    std::size_t displayedTempoHash = 0;
    studio::TransportReadout bars { "Bars / Beats" }, position { "Elapsed" }, tempo { "BPM", true }, meter { "Meter", true };
    ComboBox zoom;
    StringArray trackNames;
    TextButton automationButton { "A" };
    TextButton arrangementZoomOut { "-" }, arrangementZoomIn { "+" };
    studio::RailButton instrumentsButton { "Instruments", studio::RailIcon::instruments },
                       pictureButton { "Picture", studio::RailIcon::picture },
                       pianoButton { "Piano Roll", studio::RailIcon::piano },
                       audioEditorButton { "Audio Editor", studio::RailIcon::waveform },
                       articulationsButton { "Articulations", studio::RailIcon::articulations },
                       stageButton { "Stage", studio::RailIcon::stage },
                       mixButton { "Mixer", studio::RailIcon::mixer },
                       deskButton { "Desk", studio::RailIcon::desk },
                       journalButton { "Journal", studio::RailIcon::journal },
                       ostinatoButton { "Ostinato", studio::RailIcon::piano };
    TextButton compactButton { "Compact" }, splitButton { "Split" },
               expandedButton { "Expanded" }, closeWorkspace { "Hide" };
    std::array<TextButton, 3> workspaceLinks;
    studio::TrackActions trackActions;
    studio::MidiPerformanceFocus midiFocus;
    bool followSelectedMidi = true;
    juce::String midiFocusStatus;
    studio::aria::Catalog ariaCatalog { studio::aria::Catalog::localDirectory() };
    std::unique_ptr<FileChooser> ariaRootChooser;
    struct AriaScan final : Thread, private Timer
    {
        AriaScan (studio::aria::Catalog previous, Array<File> roots, Component& owner)
            : Thread ("ARIA library discovery"), catalog (std::move (previous)),
              selectedRoots (std::move (roots)),
              window ("Discover Garritan/ARIA instruments", "Preparing scan...", MessageBoxIconType::NoIcon, &owner)
        {
            window.addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            window.addProgressBarComponent (indeterminate);
        }

        ~AriaScan() override
        {
            stopTimer();
            stopThread (-1);
        }

        void launch()
        {
            if (! startThread (Priority::low))
            {
                finished (false);
                return;
            }
            window.enterModalState (true, ModalCallbackFunction::create (
                [safe = Component::SafePointer<AlertWindow> (&window), this] (int)
                {
                    if (safe != nullptr && isThreadRunning()) signalThreadShouldExit();
                }));
            startTimer (150);
        }

        void run() override
        {
            uint32 lastUpdate = 0;
            catalog.scan (selectedRoots, [this, &lastUpdate] (const studio::aria::Progress& progress)
            {
                const auto now = Time::getMillisecondCounter();
                if (now - lastUpdate >= 150)
                {
                    lastUpdate = now;
                    const ScopedLock lock (progressLock);
                    status = progress.root.getFullPathName() + "\nFiles examined: "
                           + String (progress.examined) + " | Candidates: " + String (progress.discovered)
                           + " | Missing samples: " + String (progress.missing)
                           + " | Root errors: " + String (progress.errors);
                }
                return threadShouldExit();
            });
            result = catalog.save();
        }

        void timerCallback() override
        {
            if (! isThreadRunning())
            {
                stopTimer();
                window.exitModalState (1);
                window.setVisible (false);
                finished (threadShouldExit());
                return;
            }
            const ScopedLock lock (progressLock);
            if (status.isNotEmpty() && window.isVisible()) window.setMessage (status);
        }

        studio::aria::Catalog catalog;
        Array<File> selectedRoots;
        Result result = Result::fail ("Scan did not finish writing its checkpoint.");
        std::function<void(bool)> finished;
        double indeterminate = -1.0;
        AlertWindow window;
        CriticalSection progressLock;
        String status;
    };
    std::unique_ptr<AriaScan> ariaScan;
    studio::InstrumentBrowser browser { engine.getPluginManager().knownPluginList,
                                        &engine.getPropertyStorage().getPropertiesFile() };
    studio::ChannelInspector channelInspector { trackActions };
    studio::InspectorDrawer inspectorDrawer { trackActions };
    studio::StudioMixer mixer { trackActions };
    studio::StudioResources resources { engine.getDeviceManager() };
    studio::spatial::SpatialWorkspace spatialWorkspace;
    studio::film::Workspace filmWorkspace;
   #if JUCE_MAC
    studio::seating::Workspace seatingWorkspace;
   #endif
    studio::ArticulationPalette articulation { engine.getPropertyStorage().getPropertiesFile() };
    studio::ArticulationStrip articulationStrip { articulation };
    std::unique_ptr<ArticulationWindow> articulationWindow;
    std::unique_ptr<studio::ostinato::MatrixWindow> ostinatoWindow;
    unsigned ostinatoRefreshTicks=0;
    struct OstinatoTimer final:juce::Timer {std::function<void()> tick;void timerCallback()override{if(tick)tick();}};
    OstinatoTimer ostinatoTimer;
    struct OstinatoRoute
    {
        te::EditItemID track,plugin;
        String mappingSnapshot;
        std::map<int,studio::ArticulationMapping> mappings;
        std::array<int,16> switchHolds{};
    };
    std::vector<OstinatoRoute> ostinatoRoutes;
    studio::ostinato::TimedRender ostinatoRender;
    std::unique_ptr<studio::ostinato::AuditionCursor> ostinatoCursor;
    double ostinatoStartMs=0;
    uint64 ostinatoGeneration=0;
    const void* ostinatoContext=nullptr;
    te::TimePosition ostinatoPosition;
    bool ostinatoDispatchFailed=false;
    studio::ostinato::ConductingInput ostinatoInput;
    studio::ostinato::Harmony ostinatoHarmony;
    studio::ostinato::HarmonyLatch ostinatoHarmonyLatch;
    String ostinatoDevice;
    int ostinatoChannel=1;
    studio::ostinato::ConductingMapping ostinatoMapping;
    std::size_t ostinatoTempoHash=0;

    struct PendingPlugin
    {
        te::Plugin::Ptr plugin;
        te::EditItemID destination;
        bool addTrack = false, instrument = false;
        uint32 startedAt = 0;
        int gmProgram = -1; // deferred Apple DLS Program Change, not a generic AU preset
        String ariaPatch;
        studio::aria::Preset ariaPreset;
    };

    std::optional<PendingPlugin> pendingPlugin;
    StringPairArray appliedDlsPrograms; // id -> queued program + AU/context identity
    StringPairArray settlingDlsPrograms; // wait for a stable playback graph before enqueueing
    uint64 projectGeneration = 0;
    unsigned workspaceTicks = 0;
    StudioMidiMonitor monitor;
    StudioPianoRoll piano;
    StudioAudioEditor audioEditor;
    std::unique_ptr<MidiMonitorWindow> monitorWindow;
    TextButton monitorButton { "MIDI Monitor" };
    TextButton transportOptions { "Customize..." }, keyboardButton { "Keyboard" };
    te::Plugin::Ptr samplerTransportPlugin;
    std::unique_ptr<studio::sampler::SamplerInstrumentView> samplerTransportView;
    TextButton samplerTransportOpen { "Open panel" };
    studio::TransportButton flashbackButton { "Capture MIDI", studio::TransportIcon::captureMidi };
    TextButton retryAriaButton { "Retry ARIA" };
    TextButton confirmAriaButton { "Confirm ARIA" };
    TextButton newProject { "New Project" }, openProject { "Open Project" },
               saveProject { "Save" }, saveAsProject { "Save As" },
               audioSettings { "Audio Settings" }, plugins { "Plugin Manager" },
               regionActions { "Edit Regions" }, trackOptions { "Track..." },
               addTrackButton { "+" }, removeTrackButton { "..." },
               addSynthTrack { "Add Synth" }, addSamplerTrack { "Add Sampler" },
               addMidi { "+ Instrument" }, addAudio { "+ Audio" }, importAudio { "Import Audio" },
               addMidiClip { "+ MIDI Clip" };

    using TransportIcon = studio::TransportIcon;
    studio::TransportButton rewind { "Return to start", TransportIcon::start }, play { "Play", TransportIcon::play },
                            stop { "Stop", TransportIcon::stop }, record { "Record", TransportIcon::record },
                            cycleButton { "Toggle cycle playback", TransportIcon::cycle },
                            clickButton { "Toggle metronome", TransportIcon::click };

    struct RailItem { Workspace destination; studio::RailButton* button; };
    struct DockItem { DockMode mode; TextButton* button; };
    struct WorkspaceEntry { Workspace destination; const char* name; };

    std::array<RailItem, 7> railItems()
    {
        return {{ { Workspace::instruments, &instrumentsButton }, { Workspace::piano, &pianoButton },
                  { Workspace::audioEditor, &audioEditorButton }, { Workspace::articulations, &articulationsButton },
                  { Workspace::stage, &stageButton },
                  { Workspace::filmScoring, &pictureButton }, { Workspace::mix, &mixButton } }};
    }

    std::array<DockItem, 3> dockItems()
    {
        return {{ { DockMode::compact, &compactButton }, { DockMode::split, &splitButton },
                  { DockMode::expanded, &expandedButton } }};
    }

    std::array<WorkspaceEntry, 3> contextLinks() const
    {
        const WorkspaceEntry none { Workspace::closed, "" };
        switch (workspace)
        {
            case Workspace::stage:
            case Workspace::rooms:
            case Workspace::microphones:
                return {{ { Workspace::stage, "Stage" }, { Workspace::rooms, "Acoustic Space" },
                          { Workspace::microphones, "Microphones" } }};
            case Workspace::instrumentEditor: return {{ { Workspace::instruments, "Browser" }, { Workspace::channel, "Inspector" }, none }};
            case Workspace::orchestraSeating: return {{ { Workspace::stage, "Stage" }, { Workspace::rooms, "Acoustic Space" }, none }};
            case Workspace::channel: return {{ { Workspace::instruments, "Instruments" }, { Workspace::stage, "Stage" }, none }};
            default: return {{ none, none, none }};
        }
    }

    void applyPerformanceMode()
    {
        auto& preferences = engine.getPropertyStorage().getPropertiesFile();
        preferences.setValue ("studio.performanceMode", performanceMode.getSelectedId());
        preferences.saveIfNeeded();
        if (performanceMode.getSelectedId() == (int) studio::PerformanceMode::hidden)
            showWorkspace (Workspace::closed);
        else
            resized();
    }

    void layoutPerformance (Rectangle<int>& area)
    {
        universalStrip.setVisible(false);
        // Mixer, Picture and docked Cinematic Atelier need the dock height
        // for their own console. The right Inspector remains available.
        const bool dockedAtelier = workspace == Workspace::instrumentEditor
            && instrumentWorkspace.isAtelier() && ! instrumentWorkspace.isFloating();
        const bool dockedObsidian = workspace == Workspace::instrumentEditor
            && dynamic_cast<studio::obsidian::Plugin*>(instrumentWorkspace.getPlugin()) != nullptr
            && ! instrumentWorkspace.isFloating();
        // Obsidian already contains Motion, Trim, audition and a keyboard. A second
        // performance strip takes the vertical space needed to keep that keyboard visible.
        if (workspace == Workspace::mix || workspace == Workspace::filmScoring || dockedAtelier || dockedObsidian)
        {
            performance.setVisible (false);
            articulationStrip.setVisible (false);
            return;
        }
        const auto& m = studio::appearance;
        const auto mode = (studio::PerformanceMode) performanceMode.getSelectedId();
        const bool editingAudio = workspace == Workspace::audioEditor && dockMode != DockMode::compact;
        const bool visible = edit != nullptr && mode != studio::PerformanceMode::hidden && ! editingAudio;
        const auto keyboardReserve=keyboardDocked
            ? m.keyboardAllocation(area.getHeight(),keyboardPreferredHeight,currentWorkspaceProfile())
            : studio::KeyboardAllocation{0,0};
        const int arrangementReserve=m.control(29)+m.control(26)+m.control(18)+m.px(65)
                                     +keyboardReserve.height+keyboardReserve.divider;
        const bool stripFits=!keyboardDocked||area.getHeight()>=arrangementReserve+m.control(66);
        if (visible && universalAvailable && workspace != Workspace::articulations && stripFits)
        {
            universalStrip.setVisible(true);
            universalStrip.setBounds(area.removeFromBottom(jmin(area.getHeight(),m.control(66))));
            performance.setVisible(false);articulationStrip.setVisible(false);
            return;
        }
        // The full mapping editor already displays these same actions.
        const bool stageNeedsHeight = getHeight() <= 700 && workspace == Workspace::stage;
        const bool showStrip = visible && workspace != Workspace::articulations && ! stageNeedsHeight
            && (!keyboardDocked||area.getHeight()>=arrangementReserve+studio::ArticulationStrip::height());
        articulationStrip.setVisible (showStrip);
        if (showStrip) articulationStrip.setBounds (area.removeFromBottom (studio::ArticulationStrip::height()));
        int panelHeight = jmin (studio::InstrumentPerformance::height(), getHeight() * 26 / 100);
        if (workspace != Workspace::closed && dockMode != DockMode::compact)
        {
            // Keep room for the ruler and an interactive editor at large appearance scales.
            const auto reserved = m.control (32) + m.control (26) + m.px (9 + 28)
                                 + m.control (34) + m.control (24);
            panelHeight = jmin (panelHeight, area.getHeight() - reserved);
        }
        if(keyboardDocked)
        {
            const auto keyboard=m.keyboardAllocation(area.getHeight(),keyboardPreferredHeight,currentWorkspaceProfile());
            const int reserve=m.control(29)+m.control(26)+m.control(18)+m.px(65)+keyboard.height+keyboard.divider;
            panelHeight=jmin(panelHeight,area.getHeight()-reserve);
        }
        const int usableHeight = m.control (28, 12) + m.line (11, 2) + m.line (12, 2) + m.px (33);
        performance.setVisible (visible && mode == studio::PerformanceMode::full && panelHeight >= usableHeight);
        if (performance.isVisible())
            performance.setBounds (area.removeFromBottom (panelHeight));
    }

    bool isWorkspaceDividerLocked() const
    {
        return workspace == Workspace::filmScoring
            || (workspace == Workspace::instrumentEditor && ! instrumentWorkspace.isFloating());
    }

    void layoutDock (Rectangle<int>& arrangement,int reservedKeyboard=0)
    {
        const auto& m = studio::appearance;
        const int available = jmax(0,arrangement.getHeight()-reservedKeyboard);
        const bool unifiedInstrumentHeader = workspace == Workspace::instrumentEditor
            && dockMode != DockMode::compact && ! instrumentWorkspace.isFloating()
            && instrumentWorkspace.getEditor() != nullptr;
        const int headerHeight = m.control (unifiedInstrumentHeader ? 42 : 34);
        const int dividerHeight = m.px (12);
        workspaceDivider.setResizeLocked (isWorkspaceDividerLocked());
        // Match the accepted composer screenshot. The content viewport can
        // scroll if a detailed editor needs more room; only Score is taller.
        int requestedHeight = workspaceHeight;
        if (workspace == Workspace::filmScoring)
            requestedHeight = m.px (438);
        if (workspace == Workspace::instrumentEditor && !instrumentWorkspace.isFloating()
            && dynamic_cast<studio::obsidian::Plugin*>(instrumentWorkspace.getPlugin()) != nullptr)
            requestedHeight = jmax(requestedHeight, headerHeight + instrumentWorkspace.minimumContentHeight());
        auto room = m.dockRoom (available, requestedHeight, dockMode);
        if(reservedKeyboard>0 && dockMode!=DockMode::expanded)
        {
            const int timelineReserve=m.control(29)+m.control(26)+m.control(18)+m.px(65)+dividerHeight;
            room.splitLimit=jmin(room.splitLimit,jmax(0,available-timelineReserve));
            room.panelHeight=jmin(room.panelHeight,room.splitLimit);
        }
        splitLimit = room.splitLimit;
        const int panelHeight = workspace == Workspace::closed ? 0 : room.panelHeight;
        workspacePanel = arrangement.removeFromBottom (panelHeight);
        workspaceDivider.setBounds (panelHeight > 0 ? arrangement.removeFromBottom (dividerHeight) : Rectangle<int>());
        auto body = workspacePanel;
        auto header = body.removeFromTop (headerHeight).reduced (m.px (9), m.px (3));
        const auto links = contextLinks();
        const bool hasLinks = links[0].destination != Workspace::closed;
        const bool spatialLinks = links[2].destination != Workspace::closed;
        const bool collapse = header.getWidth() < m.span (spatialLinks ? 790 : hasLinks ? 696 : 470);
        collapsedDockLinks = hasLinks && (spatialLinks ? header.getWidth() < m.span (498) : collapse);
        dockMenu.setVisible (panelHeight > 0 && collapse);
        for (const auto& item : dockItems())
            item.button->setVisible (panelHeight > 0 && ! collapse);
        closeWorkspace.setVisible (panelHeight > 0 && ! collapse);
        if (dockMenu.isVisible())
            dockMenu.setBounds (header.removeFromRight (m.span (96)));
        if (! collapse)
        {
            closeWorkspace.setBounds (header.removeFromRight (m.span (54)).reduced (m.px (2), 0));
            expandedButton.setBounds (header.removeFromRight (m.span (85)).reduced (m.px (2), 0));
            splitButton.setBounds (header.removeFromRight (m.span (48)).reduced (m.px (2), 0));
            compactButton.setBounds (header.removeFromRight (m.span (76)).reduced (m.px (2), 0));
        }
        for (int i = (int) workspaceLinks.size() - 1; i >= 0; --i)
        {
            auto& button = workspaceLinks[(size_t) i];
            const auto destination = links[(size_t) i].destination;
            button.setVisible (panelHeight > 0 && destination != Workspace::closed && ! collapsedDockLinks);
            if (button.isVisible())
                button.setBounds (header.removeFromRight (m.span (destination == Workspace::rooms ? 122 : 96)).reduced (m.px (2), 0));
        }
        if (unifiedInstrumentHeader)
        {
            // One compact bar: the real instrument selector and Float action
            // sit beside the existing Browser/Inspector/layout controls.
            // Remove the duplicate Instrument Editor label and second row.
            workspaceTitle.setVisible (false);
            workspaceTitle.setBounds ({});
            instrumentWorkspace.layoutDockedHeader (this, header.withWidth (jmin (header.getWidth(), m.span (450))));
        }
        else
        {
            instrumentWorkspace.layoutDockedHeader (nullptr, {});
            workspaceTitle.setVisible (workspace != Workspace::closed);
            workspaceTitle.setBounds (header);
        }
        workspaceSummary.setBounds (body.reduced (m.px (9), m.px (1)));
       #if JUCE_MAC
        seatingWorkspace.setBounds (body);
        updateSeatingVisibility();
       #endif

        const bool dockedMonitor = monitor.getParentComponent() == &workspaceBody && monitor.isVisible();
        const auto minimumContentHeight = [this, dockedMonitor] (int width)
        {
            if (instrumentWorkspace.isVisible()) return instrumentWorkspace.minimumContentHeight();
            if (channelInspector.isVisible()) return channelInspector.minimumContentHeight (width);
            if (mixer.isVisible()) return mixer.minimumContentHeight();
            if (piano.isVisible()) return piano.minimumContentHeight (width);
            if (audioEditor.isVisible()) return audioEditor.minimumContentHeight (width);
            if (resources.isVisible()) return resources.minimumContentHeight (width);
            if (spatialWorkspace.isVisible()) return spatialWorkspace.minimumContentHeight (width);
            if (filmWorkspace.isVisible()) return filmWorkspace.minimumContentHeight (width);
            if (articulationWindow == nullptr && articulation.isVisible()) return articulation.minimumContentHeight (width);
            return dockedMonitor ? monitor.minimumContentHeight (width) : 0;
        };
        auto width = body.getWidth();
        auto height = minimumContentHeight (width);
        workspaceViewport.setVisible (height > 0 && ! body.isEmpty());
        workspaceViewport.setBounds (body);
        if (height > body.getHeight())
        {
            width = jmax (1, width - workspaceViewport.getScrollBarThickness());
            height = minimumContentHeight (width);
        }
        workspaceBody.setSize (width, jmax (height, body.getHeight()));
        for (Component* item : std::initializer_list<Component*> { &channelInspector, &mixer, &piano, &audioEditor, &resources, &spatialWorkspace, &instrumentWorkspace, &filmWorkspace })
            if (item->isVisible()) item->setBounds (workspaceBody.getLocalBounds());
        if (dockedMonitor) monitor.setBounds (workspaceBody.getLocalBounds());
        if (articulationWindow == nullptr && articulation.isVisible()) articulation.setBounds (workspaceBody.getLocalBounds());
        fitDockedPicture();
    }

    void fitDockedPicture()
    {
        if (filmWorkspace.isVisible())
            filmWorkspace.setDockedVideoViewport (workspaceViewport.getScreenBounds());
        style.setNativeVideoTooltipAvoidance (filmWorkspace.dockedVideoScreenBounds());
    }

   #if JUCE_MAC
    void updateSeatingVisibility()
    {
        seatingWorkspace.setVisible (workspace == Workspace::orchestraSeating && dockMode != DockMode::compact
                                     && ! seatingWorkspace.getBounds().isEmpty() && ! environmentWelcome.isVisible());
    }
   #endif

    void updateActivityControls()
    {
        String name ("Workspaces");
        for (size_t i = 0; i < studio::activities.size(); ++i)
        {
            const auto entry = studio::activities[i];
            const bool selected = activeActivity && *activeActivity == entry.activity;
            activityButtons[i].setToggleState (selected, dontSendNotification);
            if (selected) name = entry.label;
        }
        activityMenuButton.setButtonText (name + " ...");
        activityMenuButton.setTitle ("Musical workspaces: " + name);
    }

    void layoutActivityControls (Rectangle<int>& commands)
    {
        const auto& m = studio::appearance;
        const bool full = studio::activitiesFit (commands.getWidth(), m);
        activityMenuButton.setVisible (! full && commands.getWidth() > 0);
        activityMenuButton.setBounds (activityMenuButton.isVisible()
            ? commands.removeFromLeft (jmin (m.span (118), commands.getWidth())).reduced (m.px (1), 0)
            : Rectangle<int>());
        for (auto& button : activityButtons)
        {
            button.setVisible (full);
            button.setBounds (full ? commands.removeFromLeft (m.span (79)).reduced (m.px (1), 0)
                                   : Rectangle<int>());
        }
    }

    void populateActivityMenu (PopupMenu& menu)
    {
        auto safe = SafePointer<StudioView> (this);
        for (const auto entry : studio::activities)
            menu.addItem (entry.label, edit != nullptr, activeActivity == entry.activity,
                [safe, activity = entry.activity] { if (safe != nullptr) safe->selectActivity (activity); });
    }

    void selectActivity (studio::Activity activity)
    {
        // Workspace commands change presentation only. In particular, Record
        // never arms a track, changes routing or starts transport.
        if (edit == nullptr || environmentWelcome.isVisible()) return;
        using A = studio::Activity;
        if (dockMode != DockMode::split) setDockMode (DockMode::split);
        setLibraryOpen (false);
        switch (activity)
        {
            case A::compose:
                setInspectorOpen (false, false);
                showWorkspace (Workspace::piano);
                break;
            case A::perform:
            {
                auto* track = workflowTrack();
                const bool hasInstrument = track != nullptr && studio::findInstrument (*track) != nullptr;
                setInspectorOpen (hasInstrument, false);
                showWorkspace (Workspace::closed);
                if (! hasInstrument) showWorkspace (Workspace::instruments);
                break;
            }
            case A::record:
                showWorkspace (Workspace::closed);
                setInspectorOpen (workflowTrack() != nullptr, false);
                break;
            case A::design:
            {
                setInspectorOpen (false, false);
                auto* track = workflowTrack();
                auto* instrument = track != nullptr ? studio::findInstrument (*track) : nullptr;
                if (instrument == nullptr || ! showNativeInstrument (*instrument))
                { showWorkspace (Workspace::closed); showWorkspace (Workspace::instruments); }
                break;
            }
            case A::mix:
                setInspectorOpen (false, false);
                showWorkspace (Workspace::mix);
                break;
            case A::score:
                setInspectorOpen (false, false);
                showWorkspace (Workspace::filmScoring);
                break;
        }
        activeActivity = activity;
        updateActivityControls();
    }

    void setLibraryOpen (bool open)
    {
        libraryOpen = open;
        instrumentsButton.setToggleState (open || workspace == Workspace::instrumentEditor, dontSendNotification);
        if (open) { libraryTrack = {}; librarySound.clear(); workspaceTicks = 1; }
        resized();
    }

    void toggleWorkspace (Workspace destination)
    {
        if (destination == Workspace::instruments) { setLibraryOpen (! libraryOpen); return; }
        showWorkspace (workspace == destination ? Workspace::closed : destination);
    }

    static bool isAcousticWorkspace (Workspace w)
    {
        return w == Workspace::stage || w == Workspace::rooms || w == Workspace::microphones;
    }

    int preferredWorkspaceHeight (Workspace w) const
    {
        const auto& m = studio::appearance;
        const auto standard = m.defaultWorkspaceHeight (getHeight());
        if (w == Workspace::audioEditor)
        {
            const auto width = timeline.getWidth() > 0 ? timeline.getWidth() : jmax (1, getWidth() - m.span (80));
            return jmax (standard, m.control (34) + audioEditor.minimumContentHeight (width));
        }
        return isAcousticWorkspace (w) ? jmax (standard, getHeight() * 55 / 100) : standard;
    }

    void setDockMode (DockMode mode)
    {
        if (workspace == Workspace::filmScoring && mode != DockMode::split) return;
        if (dockMode == mode) return;
        rememberWorkspaceScroll();
        dockMode = mode;
        if (mode == DockMode::split)
            workspaceHeight = preferredWorkspaceHeight (workspace);
        syncWorkspace();
        restoreWorkspaceScroll();
    }

    void rememberWorkspaceScroll()
    {
        if (workspaceViewport.isVisible()) workspaceScroll.store (workspace, workspaceViewport.getViewPositionY());
    }

    void restoreWorkspaceScroll()
    {
        if (workspaceViewport.isVisible()) workspaceViewport.setViewPosition (0, workspaceScroll.position (workspace));
    }

    void showWorkspace (Workspace next)
    {
        if (next == Workspace::instruments) { setLibraryOpen (true); return; }
        const bool changing = workspace != next;
        if (changing) rememberWorkspaceScroll();
        if (changing && next != Workspace::closed && !(isAcousticWorkspace (workspace) && isAcousticWorkspace (next)))
        {
            dockMode = DockMode::split;
            workspaceHeight = preferredWorkspaceHeight (next);
        }
        workspace = next;
        if (changing)
        {
            activeActivity = studio::activityForWorkspace (workspace);
            updateActivityControls();
        }
        if (workspace == Workspace::filmScoring)
            dockMode = DockMode::split;
        syncWorkspace();
        if (changing) restoreWorkspaceScroll();
    }

    void syncWorkspace()
    {
        const bool open = workspace != Workspace::closed;
        const bool compact = dockMode == DockMode::compact;
        const bool mixing = workspace == Workspace::mix;
        const bool monitoring = workspace == Workspace::midi;
        const bool editingMidi = workspace == Workspace::piano;
        const bool inspecting = workspace == Workspace::channel;
        const bool checkingResources = workspace == Workspace::resources;
        const bool scoringPicture = workspace == Workspace::filmScoring;
        const bool showingArticulation = workspace == Workspace::articulations;
        const bool showingSpatial = workspace == Workspace::stage || workspace == Workspace::rooms
                                 || workspace == Workspace::microphones;
        String name;
        for (const auto& item : railItems())
        {
            const bool stageSubview = item.destination == Workspace::stage
                && (workspace == Workspace::rooms || workspace == Workspace::microphones
                    || workspace == Workspace::orchestraSeating);
            const bool instrumentSubview = item.destination == Workspace::instruments
                && workspace == Workspace::instrumentEditor;
            const bool selected = workspace == item.destination || stageSubview || instrumentSubview
                || (item.destination == Workspace::instruments && libraryOpen)
                || (item.destination == Workspace::articulations && articulationWindow != nullptr);
            item.button->setToggleState (selected, dontSendNotification);
            if (workspace == item.destination)
                name = item.button->getButtonText();
        }
        // Contextual tools stay under their owning destination, not in a
        // second global navigation list.
        switch (workspace)
        {
            case Workspace::instruments:       name = "Instrument Browser"; break;
            case Workspace::instrumentEditor: name = "Instrument Editor"; break;
            case Workspace::stage:             name = "Orchestral Stage"; break;
            case Workspace::rooms:             name = "Acoustic Space"; break;
            case Workspace::microphones:       name = "Virtual Microphones"; break;
            case Workspace::orchestraSeating:  name = "Arrangement Reference"; break;
            case Workspace::midi:              name = "MIDI Monitor"; break;
            case Workspace::resources:         name = "Resource Inspector"; break;
            default: break;
        }

        instrumentWorkspace.setVisible (workspace == Workspace::instrumentEditor && ! compact);
        channelInspector.setVisible (inspecting && ! compact);
        resources.setVisible (checkingResources && ! compact);
        filmWorkspace.setVisible (scoringPicture && ! compact);
        spatialWorkspace.setVisible (showingSpatial && (! compact || workspace == Workspace::stage));
        if (showingSpatial)
        {
            using View = studio::spatial::SpatialWorkspace::View;
            const auto view = workspace == Workspace::stage ? View::stage : workspace == Workspace::rooms ? View::rooms : View::microphones;
            spatialWorkspace.setView (view);
            spatialWorkspace.setCompactStage (compact && view == View::stage);
        }
        articulation.setVisible (articulationWindow != nullptr || (showingArticulation && ! compact));
        mixer.setVisible (mixing && ! compact);
        if (! mixer.isVisible()) mixer.pauseMeters();
        workspaceTicks = 1; // Refresh the newly shown workspace on the next host tick.
        for (const auto& item : dockItems())
        {
            item.button->setVisible (open);
            item.button->setEnabled (! scoringPicture || item.mode == DockMode::split);
            item.button->setToggleState (dockMode == item.mode, dontSendNotification);
        }
        const auto links = contextLinks();
        for (size_t index = 0; index < links.size(); ++index)
        {
            workspaceLinks[index].setVisible (links[index].destination != Workspace::closed);
            workspaceLinks[index].setButtonText (links[index].name);
            workspaceLinks[index].setToggleState (links[index].destination == workspace, dontSendNotification);
        }
        closeWorkspace.setVisible (open);
        workspaceTitle.setVisible (open);
        workspaceDivider.setVisible (open);
        workspaceTitle.setText (name, dontSendNotification);
        workspaceSummary.setVisible (open && compact && workspace != Workspace::stage);
        workspaceSummary.setText ("Choose Split or Expanded to show controls.", dontSendNotification);
        if (! editingMidi || compact)
            piano.silencePreview();
        piano.setVisible (editingMidi && ! compact);
        audioEditor.setVisible (workspace == Workspace::audioEditor && ! compact);
        syncAudioEditor();
        monitorButton.setToggleState (monitoring, dontSendNotification);
        if (monitor.getParentComponent() == &workspaceBody)
        {
            monitor.setVisible (monitoring && ! compact);
            monitor.setCaptureOpen (monitoring);
        }
        resized();
    }

    void syncAudioEditor()
    {
        if (workspace != Workspace::audioEditor || edit == nullptr)
        {
            audioEditor.setClip (nullptr);
            return;
        }
        if (! audioEditor.isVisible()) return;
        auto clips = selection.getItemsOfType<te::WaveAudioClip>();
        clips.removeIf ([] (const auto* clip) { return ! clip->state.getParent().isValid(); });
        audioEditor.setClip (clips.getFirst());
        audioEditor.refresh (canEditRegions() && ! chaseStarting);
    }

    void openAudioEditor (te::EditItemID id)
    {
        if (edit == nullptr || busy) return;
        if (auto* clip = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*edit, id)))
        {
            selection.selectOnly (clip);
            if (workspace == Workspace::audioEditor && dockMode == DockMode::compact)
                setDockMode (DockMode::split);
            showWorkspace (Workspace::audioEditor);
        }
    }

    void performAudioEditorCommand (StudioAudioEditor::Command command, te::EditItemID id, te::TimeRange range)
    {
        using Command = StudioAudioEditor::Command;
        if (! canEditRegions() || chaseStarting || ! audioEditor.isVisible()) return;
        auto* clip = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*edit, id));
        if (clip == nullptr || ! selection.isSelected (clip)) return;
        const auto bounds = clip->getPosition().time;
        if (range.getStart() < bounds.getStart() || range.getEnd() > bounds.getEnd()) return;

        auto& transport = edit->getTransport();
        if (command == Command::seek)
        {
            transport.setPosition (range.getStart());
            return;
        }
        if (command == Command::audition)
        {
            if (! transport.isPlaying() && ! range.isEmpty())
            {
                piano.silencePreview();
                transport.playSectionAndReset (range);
            }
            return;
        }
        if (command == Command::loop)
        {
            studio::setCycle (*edit, range);
            return;
        }
        if (transport.isPlaying()) return;
        if (command == Command::relink)
        {
            showMissingArrangementAudio();
            return;
        }
        if (command == Command::undo || command == Command::redo)
        {
            if (command == Command::undo) edit->undo();
            else edit->redo();
            return;
        }

        auto* track = clip->getClipTrack();
        if (track == nullptr || track->isFrozen (te::Track::anyFreeze) || clip->isGrouped() || clip->isLinked())
            return;

        auto& history = edit->getUndoManager();
        const bool simpleSource = ! clip->isLooping() && ! clip->getAutoTempo() && ! clip->getAutoPitch()
            && ! clip->getWarpTime() && ! clip->getIsReversed() && ! clip->isUsingARA()
            && clip->getPitchChange() == 0 && clip->getTransposeSemiTones (false) == 0
            && clip->getClipEffects() == nullptr && clip->getNumTakes (true) == 0
            && clip->getFadeInBehaviour() == te::AudioClipBase::gainFade
            && clip->getFadeOutBehaviour() == te::AudioClipBase::gainFade
            && std::isfinite (clip->getSpeedRatio()) && clip->getSpeedRatio() > 0.0;
        const bool plainRange = simpleSource && clip->getFadeIn() == 0_td
            && clip->getFadeOut() == 0_td && ! clip->getAutoCrossfade();
        if (command == Command::pasteRange)
        {
            if (! audioRangeClipboard || regionClipboard.size() != 1)
            {
                message.setText ("Copy or cut an audio range first.", dontSendNotification);
                return;
            }
            if (auto* destination = dynamic_cast<te::AudioTrack*> (clip->getTrack()))
                pasteRegions (destination);
            return;
        }
        if (command == Command::slipEarlier || command == Command::slipLater
            || command == Command::slipEarlier10ms || command == Command::slipLater10ms)
        {
            if (! plainRange || ! clip->getOriginalFile().existsAsFile()) return;
            const auto rate = clip->getAudioFile().getInfo().sampleRate;
            const auto speed = clip->getSpeedRatio();
            const auto sourceSeconds = clip->getSourceLength().inSeconds();
            if (! std::isfinite (rate) || rate <= 0 || ! std::isfinite (sourceSeconds) || sourceSeconds <= 0) return;
            const auto maxOffset = sourceSeconds / speed - bounds.getLength().inSeconds();
            if (maxOffset < 0) return;
            const bool earlier = command == Command::slipEarlier || command == Command::slipEarlier10ms;
            const bool coarse = command == Command::slipEarlier10ms || command == Command::slipLater10ms;
            const auto frames = coarse ? std::max (1.0, std::round (rate * 0.010)) : 1.0;
            const auto oldOffset = clip->getPosition().getOffset().inSeconds();
            const auto nextFrame = std::round (oldOffset * rate * speed) + (earlier ? -frames : frames);
            const auto next = std::clamp (nextFrame, 0.0, std::floor (maxOffset * rate * speed + 1e-7)) / (rate * speed);
            if (std::abs (next - oldOffset) < 1e-12) return;
            history.beginNewTransaction ("Slip audio source");
            clip->setOffset (te::TimeDuration::fromSeconds (next));
            history.beginNewTransaction();
            return;
        }

        std::vector<RegionClipboardItem> pendingCut;
        int pendingCutTrack = -1;
        const auto publishCut = [&]
        {
            if (pendingCut.empty()) return;
            regionClipboard = std::move (pendingCut);
            clipboardBaseTrack = pendingCutTrack;
            audioRangeClipboard = true;
            message.setText ("Audio range cut. Paste at playhead to create a separate region.", dontSendNotification);
        };
        if (command == Command::copyRange || command == Command::cutRange)
        {
            if (range.getLength() < 0.001s || ! plainRange) return;

            const auto tracks = te::getAudioTracks (*edit);
            const int index = tracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            if (index < 0) return;
            // Snapshot only: no temporary live clip and no undoable source mutation.
            const auto original = te::ClipCopy::fromClip (*clip);
            auto state = original.getState().createCopy();
            state.setProperty (te::IDs::start, range.getStart().inSeconds(), nullptr);
            state.setProperty (te::IDs::length, range.getLength().inSeconds(), nullptr);
            state.setProperty (te::IDs::offset, (clip->getPosition().getOffset()
                                                 + (range.getStart() - bounds.getStart())).inSeconds(), nullptr);
            if (command == Command::copyRange)
            {
                regionClipboard = { { te::ClipCopy::fromClipboardState (state, original.wasInLauncher()), 0.0, 0 } };
                clipboardBaseTrack = index;
                audioRangeClipboard = true;
                message.setText ("Audio range copied. Paste at playhead to create a separate region.", dontSendNotification);
                return;
            }
            pendingCut.push_back ({ te::ClipCopy::fromClipboardState (state, original.wasInLauncher()), 0.0, 0 });
            pendingCutTrack = index;
            if (range == bounds)
            {
                history.beginNewTransaction ("Cut audio range");
                te::Clip::Ptr keepAlive = clip;
                selection.deselectAll();
                clip->removeFromParent();
                history.beginNewTransaction();
                publishCut();
                return;
            }
            // Reuse the range deletion transaction. Publish the clipboard
            // only after a successful edit; failed splits leave it untouched.
            command = Command::deleteRange;
        }

        if (command == Command::gainUp || command == Command::gainDown || command == Command::gainReset)
        {
            const float value = command == Command::gainReset ? 0.0f
                : juce::jlimit (-100.0f, 24.0f, clip->getGainDB() + (command == Command::gainUp ? 3.0f : -3.0f));
            if (value == clip->getGainDB()) return;
            history.beginNewTransaction ("Adjust audio clip gain");
            clip->setGainDB (value);
            history.beginNewTransaction();
            return;
        }

        const bool inCurve = command == Command::fadeInLinear || command == Command::fadeInConvex
            || command == Command::fadeInConcave || command == Command::fadeInSCurve;
        const bool outCurve = command == Command::fadeOutLinear || command == Command::fadeOutConvex
            || command == Command::fadeOutConcave || command == Command::fadeOutSCurve;
        if (command == Command::fadeLinear || command == Command::fadeConvex
            || command == Command::fadeConcave || command == Command::fadeSCurve || inCurve || outCurve)
        {
            if (clip->getAutoCrossfade() || clip->getFadeInBehaviour() != te::AudioClipBase::gainFade
                || clip->getFadeOutBehaviour() != te::AudioClipBase::gainFade) return;
            const auto curve = command == Command::fadeLinear || command == Command::fadeInLinear || command == Command::fadeOutLinear
                ? te::AudioFadeCurve::linear
                : command == Command::fadeConvex || command == Command::fadeInConvex || command == Command::fadeOutConvex
                ? te::AudioFadeCurve::convex
                : command == Command::fadeConcave || command == Command::fadeInConcave || command == Command::fadeOutConcave
                ? te::AudioFadeCurve::concave : te::AudioFadeCurve::sCurve;
            history.beginNewTransaction ("Choose audio fade curve");
            if (! outCurve) clip->setFadeInType (curve);
            if (! inCurve) clip->setFadeOutType (curve);
            history.beginNewTransaction();
            return;
        }
        if (command == Command::fadeInRange || command == Command::fadeOutRange
            || command == Command::edgeFades || command == Command::clearFades)
        {
            if (clip->getAutoCrossfade() || clip->getFadeInBehaviour() != te::AudioClipBase::gainFade
                || clip->getFadeOutBehaviour() != te::AudioClipBase::gainFade)
                return;
            if (command == Command::fadeInRange && (range.isEmpty() || range.getStart() != bounds.getStart())) return;
            if (command == Command::fadeOutRange && (range.isEmpty() || range.getEnd() != bounds.getEnd())) return;
            history.beginNewTransaction ("Edit audio clip fades");
            if (command == Command::fadeInRange) clip->setFadeIn (range.getLength());
            else if (command == Command::fadeOutRange) clip->setFadeOut (range.getLength());
            else
            {
                clip->setFadeIn (0_td);
                clip->setFadeOut (0_td);
                if (command == Command::edgeFades)
                {
                    // Both operands must be Tracktion durations, not std::chrono seconds.
                    const auto edge = juce::jmin (te::TimeDuration::fromSeconds (0.03), bounds.getLength() * 0.5);
                    clip->setFadeIn (edge);
                    clip->setFadeOut (edge);
                }
            }
            history.beginNewTransaction();
            return;
        }
        if (command != Command::trimRange && command != Command::split
            && command != Command::splitRange && command != Command::deleteRange) return;

        if (command == Command::trimRange)
        {
            if (range.isEmpty() || bounds == range) return;
            history.beginNewTransaction ("Trim audio to range");
            clip->setStart (range.getStart(), true, false);
            clip->setEnd (range.getEnd(), true);
            history.beginNewTransaction();
            return;
        }

        const bool removing = command == Command::deleteRange;
        const auto start = range.getStart();
        const auto end = range.getEnd();
        const bool atLeft = start == bounds.getStart();
        const bool atRight = end == bounds.getEnd();
        if (removing)
        {
            if (range.isEmpty() || (atLeft && atRight)) return;
            if (atLeft || atRight)
            {
                history.beginNewTransaction (pendingCut.empty() ? "Delete audio range" : "Cut audio range");
                if (atLeft) clip->setStart (end, true, false);
                else clip->setEnd (start, true);
                history.beginNewTransaction();
                publishCut();
                return;
            }
        }

        // Tracktion's split requires at least 1 ms from existing edges.
        const bool splitStart = ! atLeft;
        const bool splitEnd = command != Command::split && ! atRight;
        const auto canSplit = [&] (te::TimePosition point)
        {
            return point - bounds.getStart() >= 0.001s && bounds.getEnd() - point >= 0.001s;
        };
        if ((! splitStart && ! splitEnd) || (splitStart && ! canSplit (start))
            || (splitEnd && ! canSplit (end)) || (splitStart && splitEnd && end - start < 0.001s)) return;

        history.beginNewTransaction (removing ? (pendingCut.empty() ? "Delete audio range" : "Cut audio range")
                                              : command == Command::split ? "Split audio at cursor" : "Split audio at range");
        auto* right = splitEnd ? track->splitClip (*clip, end) : nullptr;
        if (splitEnd && right == nullptr)
        {
            history.beginNewTransaction();
            return;
        }
        if (splitStart)
        {
            if (auto* middle = track->splitClip (*clip, start))
            {
                if (removing) middle->removeFromParent();
                selection.selectOnly (removing ? right : middle);
                publishCut();
            }
            else if (splitEnd)
                history.undoCurrentTransactionOnly();
        }
        history.beginNewTransaction();
    }

    void createMidiClip()
    {
        if (edit == nullptr || busy || edit->getTransport().isRecording())
            return;
        auto* track = selectedTrack();
        if (track == nullptr)
            track = addTrack ("Instrument");
        if (track == nullptr)
            return;

        const auto start = edit->getTransport().getPosition();
        const auto startBeat = edit->tempoSequence.toBeats (start);
        const auto end = edit->tempoSequence.toTime (startBeat + te::BeatDuration::fromBeats (16.0));
        if (auto clip = track->insertMIDIClip ("MIDI Clip", { start, end }, &selection))
        {
            piano.setClip (clip);
            showWorkspace (Workspace::piano);
            message.setText ("Draw notes in the piano roll, then Save to keep your edits.", dontSendNotification);
        }
    }

    void fitFloatingMonitor()
    {
        if (monitorWindow == nullptr || monitor.getParentComponent() != monitorWindow.get())
            return;
        const int height = monitor.minimumContentHeight (monitor.getWidth()) + studio::appearance.px (40);
        monitorWindow->setResizeLimits (770, jmax (200, height), 2200, 1000);
        auto bounds = monitorWindow->getBounds();
        bounds.setHeight (jmax (bounds.getHeight(), height));
        if (const auto* display = Desktop::getInstance().getDisplays().getDisplayForRect (bounds))
            bounds = bounds.constrainedWithin (displayClientArea (*monitorWindow, *display));
        monitorWindow->setBounds (bounds);
    }

    void toggleMonitorDock()
    {
        if (monitorWindow != nullptr && monitorWindow->isVisible())
        {
            monitorWindow->setVisible (false);
            monitorWindow->clearContentComponent();
            workspaceBody.addAndMakeVisible (monitor);
            monitor.setFloating (false);
            if (dockMode == DockMode::compact)
                dockMode = DockMode::split;
            showWorkspace (Workspace::midi);
        }
        else
        {
            if (monitorWindow == nullptr)
            {
                monitorWindow = std::make_unique<MidiMonitorWindow>();
                monitorWindow->setLookAndFeel (&style);
                monitorWindow->onAppearanceKey = [this] (const KeyPress& key) { return handleAppearanceKey (key); };
                monitorWindow->onClose = [this] { toggleMonitorDock(); };
                monitorWindow->centreWithSize (860, 350);
            }
            monitorWindow->setContentNonOwned (&monitor, false);
            monitor.setVisible (true);
            monitor.setFloating (true);
            fitFloatingMonitor();
            monitorWindow->setVisible (true);
            monitorWindow->toFront (true);
            showWorkspace (Workspace::closed);
        }
    }

    void rememberArticulationWindow()
    {
        auto& prefs = engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue ("studio.articulationWindow", articulationWindow->getWindowStateAsString());
        prefs.saveIfNeeded();
    }

    // Called from Studio's 24 Hz GUI timer, after MIDI focus routing settles.
    // Reading note activity never sends MIDI or modifies the audio graph.
    void refreshKeyboardActivity()
    {
        if ((! keyboardDocked && midiKeyboardWindow == nullptr && ! inspectorOpen) || edit == nullptr || busy)
        {
            keyboardInputActivity.detach();
            displayedKeyboardTrack = {};
            lastKeyboardPlaybackPosition.reset();
            dockedKeyboard.clearActivity();
            if (midiKeyboardWindow != nullptr) midiKeyboardWindow->panel.clearActivity();
            return;
        }

        auto* selected = workflowTrack();
        if (selected != nullptr && (selected->isFrozen (te::Track::anyFreeze)
            || studio::findInstrument (*selected) == nullptr))
            selected = nullptr;
        const auto nextId = selected != nullptr ? selected->itemID : te::EditItemID {};
        if (displayedKeyboardTrack != nextId)
        {
            // Release only the keyboard's own audition notes when the target
            // changes; monitored notes never pass through these callbacks.
            dockedKeyboard.releaseNotes();
            if (midiKeyboardWindow != nullptr)
                midiKeyboardWindow->panel.releaseNotes();
            keyboardInputActivity.detach();
            displayedKeyboardTrack = nextId;
            displayedSharedCC.clear(); displayedPreviewChannel = 0;
            observedInspectorValues = {};
            lastKeyboardPlaybackPosition.reset();
            dockedKeyboard.resetPerformance();
            if (midiKeyboardWindow != nullptr)
                midiKeyboardWindow->panel.resetPerformance();
        }

        dockedKeyboardTarget = keyboardDocked ? nextId : te::EditItemID {};
        keyboardTarget = midiKeyboardWindow != nullptr ? nextId : te::EditItemID {};
        const auto name = selected != nullptr ? selected->getName() : juce::String();
        if (keyboardDocked) dockedKeyboard.setSelectedInstrument (name);
        if (midiKeyboardWindow != nullptr)
            midiKeyboardWindow->panel.setSelectedInstrument (name);

        studio::KeyboardActivitySnapshot activity;
        std::array<String,12> switchNames;
        studio::KeyboardPerformanceValues liveControls;
        studio::KeyboardPerformanceValues playbackControls;
        if (selected != nullptr)
        {
            const int channel = jlimit (1,16,(int) selected->state.getProperty ("studioAtelierPreviewChannel",1));
            if(auto* native=dynamic_cast<studio::sampler::Plugin*>(studio::findInstrument(*selected))){
                if(keyboardSwitchInstrument!=native->itemID||keyboardSwitchRevision!=native->changeCount()
                    ||keyboardSwitchChannel!=channel){
                    keyboardSwitchInstrument=native->itemID;
                    keyboardSwitchRevision=native->changeCount();
                    keyboardSwitchChannel=channel;
                    keyboardSwitchLabels=native->keyboardSwitchNames(channel);
                }
                switchNames=keyboardSwitchLabels;
            }else keyboardSwitchInstrument={};
            const auto saved = selected->state.getProperty ("studioAtelierCCState").toString();
            if (saved != displayedSharedCC || channel != displayedPreviewChannel)
            {
                if (channel != displayedPreviewChannel) { dockedKeyboard.resetPerformance(); if (midiKeyboardWindow) midiKeyboardWindow->panel.resetPerformance(); }
                displayedSharedCC = saved; displayedPreviewChannel = channel;
                const auto shared = studio::sharedKeyboardValues (selected->state);
                dockedKeyboard.reflectChannel(channel); dockedKeyboard.reflectPerformance(shared);
                if (midiKeyboardWindow) { midiKeyboardWindow->panel.reflectChannel(channel); midiKeyboardWindow->panel.reflectPerformance(shared); }
                observedInspectorValues = shared;
            }
            keyboardInputActivity.watch (*edit, nextId, engine.getDeviceManager(), channel);
            activity = keyboardInputActivity.detailedSnapshot();
            liveControls = keyboardInputActivity.consumePerformance();

            auto& transport = edit->getTransport();
            if (transport.isPlaying() || transport.isRecording())
            {
                const auto position = transport.getPosition();
                activity.merge (studio::keyboardPlaybackActivity (*selected, position,
                                                            lastKeyboardPlaybackPosition));
                playbackControls = studio::keyboardPlaybackPerformance (*selected, position, displayedPreviewChannel);
                lastKeyboardPlaybackPosition = position;
            }
            else
                lastKeyboardPlaybackPosition.reset();
        }
        else
        {
            keyboardInputActivity.detach();
            lastKeyboardPlaybackPosition.reset();
        }

        // Displaying input and playback controllers must never echo MIDI.
        const auto merge = [this] (const studio::KeyboardPerformanceValues& v)
        {
            using V=studio::KeyboardPerformanceValues;
            auto& o=observedInspectorValues;
            if(v.changed & V::bit(V::modulation)) o.mod=v.mod;
            if(v.changed & V::bit(V::expression)) o.expr=v.expr;
            if(v.changed & V::bit(V::volume)) o.vol=v.vol;
            if(v.changed & V::bit(V::brightness)) o.tone=v.tone;
            if(v.changed & V::bit(V::room)) o.reverb=v.reverb;
            o.changed |= v.changed & ~V::bit(V::pitch);
        };
        merge(playbackControls); merge(liveControls);
        if (inspectorOpen && nextId.isValid()) inspectorDrawer.reflectPerformance(nextId, observedInspectorValues);
        if (keyboardDocked)
        {
            dockedKeyboard.displaySwitches(switchNames);
            dockedKeyboard.displayActivity (activity);
            dockedKeyboard.reflectPerformance (observedInspectorValues);
            dockedKeyboard.reflectPerformance (playbackControls);
            dockedKeyboard.reflectPerformance (liveControls);
        }
        else dockedKeyboard.clearActivity();
        if (midiKeyboardWindow != nullptr)
        {
            midiKeyboardWindow->panel.displaySwitches(switchNames);
            midiKeyboardWindow->panel.displayActivity (activity);
            midiKeyboardWindow->panel.reflectPerformance (observedInspectorValues);
            midiKeyboardWindow->panel.reflectPerformance (playbackControls);
            midiKeyboardWindow->panel.reflectPerformance (liveControls);
        }
    }

    // The transport button is a one-click toggle; all placement options
    // are in the macOS View menu rather than a button dropdown.

    void hideAuditionKeyboard()
    {
        dockedKeyboard.releaseNotes();
        dockedKeyboard.clearActivity();
        dockedKeyboard.send = {};
        keyboardDocked = false;
        closeAuditionKeyboard();
        keyboardInputActivity.detach();
        displayedKeyboardTrack = {};
        dockedKeyboardTarget = {};
        lastKeyboardPlaybackPosition.reset();
        auto& prefs = engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue ("studio.keyboardDocked", false);
        prefs.saveIfNeeded();
        resized();
    }

    void setKeyboardDocked (bool dock)
    {
        // Re-selecting the current mode is a no-op; never discard its values.
        if (dock && keyboardDocked && midiKeyboardWindow == nullptr) return;
        if (! dock && ! keyboardDocked && midiKeyboardWindow != nullptr) return;

        displayedPreviewChannel = 0;
        const auto positions = dock && midiKeyboardWindow != nullptr
            ? midiKeyboardWindow->panel.performanceSnapshot()
            : dockedKeyboard.performanceSnapshot();
        if (dock)
        {
            closeAuditionKeyboard();
            keyboardDocked = true;
            dockedKeyboard.setDocked (true);
            dockedKeyboard.reflectPerformance (positions);
            if (auto* track = workflowTrack())
            {
                dockedKeyboardTarget = track->itemID;
                dockedKeyboard.setSelectedInstrument (track->getName());
            }
            else dockedKeyboardTarget = {};
            const SafePointer<StudioView> safe (this);
            dockedKeyboard.onChannelChanged = [safe](int ch) { if (safe) if(auto* t=safe->workflowTrack()) t->state.setProperty("studioAtelierPreviewChannel",ch,nullptr); };
            dockedKeyboard.send = [safe] (const MidiMessage& note)
            {
                if (safe == nullptr || safe->edit == nullptr || safe->busy || ! safe->dockedKeyboardTarget.isValid()) return;
                if (auto* track = te::findAudioTrackForID (*safe->edit, safe->dockedKeyboardTarget))
                    if (studio::findInstrument (*track) != nullptr
                        && safe->edit->getTransport().getCurrentPlaybackContext() != nullptr)
                    {
                        if (note.isController()) studio::writeSharedCC(track->state,note.getControllerNumber(),note.getControllerValue());
                        track->injectLiveMidiMessage (note, {});
                    }
            };
        }
        else
        {
            dockedKeyboard.releaseNotes();
            dockedKeyboard.send = {};
            keyboardDocked = false;
            if (midiKeyboardWindow == nullptr) openFloatingAuditionKeyboard();
            if (midiKeyboardWindow != nullptr)
                midiKeyboardWindow->panel.reflectPerformance (positions);
        }
        keyboardPreferredDocked = dock;
        auto& prefs = engine.getPropertyStorage().getPropertiesFile();
        prefs.setValue ("studio.keyboardDocked", keyboardDocked);
        prefs.setValue ("studio.keyboardPreferredDocked", keyboardPreferredDocked);
        prefs.saveIfNeeded();
        resized();
    }

    void closeAuditionKeyboard()
    {
        if (midiKeyboardWindow == nullptr) return;
        midiKeyboardWindow->panel.releaseNotes();
        midiKeyboardWindow->panel.send = {};
        midiKeyboardWindow->panel.onToggleDock = {};
        midiKeyboardWindow->panel.onHide = {};
        midiKeyboardWindow->onClose = {};
        midiKeyboardWindow->setLookAndFeel (nullptr);
        midiKeyboardWindow.reset();
        keyboardTarget = {};
    }

    void toggleAuditionKeyboard()
    {
        if (keyboardDocked || midiKeyboardWindow != nullptr)
        {
            hideAuditionKeyboard();
            return;
        }
        // Reopen in the last chosen placement, defaulting to the bottom dock.
        setKeyboardDocked (keyboardPreferredDocked);
    }

    void openFloatingAuditionKeyboard()
    {
        if (midiKeyboardWindow != nullptr) return;
        midiKeyboardWindow = std::make_unique<studio::AuditionKeyboardWindow>();
        midiKeyboardWindow->panel.setDocked (false);
        const SafePointer<StudioView> dockHost (this);
        midiKeyboardWindow->panel.onToggleDock = [dockHost]
        {
            // Never destroy the floating window while its Dock button is
            // still executing an onClick handler.
            MessageManager::callAsync ([dockHost]
            {
                if (dockHost != nullptr) dockHost->setKeyboardDocked (true);
            });
        };
        auto* active = workflowTrack();
        keyboardTarget = active != nullptr && studio::findInstrument (*active) != nullptr
            ? active->itemID : te::EditItemID {};
        midiKeyboardWindow->panel.setSelectedInstrument (
            keyboardTarget.isValid() && active != nullptr ? active->getName() : String());
        const SafePointer<StudioView> safe (this);
        midiKeyboardWindow->panel.onChannelChanged = [safe](int ch) { if (safe) if(auto* t=safe->workflowTrack()) t->state.setProperty("studioAtelierPreviewChannel",ch,nullptr); };
        displayedPreviewChannel=0;
        midiKeyboardWindow->panel.send = [safe] (const MidiMessage& note)
        {
            if (safe == nullptr || safe->edit == nullptr || safe->busy
                || ! safe->keyboardTarget.isValid()) return;
            if (auto* track = te::findAudioTrackForID (*safe->edit, safe->keyboardTarget))
                if (studio::findInstrument (*track) != nullptr
                    && safe->edit->getTransport().getCurrentPlaybackContext() != nullptr)
                {
                    if (note.isController()) studio::writeSharedCC(track->state,note.getControllerNumber(),note.getControllerValue());
                    track->injectLiveMidiMessage (note, {});
                }
        };
        midiKeyboardWindow->onClose = [safe]
        {
            if (safe == nullptr || safe->midiKeyboardWindow == nullptr) return;
            safe->midiKeyboardWindow->panel.releaseNotes();
            safe->midiKeyboardWindow->setVisible (false);
            // Do not delete a DocumentWindow in its own close handler.
            MessageManager::callAsync ([safe]
            {
                if (safe != nullptr) safe->closeAuditionKeyboard();
            });
        };
        midiKeyboardWindow->setLookAndFeel (&style);
        midiKeyboardWindow->setVisible (true);
        midiKeyboardWindow->toFront (true);
    }

    void toggleArticulationDock()
    {
        if (articulationWindow != nullptr)
        {
            rememberArticulationWindow();
            // Close may originate in the window's own close-button handler.
            // Keep the window alive until that callback has unwound.
            MessageManager::callAsync ([safe = SafePointer<StudioView> (this)]
            {
                if (! safe || safe->articulationWindow == nullptr) return;
                safe->articulationWindow.reset();
                safe->workspaceBody.addAndMakeVisible (safe->articulation);
                safe->articulation.setFloating (false);
                if (safe->dockMode == DockMode::compact) safe->dockMode = DockMode::split;
                safe->showWorkspace (Workspace::articulations);
            });
            return;
        }

        articulationWindow = std::make_unique<ArticulationWindow> (articulation);
        articulationWindow->setLookAndFeel (&style);
        articulationWindow->onClose = [this] { toggleArticulationDock(); };
        articulationWindow->onAppearanceKey = [this] (const KeyPress& key) { return handleAppearanceKey (key); };
        auto& prefs = engine.getPropertyStorage().getPropertiesFile();
        if (! articulationWindow->restoreWindowStateFromString (prefs.getValue ("studio.articulationWindow")))
            articulationWindow->centreAroundComponent (this, studio::appearance.px (520), studio::appearance.px (300));
        auto bounds = articulationWindow->getBounds();
        if (const auto* display = Desktop::getInstance().getDisplays().getDisplayForRect (bounds))
            articulationWindow->setBounds (bounds.constrainedWithin (displayClientArea (*articulationWindow, *display)));
        articulation.setFloating (true);
        articulationWindow->setVisible (true);
        showWorkspace (Workspace::closed);
    }

    te::AudioTrack* selectedTrack()
    {
        return dynamic_cast<te::AudioTrack*> (selection.getSelectedObject (0));
    }

    te::FolderTrack* selectedFolder()
    {
        return dynamic_cast<te::FolderTrack*> (selection.getSelectedObject (0));
    }

    void showAutomation (bool visible)
    {
        if (! editor) return;
        if (! visible) studio::automation::disarm (*edit);
        automationButton.setToggleState (visible, dontSendNotification);
        auto& view = editor->getEditViewState();
        view.automationVisible = visible;
        view.layoutAutomation();
    }

    void sizeEditor()
    {
        if (editor != nullptr)
        {
            const int width = jmax (1, timeline.getMaximumVisibleWidth() - timeline.getScrollBarThickness());
            const int height = jmax (timeline.getMaximumVisibleHeight(),
                                     editor->getStudioContentHeight());
            if (editor->getWidth() != width || editor->getHeight() != height)
                editor->setSize (width, height);
        }
    }

    void zoomArrangement (double scale)
    {
        if (edit == nullptr || editor == nullptr)
            return;

        auto& view = editor->getEditViewState();
        const double start = view.viewX1.get().inSeconds();
        const double end = view.viewX2.get().inSeconds();
        const double oldSpan = jmax (0.001, end - start);
        const double newSpan = jlimit (1.0, 3600.0, oldSpan * scale);
        double anchor = edit->getTransport().getPosition().inSeconds();
        if (anchor < start || anchor > end)
            anchor = (start + end) / 2.0;

        const double anchorRatio = (anchor - start) / oldSpan;
        const double nextStart = jmax (0.0, anchor - anchorRatio * newSpan);
        view.viewX1 = te::TimePosition::fromSeconds (nextStart);
        view.viewX2 = te::TimePosition::fromSeconds (nextStart + newSpan);
        zoom.setSelectedId (6, dontSendNotification);
        repaint();
    }

    void copySelectedRegions()
    {
        if (edit == nullptr)
            return;
        auto clips = selection.getItemsOfType<te::Clip>();
        if (clips.isEmpty())
        {
            message.setText ("Select one or more regions in the arrangement first.", dontSendNotification);
            return;
        }
        regionClipboard.clear(); audioRangeClipboard = false;
        const auto tracks = te::getAudioTracks (*edit);
        double earliest = std::numeric_limits<double>::max();
        int firstTrack = tracks.size();
        for (auto* clip : clips)
        {
            earliest = jmin (earliest, clip->getPosition().getStart().inSeconds());
            const int index = tracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            if (index >= 0)
                firstTrack = jmin (firstTrack, index);
        }
        if (firstTrack < 0 || firstTrack >= tracks.size())
            return;
        std::vector<RegionClipboardItem> copied;
        copied.reserve ((size_t) clips.size());
        for (auto* clip : clips)
        {
            const int index = tracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            if (index < 0)
                continue;
            copied.push_back ({ te::ClipCopy::fromClip (*clip),
                                clip->getPosition().getStart().inSeconds() - earliest,
                                index - firstTrack });
        }
        regionClipboard = std::move (copied);
        clipboardBaseTrack = firstTrack;
        message.setText (String (regionClipboard.size()) + " region(s) copied. Select a destination track and seek, then Paste.",
                         dontSendNotification);
    }

    void pasteRegions (te::AudioTrack* destination = nullptr)
    {
        if (edit == nullptr || regionClipboard.empty())
            return;
        const auto tracks = te::getAudioTracks (*edit);
        int baseTrack = clipboardBaseTrack;
        if (auto* chosen = destination != nullptr ? destination : selectedTrack())
            baseTrack = tracks.indexOf (chosen);
        if (! isPositiveAndBelow (baseTrack, tracks.size()))
            return;

        const double start = edit->getTransport().getPosition().inSeconds();
        edit->getUndoManager().beginNewTransaction ("Paste regions");
        int pasted = 0;
        te::Clip::Ptr last;
        for (const auto& item : regionClipboard)
        {
            const int index = baseTrack + item.relativeTrack;
            if (! isPositiveAndBelow (index, tracks.size()))
                continue;
            if (auto* inserted = te::insertClipCopy (*tracks[index], item.copy.withNewItemID (*edit)))
            {
                inserted->setStart (te::TimePosition::fromSeconds (start + item.relativeStartSeconds), false, true);
                last = inserted;
                ++pasted;
            }
        }
        if (last != nullptr)
            selection.selectOnly (last.get());
        if (destination != nullptr) edit->getUndoManager().beginNewTransaction();
        message.setText (String (pasted) + " region(s) pasted at the playhead.", dontSendNotification);
    }

    void performRegionAction (int action)
    {
        if (edit == nullptr || busy || edit->getTransport().isRecording())
            return;
        if (action == 3)
        {
            copySelectedRegions();
            return;
        }
        if (action == 4)
        {
            pasteRegions();
            return;
        }
        if (action == 5)
        {
            const int selectedCount = selection.getItemsOfType<te::Clip>().size();
            copySelectedRegions();
            if ((int) regionClipboard.size() != selectedCount)
                return; // Never delete a region if its clipboard copy failed.
        }
        auto clips = selection.getItemsOfType<te::Clip>();
        if (clips.isEmpty())
            return;
        // The owning track's split and ClipCopy insert APIs retain clip
        // state, source offsets, channel data and AU/plugin parameters.
        edit->getUndoManager().beginNewTransaction (action == 1 ? "Split regions"
                                                   : action == 2 ? "Duplicate regions"
                                                   : action == 5 ? "Cut regions" : "Delete regions");
        int count = 0;
        te::Clip::Ptr last;
        for (auto* clip : clips)
        {
            if (auto* track = clip->getClipTrack())
            {
                if (action == 1)
                {
                    const auto pos = edit->getTransport().getPosition();
                    if (pos <= clip->getPosition().getStart() || pos >= clip->getPosition().getEnd())
                        continue;
                    if (auto* right = track->splitClip (*clip, pos))
                    {
                        last = right;
                        ++count;
                    }
                }
                else if (action == 2)
                {
                    const auto nextStart = clip->getPosition().getEnd();
                    if (auto* duplicated = te::insertClipCopy (*track,
                            te::ClipCopy::fromClip (*clip).withNewItemID (*edit)))
                    {
                        duplicated->setStart (nextStart, false, true);
                        last = duplicated;
                        ++count;
                    }
                }
                else if (action == 5 || action == 6)
                {
                    clip->removeFromParent();
                    ++count;
                }
            }
        }
        if (action == 5 || action == 6)
        {
            piano.setClip (nullptr);
            selection.deselectAll();
        }
        else if (last != nullptr)
            selection.selectOnly (last.get());
        message.setText (String (count) + (action == 1 ? " region(s) split."
                                   : action == 2 ? " region(s) duplicated."
                                   : action == 5 ? " region(s) cut." : " region(s) deleted."),
                         dontSendNotification);
    }

    void joinSelectedMidi()
    {
        const auto midi = selection.getItemsOfType<te::MidiClip>();
        if (midi.size() != selection.getItemsOfType<te::Clip>().size())
        {
            message.setText ("Select MIDI regions only to join them.", dontSendNotification);
            return;
        }
        te::MidiClip::Ptr merged;
        const auto result = studio::midi::join (midi, merged);
        if (result.wasOk()) selection.selectOnly (merged.get());
        message.setText (result.wasOk() ? "Joined MIDI regions." : result.getErrorMessage(), dontSendNotification);
    }

    void createGroupDialog (bool groupSelected)
    {
        if (edit == nullptr || ! canEditRegions() || edit->getTransport().isPlaying())
            return;
        Array<te::EditItemID> chosen;
        if (groupSelected)
        {
            for (auto* t : selection.getItemsOfType<te::AudioTrack>())
                chosen.add (t->itemID);
            if (chosen.isEmpty() && workflowTrack() != nullptr)
                chosen.add (workflowTrack()->itemID);
        }
        const auto generation = projectGeneration;
        auto* window = new AlertWindow (groupSelected ? "Group Selected Tracks" : "New Submix Folder",
            "Folders are real audio groups with a summed mixer bus and insert effects.",
            MessageBoxIconType::NoIcon, this);
        window->addTextEditor ("name", "Strings", "Group name");
        window->addButton ("Create Group", 1, KeyPress (KeyPress::returnKey));
        window->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        const SafePointer<StudioView> safe (this);
        window->enterModalState (true, ModalCallbackFunction::create (
            [safe, generation, window, chosen] (int result)
            {
                if (result != 1 || safe == nullptr || safe->projectGeneration != generation
                    || ! safe->canEditRegions() || safe->edit->getTransport().isPlaying())
                    return;
                Array<te::AudioTrack*> members;
                for (const auto& id : chosen)
                {
                    auto* t = safe->trackById (id);
                    if (t == nullptr)
                    {
                        safe->message.setText ("A selected track was removed; folder not created.",
                                               dontSendNotification);
                        return;
                    }
                    members.add (t);
                }
                auto group = studio::tracks::createSubmix (*safe->edit, members,
                    window->getTextEditorContents ("name"));
                if (group == nullptr)
                {
                    safe->message.setText (
                        "Couldn't create group. Use unfrozen top-level tracks and stop playback.",
                        dontSendNotification);
                    return;
                }
                safe->selection.selectOnly (group.get());
                safe->sizeEditor();
                safe->message.setText ("Submix folder created. Move tracks into it using their Track menu; "
                                       "its group fader and effects are in Mixer.", dontSendNotification);
            }), true);
    }

    void showMasterEffects (Component& anchor)
    {
        if(edit==nullptr||busy)return;
        PopupMenu menu;menu.addSectionHeader("Master Effects");
        const auto generation=projectGeneration;
        const SafePointer<StudioView> safe(this);
        for(auto* p:edit->getMasterPluginList().getPlugins())
        {
            if(dynamic_cast<studio::spatial::ConvolutionPlugin*>(p)==nullptr
                && dynamic_cast<studio::spatial::ReverbPlugin*>(p)==nullptr
                && !studio::fx::isNative(p->getPluginType()))continue;
            const auto id=p->itemID;
            PopupMenu actions;
            actions.addItem("Open editor",[safe,generation,id]
            {
                if(safe==nullptr||safe->edit==nullptr||safe->projectGeneration!=generation)return;
                for(auto* current:safe->edit->getMasterPluginList().getPlugins())
                    if(current->itemID==id){if(!safe->showSpatialEffect(*current))current->showWindowExplicitly();break;}
            });
            actions.addItem("Remove",canInsertPlugin()&&!edit->getTransport().isPlaying(),false,[safe,generation,id]
            {
                if(safe==nullptr||safe->edit==nullptr||safe->projectGeneration!=generation||!safe->canInsertPlugin()||
                   safe->edit->getTransport().isPlaying())return;
                for(auto* current:safe->edit->getMasterPluginList().getPlugins())
                    if(current->itemID==id)
                    {
                        auto& undo=safe->edit->getUndoManager();undo.beginNewTransaction("Remove master effect");
                        current->deleteFromParent();undo.beginNewTransaction();break;
                    }
            });
            menu.addSubMenu(p->getName(),actions);
        }
        PopupMenu add;
        for(const auto k:studio::fx::kinds) add.addItem(studio::fx::name(k),canInsertPlugin()&&!edit->getTransport().isPlaying(),false,[safe,generation,k]
        {
            if(safe==nullptr||safe->edit==nullptr||safe->projectGeneration!=generation||!safe->canInsertPlugin()||safe->edit->getTransport().isPlaying())return;
            auto& ed=*safe->edit;auto p=ed.getPluginCache().createNewPlugin(studio::fx::id(k),{});if(!p)return;
            auto& list=ed.getMasterPluginList();auto& undo=ed.getUndoManager();undo.beginNewTransaction("Add master effect");
            const auto volume=ed.getMasterVolumePlugin();list.insertPlugin(p,volume?list.indexOf(volume.get()):-1,nullptr);undo.beginNewTransaction();
            if(list.indexOf(p.get())>=0)p->showWindowExplicitly();
        });
        menu.addSubMenu("Add Native Effect",add);
        menu.addItem("Add Studio Reverb",canInsertPlugin()&&!edit->getTransport().isPlaying(),false,[safe,generation]
        {
            if(safe==nullptr||safe->edit==nullptr||safe->projectGeneration!=generation||!safe->canInsertPlugin()||
               safe->edit->getTransport().isPlaying())return;
            auto& ed=*safe->edit;
            auto p=ed.getPluginCache().createNewPlugin(studio::spatial::ReverbPlugin::xmlTypeName,{});
            if(!p)return;
            auto& list=ed.getMasterPluginList();auto& undo=ed.getUndoManager();
            undo.beginNewTransaction("Add master reverb");
            const auto volume=ed.getMasterVolumePlugin();
            list.insertPlugin(p,volume?list.indexOf(volume.get()):-1,nullptr);
            undo.beginNewTransaction();
            if(list.indexOf(p.get())>=0)safe->showSpatialEffect(*p);
        });
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&anchor));
    }

    void showGroupEffects (te::EditItemID id, Component& anchor)
    {
        if (edit == nullptr || busy) return;
        auto* group = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*edit, id));
        if (group == nullptr) return;
        PopupMenu menu;
        menu.addSectionHeader (group->getName() + " - Submix Effects");
        for (auto* p : group->pluginList.getPlugins())
        {
            if (dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr
                || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr
                || dynamic_cast<te::VCAPlugin*> (p) != nullptr)
                continue;
            const auto pluginId = p->itemID;
            PopupMenu actions;
            actions.addItem ("Open", [safe = SafePointer<StudioView> (this), id, pluginId]
            {
                if (safe == nullptr || safe->edit == nullptr) return;
                if (auto* folder = dynamic_cast<te::FolderTrack*> (
                    te::findTrackForID (*safe->edit, id)))
                    for (auto* current : folder->pluginList.getPlugins())
                        if (current->itemID == pluginId) { if (!safe->showSpatialEffect(*current)) current->showWindowExplicitly(); break; }
            });
            actions.addItem ("Remove Effect", canInsertPlugin() && ! edit->getTransport().isPlaying(),
                false, [safe = SafePointer<StudioView> (this), id, pluginId]
                {
                    if (safe == nullptr || safe->edit == nullptr || ! safe->canInsertPlugin()
                        || safe->edit->getTransport().isPlaying()) return;
                    if (auto* folder = dynamic_cast<te::FolderTrack*> (
                        te::findTrackForID (*safe->edit, id)))
                        for (auto* current : folder->pluginList.getPlugins())
                            if (current->itemID == pluginId
                                && dynamic_cast<te::VolumeAndPanPlugin*> (current) == nullptr
                                && dynamic_cast<te::LevelMeterPlugin*> (current) == nullptr)
                            {
                                auto& undo = safe->edit->getUndoManager();
                                undo.beginNewTransaction ("Remove submix effect");
                                current->deleteFromParent();
                                undo.beginNewTransaction();
                                break;
                            }
                });
            menu.addSubMenu (p->getName(), actions);
        }
        PopupMenu add;
        for (const auto& effect : { std::pair { studio::fx::name(studio::fx::Kind::equalizer), studio::fx::id(studio::fx::Kind::equalizer) },
                                     { studio::fx::name(studio::fx::Kind::compressor), studio::fx::id(studio::fx::Kind::compressor) },
                                     { studio::fx::name(studio::fx::Kind::multiband), studio::fx::id(studio::fx::Kind::multiband) },
                                     { studio::fx::name(studio::fx::Kind::limiter), studio::fx::id(studio::fx::Kind::limiter) },
                                     { studio::fx::name(studio::fx::Kind::gate), studio::fx::id(studio::fx::Kind::gate) },
                                     { studio::fx::name(studio::fx::Kind::deesser), studio::fx::id(studio::fx::Kind::deesser) },
                                     { studio::fx::name(studio::fx::Kind::delay), studio::fx::id(studio::fx::Kind::delay) },
                                     { studio::fx::name(studio::fx::Kind::modulation), studio::fx::id(studio::fx::Kind::modulation) },
                                     { studio::fx::name(studio::fx::Kind::saturation), studio::fx::id(studio::fx::Kind::saturation) },
                                     { studio::fx::name(studio::fx::Kind::stereo), studio::fx::id(studio::fx::Kind::stereo) },
                                     { studio::fx::name(studio::fx::Kind::analysis), studio::fx::id(studio::fx::Kind::analysis) },
                                     { "Studio Reverb", studio::spatial::ReverbPlugin::xmlTypeName } })
        {
            const String label (effect.first), kind (effect.second);
            add.addItem (label, canInsertPlugin() && ! edit->getTransport().isPlaying(), false,
                [safe = SafePointer<StudioView> (this), id, kind]
                {
                    if (safe == nullptr || ! safe->canInsertPlugin()
                        || safe->edit->getTransport().isPlaying()) return;
                    auto* folder = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*safe->edit, id));
                    if (folder == nullptr) return;
                    auto effectPlugin = safe->edit->getPluginCache().createNewPlugin (kind, {});
                    if (effectPlugin == nullptr) return;
                    auto& undo = safe->edit->getUndoManager();
                    undo.beginNewTransaction ("Add group effect");
                    auto* volume = folder->getVolumePlugin();
                    const int index = volume != nullptr ? folder->pluginList.indexOf (volume) : -1;
                    folder->pluginList.insertPlugin (effectPlugin, index, nullptr);
                    undo.beginNewTransaction();
                    if(dynamic_cast<studio::spatial::ReverbPlugin*>(effectPlugin.get())!=nullptr)
                        safe->showSpatialEffect(*effectPlugin);
                });
        }
        menu.addSubMenu ("Add Group Effect", add);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
    }

    void populateFolderEditMenu (PopupMenu& parent, te::FolderTrack& group,
                                 bool nested = true)
    {
        const auto id = group.itemID;
        PopupMenu folderMenu;
        auto& menu = nested ? folderMenu : parent;
        const auto safe = SafePointer<StudioView> (this);
        const bool collapsed = (bool) group.state.getProperty ("studioFolderCollapsed", false);
        menu.addItem (collapsed ? "Expand Group" : "Collapse Group", [safe, id]
        {
            if (safe == nullptr || safe->edit == nullptr) return;
            if (auto* target = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*safe->edit, id)))
            {
                auto& undo = safe->edit->getUndoManager();
                undo.beginNewTransaction ("Toggle group visibility");
                target->state.setProperty ("studioFolderCollapsed",
                    ! (bool) target->state.getProperty ("studioFolderCollapsed", false), &undo);
                undo.beginNewTransaction();
                safe->sizeEditor();
            }
        });
        menu.addItem ("Rename Group...", [safe, id, generation = projectGeneration]
        {
            if (safe == nullptr || safe->edit == nullptr) return;
            auto* target = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*safe->edit, id));
            if (target == nullptr) return;
            auto* window = new AlertWindow ("Rename Submix Group", {}, MessageBoxIconType::NoIcon, safe.getComponent());
            window->addTextEditor ("name", target->getName(), "Group name");
            window->addButton ("Rename", 1, KeyPress (KeyPress::returnKey));
            window->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            window->enterModalState (true, ModalCallbackFunction::create (
                [safe, generation, id, window] (int result)
                {
                    if (result != 1 || safe == nullptr || safe->projectGeneration != generation
                        || ! safe->canEditRegions()) return;
                    if (auto* current = dynamic_cast<te::FolderTrack*> (
                        te::findTrackForID (*safe->edit, id)))
                    {
                        const auto name = window->getTextEditorContents ("name").trim();
                        if (name.isNotEmpty())
                        {
                            safe->edit->getUndoManager().beginNewTransaction ("Rename submix group");
                            current->setName (name);
                        }
                    }
                }), true);
        });
        menu.addItem ("Group Effects...", [safe, id]
        {
            if (safe != nullptr) safe->showGroupEffects (id, safe->trackOptions);
        });
        if (group.getAllSubTracks (false).isEmpty())
            menu.addItem ("Delete Empty Group", canEditRegions(), false, [safe, id]
            {
                if (safe == nullptr || ! safe->canEditRegions()
                    || safe->edit->getTransport().isPlaying()) return;
                if (auto* folder = dynamic_cast<te::FolderTrack*> (
                    te::findTrackForID (*safe->edit, id)))
                    if (folder->getAllSubTracks (false).isEmpty())
                    {
                        auto& undo = safe->edit->getUndoManager();
                        undo.beginNewTransaction ("Delete empty group");
                        safe->edit->deleteTrack (folder);
                        safe->sizeEditor();
                    }
            });
        if (nested) parent.addSubMenu ("Submix Group - " + group.getName(), folderMenu);
    }

    void populateTrackEditMenu (PopupMenu& parent, te::AudioTrack& track, bool nested = true)
    {
        const auto id = track.itemID;
        PopupMenu subMenu;
        PopupMenu& tracks = nested ? subMenu : parent;
        tracks.addItem ("Show Automation Lane", trackMenuAction (id,
            [] (StudioView& owner, te::AudioTrack& target)
            {
                if (! owner.editor) return;
                owner.showAutomation (true);
                auto& view = owner.editor->getEditViewState();
                if (! view.lanesFor (&target)) view.setLanes (target.itemID, 1);
            }));
        if (studio::findInstrument (track) != nullptr)
        {
            tracks.addItem ("Open Instrument Editor", trackMenuAction (id,
                [] (StudioView& view, te::AudioTrack& target)
                {
                    if (auto* plugin = studio::findInstrument (target))
                        if (! view.showNativeInstrument (*plugin)) plugin->showWindowExplicitly();
                }));
            tracks.addItem ("Show Instrument Inspector", trackMenuAction (id,
                [] (StudioView& view, te::AudioTrack& target)
                {
                    view.selection.selectOnly (&target);
                    view.setInspectorOpen (true);
                }));
            tracks.addSeparator();
        }
        const auto general = studio::tracks::restriction (track, false);
        const auto destructive = studio::tracks::restriction (track, true);
        if(canEditRegions()&&!track.isFrozen(te::Track::anyFreeze)){
            PopupMenu recordingInputs;
            populateRecordingInputMenu(recordingInputs,track);
            tracks.addSubMenu("Recording Input",recordingInputs);
        }
        PopupMenu heights;
        const int currentHeight = (int) track.state.getProperty ("studioTrackHeight", 50);
        for (const auto& option : { std::pair { "Compact", 36 }, { "Normal", 50 },
                                     { "Tall", 84 }, { "Extra Tall", 132 }, { "Maximum", 240 } })
        {
            const int points = option.second;
            heights.addItem (String (option.first) + " - " + String (points) + " pt",
                true, currentHeight == points,
                trackMenuAction (id, [points] (StudioView& studio, te::AudioTrack& target)
                {
                    auto& undo = target.edit.getUndoManager();
                    undo.beginNewTransaction ("Set track height");
                    target.state.setProperty ("studioTrackHeight", points, &undo);
                    studio.sizeEditor();
                }));
        }
        tracks.addSubMenu ("Track Height (or drag lower edge)", heights, general.isEmpty());
        if (auto* currentGroup = track.getParentFolderTrack())
            tracks.addItem ("Move Out of Group: " + currentGroup->getName(), general.isEmpty(), false,
                trackMenuAction (id, [] (StudioView& studio, te::AudioTrack& member)
                {
                    if (! studio::tracks::removeFromSubmix (member))
                        studio.message.setText ("Couldn't move track out of group.", dontSendNotification);
                    studio.sizeEditor();
                }));
        else if (! studio::spatial::isRoomReturn (track))
        {
            PopupMenu destinations;
            for (auto* candidate : te::getAllTracks (*edit))
                if (auto* folder = dynamic_cast<te::FolderTrack*> (candidate))
                {
                    const auto groupId = folder->itemID;
                    destinations.addItem (folder->getName(), general.isEmpty(), false,
                        trackMenuAction (id, [groupId] (StudioView& studio, te::AudioTrack& member)
                        {
                            if (auto* dst = dynamic_cast<te::FolderTrack*> (
                                te::findTrackForID (*studio.edit, groupId)))
                            {
                                if (! studio::tracks::moveIntoSubmix (member, *dst))
                                    studio.message.setText ("Couldn't add track to group.", dontSendNotification);
                                studio.sizeEditor();
                            }
                        }));
                }
            if (destinations.getNumItems() > 0)
                tracks.addSubMenu ("Move Track into Group", destinations);
        }
        tracks.addItem ("Rename...", general.isEmpty(), false, trackMenuAction (id,
            [] (StudioView& view, te::AudioTrack& target) { view.renameTrack (target); }));
        for (const auto direction : { -1, 1 })
            tracks.addItem (direction < 0 ? "Move up" : "Move down", studio::tracks::canMove (track, direction),
                false, trackMenuAction (id, [direction] (StudioView&, te::AudioTrack& target)
                {
                    studio::tracks::move (target, direction);
                }));
        tracks.addItem ("Duplicate (muted)", destructive.isEmpty(), false, trackMenuAction (id,
            [] (StudioView& view, te::AudioTrack& target)
            {
                if (auto copy = studio::tracks::duplicate (target))
                {
                    view.selection.selectOnly (copy.get());
                    view.message.setText ("Duplicated track. Unmute the copy when ready.", dontSendNotification);
                }
                else
                    view.message.setText ("Could not duplicate the track.", dontSendNotification);
            }));
        tracks.addItem ("Delete track", destructive.isEmpty(), false, trackMenuAction (id,
            [] (StudioView& view, te::AudioTrack& target)
            {
                view.piano.setClip (nullptr);
                studio::tracks::remove (target);
                view.message.setText ("Deleted track. Use Undo to restore it.", dontSendNotification);
            }));
        if (destructive.isNotEmpty())
            tracks.addSectionHeader (destructive);
        if (! nested)
        {
            PopupMenu headerMenu;
            for (const auto& option : std::initializer_list<std::pair<const char*, const char*>> {
                     { "studioHeaderVolume", "Volume mini-fader" },
                     { "studioHeaderPan", "Pan mini-control" },
                     { "studioHeaderMeter", "Audio activity meter" } })
            {
                const Identifier key (option.first);
                const bool enabled = (bool) track.state.getProperty (key, false);
                headerMenu.addItem (option.second, true, enabled,
                    trackMenuAction (id, [key, enabled] (StudioView&, te::AudioTrack& target)
                    {
                        target.state.setProperty (key, ! enabled, &target.edit.getUndoManager());
                    }));
            }
            headerMenu.addSeparator();
            headerMenu.addItem ("Show All Mini Controls", trackMenuAction (id,
                [] (StudioView&, te::AudioTrack& target)
                {
                    auto& undo = target.edit.getUndoManager();
                    undo.beginNewTransaction ("Show track header mini controls");
                    for (const auto* property : { "studioHeaderVolume", "studioHeaderPan", "studioHeaderMeter" })
                        target.state.setProperty (Identifier (property), true, &undo);
                }));
            headerMenu.addItem ("Hide All Mini Controls", trackMenuAction (id,
                [] (StudioView&, te::AudioTrack& target)
                {
                    auto& undo = target.edit.getUndoManager();
                    undo.beginNewTransaction ("Hide track header mini controls");
                    for (const auto* property : { "studioHeaderVolume", "studioHeaderPan", "studioHeaderMeter" })
                        target.state.setProperty (Identifier (property), false, &undo);
                }));
            tracks.addSeparator();
            tracks.addSubMenu ("Track Header Controls", headerMenu);
        }
        if (nested)
            parent.addSubMenu ("Track - " + track.getName(), subMenu);
    }

    void renameTrack (te::AudioTrack& track)
    {
        auto* window = new AlertWindow ("Rename track", {}, MessageBoxIconType::NoIcon, this);
        window->addTextEditor ("name", track.getName(), "Track name");
        window->addButton ("Rename", 1, KeyPress (KeyPress::returnKey));
        window->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        const auto id = track.itemID;
        window->enterModalState (true, ModalCallbackFunction::create ([safe, generation, id, window] (int result)
        {
            if (result != 1 || safe == nullptr || safe->projectGeneration != generation || ! safe->canTransferMidi())
                return;
            auto* current = safe->trackById (id);
            const auto name = window->getTextEditorContents ("name").trim();
            if (current != nullptr && ! studio::tracks::rename (*current, name))
                safe->message.setText ("Enter a name for the track.", dontSendNotification);
        }), true);
    }

    void showRegionActions (Component* anchor = nullptr, te::EditItemID clicked = {})
    {
        PopupMenu menu;
        const bool editable = canEditRegions();
        const bool selected = editable && selection.getItemsOfType<te::Clip>().size() > 0;
        if (edit != nullptr)
        {
            PopupMenu snap;
            const auto division = studio::regionSnapStep (*edit);
            for (const auto& [label, step] : std::initializer_list<std::pair<const char*, double>> {
                   { "Off", 0 }, { "Beat", 1 }, { "Half beat", 0.5 },
                   { "Quarter beat", 0.25 }, { "Beat triplet", 1.0 / 3.0 } })
            {
                const SafePointer<StudioView> safe (this);
                const auto generation = projectGeneration;
                snap.addItem (label, true, step == division, [safe, generation, step]
                {
                    if (safe != nullptr && safe->projectGeneration == generation && safe->canEditRegions())
                        safe->edit->state.setProperty (studio::regionSnapProperty, step, nullptr);
                });
            }
            menu.addSubMenu ("Arrangement snap", snap);
        }
        if (edit != nullptr)
        {
            const auto waves = selection.getItemsOfType<te::WaveAudioClip>();
            auto* clip = clicked.isValid() ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*edit, clicked))
                                          : waves.getFirst();
            if (clip != nullptr)
            {
                const SafePointer<StudioView> safe (this);
                const auto generation = projectGeneration;
                menu.addItem ("Open in Audio Editor", ! busy, false, [safe, generation, id = clip->itemID]
                {
                    if (safe != nullptr && safe->projectGeneration == generation) safe->openAudioEditor (id);
                });
                menu.addSeparator();
            }
        }
        menu.addItem (1, "Split selected at playhead", selected);
        menu.addItem (2, "Duplicate selected", selected);
        menu.addSeparator();
        menu.addItem (3, "Copy selected regions", selected);
        menu.addItem (4, "Paste at playhead", editable && ! regionClipboard.empty());
        menu.addItem (5, "Cut selected regions", selected);
        menu.addItem (6, "Delete selected regions", selected);
        menu.addItem (9, "Join selected MIDI regions", selection.getItemsOfType<te::MidiClip>().size() >= 2
                      && selection.getItemsOfType<te::MidiClip>().size() == selection.getItemsOfType<te::Clip>().size()
                      && edit != nullptr && ! edit->getTransport().isPlaying());
        menu.addSeparator();
        menu.addItem (7, "Undo", edit != nullptr && edit->getUndoManager().canUndo());
        menu.addItem (8, "Redo", edit != nullptr && edit->getUndoManager().canRedo());
        Component::SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (anchor != nullptr ? anchor : &bars),
                            [safe, generation] (int choice)
                            {
                                if (safe == nullptr || choice == 0 || safe->projectGeneration != generation || ! safe->canEditRegions())
                                    return;
                                if (choice == 7)
                                    safe->edit->undo();
                                else if (choice == 8)
                                    safe->edit->redo();
                                else if (choice == 9)
                                    safe->joinSelectedMidi();
                                else
                                    safe->performRegionAction (choice);
                                safe->repaint (safe->rulerRow);
                            });
    }

    bool canEditRegions() const
    {
        return !ostinatoCursor && edit != nullptr && ! busy && studio::transportSettled (*edit) && ! recentlyStoppedRecording();
    }

    void timerCallback() override
    {
        processPendingDocument();
        updateProjectRecovery();
        if(ostinatoWindow&&ostinatoWindow->isVisible()&&++ostinatoRefreshTicks>=6){ostinatoRefreshTicks=0;refreshOstinato();}
        // Picking another sound device can recreate Tracktion output groups.
        // Correct a newly selected mono group only while stopped, never in an audio callback.
        if (++stereoScanTicks >= 24)
        {
            stereoScanTicks = 0;
            scheduleAutomaticAppearance(); // Retry after a resize gesture has finished.
            if (edit == nullptr || (! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording()))
                ensureStereoOutputGroup();
        }
       #if JUCE_MAC
        updateSeatingVisibility();
       #endif
        monitorButton.setButtonText (monitor.isActive() ? "* MIDI Monitor" : "MIDI Monitor");
        monitorButton.setColour (TextButton::textColourOffId,
                                 monitor.isActive() ? Colour (0xff8edec0) : Colours::white);
        // Tracktion creates AU instances during project setup. The successful
        // manual retry proves that resubmitting the *on-disk* state after loading
        // can restore ARIA. Defer one automatic attempt until instances are
        // available and have had a short settling interval (not audio callback).
        maybeAutoRestoreAria();
        completePendingPlugin();
        restoreDlsPrograms();
        completeImportedPreset();
        updateProjectLoad();
        updateWavExport();
        filmWorkspace.tick();
        // AVKit is embedded as a native view. Track its screen bounds for tooltips.
        fitDockedPicture();
        const bool ready = edit != nullptr && ! busy;
        const bool recording = edit != nullptr && edit->getTransport().isRecording();
        for (auto* button : { &newProject, &openProject, &audioSettings, &plugins })
            button->setEnabled (! busy && ! recording);
        regionActions.setEnabled (ready && ! recording);
        for (auto* button : { &saveProject, &saveAsProject, &addMidi,
                              &addAudio, &importAudio, &addMidiClip })
            button->setEnabled (ready && ! recording);
        addSynthTrack.setEnabled (canInsertPlugin());
        addSamplerTrack.setEnabled (canInsertPlugin());
        // ARIA review protects Save and the original AU state, not MIDI editing.
        // A loaded project must remain editable while its ARIA slots are checked.
        piano.setEditingEnabled (ready && ! recording);
        const bool playing = edit != nullptr && edit->getTransport().isPlaying();
        updatePerformanceWrite(playing,recording);
        const bool transportReady = ready && studio::transportSettled (*edit) && ! recentlyStoppedRecording();
        music.refresh (transportReady);
        cycleButton.setEnabled (transportReady);
        clickButton.setEnabled (transportReady);
        tempo.setEnabled (transportReady && ! playing);
        meter.setEnabled (transportReady && ! playing);
        cycleButton.setToggleState (edit != nullptr && edit->getTransport().looping, dontSendNotification);
        clickButton.setToggleState (edit != nullptr && edit->clickTrackEnabled, dontSendNotification);
        importMidi.setEnabled (transportReady && ! playing);
        exportMidi.setEnabled (transportReady && ! playing);
        exportWav.setEnabled (canStartAudioExport() && ! filmWorkspace.isRendering());
        rewind.setEnabled (transportReady);
        play.setEnabled (!chaseStarting && (transportReady || (ready && recording)));
        play.setToggleState (playing && ! recording, dontSendNotification);
        stop.setEnabled (ready && (playing || recording || ostinatoCursor != nullptr || chaseStarting));
        record.setEnabled (ready && (recording || (transportReady && ! edit->getTransport().looping)));
        record.setToggleState (recording, dontSendNotification);
        zoom.setEnabled (ready);
        automationButton.setEnabled (ready);
        arrangementZoomOut.setEnabled (ready);
        arrangementZoomIn.setEnabled (ready);
        retryAriaButton.setEnabled (ready && ! recording && ariaReviewPending);
        confirmAriaButton.setEnabled (ready && ! recording && ariaReviewPending && ! autoAriaRetryPending);
        if (edit != nullptr)
        {
            auto& transport = edit->getTransport();
            record.setTooltip (recording ? "Stop recording and keep the take"
                                         : transport.looping ? "Disable cycle playback to record a linear take"
                                         : "Start recording");
            const auto now = transport.getPosition();
            piano.setTransportPosition (now);
            const auto centiseconds = static_cast<int64> (juce::jmax (0.0, now.inSeconds()) * 100.0);
            const auto elapsed = String (centiseconds / 6000).paddedLeft ('0', 2) + ":"
                               + String (centiseconds / 100 % 60).paddedLeft ('0', 2) + "."
                               + String (centiseconds % 100).paddedLeft ('0', 2);
            position.setValue (elapsed);
            if (! position.isVisible()) bars.setTooltip ("Elapsed " + elapsed);
            const auto& sequence = edit->tempoSequence;
            const auto tempoHash = sequence.getInternalSequence().hash();
            if (displayedCycle != transport.getLoopRange() || displayedLooping != transport.looping.get()
                || displayedTempoHash != tempoHash)
            {
                displayedCycle = transport.getLoopRange();
                displayedLooping = transport.looping.get();
                displayedTempoHash = tempoHash;
                repaint (rulerRow);
                repaint (timeline.getBounds());
                piano.repaint();
            }
            const auto musical = sequence.toBarsAndBeats (now);
            const auto& signature = sequence.getTimeSigAt (now);
            bars.setValue (String (musical.bars + 1) + "." + String (musical.getWholeBeats() + 1));
            tempo.setValue (String (sequence.getBpmAt (now), 1));
            meter.setValue (String (signature.numerator.get()) + "/" + String (signature.denominator.get()));
            sizeEditor();
        }

        const auto selectedMidiClips = selection.getItemsOfType<te::MidiClip>();
        if (! selectedMidiClips.isEmpty())
        {
            // Use the earliest region as the active edit target so the
            // other selected clips line up to its right in the piano roll.
            auto* primary = selectedMidiClips.getFirst();
            for (auto* candidate : selectedMidiClips)
                if (candidate->getPosition().getStart() < primary->getPosition().getStart())
                    primary = candidate;
            if (piano.getClip() != primary)
            {
                piano.setClip (primary);
                if (workspace != Workspace::closed && workspace != Workspace::audioEditor && workspace != Workspace::articulations
                    && workspace != Workspace::mix && workspace != Workspace::filmScoring
                    && dockMode != DockMode::compact)
                    showWorkspace (Workspace::piano);
            }
            piano.setComparisonClips (selectedMidiClips);
        }
        else
            piano.setComparisonClips ({});

        if (audioEditor.isVisible()) syncAudioEditor();

        auto* track = selectedTrack();
        StringArray names;
        const auto tracks = edit != nullptr ? te::getAudioTracks (*edit) : juce::Array<te::AudioTrack*>();
        if (edit != nullptr)
        {
            if(!ostinatoCursor) midiFocusStatus = midiFocus.follow (*edit, workflowTrack(), followSelectedMidi,
                ready && ! recording && ! recentlyStoppedRecording(), engine.getDeviceManager());
            for (auto* item : tracks)
                names.add (item->getName());
        }
        else
            midiFocusStatus.clear();
        refreshKeyboardActivity();
        if (names != trackNames)
            trackNames = std::move (names);
        trackOptions.setEnabled (ready && workflowTrack() != nullptr);
        addTrackButton.setEnabled (ready && canEditRegions());
        removeTrackButton.setEnabled (ready && canEditRegions() && workflowTrack() != nullptr);
        trackDetails.setColour (Label::textColourId, recording ? studio::colours::record : studio::colours::secondary);
        const bool focusNeedsAttention = midiFocusStatus.contains ("record-armed")
            || midiFocusStatus.contains ("multi-track") || midiFocusStatus.contains ("Release ");
        trackDetails.setText (recording ? String ("Recording")
            : focusNeedsAttention ? midiFocusStatus
            : workflowTrack() != nullptr && midiFocus.isFollowing (workflowTrack()->itemID) ? midiFocusStatus
            : track == nullptr ? String (trackNames.size()) + " tracks"
            : EngineHelpers::isTrackArmed (*track) ? "Record armed"
            : EngineHelpers::trackHasInput (*track) ? "Input assigned" : "No input assigned", dontSendNotification);
        trackDetails.setTooltip (midiFocusStatus);

        if ((++workspaceTicks & 1u) == 0)
        {
            if (refreshSamplerTransport()) resized();
            instrumentWorkspace.updateSelection (workflowTrack(), tracks,
                workspace == Workspace::instrumentEditor || instrumentWorkspace.isFloating());
            refreshInstrumentWorkflow (tracks, selectedMidiClips.size() == 1 ? selectedMidiClips.getFirst() : nullptr);
            auto* context = workflowTrack();
            refreshUniversalInstrument();
            if (performance.isVisible()) performance.refresh (context, transportReady);
            if (inspectorOpen)
            {
                const auto recovery = ariaReviewPending
                    ? (autoAriaRetryPending ? "ARIA recovery | Restore pending"
                                            : "ARIA recovery | Verify sound before saving")
                    : "ARIA recovery | No verification pending";
                const auto* clip = selectedMidiClips.size() == 1 ? selectedMidiClips.getFirst() : nullptr;
                const bool priorAtelier = inspectorDrawer.isShowingAtelier();
                inspectorDrawer.refresh (context, ready, canEditRegions(), recovery,
                    clip != nullptr && context != nullptr && clip->getAudioTrack() == context ? clip : nullptr);
                if (priorAtelier != inspectorDrawer.isShowingAtelier())
                    resized(); // Reclaim or reserve the appropriate sidebar width.
            }
            if (articulation.isShowing() || articulationStrip.isVisible())
            {
                articulation.refresh (context, selectedMidiClips.size() == 1 ? selectedMidiClips.getFirst() : nullptr, ready);
                if (articulationStrip.isVisible()) articulationStrip.refresh();
            }
            if (spatialWorkspace.isShowing() || (stageWindow && stageWindow->isVisible()))
            {
                auto selectedTracks = selection.getItemsOfType<te::AudioTrack>();
                if (selectedTracks.isEmpty())
                    if (auto* context = workflowTrack()) selectedTracks.add (context);
                const bool canRoute = ready && ! recording && ! ariaReviewPending && ! edit->getTransport().isPlaying();
                if (spatialWorkspace.isShowing()) spatialWorkspace.refresh (tracks, selectedTracks, ready && ! recording, canRoute);
                if (stageWindow && stageWindow->isVisible())
                    stageWindow->workspace().refresh (tracks, selectedTracks, ready && ! recording, canRoute);
            }
        }
    }

    // Diagnostics intentionally contain metadata only, never AU state bytes or sample paths.
    void writeRestoreLog (const String& detail)
    {
        if (restoreLogFile == File())
        {
            auto folder = File::getSpecialLocation (File::userApplicationDataDirectory)
                              .getChildFile ("Studio");
            folder.createDirectory();
            restoreLogFile = folder.getChildFile ("aria-restore.log");
        }
        restoreLogFile.appendText (Time::getCurrentTime().toISO8601 (true) + " | " + detail + "\n");
    }

    static bool isAriaPlugin (te::ExternalPlugin& plugin)
    {
        return plugin.getName().containsIgnoreCase ("ARIA Player");
    }

    // Read directly from the disk XML, not from a live Tracktion plugin.
    // The latter can already contain the AU's freshly initialized empty state.
    static std::vector<OriginalAriaState> readOriginalAriaStates (const XmlElement& root)
    {
        std::vector<OriginalAriaState> result;
        std::function<void(const XmlElement&)> visit = [&] (const XmlElement& element)
        {
            if (element.hasTagName ("PLUGIN")
                && element.getStringAttribute ("name").containsIgnoreCase ("ARIA Player"))
            {
                auto encoded = element.getStringAttribute ("state");
                MemoryBlock decoded;
                if (encoded.isNotEmpty() && decoded.fromBase64Encoding (encoded)
                    && decoded.getSize() > 0)
                {
                    result.push_back ({ element.getStringAttribute ("id"),
                                        encoded,
                                        element.getStringAttribute ("programNum"),
                                        decoded.getSize() });
                }
            }
            forEachXmlChildElement (element, child)
                visit (*child);
        };
        visit (root);
        return result;
    }

    static File ariaBackupFor (const File& file)
    {
        const auto root = packageEditRoot (file);
        return root != File() ? root.getChildFile ("Backups").getChildFile ("Session.pre-aria-restore.tracktionedit")
                              : file.getSiblingFile (file.getFileNameWithoutExtension() + ".pre-aria-restore.tracktionedit");
    }

    void prepareAriaRecoveryOnLoad (bool backupAvailable)
    {
        ariaReviewPending = ! originalAriaStates.empty();
        if (! ariaReviewPending)
            return;

        for (const auto& saved : originalAriaStates)
            writeRestoreLog ("Captured original on-disk ARIA state before load: plugin id="
                             + saved.pluginId + "; bytes=" + String (saved.decodedBytes));
        writeRestoreLog ("Original on-disk ARIA states=" + String (originalAriaStates.size())
                         + "; backup " + (backupAvailable ? "available" : "FAILED")
                         + "; Save locked pending verification.");
        if (! backupAvailable)
            message.setText ("WARNING: could not back up ARIA project. Saving is blocked.",
                             dontSendNotification);
    }

    void maybeAutoRestoreAria()
    {
        if (! autoAriaRetryPending || ! ariaReviewPending || edit == nullptr || busy)
            return;

        if (edit->getTransport().isPlaying() || edit->getTransport().isRecording())
            return;

        const auto elapsed = Time::getMillisecondCounter() - autoAriaRetryScheduledAt;
        if (elapsed < 1000)
            return;

        // Wait for all matching ARIA instances. This is a bounded readiness
        // check, not a blind repeating state injection.
        int readyCount = 0;
        for (const auto& saved : originalAriaStates)
        {
            bool foundReady = false;
            for (auto* track : te::getAudioTracks (*edit))
                for (auto* plugin : track->pluginList)
                    if (auto* external = dynamic_cast<te::ExternalPlugin*> (plugin))
                        if (isAriaPlugin (*external)
                            && external->state.getProperty ("id").toString() == saved.pluginId)
                        {
                            external->initialiseFully();
                            foundReady = ! external->isInitialisingAsync()
                                         && external->getAudioPluginInstance() != nullptr;
                            break;
                        }
            if (foundReady)
                ++readyCount;
        }

        if (readyCount != static_cast<int> (originalAriaStates.size()))
        {
            if (elapsed >= 10000)
            {
                autoAriaRetryPending = false;
                writeRestoreLog ("Automatic ARIA retry timed out: ready=" + String (readyCount)
                                 + "/" + String (originalAriaStates.size())
                                 + "; manual Retry ARIA remains available.");
                message.setText ("ARIA not ready automatically. Use Retry ARIA; do not save until verified.",
                                 dontSendNotification);
            }
            return;
        }

        autoAriaRetryPending = false;  // Exactly one attempt for this project load.
        writeRestoreLog ("Automatic ARIA retry: all " + String (readyCount)
                         + " plugin(s) instantiated; using original on-disk state.");
        retryAriaRestoration (true);
    }

    void retryAriaRestoration (bool automatic = false)
    {
        if (! automatic)
            autoAriaRetryPending = false;
        if (edit == nullptr || ! ariaReviewPending || edit->getTransport().isPlaying()
            || edit->getTransport().isRecording())
        {
            message.setText ("Stop playback before retrying ARIA state.", dontSendNotification);
            return;
        }

        int attempted = 0, unavailable = 0, unmatched = 0;
        for (const auto& original : originalAriaStates)
        {
            te::ExternalPlugin* target = nullptr;
            String trackName;
            for (auto* track : te::getAudioTracks (*edit))
                for (auto plugin : track->pluginList)
                    if (auto* external = dynamic_cast<te::ExternalPlugin*> (plugin))
                        if (isAriaPlugin (*external)
                            && external->state.getProperty ("id").toString() == original.pluginId)
                        {
                            target = external;
                            trackName = track->getName();
                            break;
                        }

            if (target == nullptr)
            {
                ++unmatched;
                writeRestoreLog ("Retry skipped: cannot match ARIA plugin id=" + original.pluginId);
                continue;
            }

            target->initialiseFully();
            if (target->getAudioPluginInstance() == nullptr)
            {
                ++unavailable;
                writeRestoreLog ("Retry skipped " + trackName + ": instance unavailable; error="
                                 + target->getLoadError());
                continue;
            }

            // Temporary tree contains the true original bytes from disk, *not*
            // target->state, which Tracktion/ARIA may have modified on load.
            ValueTree originalState ("PLUGIN");
            originalState.setProperty ("state", original.encodedState, nullptr);
            if (original.programNumber.isNotEmpty())
                originalState.setProperty ("programNum", original.programNumber.getIntValue(), nullptr);

            MemoryBlock before;
            target->getPluginStateFromTree (before);
            writeRestoreLog ("Retry original ARIA " + trackName + ": disk bytes="
                             + String (original.decodedBytes) + "; live tree bytes="
                             + String (before.getSize()) + "; plugin id=" + original.pluginId);
            target->restorePluginStateFromValueTree (originalState);
            ++attempted;
            writeRestoreLog ("Original disk state submitted to " + trackName
                             + "; check actual instrument slot and sound; submission is not proof of success.");
        }
        message.setText ((automatic ? "Automatic ARIA restoration sent to " : "Retried original ARIA state for ")
                         + String (attempted) + " instance(s); unavailable=" + String (unavailable)
                         + ", unmatched=" + String (unmatched)
                         + ". Check instrument and sound before Confirm ARIA.", dontSendNotification);
    }

    void toggleRecordKeepingTake()
    {
        stopOstinato("Audition stopped for recording.");
        if (edit == nullptr)
            return;
        if(chaseStarting||performanceWrite){message.setText("Finish or discard Performance Write before recording a MIDI/audio take.",dontSendNotification);return;}
        // A held piano-roll audition must release before record is engaged,
        // so no preview note or trailing note-off leaks into a new take.
        piano.silencePreview();
        auto& transport = edit->getTransport();
        if (transport.isRecording())
        {
            lastRecordingStopRequestedAt = Time::getMillisecondCounter();
            transport.stop (false, false); // false: retain the take
        }
        else if (transport.looping)
            message.setText ("Disable cycle playback to record a linear take.", dontSendNotification);
        else if (canEditRegions() && checkPackageAvailable())
        {
            const auto inputs = edit->getAllInputDevices();
            const bool replaces = std::any_of (inputs.begin(), inputs.end(), [] (const auto* input)
            {
                const auto* midi = dynamic_cast<const te::MidiInputDevice*> (&input->owner);
                return input->isRecordingActive() && midi != nullptr && midi->replaceExistingClips;
            });
            if (! replaces)
            {
                transport.record (false);
                return;
            }
            const SafePointer<StudioView> safe (this);
            const auto generation = projectGeneration;
            AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Replace MIDI regions?",
                "An armed MIDI input uses Replace mode. Recording can remove existing regions under the take.",
                "Record in Replace mode", "Cancel", this,
                ModalCallbackFunction::create ([safe, generation] (int result)
                {
                    if (result == 1 && safe != nullptr && safe->projectGeneration == generation
                        && safe->canEditRegions() && ! safe->edit->getTransport().looping && safe->checkPackageAvailable())
                        safe->edit->getTransport().record (false);
                }));
        }
    }

    bool checkPackageAvailable()
    {
        if (! projectDocument.hasFileExtension ("studio")) return true;
        const auto result = projectPackage::inspect (projectPath (projectDocument));
        if (! result || result.edit != projectPath (projectFile))
        {
            message.setText ("Studio project unavailable or damaged. Reconnect storage before saving or recording.", dontSendNotification);
            return false;
        }
        return true;
    }

    bool canWriteProject()
    {
        if (! checkPackageAvailable()) return false;
        if(performanceWrite&&!performanceWrite->points.empty())
        {
            if(edit&&!edit->getTransport().isPlaying()&&!edit->getTransport().isRecording()&&canEditRegions())finishPerformanceWrite();
            if(performanceWrite&&!performanceWrite->points.empty()){message.setText("Stop playback to save pending Performance Write.",dontSendNotification);return false;}
        }
        if (! ariaReviewPending)
            return true;

        const String reason = "Saving is paused to protect the original ARIA instrument state.\n\n"
                              "Open ARIA and check that the instrument plays, then click Confirm ARIA "
                              "in the left sidebar. You can edit MIDI while checking, but Save and "
                              "Save As remain protected until confirmation.";
        message.setText ("Save blocked: verify ARIA playback, then click Confirm ARIA.",
                         dontSendNotification);
        writeRestoreLog ("Save / Save As blocked: ARIA restoration not yet confirmed.");
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon,
                                          "Confirm ARIA before saving", reason, "OK");
        return false;
    }

    bool recentlyStoppedRecording() const
    {
        return lastRecordingStopRequestedAt != 0
            && Time::getMillisecondCounter() - lastRecordingStopRequestedAt < 400;
    }

    // Tracktion's transport may still be finalising the take after Stop is
    // requested. Do not serialize the Edit until that work has finished.
    void writeWhenRecordingFinished (te::Edit* expectedEdit, int attempts,
                                     std::function<void()> write,
                                     std::function<void()> failed)
    {
        if (edit.get() != expectedEdit)
        {
            busy = false;
            failed();
            return;
        }

        const auto& transport = edit->getTransport();
        if (! transport.isRecording() && ! transport.isStopping()
            && ! transport.isRecordingStopping() && ! recentlyStoppedRecording())
        {
            write();
            return;
        }

        if (attempts >= 100)
        {
            busy = false;
            message.setText ("Could not finish the MIDI recording in time. Project was not overwritten.",
                             dontSendNotification);
            failed();
            return;
        }

        message.setText ("Finishing the MIDI take before saving...", dontSendNotification);
        Component::SafePointer<StudioView> safe (this);
        Timer::callAfterDelay (100,
            [safe, expectedEdit, attempts, write = std::move (write), failed = std::move (failed)]() mutable
            {
                if (safe != nullptr)
                    safe->writeWhenRecordingFinished (expectedEdit, attempts + 1,
                                                       std::move (write), std::move (failed));
            });
    }

    void detachProject (const File& document)
    {
        lastSuccessfulSave=File();
        clearSamplerTransport();
        pendingPlugin.reset();
        if (importedPresetLoad) importedPresetLoad->cancelled.store (true);
        spatialEffectWindow.reset();
        reverbWindow.reset();
        convolutionWindow.reset();
        stopOstinato("Audition stopped for project change.");
        cancelPerformanceChase();
        releaseUniversalNote();
        performanceWrite.reset();
        universalStates.clear();universalTrack={};universalPlugin={};universalSnapshot.clear();universalAvailable=false;
        universalStrip.setProfile({},{});
        if(universalWindow) universalWindow->panel().setProfile({},{});
        if (designerWindow) designerWindow->designer().cancelLive();
        designerLearnInput.detach();
        if (edit != nullptr)
        {
            edit->getTransport().stop (false, false);
            midiFocus.release (edit.get());
        }
        keyboardInputActivity.detach();
        displayedKeyboardTrack = {};
        lastKeyboardPlaybackPosition.reset();
        dockedKeyboard.releaseNotes();
        dockedKeyboard.clearActivity();
        if (midiKeyboardWindow != nullptr)
        {
            midiKeyboardWindow->panel.releaseNotes();
            midiKeyboardWindow->panel.clearActivity();
        }
        keyboardTarget = {};
        dockedKeyboardTarget = {};
        audioEditor.setClip (nullptr);
        piano.setClip (nullptr);
        regionClipboard.clear(); audioRangeClipboard = false;
        rememberInstrumentWorkspace();
        instrumentWorkspace.setProject (document);
        dockMode = instrumentWorkspace.rememberedLayout();
        showWorkspace (Workspace::closed);
        workspaceScroll = {};
        selection.deselectAll();
        timeline.setViewedComponent (nullptr);
        editor.reset();
        setLibraryOpen (false);
        browser.setStatus ({});
        channelInspector.setEdit (nullptr);
        inspectorDrawer.setEdit (nullptr);
        mixer.setEdit (nullptr);
        resources.setEdit (nullptr);
        stageWindow.reset();
        spatialWorkspace.setEdit (nullptr);
        filmWorkspace.setEdit (nullptr);
        articulation.setContext (nullptr);
        performance.clear();
       #if JUCE_MAC
        seatingWorkspace.setEdit (nullptr);
       #endif
        if(ostinatoWindow){ostinatoWindow->setVisible(false);ostinatoWindow->setLookAndFeel(nullptr);ostinatoWindow.reset();}
        ostinatoDevice.clear();ostinatoChannel=1;
        music.setEdit (nullptr);
        ++projectGeneration;
        appliedDlsPrograms.clear();
        settlingDlsPrograms.clear();
        cycleAnchor.reset();
    }

    void closeProject()
    {
        if (! edit || externalOpenInProgress || recoveryPromptActive) return;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        confirmProjectTransition ([safe, generation] (bool ok)
        {
            if (! ok || safe == nullptr || safe->projectGeneration != generation || safe->busy) return;
            safe->detachProject (File());
            safe->edit.reset();
            safe->projectFile = safe->projectDocument = File();
            safe->ariaReviewPending = safe->autoAriaRetryPending = false;
            safe->originalAriaStates.clear();
            safe->recoveryInMemory = safe->dirtyDisplay = false;
            safe->title.setText ("Studio 0.2", dontSendNotification);
            safe->message.setText ("Project closed.", dontSendNotification);
            safe->environmentWelcome.open (false);
            safe->resized();
        });
    }

    void revertProject()
    {
        if (! edit || busy || externalOpenInProgress || recoveryPromptActive
            || edit->getTransport().isPlaying() || edit->getTransport().isRecording()
            || edit->getTransport().isRecordingStopping() || edit->getTransport().isStopping()
            || recentlyStoppedRecording() || filmWorkspace.isRendering() || performanceWrite) return;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Revert to saved",
            "Discard unsaved changes and reopen the last saved session? Existing recovery files and recordings are retained.",
            "Revert", "Cancel", this, ModalCallbackFunction::create ([safe, generation] (int result)
            {
                if (result != 1 || safe == nullptr || safe->projectGeneration != generation || safe->busy) return;
                safe->loadProject (safe->projectDocument, false, std::nullopt, File(), false);
            }));
    }

    void showRecoverySettings()
    {
        PopupMenu menu, intervals, retention;
        const SafePointer<StudioView> safe (this);
        for (int minutes : { 0, 1, 2, 5, 10, 15, 30, 60 })
            intervals.addItem (minutes == 0 ? String ("Off") : String (minutes) + " minutes", true, minutes == recoveryMinutes,
                [safe, minutes]
                {
                    if (safe == nullptr) return;
                    safe->recoveryMinutes = minutes;
                    safe->lastRecoveryAttempt = Time::getMillisecondCounter();
                    safe->engine.getPropertyStorage().getPropertiesFile().setValue ("studio.recovery.minutes", minutes);
                });
        for (int count : { 5, 10, 20, 30, 50 })
            retention.addItem (String (count) + " versions", true, count == recoveryRetention,
                [safe, count]
                {
                    if (safe == nullptr) return;
                    safe->recoveryRetention = count;
                    safe->engine.getPropertyStorage().getPropertiesFile().setValue ("studio.recovery.versions", count);
                });
        menu.addSubMenu ("Automatic recovery interval", intervals);
        menu.addSubMenu ("Versions to retain after next save", retention);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
    }

    void showProjectInfo()
    {
        if (! edit || busy || edit->getTransport().isPlaying() || edit->getTransport().isRecording())
        {
            message.setText ("Stop playback and recording before scanning project storage.", dontSendNotification);
            return;
        }
        String info = projectDocument.getFullPathName() + "\n\n";
        info += "Audio tracks: " + String (te::getAudioTracks (*edit).size()) + "\n";
        info += "Unsaved changes: " + String (edit->hasChangedSinceSaved() || recoveryInMemory ? "Yes" : "No") + "\n";
        if (projectDocument.hasFileExtension ("studio"))
        {
            try
            {
                const auto root = projectPath (projectDocument);
                if (! projectPackage::inspect (root)) throw std::runtime_error ("Package unavailable");
                std::uintmax_t total = 0;
                for (auto category : projectPackage::directories)
                {
                    std::uintmax_t bytes = 0;
                    for (const auto& item : std::filesystem::recursive_directory_iterator (root / category))
                        if (projectPackage::ordinaryFile (item.path())) bytes += std::filesystem::file_size (item.path());
                    total += bytes;
                    info += String (category) + ": " + File::descriptionOfSizeInBytes (static_cast<int64> (bytes)) + "\n";
                }
                info += "\nPackage file bytes: " + File::descriptionOfSizeInBytes (static_cast<int64> (total));
                info += "\nFree volume space: " + File::descriptionOfSizeInBytes (static_cast<int64> (std::filesystem::space (root).available));
                info += "\nExternal libraries excluded.";
            }
            catch (const std::exception&) { info += "\nStorage scan incomplete."; }
        }
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Project information", info);
    }

    void saveAsTemplate()
    {
        if (! edit || busy || ! canWriteProject() || ! studio::transportSettled (*edit)
            || edit->getTransport().isPlaying() || edit->getTransport().isRecording()) return;
        const auto folder = studio::templates::directory();
        if (folder.createDirectory().failed()) return;
        chooser = std::make_unique<FileChooser> ("Save template in Studio's template library",
            folder.getChildFile (cleanProjectName (projectDocument) + ".studio"), "*.studio");
        busy = true;
        const auto generation = projectGeneration;
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
            [this, folder, generation] (const FileChooser& dialog)
            {
                busy = false;
                if (! edit || projectGeneration != generation || ! canWriteProject()
                    || ! studio::transportSettled (*edit) || edit->getTransport().isPlaying() || edit->getTransport().isRecording()) return;
                auto file = dialog.getResult();
                if (file == File()) return;
                file = nativeProjectDestination (file);
                if (file == File() || file.getParentDirectory() != folder)
                {
                    message.setText ("Save templates in the Studio Project Templates folder.", dontSendNotification);
                    return;
                }
                const ScopedValueSetter<bool> writing (busy, true);
                const auto result = createProjectCopy (*edit, projectDocument, file, true);
                message.setText (result ? "Template saved. Find it under My Templates on the Composer's Desk."
                    : "Template not saved: " + String::fromUTF8 (result.error.c_str()), dontSendNotification);
            });
    }

    void createFromCustomTemplate (const File& source)
    {
        if (source.getParentDirectory() != studio::templates::directory() || busy || externalOpenInProgress) return;
        confirmProjectTransition ([this, source] (bool ok)
        {
            if (! ok) return;
            const auto folder = defaultStudioProjectsDirectory();
            if (folder == File())
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Studio Projects", "Cannot create or access the Studio Projects folder in Documents.");
                return;
            }
            chooser = std::make_unique<FileChooser> ("New composition from template",
                folder.getChildFile (cleanProjectName (source) + ".studio"), "*.studio");
            busy = true;
            chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
                [this, source] (const FileChooser& dialog)
                {
                    busy = false;
                    const auto destination = dialog.getResult();
                    if (destination == File()) return;
                    const auto target = nativeProjectDestination (destination);
                    if (target == File()) { message.setText ("Choose a valid project name.", dontSendNotification); return; }
                    const auto result = studio::templates::instantiate (source, target);
                    if (result) { loadProject (target, false); environmentWelcome.dismiss(); }
                    else message.setText ("Template creation failed: " + String::fromUTF8 (result.error.c_str()), dontSendNotification);
                });
        });
    }

    void chooseTemplateArtwork()
    {
        if (busy) return;
        PopupMenu menu;
        const SafePointer<StudioView> safe (this);
        for (const auto& file : studio::templates::available())
            menu.addItem (file.getFileNameWithoutExtension(), [safe, file]
            {
                if (safe == nullptr || safe->busy) return;
                safe->chooser = std::make_unique<FileChooser> ("Choose template artwork", File(), "*.png;*.jpg;*.jpeg");
                safe->busy = true;
                safe->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                    [safe, file] (const FileChooser& dialog)
                    {
                        if (safe == nullptr) return;
                        safe->busy = false;
                        const auto selected = dialog.getResult();
                        if (! selected.existsAsFile() || selected.getSize() > 30 * 1024 * 1024
                            || ! projectPackage::inspect (projectPath (file))) return;
                        auto image = ImageFileFormat::loadFrom (selected);
                        if (! image.isValid()) return;
                        auto thumbnail = studio::templates::thumbnail (file);
                        TemporaryFile temp (thumbnail);
                        auto stream = temp.getFile().createOutputStream();
                        if (! stream) return;
                        PNGImageFormat png;
                        const double scale = jmin (1.0, 512.0 / jmax (image.getWidth(), image.getHeight()));
                        const auto reduced = image.rescaled (jmax (1, roundToInt (image.getWidth() * scale)),
                                                            jmax (1, roundToInt (image.getHeight() * scale)));
                        const bool wrote = png.writeImageToStream (reduced, *stream);
                        stream.reset();
                        if (wrote && temp.overwriteTargetFileWithTemporary())
                            safe->message.setText ("Template artwork updated.", dontSendNotification);
                    });
            });
        if (menu.getNumItems() == 0) menu.addItem (1, "No user templates", false);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
    }

    void choosePortableCopy()
    {
        if (! edit || busy || ! canWriteProject()) return;
        chooser = std::make_unique<FileChooser> ("Create copy with collected arrangement audio",
            projectDocument.getSiblingFile (cleanProjectName (projectDocument) + " Portable.studio"), "*.studio");
        busy = true;
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
            [this] (const FileChooser& dialog)
            {
                busy = false;
                const auto target = nativeProjectDestination (dialog.getResult());
                if (target != File()) saveProjectCopy (target, true);
            });
    }

    void showMissingArrangementAudio()
    {
        if (! edit || busy || ! studio::transportSettled (*edit) || edit->getTransport().isPlaying()) return;
        StringArray missing;
        std::function<void(ValueTree, bool)> scan = [&] (ValueTree node, bool audio)
        {
            const bool clip = node.hasType (te::IDs::AUDIOCLIP);
            if ((clip || (audio && node.hasType (te::IDs::TAKE))) && node.hasProperty (te::IDs::source))
            {
                auto source = node.getProperty (te::IDs::source).toString();
                if (source.isNotEmpty() && ! te::SourceFileReference::findFileFromString (*edit, source).existsAsFile())
                    missing.addIfNotAlreadyThere (source);
            }
            for (int i = 0; i < node.getNumChildren(); ++i) scan (node.getChild (i), audio || clip);
        };
        scan (edit->state, false);
        PopupMenu menu;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        for (const auto& source : missing)
            menu.addItem ("Relink: " + source, [safe, generation, source]
            {
                if (safe != nullptr && safe->projectGeneration == generation) safe->relinkArrangementAudio (source);
            });
        if (missing.isEmpty()) menu.addItem (1, "No missing arrangement audio detected", false);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
    }

    void relinkArrangementAudio (const String& source)
    {
        if (! edit || busy || ! studio::transportSettled (*edit) || edit->getTransport().isPlaying()) return;
        const auto generation = projectGeneration;
        chooser = std::make_unique<FileChooser> ("Locate replacement audio: " + source, File(),
            engine.getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats());
        busy = true;
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [this, generation, source] (const FileChooser& dialog)
            {
                busy = false;
                if (! edit || projectGeneration != generation || ! studio::transportSettled (*edit)
                    || edit->getTransport().isPlaying()) return;
                const auto file = dialog.getResult();
                if (! file.existsAsFile() || ! te::AudioFile (engine, file).isValid()) return;
                if (te::SourceFileReference::findFileFromString (*edit, source).existsAsFile()) return;
                auto& undo = edit->getUndoManager();
                undo.beginNewTransaction ("Relink arrangement audio");
                std::function<void(ValueTree, bool)> replace = [&] (ValueTree node, bool audio)
                {
                    const bool clip = node.hasType (te::IDs::AUDIOCLIP);
                    if ((clip || (audio && node.hasType (te::IDs::TAKE))) && node.getProperty (te::IDs::source).toString() == source)
                        node.setProperty (te::IDs::source, file.getFullPathName(), &undo);
                    for (int i = 0; i < node.getNumChildren(); ++i) replace (node.getChild (i), audio || clip);
                };
                replace (edit->state, false);
                edit->markAsChanged();
                edit->restartPlayback();
                message.setText ("Audio references relinked. Check clip timing and sound, then Save.", dontSendNotification);
            });
    }

    bool recoverySafe() const
    {
        return edit && projectDocument.hasFileExtension ("studio") && ! busy
            && ! externalOpenInProgress && ! recoveryPromptActive && ! ariaReviewPending
            && ! edit->isSaveInhibited() && ! filmWorkspace.isRendering()
            && ! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording()
            && ! edit->getTransport().isStopping() && ! edit->getTransport().isRecordingStopping()
            && ! recentlyStoppedRecording() && ! performanceWrite
            && Component::getCurrentlyModalComponent() == nullptr;
    }

    void updateProjectRecovery()
    {
        if (! edit) return;
        const bool dirty = edit->hasChangedSinceSaved() || recoveryInMemory;
        if (dirty != dirtyDisplay)
        {
            dirtyDisplay = dirty;
            title.setText ("Studio 0.2  /  " + projectDocument.getFileNameWithoutExtension()
                           + (dirty ? " *" : ""), dontSendNotification);
        }
        // Five-minute attempt cadence; never flush hosted plugins or perform
        // filesystem I/O during playback/recording or from the audio callback.
        if (dirty && ! keepPreviousRecovery && recoveryMinutes > 0 && recoverySafe()
            && Time::getMillisecondCounter() - lastRecoveryAttempt >= static_cast<uint32> (recoveryMinutes * 60000))
            createRecoverySnapshot (false);
    }

    void createRecoverySnapshot (bool manual)
    {
        if (keepPreviousRecovery)
        {
            if (manual) message.setText ("Previous recovery is preserved. Save or restore it before replacing the recovery snapshot.", dontSendNotification);
            return;
        }
        if (! recoverySafe())
        {
            if (manual) message.setText ("Stop playback/recording and finish pending edits or ARIA verification before creating recovery.", dontSendNotification);
            return;
        }
        lastRecoveryAttempt = Time::getMillisecondCounter();
        if (! checkPackageAvailable()) return;
        const ScopedValueSetter<bool> writing (busy, true);
        const auto root = projectPath (projectDocument);
        const auto result = projectPackage::writeSnapshot (root, projectPackage::recoveryFile (root),
            [this] (const auto& path)
            {
                edit->getParameterControlMappings().saveToEdit();
                edit->flushState();
                auto xml = edit->state.createXml();
                return xml && xml->writeTo (File (String::fromUTF8 (path.string().c_str())));
            }, true);
        if (! result || manual)
            message.setText (result ? "Recovery snapshot saved. Your last deliberate save is unchanged."
                                    : "Recovery snapshot failed: " + String::fromUTF8 (result.error.c_str()), dontSendNotification);
    }

    bool preservePreviousSave()
    {
        if (! projectDocument.hasFileExtension ("studio")) return true;
        const auto root = projectPath (projectDocument);
        try
        {
            const auto history = projectPackage::versions (root);
            if (! history.empty() && projectPackage::identicalFiles (history.front(), projectPath (projectFile)))
                return true;
        }
        catch (const std::exception&) { /* Try to create a protected copy below. */ }
        const auto versionName = "Version-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S")
                               + "-" + Uuid().toString() + ".tracktionedit";
        const auto result = projectPackage::writeSnapshot (root,
            root / "Backups" / std::filesystem::u8path (versionName.toRawUTF8()),
            [this] (const auto& path)
            {
                projectPackage::copyMediaFile (projectPath (projectFile), path);
                return true;
            }, false);
        if (! result)
        {
            message.setText ("Save cancelled: previous version could not be protected. " + String::fromUTF8 (result.error.c_str()), dontSendNotification);
            return false;
        }
        return true;
    }

    void clearRecoveryAfterSave()
    {
        recoveryInMemory = false;
        if (! projectDocument.hasFileExtension ("studio")) return;
        const auto root = projectPath (projectDocument);
        try
        {
            const auto recovery = projectPackage::recoveryFile (root);
            if (projectPackage::ordinaryFile (recovery))
            {
                const auto name = "Version-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S")
                                + "-" + Uuid().toString() + ".tracktionedit";
                auto archived = projectPackage::writeSnapshot (root, root / "Backups" / std::filesystem::u8path (name.toRawUTF8()),
                    [&] (const auto& path) { projectPackage::copyMediaFile (recovery, path); return true; }, false);
                if (archived) { std::filesystem::remove (recovery); keepPreviousRecovery = false; }
                else keepPreviousRecovery = true;
            }
            else keepPreviousRecovery = false;
            projectPackage::pruneVersions (root, static_cast<std::size_t> (recoveryRetention));
        }
        catch (const std::exception&)
        {
            message.setText ("Project saved; recovery retention cleanup could not finish.", dontSendNotification);
        }
    }

    void restoreBackup (const File& snapshot)
    {
        if (! recoverySafe()) return;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Restore project version",
            "Open this backup into the arrangement? Unsaved changes will be replaced. The last deliberate save remains on disk until you choose Save.",
            "Restore", "Cancel", this, ModalCallbackFunction::create ([safe, snapshot, generation] (int result)
            {
                if (result != 1 || safe == nullptr || safe->projectGeneration != generation || ! safe->recoverySafe()) return;
                // Protect unsaved work before replacing the live arrangement.
                // Recovery itself must not be overwritten when restoring it.
                if (safe->edit->hasChangedSinceSaved() || safe->recoveryInMemory)
                {
                    const auto root = projectPath (safe->projectDocument);
                    const auto name = "Version-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S")
                                    + "-" + Uuid().toString() + ".tracktionedit";
                    auto protectedState = projectPackage::writeSnapshot (root, root / "Backups" / std::filesystem::u8path (name.toRawUTF8()),
                        [safe] (const auto& path)
                        {
                            safe->edit->flushState();
                            auto xml = safe->edit->state.createXml();
                            return xml && xml->writeTo (File (String::fromUTF8 (path.string().c_str())));
                        }, false);
                    if (! protectedState)
                    {
                        safe->message.setText ("Restore cancelled: could not protect the current arrangement.", dontSendNotification);
                        return;
                    }
                }
                safe->loadProject (safe->projectDocument, false, std::nullopt, snapshot);
            }));
    }

    void showProjectBackups()
    {
        if (! recoverySafe())
        {
            message.setText ("Stop playback and finish pending operations before restoring a backup.", dontSendNotification);
            return;
        }
        PopupMenu menu;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        auto add = [&] (const File& snapshot, const String& label)
        {
            menu.addItem (label, [safe, generation, snapshot]
            {
                if (safe != nullptr && safe->projectGeneration == generation) safe->restoreBackup (snapshot);
            });
        };
        try
        {
            auto root = projectPath (projectDocument);
            auto recovery = projectPackage::recoveryFile (root);
            if (projectPackage::ordinaryFile (recovery))
                add (File (String::fromUTF8 (recovery.string().c_str())), "Latest automatic recovery");
            auto previous = projectPackage::versions (root);
            for (const auto& path : previous)
            {
                auto file = File (String::fromUTF8 (path.string().c_str()));
                add (file, file.getLastModificationTime().formatted ("%Y-%m-%d %H:%M:%S") + " - " + file.getFileNameWithoutExtension().substring (8, 23));
            }
            if (menu.getNumItems() == 0) menu.addItem (1, "No recovery versions yet", false);
        }
        catch (const std::exception&)
        {
            message.setText ("Backup directory could not be read.", dontSendNotification);
            return;
        }
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
    }

    void offerRecoveryAfterOpen()
    {
        if (! edit || ! projectDocument.hasFileExtension ("studio") || ariaReviewPending || recoveryInMemory) return;
        const auto root = projectPath (projectDocument);
        const auto path = projectPackage::recoveryFile (root);
        if (! projectPackage::ordinaryFile (path)) return;
        const auto file = File (String::fromUTF8 (path.string().c_str()));
        if (file.getLastModificationTime() <= projectFile.getLastModificationTime()) return;
        recoveryPromptActive = true;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        MessageManager::callAsync ([safe, file, generation]
        {
            if (safe == nullptr || safe->projectGeneration != generation) return;
            AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Recover unsaved composition?",
                "A recovery snapshot is newer than your last deliberate save. Open the recovered arrangement? Keeping the saved version will not delete the recovery file.",
                "Recover", "Keep saved version", safe.getComponent(), ModalCallbackFunction::create ([safe, file, generation] (int result)
                {
                    if (safe == nullptr || safe->projectGeneration != generation) return;
                    safe->recoveryPromptActive = false;
                    if (result == 1 && safe->recoverySafe())
                        safe->loadProject (safe->projectDocument, false, std::nullopt, file);
                    else
                        safe->keepPreviousRecovery = true;
                }));
        });
    }

    // All user-requested transitions use the same guarded save/discard/cancel
    // decision. Discard does not delete audio or recovery snapshots.
    void confirmProjectTransition (std::function<void(bool)> after)
    {
        if (! edit) { after (true); return; }
        if (busy || recoveryPromptActive || Component::getCurrentlyModalComponent() != nullptr
            || filmWorkspace.isRendering() || edit->getTransport().isRecording()
            || edit->getTransport().isRecordingStopping() || edit->getTransport().isStopping()
            || recentlyStoppedRecording() || (performanceWrite && ! performanceWrite->points.empty()))
        {
            message.setText ("Finish recording, rendering or pending edits before changing projects.", dontSendNotification);
            after (false);
            return;
        }
        // Hosted instrument changes may not register in the engine dirty flag
        // until flush. Preserve the normal save path for apparently clean edits.
        if (! edit->hasChangedSinceSaved() && ! recoveryInMemory && ! ariaReviewPending)
        {
            saveWithFeedback(false,std::move(after),true);
            return;
        }
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        recoveryPromptActive = true;
        AlertWindow::showYesNoCancelBox (MessageBoxIconType::WarningIcon, "Unsaved project",
            ariaReviewPending ? "ARIA restoration is unconfirmed. Saving is protected until you confirm the instrument. Leave without saving?"
                              : "Save changes to " + projectDocument.getFileNameWithoutExtension() + " before leaving?",
            ariaReviewPending ? "Verify ARIA" : "Save", "Don't Save", "Cancel", this,
            ModalCallbackFunction::create ([safe, generation, after = std::move (after)] (int result)
            {
                if (safe == nullptr || safe->projectGeneration != generation) return;
                safe->recoveryPromptActive = false;
                if (result == 1) safe->saveWithFeedback(false,after);
                else if (result == 2) after (true);
                else after (false);
            }));
    }

    void rememberOpenedDocument (const File& file)
    {
        environmentWelcome.rememberProject (file);
       #if JUCE_MAC
        // Avoid registering headless integration test fixtures as OS recents.
        if (getPeer() != nullptr)
            studioNoteRecentDocument (file.getFullPathName().toRawUTF8(), file.isDirectory());
       #endif
    }

    void finishDocumentOpen (const File& file, bool saved, std::uint64_t generation)
    {
        externalOpenInProgress = false;
        openingDocument = File();
        if (saved && generation == projectGeneration && ! busy
            && (! edit || (! edit->getTransport().isRecording() && ! edit->getTransport().isRecordingStopping())))
        {
            startProjectLoad(file);
            return;
        }
        else
            message.setText ("Open cancelled; current project retained.", dontSendNotification);
        if (! edit)
        {
            directDocumentRequested = false;
            showStartupWelcome();
        }
    }

    void processPendingDocument()
    {
        if (pendingDocument == File() || externalOpenInProgress || busy || recoveryPromptActive
            || Component::getCurrentlyModalComponent() != nullptr || filmWorkspace.isRendering()
            || (edit && (edit->getTransport().isRecording() || edit->getTransport().isRecordingStopping()
                         || edit->getTransport().isStopping() || recentlyStoppedRecording()))) return;
        const auto file = std::exchange (pendingDocument, File());
        File internalEdit = file;
        if (file.hasFileExtension ("studio"))
        {
            const auto result = projectPackage::inspect (projectPath (file));
            if (result) internalEdit = File (String::fromUTF8 (result.edit.string().c_str()));
            else internalEdit = File();
        }
        else if (packageEditRoot (file) != File()) internalEdit = File();
        if (! internalEdit.existsAsFile())
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Open Studio project",
                "Cannot read the selected project. Select an intact .studio package or legacy edit:\n" + file.getFullPathName());
            if (! edit)
            {
                directDocumentRequested = false;
                showStartupWelcome();
            }
            return;
        }
        if (edit && projectDocument == file) { environmentWelcome.dismiss(); return; }
        externalOpenInProgress = true;
        openingDocument = file;
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        confirmProjectTransition ([safe, file, generation] (bool ok)
        {
            if (safe != nullptr) safe->finishDocumentOpen (file, ok, generation);
        });
    }

    // Paint an honest indeterminate status before calling the pinned
    // Tracktion save API. Plugin flushing and Edit destruction must stay
    // on the message thread. This is feedback, not an async save claim.
    void saveWithFeedback(bool quitAfter, std::function<void(bool)> after = {}, bool allowUnchangedSkip=false)
    {
        if(busy||!canWriteProject()){if(after)after(false);return;}
        if(edit==nullptr){if(after)after(true);if(quitAfter)JUCEApplicationBase::quit();return;}
        busy=true;
        auto* window=new AlertWindow(quitAfter?"Saving and closing Studio":"Saving Studio project",
            "Checking and saving project state...",MessageBoxIconType::NoIcon,this);
        projectSavingWindow=window;
        // No invented percentage: Tracktion's save is synchronous and
        // does not expose determinate progress.
        window->enterModalState(true,nullptr,true);
        const SafePointer<StudioView> safe(this);
        Timer::callAfterDelay(100,[safe,quitAfter,after,allowUnchangedSkip]{
            if(!safe)return;
            safe->busy=false;
            safe->save([safe,quitAfter,after](bool ok){
                if(!safe)return;
                if(ok&&quitAfter){
                    safe->busy=true;
                    if(safe->projectSavingWindow!=nullptr)
                        safe->projectSavingWindow->setMessage("Project saved. Closing instruments and audio engine...");
                    Timer::callAfterDelay(100,[safe]{if(safe)JUCEApplicationBase::quit();});
                }else{
                    if(safe->projectSavingWindow!=nullptr)safe->projectSavingWindow->exitModalState(0);
                    if(!ok)AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,
                        "Project not saved","The project remains open. Try Save As to a new filename.");
                }
                if(after)after(ok);
            },allowUnchangedSkip||quitAfter);
        });
    }

    bool unchangedSavedProject()
    {
        if(!edit||recoveryInMemory||ariaReviewPending||lastSuccessfulSave!=projectFile||!projectFile.existsAsFile()
            ||edit->hasChangedSinceSaved()||edit->isSaveInhibited()
            ||edit->getTransport().isPlaying()||edit->getTransport().isRecording())return false;
        const auto started=Time::getMillisecondCounterHiRes();
        // An apparently clean Edit can still contain unsaved hosted AU
        // parameters. Flush and compare ALL serialized state to disk.
        // If anything differs, use the ordinary Tracktion save.
        StudioLifecycleScope probe;
        edit->getParameterControlMappings().saveToEdit();
        edit->flushState();
        auto disk=XmlDocument::parse(projectFile);
        auto current=edit->state.createXml();
        const bool same=disk&&current&&disk->isEquivalentTo(current.get(),true);
        workflowTiming(same?"Save: exact persisted state unchanged; skipped redundant write"
                           :"Save: persisted state differs; full write required",started);
        return same;
    }

    void save (std::function<void (bool)> after = {},bool allowUnchangedSkip=false)
    {
        if (edit == nullptr)
        {
            if (after) after (true);
            return;
        }

        if (busy || ! canWriteProject())
        {
            if (after) after (false);
            return;
        }
        if (edit->getTransport().isRecording())
            toggleRecordKeepingTake();
        busy = true;
        const auto requested=Time::getMillisecondCounterHiRes();
        auto onFailure = [after] { if (after) after (false); };
        writeWhenRecordingFinished (edit.get(), 0,
            [this, requested, allowUnchangedSkip, after = std::move (after)] () mutable
            {
                if (! checkPackageAvailable())
                {
                    busy = false;
                    if (after) after (false);
                    return;
                }
                workflowTiming("Save: wait for recording finalisation",requested);
                if(allowUnchangedSkip&&!edit->isSaveInhibited()&&unchangedSavedProject()){
                    busy=false;
                    if(after)MessageManager::callAsync([after]{after(true);});
                    return;
                }
                if(projectSavingWindow!=nullptr)projectSavingWindow->setMessage("Writing project and instrument states...");
                // Opaque hosted state may change without setting the engine
                // dirty flag. Protect the prior disk bytes before every native
                // save; identical history entries are deduplicated.
                const auto protectionStarted=Time::getMillisecondCounterHiRes();
                const bool protectedSave=!edit->isSaveInhibited()&&preservePreviousSave();
                workflowTiming("Save detail: protect previous native version",protectionStarted);
                if (!protectedSave)
                {
                    busy = false;
                    if (after) after (false);
                    return;
                }
                // A save failure must never authorize changing documents via
                // Tracktion's optional "Carry on anyway" confirmation.
                const auto writingStarted=Time::getMillisecondCounterHiRes();
                StudioLifecycleScope probe;
                const auto snapshotStarted=Time::getMillisecondCounterHiRes();
                te::EditFileOperations operations(*edit);
                workflowTiming("Save detail: construct EditFileOperations/snapshot",snapshotStarted);
                operations.save (false, true, false,
                    [this, writingStarted, after = std::move (after)] (bool ok)
                    {
                        if(ok)lastSuccessfulSave=projectFile;
                        else lastSuccessfulSave=File();
                        workflowTiming(ok?"Save: Tracktion flush/write/publish succeeded":"Save: Tracktion flush/write/publish failed",writingStarted);
                        busy = false;
                        if (ok)
                        {
                            const auto cleanupStarted=Time::getMillisecondCounterHiRes();
                            clearRecoveryAfterSave();
                            environmentWelcome.rememberProject (projectDocument);
                            workflowTiming("Save detail: recovery cleanup and recent document",cleanupStarted);
                        }
                        message.setText (ok ? "Saved " + projectDocument.getFileName()
                                            : "Project save failed. Try Save As with a new filename.",
                                         dontSendNotification);
                        if (after)
                            MessageManager::callAsync ([after, ok] { after (ok); });
                    });
            }, std::move (onFailure));
    }

    // The original on-disk edit is not saved or replaced by this operation.
    // A successful copy is opened through the ordinary protected load path.
    void saveProjectCopy (const File& destination, bool collectExternal)
    {
        if (! edit || busy || ! canWriteProject()) return;
        if (edit->getTransport().isRecording()) toggleRecordKeepingTake();
        busy = true;
        writeWhenRecordingFinished (edit.get(), 0, [this, destination, collectExternal]
        {
            if (! checkPackageAvailable()) { busy = false; return; }
            stopOstinato ("Audition stopped for project copy.");
            edit->getTransport().stop (false, false);
            const auto original = projectDocument;
            message.setText ("Preparing independent Studio project copy...", dontSendNotification);
            const auto copied = createProjectCopy (*edit, original, destination, collectExternal);
            busy = false;
            if (! copied)
            {
                const auto reason = String::fromUTF8 (copied.error.c_str());
                message.setText ("Project copy failed: " + reason, dontSendNotification);
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Studio project copy",
                    reason + "\n\nThe original project was not overwritten.");
                return;
            }
            loadProject (destination, false);
            if (projectDocument == destination)
                message.setText ("Opened new copy: " + destination.getFileName(), dontSendNotification);
            else
                message.setText ("Copy created; automatic opening failed. Open it manually: " + destination.getFullPathName(), dontSendNotification);
        }, [] {});
    }

    void chooseSaveAs()
    {
        if (! edit || busy || ! canWriteProject()) return;
        const bool legacy = ! projectDocument.hasFileExtension ("studio");
        auto target = projectDocument.getSiblingFile (cleanProjectName (projectDocument) + (legacy ? ".studio" : " Copy.studio"));
        if (target.exists()) target = projectDocument.getSiblingFile (cleanProjectName (projectDocument) + " Copy.studio");
        chooser = std::make_unique<FileChooser> (legacy ? "Convert to Studio project" : "Save as Studio project",
                                                 target, "*.studio");
        busy = true;
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
            [this, legacy] (const FileChooser& dialog)
            {
                busy = false;
                auto newFile = dialog.getResult();
                if (newFile == File()) return;
                newFile = nativeProjectDestination (newFile);
                if (newFile == File() || newFile == projectDocument || newFile.exists())
                {
                    message.setText ("Choose a new, unused project name. Nothing was overwritten.", dontSendNotification);
                    return;
                }
                // Legacy conversion collects every referenced arrangement
                // audio file: there is no trustworthy prior ownership marker.
                if (legacy) { saveProjectCopy (newFile, true); return; }
                PopupMenu choices;
                const SafePointer<StudioView> safe (this);
                const auto generation = projectGeneration;
                choices.addItem ("Copy project (keep external audio references)", [safe, newFile, generation]
                {
                    if (safe != nullptr && safe->projectGeneration == generation) safe->saveProjectCopy (newFile, false);
                });
                choices.addItem ("Copy and collect external arrangement audio", [safe, newFile, generation]
                {
                    if (safe != nullptr && safe->projectGeneration == generation) safe->saveProjectCopy (newFile, true);
                });
                choices.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
            });
    }

    void chooseProject (bool create, std::optional<studio::environments::TemplateId> templateId = std::nullopt)
    {
        confirmProjectTransition ([this, create, templateId] (bool ok)
        {
            if (! ok)
                return;
            const auto folder = defaultStudioProjectsDirectory();
            if (create && folder == File())
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Studio Projects", "Cannot create or access the Studio Projects folder in Documents.");
                return;
            }
            const auto initial = folder != File() ? folder : File::getSpecialLocation (File::userDocumentsDirectory);
            chooser = std::make_unique<FileChooser> (create ? "New Studio project" : "Open Studio project",
                            create ? initial.getChildFile ("Untitled.studio") : initial, create ? "*.studio" : "*.studio;*.tracktionedit");
            busy = true;
            // Accept registered packages and ordinary directories before Launch Services refreshes.
            const auto flags = FileBrowserComponent::canSelectFiles
                             | (create ? FileBrowserComponent::saveMode : (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories));
            chooser->launchAsync (flags, [this, create, templateId] (const FileChooser& dialog)
            {
                busy = false;
                auto file = dialog.getResult();
                if (file == File())
                    return;
                if (create)
                    file = nativeProjectDestination (file);
                if (create && (file == File() || file.exists()))
                {
                    message.setText ("Choose a new project filename.", dontSendNotification);
                    return;
                }
                if(create)loadProject(file,true,templateId);
                else startProjectLoad(file);
            });
        });
    }

    void startProjectLoad(const File& document)
    {
        if(busy||projectLoad)return;
        File file=document;
        if(document.hasFileExtension("studio")){
            const auto inspected=projectPackage::inspect(projectPath(document));
            if(inspected)file=File(String::fromUTF8(inspected.edit.string().c_str()));else file=File();
        }else if(packageEditRoot(file)!=File()||!file.hasFileExtension("tracktionedit"))file=File();
        if(document.isAChildOf(studio::templates::directory())||!file.existsAsFile()){
            message.setText("Cannot open the selected Studio project.",dontSendNotification);
            AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Open Studio project","Choose an intact .studio package or legacy edit.");
            if(!edit){directDocumentRequested=false;showStartupWelcome();}
            return;
        }
        busy=true;
        // A pending import must not publish into the old project while
        // the next project's samples are being prepared.
        pendingPlugin.reset();
        if(importedPresetLoad)importedPresetLoad->cancelled.store(true);
        projectLoad=std::make_unique<ProjectLoad>();
        projectLoad->file=file;
        projectLoad->document=document;
        projectLoadingProgress=-1;
        auto* window=new AlertWindow("Opening Studio project",
            document.getFileNameWithoutExtension()+"\nReading project and instrument definitions...",
            MessageBoxIconType::NoIcon,this);
        projectLoadingWindow=window;
        window->addProgressBarComponent(projectLoadingProgress);
        window->addButton("Cancel",1,KeyPress(KeyPress::escapeKey));
        const SafePointer<StudioView> safe(this);
        window->enterModalState(true,ModalCallbackFunction::create([safe](int answer){
            if(answer==1&&safe&&safe->projectLoad&&!safe->projectLoad->installing)
                safe->projectLoad->cancelled.store(true);
        }),true);
        auto* job=projectLoad.get();
        const auto catalog=File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio")
            .getChildFile("Instrument Library").getChildFile("Catalog.xml");
        job->worker=std::thread([job,catalog]{
            try{job->error=job->preparation.prepare(job->file,catalog,job->cancelled).getErrorMessage();}
            catch(const std::exception& e){job->error="Instrument preparation failed: "+String(e.what());}
            catch(...){job->error="Instrument preparation failed.";}
            job->done.store(true,std::memory_order_release);
        });
    }

    void finishProjectLoad()
    {
        if(!projectLoad)return;
        auto job=std::move(projectLoad);
        bool sameDocument=true;
        if(job->document.hasFileExtension("studio")){
            const auto inspected=projectPackage::inspect(projectPath(job->document));
            sameDocument=inspected&&File(String::fromUTF8(inspected.edit.string().c_str()))==job->file;
        }
        if(job->cancelled.load()||job->error.isNotEmpty()||!sameDocument||!job->preparation.matchesProject(job->file)){
            if(projectLoadingWindow!=nullptr)projectLoadingWindow->exitModalState(0);
            busy=false;
            message.setText(job->cancelled.load()?"Project opening cancelled. Current project unchanged."
                :job->error.isNotEmpty()?job->error:"Project changed during loading. Open it again.",dontSendNotification);
            if(!edit){directDocumentRequested=false;showStartupWelcome();}
            return;
        }
        // Installation is deliberately on the message thread. Tracktion
        // owns the edit, plugins, device graph and UI. Sample preparation
        // is already complete for exact matching native sampler states.
        const auto installationStarted=Time::getMillisecondCounterHiRes();
        const auto oldGeneration=projectGeneration;
        if(projectLoadingWindow!=nullptr)projectLoadingWindow->exitModalState(0);
        {
            studio::sampler::ScopedProjectSamplePreparation prepared(&job->preparation);
            loadProject(job->document,false,std::nullopt,File(),true,job->preparation.projectDocument());
        }
        workflowTiming("Open: install edit, prepared="+String(job->preparation.progress().completed)
            +", reused="+String(job->preparation.reusedCount())
            +", directory misses="+String(job->preparation.directoryMissCount())
            +", state misses="+String(job->preparation.stateMissCount()),installationStarted);
        busy=false;
        if(edit&&projectGeneration!=oldGeneration&&projectDocument==job->document)environmentWelcome.dismiss();
        else{
            message.setText("Project could not be opened. Current project retained.",dontSendNotification);
            if(!edit){directDocumentRequested=false;showStartupWelcome();}
        }
    }

    void updateProjectLoad()
    {
        if(!projectLoad||projectLoad->installing)return;
        auto& job=*projectLoad;
        const auto p=job.preparation.progress();
        if(projectLoadingWindow!=nullptr){
            const double fraction=p.regions>0?double(p.regionsCompleted)/p.regions:0.;
            projectLoadingProgress=p.total>0?std::clamp((p.completed+fraction)/p.total,0.,1.):-1.;
            String status=job.file.getFileNameWithoutExtension()+"\n";
            if(job.cancelled.load())status+="Cancelling sample preparation...";
            else if(p.total==0)status+="Reading project and instrument definitions...";
            else if(p.completed<p.total){
                status+=(p.regions>0?"Preparing ":"Reading definition for ")+p.name+"\nInstrument "+String(p.completed+1)+" of "+String(p.total);
                if(p.regions>0)status+=" | Regions "+String(p.regionsCompleted)+" / "+String(p.regions);
                status+=" | "+String(roundToInt(projectLoadingProgress*100))+"%";
            }else status+="Native sample preparation complete: "+String(p.completed)+" / "+String(p.total)+" instruments.";
            status+="\nElapsed "+String((Time::getMillisecondCounterHiRes()-job.started)/1000.,1)+" s";
            projectLoadingWindow->setMessage(status);
        }
        if(!job.done.load(std::memory_order_acquire))return;
        if(job.worker.joinable())job.worker.join();
        const auto finished=job.preparation.progress();
        const auto measured=job.preparation.timings();
        workflowDuration("Open detail: project XML parse",measured.xmlMs);
        workflowDuration("Open detail: sampler state discovery",measured.discoveryMs);
        workflowDuration("Open detail: native definitions decode",measured.definitionMs);
        workflowDuration("Open detail: native sample/cache preparation",measured.samplesMs);
        workflowTiming("Open: background preparation, discovered="+String(finished.total)
            +", prepared="+String(finished.completed)+(job.error.isNotEmpty()?", failed":""),job.started);
        job.installing=true;
        if(projectLoadingWindow!=nullptr){
            projectLoadingProgress=-1;
            projectLoadingWindow->setMessage("Installing project and connecting audio engine...\n"
                +String(finished.completed)+" native instrument(s) prepared. Final setup may pause briefly.");
            if(auto* cancel=projectLoadingWindow->getButton("Cancel"))cancel->setEnabled(false);
        }
        // Allow the final phase to paint before entering Tracktion's
        // synchronous construction; never pump nested event loops.
        const SafePointer<StudioView> safe(this);
        Timer::callAfterDelay(100,[safe]{if(safe)safe->finishProjectLoad();});
    }

    // Apply only to a newly created, not-yet-installed Edit. No plug-in
    // scanning, sample loading, audio routing or recording takes place here.
    bool prepareEnvironment (te::Edit& candidate, studio::environments::TemplateId id)
    {
        using namespace studio::environments;
        using namespace studio::spatial;
        const auto& p = plan (id);
        auto initial = te::getAudioTracks (candidate);
        if (initial.size() > p.count) return false; // Never delete pre-existing tracks.
        for (auto* track : initial)
            if (! track->getClips().isEmpty() || studio::findInstrument (*track) != nullptr)
                return false;
        std::array<int, sectionNames.size()> totals {}, indexes {};
        for (int i = 0; i < p.count; ++i)
            if (p.tracks[i].stage) ++totals[(size_t) p.tracks[i].section];
        for (int i = 0; i < p.count; ++i)
        {
            auto* track = EngineHelpers::getOrInsertAudioTrackAt (candidate, i);
            if (track == nullptr) return false;
            const auto& spec = p.tracks[i];
            track->setName (spec.name);
            track->state.setProperty (Identifier ("studioTrackIcon"), spec.icon, nullptr);
            switch (spec.section)
            {
                case Section::strings: track->setColour (studio::colours::strings); break;
                case Section::woodwinds: track->setColour (studio::colours::winds); break;
                case Section::brass: track->setColour (studio::colours::brass); break;
                case Section::percussion: track->setColour (studio::colours::percussion); break;
                case Section::keys: track->setColour (studio::colours::keys); break;
                default: track->setColour (studio::colours::other); break;
            }
            if (spec.stage)
            {
                const auto group = (size_t) spec.section;
                const auto position = seat (p.seating, spec.section, indexes[group]++, totals[group]);
                track->state.addChild (writeSeat (track->itemID.toString(), { position, spec.section, -14.0f }), -1, nullptr);
            }
        }
        if (p.room >= 0)
        {
            auto root = candidate.state.getOrCreateChildWithName (sceneType, nullptr);
            root.setProperty ("version", studio::spatial::version, nullptr);
            root.setProperty ("seating", (int) p.seating, nullptr);
            const auto& room = factoryRooms[(size_t) p.room];
            root.addChild (writeRoom (room.room, room.name), -1, nullptr);
        }
        auto& tempo = candidate.tempoSequence.getTempoAt (te::BeatPosition::fromBeats (0));
        tempo.setBpm (p.bpm);
        candidate.state.setProperty (Identifier ("studioEnvironmentTemplate"), p.key, nullptr);
        return true;
    }

    void loadProject (const File& document, bool create, std::optional<studio::environments::TemplateId> templateId = std::nullopt,
                      const File& snapshot = File(), bool promptRecovery = true, const XmlElement* preparedXml=nullptr)
    {
        if(performanceWrite&&!performanceWrite->points.empty()){message.setText("Stop and commit or discard Performance Write before changing projects.",dontSendNotification);return;}
        if (document.isAChildOf (studio::templates::directory()))
        {
            message.setText ("Use My Templates to create a separate composition; templates are protected.", dontSendNotification);
            return;
        }
        File file = document;
        const bool packaged = document.hasFileExtension ("studio");
        const bool nativeCreated = packaged && create;
        if (packaged)
        {
            if (create)
            {
                // Prepare the initial real edit before publishing any package.
                // No media or instruments are loaded by factory templates.
                if (! templateId) templateId = studio::environments::TemplateId::empty;
                const ScopedValueSetter<bool> loading (busy, true);
                auto made = projectPackage::create (projectPath (document), [this, templateId] (const auto& destination)
                {
                    auto candidate = te::createEmptyEdit (engine, File (String::fromUTF8 (destination.string().c_str())));
                    if (! candidate || ! prepareEnvironment (*candidate, *templateId)) return false;
                    candidate->clickTrackEmphasiseBars = true;
                    candidate->playInStopEnabled = true;
                    return te::EditFileOperations (*candidate).writeToFile (candidate->editFileRetriever(), false);
                });
                if (! made)
                {
                    message.setText ("Create Studio project: " + String::fromUTF8 (made.error.c_str()), dontSendNotification);
                    return;
                }
                create = false; // Load the published edit, never the staging path.
            }
            const auto result = projectPackage::inspect (projectPath (document));
            if (! result)
            {
                message.setText ("Open Studio project: " + String::fromUTF8 (result.error.c_str()), dontSendNotification);
                return;
            }
            file = File (String::fromUTF8 (result.edit.string().c_str()));
        }
        else if (packageEditRoot (file) != File())
        {
            message.setText ("Select the outer .studio package, not its internal edit file.", dontSendNotification);
            return;
        }
        else if (! file.hasFileExtension ("tracktionedit") || (! create && ! file.existsAsFile()))
        {
            message.setText ("Choose a .studio package or a legacy .tracktionedit file.", dontSendNotification);
            return;
        }
        const bool recovering = snapshot != File();
        if (recovering && (! packaged || create || snapshot.getParentDirectory() != document.getChildFile ("Backups")
            || ! projectPackage::nonemptyFile (projectPath (snapshot)))) return;
        std::vector<OriginalAriaState> pendingOriginalStates;
        bool backupAvailable = true;
        const auto protectionStarted=Time::getMillisecondCounterHiRes();
        std::unique_ptr<XmlElement> ownedXml;
        const XmlElement* xml=nullptr;
        if (! create)
        {
            if(!recovering&&preparedXml)xml=preparedXml;
            else{ownedXml=XmlDocument::parse(recovering?snapshot:file);xml=ownedXml.get();}
            if (xml == nullptr || ! xml->hasTagName ("EDIT"))
            {
                message.setText ("Could not read this Studio project.", dontSendNotification);
                return;
            }
            pendingOriginalStates = readOriginalAriaStates (*xml);
            if (! pendingOriginalStates.empty())
            {
                const auto backup = ariaBackupFor (file);
                // Existing backup is never overwritten; copy BEFORE load or
                // plugin state flushing has any chance to touch the project.
                backupAvailable = backup.existsAsFile() || file.copyFileTo (backup);
                // The recovery source is itself immutable until an explicit save.
                if (recovering) backupAvailable = backupAvailable && snapshot.existsAsFile();
            }
        }

        pendingPlugin.reset();
        if (importedPresetLoad) importedPresetLoad->cancelled.store (true);
        workflowTiming("Open detail: package and ARIA preservation checks",protectionStarted);
        const auto constructionStarted=Time::getMillisecondCounterHiRes();
        auto next = [&]
        {
            const ScopedValueSetter<bool> loading (busy, true);
            if (recovering)
            {
                auto id = te::ProjectItemID::createNewID (te::ProjectID {});
                auto state = te::loadEditFromFile (engine, snapshot, id);
                if (! state.isValid()) return std::unique_ptr<te::Edit>();
                return te::Edit::createEdit (te::Edit::Options { engine, state, id, te::Edit::forEditing,
                    nullptr, te::Edit::getDefaultNumUndoLevels(), [file] { return file; }, {} });
            }
            if(create)return te::createEmptyEdit(engine,file);
            // Mirror the pinned Tracktion loadEditFromFile/createEdit path,
            // including legacy normalization, fresh project ID and the
            // original file retriever. Avoid parsing the same large XML twice.
            const auto stateStarted=Time::getMillisecondCounterHiRes();
            XmlElement normalized(*xml);
            te::updateLegacyEdit(normalized);
            auto state=ValueTree::fromXml(normalized);
            if(!state.hasType(te::IDs::EDIT))return std::unique_ptr<te::Edit>{};
            state.setProperty(te::IDs::projectID,te::ProjectItemRef(te::ProjectItemID{}).toString(),nullptr);
            auto id=te::ProjectItemID::fromProperty(state,te::IDs::projectID);
            if(!id.isValid())id=te::ProjectItemID::createNewID(te::ProjectID{});
            workflowTiming("Open detail: legacy normalization and ValueTree",stateStarted);
            const auto editStarted=Time::getMillisecondCounterHiRes();
            auto loaded=te::Edit::createEdit(te::Edit::Options{engine,state,id,te::Edit::forEditing,nullptr,
                te::Edit::getDefaultNumUndoLevels(),[file]{return file;},{}});
            workflowTiming("Open detail: Edit graph and plugin construction",editStarted);
            return loaded;
        }();
        workflowTiming("Open: Tracktion edit construction",constructionStarted);
        if (next == nullptr)
            return;
        if (create && templateId && ! prepareEnvironment (*next, *templateId))
        {
            message.setText ("Could not prepare the template. The current project remains open.", dontSendNotification);
            return;
        }

        const auto detachStarted=Time::getMillisecondCounterHiRes();
        detachProject (document);
        workflowTiming("Open detail: detach old project and views",detachStarted);
        const auto replacementStarted=Time::getMillisecondCounterHiRes();
        edit = std::move (next);
        studio::automation::disarm (*edit);
        lastSuccessfulSave=File();
        workflowTiming("Open: replace old edit",replacementStarted);
        const auto graphStarted=Time::getMillisecondCounterHiRes();
        music.setEdit (edit.get());
        studio::spatial::prepareRoomPlayback (*edit);
        channelInspector.setEdit (edit.get());
        inspectorDrawer.setEdit (edit.get());
        resources.setEdit (edit.get());
        spatialWorkspace.setEdit (edit.get());
        filmWorkspace.setEdit (edit.get());
       #if JUCE_MAC
        seatingWorkspace.setEdit (edit.get());
       #endif
        articulation.setContext (edit.get());
        mixer.setEdit (edit.get());
        projectFile = file;
        projectDocument = document;
        recoveryPromptActive = false;
        recoveryInMemory = recovering;
        keepPreviousRecovery = false;
        dirtyDisplay = false;
        lastRecoveryAttempt = Time::getMillisecondCounter();
        if (! create) rememberOpenedDocument (document);
        lastRecordingStopRequestedAt = 0;
        ariaReviewPending = false;
        autoAriaRetryPending = false;
        originalAriaStates = std::move (pendingOriginalStates);
        if (! create)
            prepareAriaRecoveryOnLoad (backupAvailable);
        edit->editFileRetriever = [file] { return file; };
        edit->playInStopEnabled = true;
        if (create) edit->clickTrackEmphasiseBars = true;

        auto& devices = engine.getDeviceManager();
        for (auto& midi : devices.getMidiInDevices())
        {
            midi->setMonitorMode (te::InputDevice::MonitorMode::automatic);
            midi->setEnabled (true);
        }
        for (int i = 0; i < devices.getNumWaveInDevices(); ++i)
            if (auto input = devices.getWaveInDevice (i))
            {
                input->setMonitorMode (te::InputDevice::MonitorMode::off);
                input->setEnabled (true);
            }

        edit->getTransport().ensureContextAllocated();
        if (create && te::getAudioTracks (*edit).isEmpty())
            addTrack ("Instrument");
        edit->restartPlayback();
        workflowTiming("Open: audio graph and device setup",graphStarted);

        editor = std::make_unique<EditComponent> (*edit, selection);
        auto& view = editor->getEditViewState();
        view.automationVisible = automationButton.getToggleState();
        view.layoutAutomation = [this]
        {
            sizeEditor();
            editor->refreshStudioLayout();
        };
        // The FX menu now lives in the left-hand track header. Retain the
        // actual plug-in chain but reclaim the old Tracktion footer column.
        view.showFooters = false;
        view.showMidiDevices = true;
        view.showStudioTrackFX = [this] (te::EditItemID id, Component& anchor)
        {
            if (edit == nullptr || busy) return;
            if (auto* folder = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*edit, id)))
            {
                selection.selectOnly (folder);
                showGroupEffects (id, anchor);
            }
            else if (auto* track = trackById (id))
            {
                selection.selectOnly (track);
                showTrackMenu (id, studio::TrackMenu::inserts, anchor);
            }
        };
        view.showStudioTrackMenu = [this] (te::EditItemID id, Component& anchor)
        {
            if (edit == nullptr || busy) return;
            if (auto* folder = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*edit, id)))
            {
                selection.selectOnly (folder);
                PopupMenu menu;
                populateFolderEditMenu (menu, *folder, false);
                menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
            }
            else if (auto* track = trackById (id))
            {
                selection.selectOnly (track);
                PopupMenu menu;
                populateTrackEditMenu (menu, *track, false);
                menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
            }
        };
        view.showStudioRegionMenu = [this] (te::EditItemID id, Component& anchor)
        {
            if (edit == nullptr || busy || te::findClipForID (*edit, id) == nullptr) return;
            // The clip gesture has already applied the correct selection rules.
            showRegionActions (&anchor, id);
        };
        view.openStudioAudioEditor = [this] (te::EditItemID id) { openAudioEditor (id); };
        view.showWaveDevices = true;
        // New and existing sessions keep their managed aux return in the
        // actual Edit and Mixer; only the arrangement defaults to hiding it.
        editor->setStudioRoomReturnVisible (showRoomReturnTrack);
        timeline.setViewedComponent (editor.get(), false);
        zoom.onChange();
        sizeEditor();
        title.setText ("Studio 0.2  /  " + document.getFileNameWithoutExtension(), dontSendNotification);
        message.setText ("Select an instrument track to play your MIDI keyboard. A only arms recording.", dontSendNotification);
        const auto lastInstrument = instrumentWorkspace.rememberedInstrument();
        if (! create && lastInstrument.isValid())
            if (auto savedPlugin = te::findPluginForID (*edit, lastInstrument); savedPlugin != nullptr)
            {
                const bool savedAtelier = instrumentWorkspace.rememberedAtelier() && ! ariaReviewPending;
                const bool restoreFloating = instrumentWorkspace.rememberedFloating();
                if (savedAtelier)
                {
                    // Restore a hosted instrument to its Inspector, preserving
                    // an explicitly floating full editor only when requested.
                    if (restoreFloating) showFullAtelierInstrument (*savedPlugin);
                    else showAtelierInstrument (*savedPlugin);
                }
                else if (showNativeInstrument (*savedPlugin))
                {
                    if (restoreFloating) { setDockMode (instrumentWorkspace.rememberedLayout()); instrumentWorkspace.setFloating (true); }
                }
            }
        if (create || nativeCreated)
        {
            if (templateId)
            {
                const auto& p = studio::environments::plan (*templateId);
                auto tracks = te::getAudioTracks (*edit);
                if (! tracks.isEmpty()) selection.selectOnly (tracks.getFirst());
                selectActivity (p.activity);
                message.setText (String (p.name) + " ready. Choose instruments for your tracks; Stage audio is opt-in.", dontSendNotification);
            }
            save();
        }
        else if (ariaReviewPending)
        {
            autoAriaRetryScheduledAt = Time::getMillisecondCounter();
            autoAriaRetryPending = true;
            message.setText ("ARIA original state protected. Automatic restore queued; check instrument and sound.",
                             dontSendNotification);
            writeRestoreLog ("Automatic restore queued for " + String (originalAriaStates.size())
                             + " original AU state(s); Save remains locked until user confirmation.");
        }
        if (recovering)
        {
            edit->markAsChanged();
            if (! ariaReviewPending) message.setText ("Recovered arrangement opened. Save to make it the current version.", dontSendNotification);
        }
        else if (! create && ! nativeCreated && getPeer() != nullptr)
        {
            if (promptRecovery) offerRecoveryAfterOpen();
            else if (packaged && projectPackage::ordinaryFile (projectPackage::recoveryFile (projectPath (document))))
                keepPreviousRecovery = true;
        }
        resized();
    }

    void createTrackFromMenu (int choice)
    {
        if (! canEditRegions()) return;
        if (choice == 1)
        {
            if (addTrack ("Instrument") != nullptr)
            {
                dockMode = DockMode::split;
                workspaceHeight = studio::appearance.defaultWorkspaceHeight (getHeight());
                browser.browseAllSounds();
                showWorkspace (Workspace::instruments);
            }
        }
        else if (choice == 2 && canInsertPlugin() && browser.loadSampler)
        {
            dockMode = DockMode::split;
            workspaceHeight = studio::appearance.defaultWorkspaceHeight (getHeight());
            browser.loadSampler (true);
        }
        else if (choice == 3 && canInsertPlugin() && browser.loadSynth)
        {
            dockMode = DockMode::split;
            workspaceHeight = studio::appearance.defaultWorkspaceHeight (getHeight());
            browser.loadSynth ("Analog", true);
        }
        else if (choice == 4)
        {
            if (auto* audioTrack = addTrack ("Audio"))
            {
                audioTrack->state.setProperty (Identifier ("studioAudioTrack"), true, &edit->getUndoManager());
                setLibraryOpen (false);
                showWorkspace (Workspace::closed);
                setInspectorOpen (true);
                message.setText ("Use the track's Input control to choose audio channels or enable audio input.", dontSendNotification);
            }
        }
    }

    void showAddTrackMenu()
    {
        if (! canEditRegions()) return;
        PopupMenu menu;
        menu.addItem (1, "Instrument Track");
        menu.addItem (2, "Studio Sampler Track", canInsertPlugin());
        menu.addItem (3, "Studio Synth Track", canInsertPlugin());
        menu.addItem (4, "Audio Track");
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&addTrackButton),
            [safe, generation] (int choice)
            {
                if (safe != nullptr && safe->projectGeneration == generation)
                    safe->createTrackFromMenu (choice);
            });
    }

    te::AudioTrack* addTrack (const String& kind)
    {
        auto index = te::getAudioTracks (*edit).size();
        if (auto* track = EngineHelpers::getOrInsertAudioTrackAt (*edit, index))
        {
            track->setName (kind + " " + String (index + 1));
            selection.selectOnly (track);
            sizeEditor();
            return track;
        }
        return nullptr;
    }

    bool canTransferMidi() const
    {
        return canEditRegions() && ! edit->getTransport().isPlaying();
    }

    void chooseMidiImport()
    {
        if (! canTransferMidi()) return;
        const auto generation = projectGeneration;
        const auto destination = workflowTrack() != nullptr ? workflowTrack()->itemID : te::EditItemID();
        chooser = std::make_unique<FileChooser> ("Import Standard MIDI File", projectDocument.getParentDirectory(), "*.mid;*.midi");
        const SafePointer<StudioView> safe (this);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [safe, generation, destination] (const FileChooser& dialog)
            {
                if (safe == nullptr || safe->projectGeneration != generation || ! safe->canTransferMidi()
                    || dialog.getResult() == File())
                    return;
                auto smf = std::make_shared<studio::midi::Smf>();
                if (auto result = studio::midi::read (dialog.getResult(), *smf); result.failed())
                {
                    safe->message.setText (result.getErrorMessage(), dontSendNotification);
                    return;
                }
                safe->showMidiImportOptions (std::move (smf), destination);
            });
    }

    void showMidiImportOptions (std::shared_ptr<const studio::midi::Smf> smf, te::EditItemID selected)
    {
        auto* window = new AlertWindow ("Import MIDI", "Choose where the MIDI parts and tempo map go.",
                                        MessageBoxIconType::NoIcon, this);
        StringArray destinations { "New tracks in this project" };
        if (auto* track = trackById (selected); track != nullptr && ! studio::spatial::isRoomReturn (*track))
            destinations.add ("Selected track: " + track->getName());
        window->addComboBox ("tracks", destinations, "Track placement");
        window->addComboBox ("tempo", { "Keep project tempo and meter (at playhead)",
                                          "Replace tempo and meter from file (at project start)" }, "Tempo map");
        window->addButton ("Import", 1, KeyPress (KeyPress::returnKey));
        window->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        window->enterModalState (true, ModalCallbackFunction::create ([safe, generation, window, smf, selected] (int answer)
        {
            if (answer != 1 || safe == nullptr || safe->projectGeneration != generation || ! safe->canTransferMidi())
                return;
            const bool intoTrack = window->getComboBoxComponent ("tracks")->getSelectedId() == 2;
            auto* track = intoTrack ? safe->trackById (selected) : nullptr;
            if (intoTrack && track == nullptr)
            {
                safe->message.setText ("The selected destination is no longer available.", dontSendNotification);
                return;
            }
            const bool useFileTempo = window->getComboBoxComponent ("tempo")->getSelectedId() == 2;
            auto& project = *safe->edit;
            const auto result = studio::midi::import (project, *smf, project.getTransport().getPosition(), track, useFileTempo);
            safe->message.setText (result.wasOk() ? "Imported MIDI. Load instruments on any new tracks to hear them."
                                                 : result.getErrorMessage(), dontSendNotification);
            safe->repaint();
        }), true);
    }

    void chooseMidiExport()
    {
        if (! canTransferMidi()) return;
        auto clips = selection.getItemsOfType<te::MidiClip>();
        if (clips.isEmpty())
            for (auto* track : selection.getItemsOfType<te::AudioTrack>())
                for (auto* clip : track->getClips())
                    if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                        clips.add (midi);
        if (clips.isEmpty())
        {
            message.setText ("Select MIDI regions or tracks containing MIDI regions.", dontSendNotification);
            return;
        }
        Array<te::EditItemID> ids;
        for (const auto* clip : clips) ids.add (clip->itemID);
        const auto generation = projectGeneration;
        chooser = std::make_unique<FileChooser> ("Export selected MIDI", projectDocument.withFileExtension (".mid"), "*.mid");
        const SafePointer<StudioView> safe (this);
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
            [safe, generation, ids] (const FileChooser& dialog)
            {
                if (safe == nullptr || safe->projectGeneration != generation || ! safe->canTransferMidi()
                    || dialog.getResult() == File()) return;
                Array<te::MidiClip*> sources;
                for (const auto id : ids)
                    if (auto* clip = dynamic_cast<te::MidiClip*> (te::findClipForID (*safe->edit, id)))
                        sources.add (clip);
                const auto result = studio::midi::write (*safe->edit, sources, dialog.getResult().withFileExtension (".mid"));
                safe->message.setText (result.wasOk() ? "Exported selected MIDI." : result.getErrorMessage(), dontSendNotification);
            });
    }

    bool canStartAudioExport() const
    {
        return canTransferMidi() && ! ariaReviewPending;
    }

    void chooseWavExport()
    {
        if (! canStartAudioExport() || filmWorkspace.isRendering()) return;
        Array<te::EditItemID> ids;
        for (const auto* track : selection.getItemsOfType<te::AudioTrack>())
            ids.add (track->itemID);
        for (const auto* clip : selection.getItemsOfType<te::Clip>())
            if (const auto* track = clip->getClipTrack())
                ids.addIfNotAlreadyThere (track->itemID);
        const SafePointer<StudioView> safe (this);
        const auto generation = projectGeneration;
        studio::bounce::showOptions (*this, *edit, ids, [safe, generation] (Result result, studio::bounce::Options options)
        {
            if (safe == nullptr || generation != safe->projectGeneration || ! safe->canTransferMidi()
                || safe->ariaReviewPending || safe->filmWorkspace.isRendering())
                return;
            if (result.failed())
                safe->message.setText (result.getErrorMessage(), dontSendNotification);
            else
                safe->chooseWavDestination (std::move (options));
        });
    }

    void chooseWavDestination (studio::bounce::Options options)
    {
        const auto generation = projectGeneration;
        const SafePointer<StudioView> safe (this);
        chooser = std::make_unique<FileChooser> (options.stems ? "Choose a folder for WAV stems" : "Export WAV mix",
            options.stems ? projectDocument.getParentDirectory() : projectDocument.withFileExtension (".wav"),
            options.stems ? "*" : "*.wav");
        const auto flags = options.stems ? FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories
                                         : FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles;
        chooser->launchAsync (flags, [safe, generation, options = std::move (options)] (const FileChooser& dialog) mutable
        {
            if (safe == nullptr || safe->projectGeneration != generation || dialog.getResult() == File()
                || ! safe->canStartAudioExport() || safe->filmWorkspace.isRendering())
                return;
            options.destination = options.stems ? dialog.getResult() : dialog.getResult().withFileExtension (".wav");
            safe->startWavExport (options);
        });
    }

    void startWavExport (const studio::bounce::Options& options)
    {
        piano.silencePreview();
        busy = true;
        if (auto result = studio::bounce::Job::create (*edit, options, bounce); result.failed())
        {
            busy = false;
            message.setText (result.getErrorMessage(), dontSendNotification);
            return;
        }
        bounceProgress = 0;
        auto* window = new AlertWindow ("Exporting WAV", "Rendering " + String (bounce->fileCount()) + " file(s).",
                                        MessageBoxIconType::NoIcon, this);
        bounceWindow = window;
        window->addProgressBarComponent (bounceProgress);
        window->addButton ("Cancel", 1, KeyPress (KeyPress::escapeKey));
        const SafePointer<StudioView> safe (this);
        window->enterModalState (true, ModalCallbackFunction::create ([safe] (int answer)
        {
            if (answer == 1 && safe != nullptr && safe->bounce != nullptr)
                safe->bounce->cancel();
        }), true);
        bounce->start();
    }

    void updateWavExport()
    {
        if (bounce == nullptr) return;
        busy = true;
        bounceProgress = bounce->progress();
        if (! bounce->isFinished()) return;
        const auto result = bounce->publish();
        message.setText (result.wasOk() ? "Exported " + String (bounce->fileCount()) + " WAV file(s)." : result.getErrorMessage(),
                         dontSendNotification);
        if (bounceWindow != nullptr)
            bounceWindow->exitModalState (0);
        bounce.reset();
        busy = false;
    }

    void chooseAudio()
    {
        chooser = std::make_unique<FileChooser> ("Import audio",
                           projectDocument.getParentDirectory(),
                           engine.getAudioFileFormatManager().readFormatManager.getWildcardForAllFormats());
        busy = true;
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [this] (const FileChooser& dialog)
            {
                busy = false;
                auto file = dialog.getResult();
                if (! file.existsAsFile())
                    return;

                te::AudioFile media (engine, file);
                if (! media.isValid())
                {
                    message.setText ("Could not read this audio file.", dontSendNotification);
                    return;
                }
                if (auto* track = addTrack ("Audio"))
                {
                    auto start = edit->getTransport().getPosition();
                    auto end = start + te::TimeDuration::fromSeconds (media.getLength());
                    if (auto clip = track->insertWaveClip (file.getFileNameWithoutExtension(), file, { { start, end }, {} }, false))
                    {
                        // Outside media remains external until explicit consolidation.
                        if (projectDocument.hasFileExtension ("studio") && ! file.isAChildOf (projectDocument))
                            clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                        message.setText ("Imported " + file.getFileName() + " at the playhead. Keep the source file in place.",
                                         dontSendNotification);
                    }
                    else
                        message.setText ("Could not insert the audio clip.", dontSendNotification);
                }
            });
    }

    te::AudioTrack* trackById (te::EditItemID id) const
    {
        return edit != nullptr && id.isValid() ? te::findAudioTrackForID (*edit, id) : nullptr;
    }

    te::AudioTrack* workflowTrack()
    {
        te::AudioTrack* target = nullptr;
        for (int i = 0; i < selection.getNumObjectsSelected(); ++i)
        {
            auto* item = selection.getSelectedObject (i);
            auto* track = dynamic_cast<te::AudioTrack*> (item);
            if (auto* clip = dynamic_cast<te::Clip*> (item))
                track = dynamic_cast<te::AudioTrack*> (clip->getClipTrack());
            else if (auto* plugin = dynamic_cast<te::Plugin*> (item))
                track = dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack());
            if (track == nullptr || (target != nullptr && target != track)) return nullptr;
            target = track;
        }
        return target;
    }

    void rememberInstrumentWorkspace()
    {
        instrumentWorkspace.saveSession (workspace == Workspace::instrumentEditor || instrumentWorkspace.isFloating(), dockMode);
    }

    void showFloatingStage()
    {
        if (edit == nullptr) return;
        if (! stageWindow)
        {
            stageWindow = std::make_unique<studio::spatial::StageWindow>();
            auto& stage = stageWindow->workspace();
            stage.onSelectTrack = spatialWorkspace.onSelectTrack;
            stage.onOpenRoomMixer = spatialWorkspace.onOpenRoomMixer;
           #if JUCE_MAC
            stage.onOpenSeating = spatialWorkspace.onOpenSeating;
           #endif
            stage.setEdit (edit.get());
            stage.refresh (te::getAudioTracks (*edit), selection.getItemsOfType<te::AudioTrack>(),
                           ! busy && ! edit->getTransport().isRecording(), canInsertPlugin() && ! edit->getTransport().isPlaying());
        }
        stageWindow->setVisible (true);
        stageWindow->toFront (true);
    }

    bool showSpatialEffect (te::Plugin& plug)
    {
        using namespace studio::spatial;
        const bool convolution = dynamic_cast<ConvolutionPlugin*>(&plug) != nullptr;
        const bool reverb = dynamic_cast<ReverbPlugin*>(&plug) != nullptr;
        if (edit == nullptr || &plug.edit != edit.get()
            || (!convolution && !reverb && dynamic_cast<SourcePlugin*>(&plug) == nullptr)) return false;
        const auto pluginId=plug.itemID;
        const auto generation=projectGeneration;
        const auto trackId=plug.getOwnerTrack()!=nullptr ? plug.getOwnerTrack()->itemID : te::EditItemID{};
        const bool master=edit->getMasterPluginList().indexOf(&plug)>=0;
        if (!master && !trackId.isValid()) return false;
        auto resolve=[safe=SafePointer<StudioView>(this),generation,trackId,pluginId,master]() -> te::Plugin*
        {
            if (!safe || !safe->edit || safe->projectGeneration!=generation || safe->busy
                || safe->ariaReviewPending || safe->edit->getTransport().isRecording()) return nullptr;
            te::PluginList* list=nullptr;
            if (master) list=&safe->edit->getMasterPluginList();
            else if (auto* track=te::findTrackForID(*safe->edit,trackId); track && !track->isFrozen(te::Track::anyFreeze))
            {
                if (auto* audio=dynamic_cast<te::AudioTrack*>(track)) list=&audio->pluginList;
                else if (auto* group=dynamic_cast<te::FolderTrack*>(track)) list=&group->pluginList;
            }
            if (list) for (auto* plugin:list->getPlugins()) if (plugin->itemID==pluginId) return plugin;
            return nullptr;
        };
        if (convolution) convolutionWindow=std::make_unique<ConvolutionWindow>([resolve]{return dynamic_cast<ConvolutionPlugin*>(resolve());});
        else if (reverb) reverbWindow=std::make_unique<ReverbWindow>([resolve]{return dynamic_cast<ReverbPlugin*>(resolve());});
        else spatialEffectWindow=std::make_unique<SourceWindow>([resolve]{return dynamic_cast<SourcePlugin*>(resolve());});
        return true;
    }

    void clearSamplerTransport()
    {
        samplerTransportView.reset();
        samplerTransportPlugin = nullptr;
        samplerTransportOpen.setVisible (false);
    }

    bool refreshSamplerTransport()
    {
        using studio::sampler::DesignSurface;
        using studio::sampler::SamplerInstrumentView;
        auto* track = edit != nullptr ? workflowTrack() : nullptr;
        auto* native = track != nullptr && &track->edit == edit.get()
                     ? dynamic_cast<studio::sampler::Plugin*> (studio::findInstrument (*track)) : nullptr;
        if (native != nullptr && ! SamplerInstrumentView::hasControls (*native, DesignSurface::transport))
            native = nullptr;
        if (native == samplerTransportPlugin.get()) return false;
        clearSamplerTransport();
        if (native != nullptr)
        {
            samplerTransportPlugin = native;
            samplerTransportView = std::make_unique<SamplerInstrumentView> (*native, DesignSurface::transport);
            addAndMakeVisible (*samplerTransportView);
            samplerTransportOpen.setVisible (true);
        }
        return true;
    }

    bool showNativeInstrument (te::Plugin& plug)
    {
        if (edit == nullptr || &plug.edit != edit.get() || ! studio::isNativeInstrument (plug))
            return false;
        auto* track = dynamic_cast<te::AudioTrack*> (plug.getOwnerTrack());
        if (track == nullptr || ! instrumentWorkspace.open (plug, *track)) return false;
        if (workflowTrack() != track) selection.selectOnly (track);
        if (dockMode == DockMode::compact) setDockMode (DockMode::split);
        showWorkspace (Workspace::instrumentEditor);
        return true;
    }

    bool showAtelierInstrument (te::Plugin& plug)
    {
        // For hosted Audio Units, the always-available performance panel is
        // the right Inspector. The lower workspace belongs to production
        // tools, except for native Studio Synth and Studio Sampler editors.
        if (edit == nullptr || &plug.edit != edit.get()
            || dynamic_cast<te::ExternalPlugin*> (&plug) == nullptr)
            return false;
        auto* target = dynamic_cast<te::AudioTrack*> (plug.getOwnerTrack());
        if (target == nullptr) return false;
        if (workflowTrack() != target) selection.selectOnly (target);
        if (workspace == Workspace::instrumentEditor && instrumentWorkspace.isAtelier()
            && ! instrumentWorkspace.isFloating())
            showWorkspace (Workspace::closed);
        setInspectorOpen (true);
        return true;
    }

    bool showFullAtelierInstrument (te::Plugin& plug)
    {
        if (edit == nullptr || &plug.edit != edit.get()
            || dynamic_cast<te::ExternalPlugin*> (&plug) == nullptr)
            return false;
        auto* target = dynamic_cast<te::AudioTrack*> (plug.getOwnerTrack());
        if (target == nullptr || ! instrumentWorkspace.openAtelier (plug, *target)) return false;
        if (workflowTrack() != target) selection.selectOnly (target);
        // Floating opens the same original instrument. Do not reveal a
        // second docked Atelier underneath the Inspector.
        instrumentWorkspace.setFloating (true);
        if (workspace == Workspace::instrumentEditor)
            showWorkspace (Workspace::closed);
        setInspectorOpen (true);
        return true;
    }

    void scanAriaRoots (Array<File> roots)
    {
        if (ariaScan != nullptr || roots.isEmpty()) return;
        ariaScan = std::make_unique<AriaScan> (ariaCatalog, std::move (roots), *this);
        ariaScan->finished = [safe = Component::SafePointer<StudioView> (this)] (bool cancelled)
        {
            // Keep the progress window alive until its completion callback returns.
            MessageManager::callAsync ([safe, cancelled]
            {
                if (safe == nullptr || safe->ariaScan == nullptr) return;
                auto finished = std::move (safe->ariaScan);
                if (finished->result.failed())
                {
                    safe->pluginStatus (finished->result.getErrorMessage());
                    return;
                }
                safe->ariaCatalog = std::move (finished->catalog);
                safe->browser.setAriaCatalog (safe->ariaCatalog);
                if(safe->designerWindow)safe->designerWindow->designer().setInstalledCatalog(safe->ariaCatalog);
                safe->pluginStatus (cancelled ? "Scan saved. Select Resume interrupted scan to continue."
                                              : "ARIA catalog updated.");
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "ARIA discovery",
                                                  safe->ariaCatalog.report(), "OK", safe.getComponent());
            });
        };
        ariaScan->launch();
    }

    void showAriaCatalogMenu (Component& anchor)
    {
        PopupMenu menu;
        const auto guard = [safe = Component::SafePointer<StudioView> (this)] (auto action)
        {
            return [safe, action = std::move (action)] { if (safe != nullptr) action (*safe); };
        };
        auto defaults = studio::aria::Catalog::defaultRoots();
        menu.addItem ("Discover Garritan/ARIA instruments in standard locations", ! defaults.isEmpty(), false,
                      guard ([defaults] (StudioView& view) { view.scanAriaRoots (defaults); }));
        menu.addItem ("Scan a library folder...", guard ([] (StudioView& view)
        {
            view.ariaRootChooser = std::make_unique<FileChooser> ("Choose a Garritan/ARIA library folder");
            view.ariaRootChooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                [safe = Component::SafePointer<StudioView> (&view)] (const FileChooser& chooser)
                {
                    if (safe != nullptr && chooser.getResult().isDirectory())
                        safe->scanAriaRoots ({ chooser.getResult() });
                });
        }));
        menu.addItem ("Rescan all known roots", ! ariaCatalog.scannedRoots().isEmpty(), false,
                      guard ([] (StudioView& view) { view.scanAriaRoots (view.ariaCatalog.scannedRoots()); }));
        menu.addItem ("Resume interrupted scan", ! ariaCatalog.pendingRoots().isEmpty(), false,
                      guard ([] (StudioView& view) { view.scanAriaRoots (view.ariaCatalog.pendingRoots()); }));
        menu.addSeparator();
        const auto patch = browser.selectedAriaPatch();
        menu.addItem ("Register auditioned patch from selected track...", patch.has_value(), false,
                      guard ([patch] (StudioView& view) { if (patch) view.confirmAriaCapture (*patch); }));
        menu.addItem ("Show local catalog and reports", []
        {
            studio::aria::Catalog::localDirectory().revealToUser();
        });
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
    }

    void confirmAriaCapture (const studio::aria::Patch& patch)
    {
        auto* track = workflowTrack();
        auto* external = track != nullptr
            ? dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*track)) : nullptr;
        if (external == nullptr || ! isAriaPlugin (*external) || ! canInsertPlugin()
            || edit->getTransport().isPlaying() || external->getAudioPluginInstance() == nullptr)
        {
            pluginStatus ("Select a track with an initialized ARIA Player and stop the transport.");
            return;
        }
        const auto trackId = track->itemID;
        const auto pluginId = external->itemID;
        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Register ARIA preset",
            "Confirm that " + patch.name + " is the only loaded instrument in this ARIA instance, "
            "in slot 1 on MIDI channel 1, and that you heard it play without missing sample warnings.",
            "Register", "Cancel", this,
            ModalCallbackFunction::create ([safe = Component::SafePointer<StudioView> (this),
                                            generation = projectGeneration, trackId, pluginId, patch] (int answer)
            {
                if (safe == nullptr || answer == 0 || safe->projectGeneration != generation
                    || safe->ariaScan != nullptr || ! safe->canInsertPlugin()
                    || safe->edit->getTransport().isPlaying()) return;
                auto* current = safe->trackById (trackId);
                if (current == nullptr) return;
                auto* plugin = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*current));
                if (plugin == nullptr || plugin->itemID != pluginId || ! isAriaPlugin (*plugin)) return;
                if (auto* unit = plugin->getAudioPluginInstance())
                {
                    PluginDescription description;
                    unit->fillInPluginDescription (description);
                    if (description.pluginFormatName != "AudioUnit") return;
                    plugin->flushPluginStateToValueTree();
                    const studio::aria::Preset preset { description.createIdentifierString(), description.version,
                        plugin->state.getProperty ("state").toString(), int (plugin->state.getProperty ("programNum", 0)) };
                    auto result = safe->ariaCatalog.registerPreset (patch, preset);
                    if (result.wasOk()) result = safe->ariaCatalog.save();
                    safe->browser.setAriaCatalog (safe->ariaCatalog);
                    safe->pluginStatus (result.wasOk() ? "Registered " + patch.name + ". Verify it on a fresh track."
                                                      : result.getErrorMessage());
                }
            }));
    }

    // DLS patch selection must travel through the same Tracktion/JUCE MIDI
    // render path as notes. Direct MusicDeviceMIDIEvent on the UI thread can
    // report noErr without applying the patch heard in the next audio block.
    static bool isAppleDls (const te::ExternalPlugin& plugin)
    {
        return plugin.isAU() && plugin.desc.manufacturerName.containsIgnoreCase ("Apple")
            && plugin.desc.name.containsIgnoreCase ("DLSMusicDevice");
    }

    static void queueDlsProgram (te::AudioTrack& track, int index)
    {
        // A browser-selected GM instrument is one melodic sound per track.
        // Initialize every melodic channel so clips or controllers on channels
        // other than 1 cannot silently play the default piano. Channel 10 is
        // reserved for drums. Do not continually reset expression or bend.
        studio::gm::emitSelection (index, [&track] (studio::gm::SelectionMessage packet)
        {
            const juce::uint8 bytes[] { static_cast<juce::uint8> (packet.status),
                static_cast<juce::uint8> (packet.data1), static_cast<juce::uint8> (packet.data2) };
            track.injectLiveMidiMessage (MidiMessage (bytes, packet.size, 0.0), {});
        });
    }

    bool selectDlsProgram (te::ExternalPlugin& plugin, int index, bool updateStoredState)
    {
        if (edit == nullptr || ! studio::gm::valid (index) || ! isAppleDls (plugin)
            || busy || edit->getTransport().isPlaying() || edit->getTransport().isRecording())
            return false;
        auto* track = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack());
        if (track == nullptr || track->isFrozen (te::Track::anyFreeze)) return false;
        if (updateStoredState)
        {
            edit->getUndoManager().beginNewTransaction ("Select General MIDI instrument");
            plugin.state.setProperty (Identifier ("studioDlsGmProgram"), index,
                                      &edit->getUndoManager());
        }
        const auto key = plugin.state.getProperty ("id").toString();
        if (key.isNotEmpty())
        {
            appliedDlsPrograms.remove (juce::StringRef (key));
            settlingDlsPrograms.remove (juce::StringRef (key));
        }
        // Save intent now; the timer queues actual MIDI once the graph is ready.
        return true;
    }

    void restoreDlsPrograms()
    {
        if (edit == nullptr || busy || ariaReviewPending
            || edit->getTransport().isPlaying() || edit->getTransport().isRecording())
            return;
        auto* context = edit->getTransport().getCurrentPlaybackContext();
        if (context == nullptr)
        {
            appliedDlsPrograms.clear();
            settlingDlsPrograms.clear();
            return;
        }

        for (auto* track : te::getAudioTracks (*edit))
            for (auto* item : track->pluginList.getPlugins())
                if (auto* dls = dynamic_cast<te::ExternalPlugin*> (item))
                {
                    if (! isAppleDls (*dls)
                        || ! dls->isEnabled() || track->isFrozen (te::Track::anyFreeze)
                        || ! dls->state.hasProperty (Identifier ("studioDlsGmProgram"))) continue;
                    const int index = (int) dls->state.getProperty (Identifier ("studioDlsGmProgram"));
                    const auto key = dls->state.getProperty ("id").toString();
                    auto* instance = dls->getAudioPluginInstance();
                    if (key.isEmpty() || ! studio::gm::valid (index)) continue;
                    if (instance == nullptr || instance->getSampleRate() <= 0 || instance->getBlockSize() <= 0)
                    {
                        appliedDlsPrograms.remove (juce::StringRef (key));
                        settlingDlsPrograms.remove (juce::StringRef (key));
                        continue;
                    }

                    // An AU can be recreated on reopen or when the audio
                    // device changes. Never reuse a dispatch stamp across
                    // those instances. Two timer passes let graph insertion
                    // settle before using its live MIDI input node.
                    const auto stamp = String (index) + ":" + String::toHexString (
                        static_cast<juce::int64> (reinterpret_cast<std::uintptr_t> (instance)))
                        + ":" + String::toHexString (
                        static_cast<juce::int64> (reinterpret_cast<std::uintptr_t> (context)))
                        + ":" + String (instance->getSampleRate()) + ":" + String (instance->getBlockSize());
                    if (appliedDlsPrograms.getValue (key, {}) == stamp) continue;
                    if (settlingDlsPrograms.getValue (key, {}) != stamp)
                    {
                        settlingDlsPrograms.set (key, stamp);
                        continue;
                    }
                    queueDlsProgram (*track, index);
                    appliedDlsPrograms.set (key, stamp);
                    settlingDlsPrograms.remove (juce::StringRef (key));
                }
    }

    // Apple's installed Audio Unit may expose a factory sound bank through its
    // native program API. Enumerate the *actual* names; no invented DLS,
    // GarageBand, Logic or EXS patches are presented as playable.
    void showApplePrograms (const PluginDescription& description, Component& anchor)
    {
        if (edit == nullptr || busy) return;
        auto* track = workflowTrack();
        if (track == nullptr) return;
        auto* au = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*track));
        if (au == nullptr || ! au->isAU()
            || au->desc.createIdentifierString() != description.createIdentifierString()
            || ! au->desc.manufacturerName.containsIgnoreCase ("Apple")
            || au->getAudioPluginInstance() == nullptr)
        {
            pluginStatus ("Load this Apple instrument on the selected track to browse its programs.");
            return;
        }
        if (isAppleDls (*au))
        {
            // The Apple DLS synth exposes General MIDI using MIDI program
            // change, not necessarily the AU's getNumPrograms() interface.
            showWorkspace (Workspace::instruments);
            browser.browseGeneralMidi();
            pluginStatus ("Choose any General MIDI instrument in Apple Sounds. "
                         "Click a sound to select it.");
            return;
        }

        PopupMenu menu;
        menu.addSectionHeader (au->getName() + " | Installed Apple AU");
        const int reported = jmax (0, au->getNumPrograms());
        const int limit = jmin (512, reported);
        const int current = au->getCurrentProgram();
        const auto id = track->itemID;
        const auto pluginId = au->itemID;
        const auto generation = projectGeneration;
        const SafePointer<StudioView> safe (this);
        const bool editable = ! edit->getTransport().isPlaying()
            && ! edit->getTransport().isRecording() && ! ariaReviewPending;

        if (limit <= 0)
            menu.addItem ("No host-accessible programs reported by this AU", false, false, [] {});
        else
        {
            for (int start = 0; start < limit; start += 24)
            {
                PopupMenu page;
                for (int index = start; index < jmin (start + 24, limit); ++index)
                {
                    const auto name = au->getProgramName (index).trim();
                    const auto label = name.isNotEmpty() ? name
                        : "Program " + String (index + 1) + " (unnamed)";
                    page.addItem (String (index + 1) + " | " + label, editable, current == index,
                        [safe, generation, id, pluginId, index]
                        {
                            if (safe == nullptr || safe->edit == nullptr || safe->projectGeneration != generation
                                || safe->busy || safe->ariaReviewPending
                                || safe->edit->getTransport().isPlaying()
                                || safe->edit->getTransport().isRecording()) return;
                            auto* track = safe->trackById (id);
                            if (track == nullptr || track->isFrozen (te::Track::anyFreeze)) return;
                            for (auto* item : track->pluginList.getPlugins())
                                if (item != nullptr && item->itemID == pluginId)
                                    if (auto* apple = dynamic_cast<te::ExternalPlugin*> (item))
                                    {
                                        if (! apple->isAU() || apple->getAudioPluginInstance() == nullptr
                                            || ! apple->desc.manufacturerName.containsIgnoreCase ("Apple")
                                            || index >= apple->getNumPrograms()) return;
                                        safe->edit->getUndoManager().beginNewTransaction ("Select Apple AU program");
                                        apple->setCurrentProgram (index, true);
                                        apple->flushPluginStateToValueTree();
                                        safe->pluginStatus ("Apple AU program: " + apple->getCurrentProgramName()
                                            + ". Save the project to retain the instrument state.");
                                        return;
                                    }
                        });
                }
                menu.addSubMenu ("Programs " + String (start + 1) + "-"
                                 + String (jmin (start + 24, limit)), page);
            }
            if (reported > limit)
                menu.addItem ("Showing the first " + String (limit) + " of "
                              + String (reported) + " programs", false, false, [] {});
        }
        menu.addSeparator();
        menu.addItem ("Open Original Apple Interface", [safe, generation, id, pluginId]
        {
            if (safe == nullptr || safe->edit == nullptr || safe->projectGeneration != generation) return;
            if (auto* track = safe->trackById (id))
                for (auto* item : track->pluginList.getPlugins())
                    if (item != nullptr && item->itemID == pluginId)
                    {
                        item->showWindowExplicitly();
                        break;
                    }
        });
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
    }

    void startImportedPreset (const File& file, bool newTrack)
    {
        if (! canInsertPlugin() || importedPresetLoad) return;
        auto* track = workflowTrack();
        if (! newTrack)
            if (const auto reason = instrumentTrackRestriction (track); reason.isNotEmpty())
            {
                pluginStatus (reason);
                return;
            }
        importedPresetLoad = std::make_unique<ImportedPresetLoad>();
        auto* load = importedPresetLoad.get();
        load->target = track != nullptr ? track->itemID : te::EditItemID {};
        load->generation = projectGeneration;
        load->newTrack = newTrack;
        load->worker = std::thread ([load, file]
        {
            try
            {
                load->error = studio::sampler::Plugin::preparePreset (file, {}, load->instrument, &load->cancelled).getErrorMessage();
                for (const auto& zone : load->instrument.zones)
                    if (load->error.isEmpty() && (! zone.mapping.sample || zone.problem.isNotEmpty()))
                        load->error = "Sample unavailable: " + zone.file.getFileName() + ". " + zone.problem;
            }
            catch (const std::exception& e) { load->error = String::fromUTF8 (e.what()); }
            load->done.store (true, std::memory_order_release);
        });
        pluginStatus ("Loading " + file.getFileNameWithoutExtension() + "...");
    }

    void completeImportedPreset()
    {
        if (! importedPresetLoad || ! importedPresetLoad->done.load (std::memory_order_acquire)) return;
        auto load = std::move (importedPresetLoad);
        if (load->cancelled.load() || load->generation != projectGeneration) return;
        if (! canInsertPlugin())
        {
            pluginStatus ("Studio is busy. Load the instrument again when ready.");
            return;
        }
        if (load->error.isNotEmpty())
        {
            pluginStatus (load->error);
            return;
        }
        auto plugin = edit->getPluginCache().createNewPlugin (studio::sampler::Plugin::xmlTypeName, {});
        auto* sampler = dynamic_cast<studio::sampler::Plugin*> (plugin.get());
        if (sampler == nullptr)
        {
            pluginStatus ("Could not create Studio Sampler.");
            return;
        }
        sampler->commitImport (std::move (load->instrument), false);
        commitPlugin (plugin, load->target, load->newTrack, true);
    }

    void configureInstrumentWorkflow()
    {
        ariaCatalog.read();
        browser.setAriaCatalog (ariaCatalog);
        browser.openAriaCatalog = [this] (Component& anchor) { showAriaCatalogMenu (anchor); };
        browser.loadAriaPatch = [this] (const studio::aria::Patch& patch, const PluginDescription& plugin, bool addNew)
        {
            if (! patch.source.existsAsFile())
            {
                pluginStatus ("The source is unavailable. Reconnect the library and rescan.");
                return;
            }
            auto preset = ariaCatalog.preset (patch);
            if (patch.kind == "snapshot" && preset.state.isEmpty())
            {
                pluginStatus ("This snapshot needs a current single-slot ARIA capture.");
                return;
            }
            if (preset.state.isNotEmpty()
                && (preset.pluginId != plugin.createIdentifierString() || preset.pluginVersion != plugin.version))
            {
                pluginStatus ("The captured ARIA Audio Unit is unavailable. Scan for plug-ins again.");
                return;
            }
            auto* target = workflowTrack();
            startExternalPlugin (plugin, target != nullptr ? target->itemID : te::EditItemID {}, addNew, true,
                                 -1, patch.name, std::move (preset));
        };
        browser.openPluginManager = [this] { if (! busy && (edit == nullptr || canEditRegions())) showPlugins(); };
        browser.loadGeneralMidi = [this] (const PluginDescription& description, int gmProgram, bool newTrack)
        {
            if (! studio::gm::valid (gmProgram)) return;
            if (busy || ! canInsertPlugin())
            {
                pluginStatus ("Stop playback or recording before changing a General MIDI instrument.");
                return;
            }
            auto* selected = workflowTrack();
            if (! newTrack && instrumentTrackRestriction (selected).isNotEmpty())
            { pluginStatus (instrumentTrackRestriction (selected)); return; }
            if (! newTrack && selected != nullptr)
                if (auto* dls = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*selected)))
                    if (isAppleDls (*dls))
                    {
                        if (selectDlsProgram (*dls, gmProgram, true))
                        {
                            selected->setName (studio::gm::name (gmProgram));
                            pluginStatus ("Queued GM " + String (studio::gm::displayNumber (gmProgram))
                                + ": " + studio::gm::name (gmProgram) + " on " + selected->getName()
                                + ". Save the project to keep this sound.");
                        }
                        else
                            pluginStatus ("Could not select the GM sound in Apple DLSMusicDevice.");
                        return;
                    }
            // When no DLS instance is on this track, use Studio's existing
            // async Audio Unit loader with the requested GM program attached.
            startExternalPlugin (description, selected != nullptr ? selected->itemID : te::EditItemID {},
                                 newTrack, true, gmProgram);
        };
        browser.insertAppleEffect = [this] (const PluginDescription& effect)
        {
            if (auto* target = workflowTrack(); target != nullptr)
                startExternalPlugin (effect, target->itemID, false, false);
            else pluginStatus ("Select an audio or instrument track for the Apple effect.");
        };
        browser.browseApplePrograms = [this] (const PluginDescription& sound, Component& anchor)
        {
            showApplePrograms (sound, anchor);
        };
        browser.openLoadedAppleEditor = [this] (const PluginDescription& sound)
        {
            if (auto* track = workflowTrack())
                if (auto* installed = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*track)))
                    if (installed->desc.createIdentifierString() == sound.createIdentifierString()
                        && installed->isAU())
                        installed->showWindowExplicitly();
        };
        browser.loadInstrument = [this] (const PluginDescription& plugin, bool addNew)
        {
            auto* target = workflowTrack();
            startExternalPlugin (plugin, target != nullptr ? target->itemID : te::EditItemID {}, addNew, true);
        };
        browser.openSampler = [this]
        {
            if (! busy)
                if (auto* track = workflowTrack())
                    if (auto* sampler = dynamic_cast<studio::sampler::Plugin*> (studio::findInstrument (*track)))
                        showNativeInstrument (*sampler);
        };
        browser.openSynth = [this]
        {
            if (! busy)
                if (auto* track = workflowTrack())
                    if (auto* synth = dynamic_cast<studio::synth::Plugin*> (studio::findInstrument (*track)))
                        showNativeInstrument (*synth);
        };
        browser.loadImportedSampler = [this] (const File& file, bool newTrack)
        {
            startImportedPreset (file, newTrack);
        };
        browser.loadSoundFontPreset = [this] (File file,int bank,int program,String fingerprint,bool addNew)
        {
            if (! canInsertPlugin()) return;
            auto* target=workflowTrack();
            if (!addNew)
            {
                if(auto reason=instrumentTrackRestriction(target);reason.isNotEmpty()){pluginStatus(reason);return;}
                if(target!=nullptr)if(auto* existing=dynamic_cast<studio::soundfont::Plugin*>(studio::findInstrument(*target)))
                {existing->openPreset(file,bank,program,fingerprint);showNativeInstrument(*existing);return;}
            }
            auto plugin=edit->getPluginCache().createNewPlugin(studio::soundfont::Plugin::xmlTypeName,{});
            if(auto* sf=dynamic_cast<studio::soundfont::Plugin*>(plugin.get()))sf->openPreset(file,bank,program,fingerprint);
            commitPlugin(plugin,target!=nullptr?target->itemID:te::EditItemID{},addNew,true);
        };
        browser.loadSoundFont = [this] (bool addNew)
        {
            if (! canInsertPlugin()) return;
            auto* target = workflowTrack();
            if (! addNew)
            {
                if (auto reason = instrumentTrackRestriction (target); reason.isNotEmpty()) { pluginStatus (reason); return; }
                if (target != nullptr)
                    if (auto* existing = dynamic_cast<studio::soundfont::Plugin*> (studio::findInstrument (*target)))
                    { showNativeInstrument (*existing); return; }
            }
            auto plugin = edit->getPluginCache().createNewPlugin (studio::soundfont::Plugin::xmlTypeName, {});
            commitPlugin (plugin, target != nullptr ? target->itemID : te::EditItemID {}, addNew, true);
        };
        browser.loadSampler = [this] (bool addNew)
        {
            if (! canInsertPlugin()) return;
            auto* target = workflowTrack();
            if (! addNew)
                if (auto reason = instrumentTrackRestriction (target); reason.isNotEmpty())
                {
                    pluginStatus (reason);
                    return;
                }
            auto plugin = edit->getPluginCache().createNewPlugin (studio::sampler::Plugin::xmlTypeName, {});
            commitPlugin (plugin, target != nullptr ? target->itemID : te::EditItemID {}, addNew, true);
        };
        browser.loadLibraryInstrument = [this] (studio::sampler::Instrument instrument, studio::library::Presentation presentation)
        {
            if (! canInsertPlugin()) { pluginStatus ("Stop playback before loading a library instrument."); return; }
            auto plugin = edit->getPluginCache().createNewPlugin (studio::sampler::Plugin::xmlTypeName, {});
            auto* sampler = dynamic_cast<studio::sampler::Plugin*> (plugin.get());
            if (sampler == nullptr) { pluginStatus ("Could not create Studio Sampler."); return; }
            const auto name = presentation.name.isNotEmpty() ? presentation.name : instrument.name;
            sampler->commitImport (std::move (instrument), false);
            studio::library::writePresentation (*sampler, presentation);
            auto* target = workflowTrack();
            if (auto reason = instrumentTrackRestriction (target); reason.isNotEmpty()) { pluginStatus (reason); return; }
            commitPlugin (plugin, target->itemID, false, true);
            if (auto* track = dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack()))
            {
                track->setName (name);
                pluginStatus ("Loaded library instrument: " + name);
            }
        };
        browser.loadSynth = [this] (String family, bool addNew)
        {
            if (! canInsertPlugin()) return;
            auto* target = workflowTrack();
            if (! addNew)
                if (const auto reason = instrumentTrackRestriction (target); reason.isNotEmpty())
                {
                    pluginStatus (reason);
                    return;
                }
            if(family.startsWith("obsidian-file:")) {
                const File file(family.substring(14));
                auto plugin=edit->getPluginCache().createNewPlugin(studio::obsidian::Plugin::xmlTypeName,{});
                auto* obsidian=dynamic_cast<studio::obsidian::Plugin*>(plugin.get());
                if(!obsidian){pluginStatus("Could not create Obsidian");return;}
                if(auto result=obsidian->loadPreset(file);result.failed()){pluginStatus(result.getErrorMessage());return;}
                const auto name=obsidian->presetName();
                commitPlugin(plugin,target!=nullptr?target->itemID:te::EditItemID{},addNew,true);
                if(auto* track=dynamic_cast<te::AudioTrack*>(plugin->getOwnerTrack())){
                    track->setName(name);pluginStatus("Loaded native Obsidian preset: "+name);
                }
                return;
            }
            if(family == "obsidian") {
                auto plugin=edit->getPluginCache().createNewPlugin(studio::obsidian::Plugin::xmlTypeName,{});
                if(!plugin){pluginStatus("Could not create Obsidian");return;}
                commitPlugin(plugin,target!=nullptr?target->itemID:te::EditItemID{},addNew,true);
                return;
            }
            auto plugin = edit->getPluginCache().createNewPlugin (studio::synth::Plugin::xmlTypeName, {});
            auto* synth = dynamic_cast<studio::synth::Plugin*> (plugin.get());
            if (synth == nullptr)
            {
                pluginStatus ("Could not create Studio Synth.");
                return;
            }
            const auto wanted = studio::synth::parseFamily (family);
            const auto& catalog = studio::synth::catalog().sounds;
            const auto first = std::find_if (catalog.begin(), catalog.end(), [&] (const auto& sound)
            { return family.startsWith ("preset:") ? sound.id == family.substring (7) : sound.family == wanted; });
            if (first == catalog.end())
            {
                pluginStatus ("No Studio Synth presets were found for that family.");
                return;
            }
            if (auto result = synth->selectFactory (*first); result.failed())
            {
                pluginStatus (result.getErrorMessage());
                return;
            }
            commitPlugin (plugin, target != nullptr ? target->itemID : te::EditItemID {}, addNew, true);
        };
        trackActions.canChangeMix = [this] { return edit != nullptr && ! busy; };
        trackActions.selectTrack = [this] (te::EditItemID id)
        {
            if (edit != nullptr)
                if (auto* track = te::findTrackForID (*edit, id))
                    selection.selectOnly (track);
        };
        trackActions.showMenu = [this] (te::EditItemID id, studio::TrackMenu kind, Component& anchor)
        {
            showTrackMenu (id, kind, anchor);
        };
        trackActions.openChannelEffect = [this](te::EditItemID id,const String& type)
        {
            if(!edit||busy)return;
            auto* track=trackById(id);if(!track)return;
            for(auto* p:track->pluginList.getPlugins())if(p->getPluginType()==type){p->showWindowExplicitly();return;}
            if(!canInsertPlugin()||edit->getTransport().isPlaying()||track->isFrozen(te::Track::anyFreeze)){
                pluginStatus("Stop playback and select an unfrozen track to insert an effect.");return;
            }
            auto p=edit->getPluginCache().createNewPlugin(type,{});
            if(!p)return;
            commitPlugin(p,id,false,false);
            if(track->pluginList.indexOf(p.get())>=0)p->showWindowExplicitly();
        };
        trackActions.editTrackColour = [this] (te::EditItemID id, Component& anchor)
        {
            if (edit == nullptr || busy || edit->getTransport().isRecording()) return;
            auto* target = trackById (id);
            if (target == nullptr || target->isFrozen (te::Track::anyFreeze)) return;
            PopupMenu menu;
            constexpr std::array<std::pair<const char*, uint32_t>, 10> palette {{
                { "Strings blue", 0xff7ba9db }, { "Woodwinds green", 0xff75b8a1 },
                { "Brass gold", 0xffd2ad70 }, { "Percussion red", 0xffcf8194 },
                { "Keyboards violet", 0xffa08fd7 }, { "Guitars amber", 0xffc6956a },
                { "Voice pink", 0xffcf92bd }, { "Audio teal", 0xff55aeb9 },
                { "Neutral silver", 0xff9caabd }, { "Deep blue", 0xff5978af }
            }};
            for (const auto& [name, colour] : palette)
                menu.addItem (name, true, target->getColour() == Colour (colour),
                    [safe = Component::SafePointer<StudioView> (this), id, colour]
                    {
                        if (safe == nullptr || safe->edit == nullptr || safe->busy
                            || safe->edit->getTransport().isRecording()) return;
                        if (auto* track = safe->trackById (id))
                        {
                            safe->edit->getUndoManager().beginNewTransaction ("Set track colour");
                            track->setColour (Colour (colour));
                            safe->repaint();
                        }
                    });
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
        };
        trackActions.editTrackIcon = [this] (te::EditItemID id, Component& anchor)
        {
            if (edit == nullptr || busy || edit->getTransport().isRecording()) return;
            auto* target = trackById (id);
            if (target == nullptr || target->isFrozen (te::Track::anyFreeze)) return;
            PopupMenu menu;
            for (const auto& name : { "Strings", "Woodwind", "Brass", "Percussion",
                                      "Keyboard", "Guitar", "Bass", "Voice", "Synth", "Audio", "Other" })
            {
                const auto value = String (name);
                menu.addItem (value, true,
                    target->state.getProperty (Identifier ("studioTrackIcon")).toString() == value,
                    [safe = Component::SafePointer<StudioView> (this), id, value]
                    {
                        if (safe == nullptr || safe->edit == nullptr || safe->busy
                            || safe->edit->getTransport().isRecording()) return;
                        if (auto* track = safe->trackById (id))
                        {
                            safe->edit->getUndoManager().beginNewTransaction ("Set instrument icon");
                            track->state.setProperty (Identifier ("studioTrackIcon"),
                                value, &safe->edit->getUndoManager());
                        }
                    });
            }
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
        };
        trackActions.showMasterEffects = [this] (Component& anchor) { showMasterEffects (anchor); };
        trackActions.showGroupEffects = [this] (te::EditItemID id, Component& anchor)
        {
            showGroupEffects (id, anchor);
        };
        trackActions.openInstrument = [this] (te::EditItemID id)
        {
            if (! busy)
                if (auto* track = trackById (id))
                    if (auto* instrument = studio::findInstrument (*track); instrument != nullptr
                        && ! showNativeInstrument (*instrument) && ! showAtelierInstrument (*instrument))
                        instrument->showWindowExplicitly();
        };
        trackActions.openOriginalInstrument = [this] (te::EditItemID id)
        {
            if (busy || edit == nullptr) return;
            if (auto* chosen = trackById (id))
                if (auto* plug = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*chosen)))
                    plug->showWindowExplicitly(); // Reuses the existing AU; no extra instrument.
        };
        trackActions.openFullInstrument = [this] (te::EditItemID id)
        {
            if (! busy)
                if (auto* selected = trackById (id))
                    if (auto* instrument = studio::findInstrument (*selected))
                    {
                        if (selected->state.hasProperty("studioUniversalInstrument") && workflowTrack()==selected)
                        { refreshUniversalInstrument(); if(universalAvailable){showUniversalInstrument();return;} }
                        if (! showFullAtelierInstrument (*instrument))
                            showNativeInstrument (*instrument);
                    }
        };
        trackActions.openArticulations = [this] (te::EditItemID id)
        {
            if (auto* selected = trackById (id))
            {
                selection.selectOnly (selected);
                if (dockMode == DockMode::compact) setDockMode (DockMode::split);
                showWorkspace (Workspace::articulations);
            }
        };
        trackActions.toggleTrackState = [this] (te::EditItemID id, bool solo)
        {
            if (! busy && edit != nullptr)
                if (auto* track = te::findTrackForID (*edit, id))
                {
                    if (solo) track->setSolo (! track->isSolo (false));
                    else track->setMute (! track->isMuted (false));
                }
        };
        trackActions.toggleArm = [this] (te::EditItemID id)
        {
            if (auto* track = trackById (id); track != nullptr && canEditRegions() && ! track->isFrozen (te::Track::anyFreeze))
            {
                auto inputs = edit->getAllInputDevices();
                const auto assigned = [id] (te::InputDeviceInstance* i) { return i->getTargets().contains (id); };
                const bool armed = std::any_of (inputs.begin(), inputs.end(), [&] (auto* i)
                {
                    return assigned (i) && i->isRecordingEnabled (id);
                });
                for (auto* input : inputs)
                    if (assigned (input))
                        input->setRecordingEnabled (id, ! armed);
            }
        };
        trackActions.showStage = [this] (te::EditItemID id)
        {
            if (auto* track = trackById (id))
            {
                selection.selectOnly (track);
                if (dockMode == DockMode::compact) dockMode = DockMode::split;
                showWorkspace (Workspace::stage);
            }
        };
        trackActions.toggleMonitoring = [this] (te::EditItemID id)
        {
            if (auto* track = trackById (id); track != nullptr && canEditRegions() && ! track->isFrozen (te::Track::anyFreeze))
            {
                const auto inputs = edit->getAllInputDevices();
                using Mode = te::InputDevice::MonitorMode;
                const bool enabled = std::any_of (inputs.begin(), inputs.end(), [id] (auto* i)
                {
                    return i->getTargets().contains (id) && i->getInputDevice().getMonitorMode() == Mode::on;
                });
                for (auto* input : inputs)
                    if (input->getTargets().contains (id))
                        if (auto& device = input->getInputDevice(); device.getMonitorMode() != Mode::automatic)
                            device.setMonitorMode (enabled ? Mode::off : Mode::on);
            }
        };
    }

    void refreshInstrumentWorkflow (const Array<te::AudioTrack*>& tracks, const te::MidiClip* selectedClip)
    {
        auto* target = workflowTrack();
        if (libraryOpen)
        {
            const auto restriction = edit == nullptr ? "Open or create a project to load an instrument."
                : ariaReviewPending ? "Complete ARIA verification before adding plug-ins."
                : pendingPlugin ? "An Audio Unit is loading."
                : canEditRegions() ? instrumentTrackRestriction (target) : "Finish the current task or stop recording.";
            const bool hasSampler = target != nullptr && ! busy
                && dynamic_cast<studio::sampler::Plugin*> (studio::findInstrument (*target)) != nullptr;
            const bool hasSynth = target != nullptr && ! busy
                && dynamic_cast<studio::synth::Plugin*> (studio::findInstrument (*target)) != nullptr;
            String selectedAppleInstrument, soundKey;
            int currentGeneralMidi = -1;
            if (hasSampler) soundKey = "studio-sampler";
            if (hasSynth)
                if (auto* native = dynamic_cast<studio::synth::Plugin*> (studio::findInstrument (*target)); native != nullptr && native->factoryID().isNotEmpty())
                    soundKey = "studio-preset-" + native->factoryID();
            if (target != nullptr)
                if (auto* hosted = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*target)))
                    soundKey = hosted->desc.createIdentifierString();
            if (target != nullptr)
                if (auto* hosted = dynamic_cast<te::ExternalPlugin*> (studio::findInstrument (*target)))
                    if (hosted->isAU() && hosted->desc.manufacturerName.containsIgnoreCase ("Apple")
                        && hosted->getAudioPluginInstance() != nullptr)
                    {
                        selectedAppleInstrument = hosted->desc.createIdentifierString();
                        if (isAppleDls (*hosted)
                            && hosted->state.hasProperty (Identifier ("studioDlsGmProgram")))
                            currentGeneralMidi = (int) hosted->state.getProperty (Identifier ("studioDlsGmProgram"));
                    }
            if (currentGeneralMidi >= 0) soundKey = "apple-dls-gm-" + String (currentGeneralMidi);
            const auto id = target != nullptr ? target->itemID : te::EditItemID {};
            if (id != libraryTrack || soundKey != librarySound)
            { libraryTrack = id; librarySound = soundKey; browser.syncLoadedSound (soundKey); }
            browser.setLoadContext (canInsertPlugin() && edit != nullptr && ! edit->getTransport().isPlaying(), target != nullptr ? target->getName() : String(),
                                    restriction, hasSampler, hasSynth,
                                    canInsertPlugin() && target != nullptr
                                        && ! target->isFrozen (te::Track::anyFreeze),
                                    selectedAppleInstrument, currentGeneralMidi);
        }
        if (dockMode == DockMode::compact) return;
        if (workspace == Workspace::channel)
        {
            const auto recovery = ariaReviewPending
                ? (autoAriaRetryPending ? "ARIA recovery | Automatic restore pending"
                                        : "ARIA recovery | Verify sound, then Confirm ARIA below transport")
                : "ARIA recovery | No verification pending";
            channelInspector.refresh (target, edit != nullptr && ! busy, canEditRegions(), recovery,
                selectedClip != nullptr && selectedClip->getAudioTrack() == target ? selectedClip : nullptr);
        }
        else if (workspace == Workspace::mix)
        {
            te::Track* selectedMixerTrack = selectedFolder() != nullptr
                ? static_cast<te::Track*> (selectedFolder())
                : static_cast<te::Track*> (target);
            mixer.refresh (tracks, selectedMixerTrack, edit != nullptr && ! busy, canEditRegions());
        }
    }

    bool canInsertPlugin() const
    {
        return canEditRegions() && ! ariaReviewPending && ! pendingPlugin.has_value();
    }

    String instrumentTrackRestriction (te::AudioTrack* track) const
    {
        if (track == nullptr) return "Select an instrument track or use Add as New Track.";
        if (track->isFrozen (te::Track::anyFreeze)) return "The selected track is frozen.";
        if (edit->getTransport().isPlaying()) return "Stop playback to change sounds.";
        if (studio::spatial::isRoomReturn (*track) || (bool) track->state.getProperty (Identifier ("studioAudioTrack"), false))
            return "Select an instrument track.";
        for (auto* clip : track->getClips())
            if (dynamic_cast<te::AudioClipBase*> (clip) != nullptr)
                return "The selected track contains audio. Use Add as New Track.";
        for (auto* input : track->edit.getAllInputDevices())
            if (input->getInputDevice().getDeviceType() == te::InputDevice::waveDevice
                && input->getTargets().contains (track->itemID))
                return "The selected track has an audio input. Use Add as New Track.";
        return {};
    }

    void pluginStatus (const String& status)
    {
        browser.setStatus (status);
        message.setText (status, dontSendNotification);
    }

    void startExternalPlugin (PluginDescription description, te::EditItemID target, bool addNew,
                              bool instrument, int gmProgram = -1,
                              String ariaPatch = {}, studio::aria::Preset ariaPreset = {})
    {
        if (! canInsertPlugin())
        {
            pluginStatus (ariaReviewPending ? "Complete ARIA verification before adding plug-ins."
                                            : "Stop recording or wait for the current plug-in to finish.");
            return;
        }
        if (! addNew)
        {
            auto* track = trackById (target);
            const auto restriction = instrument ? instrumentTrackRestriction (track)
                : (track == nullptr || track->isFrozen (te::Track::anyFreeze) ? "Choose an unfrozen track." : "");
            if (restriction.isNotEmpty())
            {
                pluginStatus (restriction);
                return;
            }
        }
        if (description.pluginFormatName != "AudioUnit"
            || engine.getPluginManager().knownPluginList.getTypeForIdentifierString (description.createIdentifierString()) == nullptr)
        {
            pluginStatus ("The Audio Unit is no longer in the host catalog. Scan for plug-ins again.");
            return;
        }

        pluginStatus ("Loading " + description.name + "...");
        {
            const ScopedValueSetter<bool> loading (busy, true);
            auto plugin = edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, description);
            if (plugin == nullptr)
            {
                pluginStatus ("Could not create " + description.name + ".");
                return;
            }
            pendingPlugin = PendingPlugin { plugin, target, addNew, instrument, Time::getMillisecondCounter(), gmProgram,
                                           std::move (ariaPatch), std::move (ariaPreset) };
            plugin->initialiseFully();
        }
        completePendingPlugin();
    }

    void completePendingPlugin()
    {
        if (! pendingPlugin) return;
        if (edit == nullptr || edit->getTransport().isRecording() || ariaReviewPending)
        {
            pendingPlugin.reset();
            pluginStatus ("Plug-in load cancelled before changing the project.");
            return;
        }
        if (busy) return;
        auto& plugin = static_cast<te::ExternalPlugin&> (*pendingPlugin->plugin);
        if (plugin.isInitialisingAsync())
        {
            if (Time::getMillisecondCounter() - pendingPlugin->startedAt < 15000u) return;
            pendingPlugin.reset();
            pluginStatus ("The Audio Unit did not finish loading. The project was not changed.");
            return;
        }
        auto requested = std::move (*pendingPlugin);
        pendingPlugin.reset();
        if (plugin.getAudioPluginInstance() == nullptr)
        {
            pluginStatus (plugin.getName() + " could not be loaded. " + plugin.getLoadError());
            return;
        }
        if (requested.ariaPreset.state.isNotEmpty())
        {
            PluginDescription description;
            plugin.getAudioPluginInstance()->fillInPluginDescription (description);
            if (description.createIdentifierString() != requested.ariaPreset.pluginId
                || description.version != requested.ariaPreset.pluginVersion)
            {
                pluginStatus ("The instantiated Audio Unit does not match the preset.");
                return;
            }
            ValueTree capture ("PLUGIN");
            capture.setProperty ("state", requested.ariaPreset.state, nullptr);
            capture.setProperty ("programNum", requested.ariaPreset.program, nullptr);
            plugin.restorePluginStateFromValueTree (capture);
            plugin.state.setProperty ("state", requested.ariaPreset.state, nullptr);
            plugin.state.setProperty ("programNum", requested.ariaPreset.program, nullptr);
        }
        commitPlugin (requested.plugin, requested.destination, requested.addTrack, requested.instrument,
                      requested.gmProgram, requested.ariaPatch, requested.ariaPreset.state.isNotEmpty());
    }

    void commitPlugin (const te::Plugin::Ptr& plugin, te::EditItemID target, bool addNew, bool instrument,
                       int gmProgram = -1, const String& ariaPatch = {}, bool appliedAriaCapture = false)
    {
        if (! canInsertPlugin() || plugin == nullptr) return;
        auto* track = trackById (target);
        if (! addNew && (track == nullptr || track->isFrozen (te::Track::anyFreeze)
                        || (instrument && instrumentTrackRestriction (track).isNotEmpty())))
        {
            pluginStatus ("The original destination is no longer available for this plug-in.");
            return;
        }
        auto& history = edit->getUndoManager();
        history.beginNewTransaction (addNew ? "Add instrument track" : instrument ? "Load instrument" : "Add insert effect");
        te::AudioTrack::Ptr newTrack;
        if (addNew)
        {
            newTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
            if (newTrack == nullptr)
            {
                pluginStatus ("Could not create a new instrument track.");
                return;
            }
            track = newTrack.get();
        }

        auto* previous = instrument && ! addNew ? studio::findInstrument (*track) : nullptr;
        const auto* volume = track->getVolumePlugin();
        // Prepare and insert the replacement before removing the working instrument.
        // All edits stay in one undo transaction, and unrelated inserts remain.
        const int index = instrument ? (previous != nullptr ? track->pluginList.indexOf (previous) : 0)
                                     : volume != nullptr ? track->pluginList.indexOf (volume) : -1;
        track->pluginList.insertPlugin (plugin, index, nullptr);
        if (track->pluginList.indexOf (plugin.get()) < 0)
        {
            if (newTrack != nullptr) edit->deleteTrack (newTrack.get());
            pluginStatus ("Could not insert " + plugin->getName() + ".");
            return;
        }
        if (previous != nullptr)
        {
            dockedKeyboard.releaseNotes();
            if (midiKeyboardWindow != nullptr) midiKeyboardWindow->panel.releaseNotes();
            piano.silencePreview();
            if (workflowTrack() == track) { selection.selectOnly (track); instrumentWorkspace.clear(); inspectorDrawer.suspendAtelier(); }
            previous->deleteFromParent();
        }
        if (instrument)
        {
            auto name = plugin->getName();
            if (appliedAriaCapture)
                name = ariaPatch;
            else if (studio::gm::valid (gmProgram))
                name = studio::gm::name (gmProgram);
            else if (const auto* sampler = dynamic_cast<const studio::sampler::Plugin*> (plugin.get());
                     sampler != nullptr && sampler->instrument().preset.isNotEmpty())
                name = sampler->instrument().name;
            if (auto* native = dynamic_cast<studio::synth::Plugin*> (plugin.get()); native != nullptr && native->presetName().isNotEmpty())
                name = native->presetName();
            track->setName (name);
        }
        if (newTrack != nullptr) selection.selectOnly (track);
        if (studio::gm::valid (gmProgram))
        {
            if (auto* dls = dynamic_cast<te::ExternalPlugin*> (plugin.get());
                dls != nullptr && selectDlsProgram (*dls, gmProgram, true))
            {
                pluginStatus ("Loaded DLSMusicDevice; queued GM " + String (studio::gm::displayNumber (gmProgram))
                             + ": " + studio::gm::name (gmProgram)
                             + " on " + track->getName() + ".");
                return;
            }
            // An AU can finish asynchronous initialization after Tracktion
            // has inserted it. Persist the requested program as a retryable
            // intent; restoreDlsPrograms applies it when the AU is ready.
            if (auto* dls = dynamic_cast<te::ExternalPlugin*> (plugin.get());
                dls != nullptr && isAppleDls (*dls))
            {
                dls->state.setProperty (Identifier ("studioDlsGmProgram"), gmProgram,
                                        &edit->getUndoManager());
                pluginStatus ("Loaded DLSMusicDevice. Applying GM "
                             + String (studio::gm::displayNumber (gmProgram))
                             + ": " + studio::gm::name (gmProgram)
                             + " when the Audio Unit is ready.");
            }
            else
                pluginStatus ("Could not initialize the requested GM instrument.");
            return;
        }
        auto status = "Loaded " + plugin->getName() + " on " + track->getName() + ".";
        if (ariaPatch.isNotEmpty())
        {
            // Opening the vendor Cocoa editor can crash inside ARIA. Keep
            // track insertion and state recall independent of opening its UI.
            status = appliedAriaCapture ? "Recalled " + ariaPatch + ". Audition the restored patch."
                                        : "ARIA Player loaded. Use Channel > Open Instrument to choose "
                                            + ariaPatch + " in slot 1.";
        }
        else if (instrument && plugin->getName().containsIgnoreCase ("ARIA Player"))
            status << " Choose the patch in Channel > Open Instrument.";
        if (studio::spatial::hasStageSource(*track) &&
            (dynamic_cast<studio::spatial::SourcePlugin*>(plugin.get()) || dynamic_cast<studio::spatial::ReverbPlugin*>(plugin.get())))
            status << " This insert adds processing to the shared Stage.";
        pluginStatus (status);
        if (dynamic_cast<studio::spatial::SourcePlugin*> (plugin.get()) != nullptr
            || dynamic_cast<studio::spatial::ReverbPlugin*> (plugin.get()) != nullptr
            || dynamic_cast<studio::spatial::ConvolutionPlugin*> (plugin.get()) != nullptr)
            showSpatialEffect (*plugin);
        if (instrument && (! libraryOpen || workspace == Workspace::instrumentEditor || addNew)
            && workflowTrack() == track) showNativeInstrument (*plugin);
    }

    // Menu callbacks re-resolve the original track and project after the popup closes.
    std::function<void()> trackMenuAction (te::EditItemID id, std::function<void(StudioView&, te::AudioTrack&)> action)
    {
        return [safe = Component::SafePointer<StudioView> (this), id, generation = projectGeneration,
                action = std::move (action)]
        {
            if (safe == nullptr || generation != safe->projectGeneration || ! safe->canEditRegions()) return;
            if (auto* track = safe->trackById (id); track != nullptr && ! track->isFrozen (te::Track::anyFreeze))
                action (*safe, *track);
        };
    }

    void showTrackMenu (te::EditItemID id, studio::TrackMenu kind, Component& anchor)
    {
        auto* track = trackById (id);
        if (track == nullptr || ! canEditRegions() || track->isFrozen (te::Track::anyFreeze)) return;
        PopupMenu menu;
        if (kind == studio::TrackMenu::inserts)
            populateInsertMenu (menu, *track);
        else if (kind == studio::TrackMenu::output)
            populateOutputMenu (menu, *track);
        else if (kind == studio::TrackMenu::recordingInput)
        {
            populateRecordingInputMenu(menu,*track);
        }
        else
            populateInputMenu (menu, *track, kind == studio::TrackMenu::midiInput);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&anchor));
    }

    void populateRecordingInputMenu(PopupMenu& menu,te::AudioTrack& track)
    {
        PopupMenu midi,audio;
        populateInputMenu(midi,track,true,true);
        populateInputMenu(audio,track,false,true);
        menu.addSubMenu("MIDI keyboard",midi);
        menu.addSubMenu("Audio device / channels",audio);
        menu.addSeparator();
        const SafePointer<StudioView> safe(this);
        menu.addItem("Enable Audio Input / Device Settings...",!edit->getTransport().isPlaying(),false,[safe]{if(safe)safe->enableAudioInput();});
        menu.addItem("Disarm track",EngineHelpers::isTrackArmed(track),false,trackMenuAction(track.itemID,[](StudioView&,te::AudioTrack& t){
            for(auto* input:t.edit.getAllInputDevices())if(input->getTargets().contains(t.itemID))input->setRecordingEnabled(t.itemID,false);
        }));
        menu.addItem("Toggle input monitoring",true,false,trackMenuAction(track.itemID,[](StudioView& v,te::AudioTrack& t){if(v.trackActions.toggleMonitoring)v.trackActions.toggleMonitoring(t.itemID);}));
    }

    void populateInputMenu (PopupMenu& menu, te::AudioTrack& track, bool midi, bool selectRecordingKind=false)
    {
        const auto type = midi ? te::InputDevice::physicalMidiDevice : te::InputDevice::waveDevice;
        const auto id = track.itemID;
        menu.addSectionHeader (midi ? "Physical MIDI inputs" : "Audio inputs");
        bool found = false;
        for (auto* instance : edit->getAllInputDevices())
        {
            auto& device = instance->getInputDevice();
            if (device.getDeviceType() != type || ! device.isEnabled()) continue;
            found = true;
            const auto deviceId = device.getDeviceID();
            const auto name = device.getName();
            const auto targets = instance->getTargets();
            const bool assigned = targets.contains (id);
            if(selectRecordingKind&&assigned){
                menu.addItem("Record from "+name,true,instance->isRecordingEnabled(id),trackMenuAction(id,[deviceId,type](StudioView&,te::AudioTrack& t){
                    for(auto* in:t.edit.getAllInputDevices()){
                        auto& d=in->getInputDevice();
                        if(d.getDeviceType()==type&&d.getDeviceID()==deviceId&&d.isEnabled()&&in->getTargets().contains(t.itemID)){
                            for(auto* other:t.edit.getAllInputDevices())if(other->getTargets().contains(t.itemID))other->setRecordingEnabled(t.itemID,other==in);
                            return;
                        }
                    }
                }));
            }
            const auto label = assigned ? "Disconnect " + name
                : ! targets.isEmpty() ? "Move " + name + " to this track" : "Assign " + name;
            menu.addItem (label, true, assigned, trackMenuAction (id,
                [deviceId, type, assigned, midi, selectRecordingKind] (StudioView& studio, te::AudioTrack& target)
                {
                    for (auto* in : target.edit.getAllInputDevices())
                    {
                        auto& current = in->getInputDevice();
                        if (current.getDeviceType() != type || current.getDeviceID() != deviceId || ! current.isEnabled())
                            continue;
                        if (in->getTargets().contains (target.itemID) != assigned) return;
                        auto& undo = target.edit.getUndoManager();
                        undo.beginNewTransaction (assigned ? "Disconnect track input" : "Assign track input");
                        if (assigned)
                        {
                            const auto result = in->removeTarget (target.itemID, &undo);
                            if (result.failed()) studio.pluginStatus (result.getErrorMessage());
                        }
                        else if (auto result = in->setTarget (target.itemID, true, &undo, 0))
                        {
                            if (midi || selectRecordingKind) in->setRecordingEnabled (target.itemID, true);
                            if(selectRecordingKind)for(auto* other:target.edit.getAllInputDevices())
                                if(other!=in&&other->getTargets().contains(target.itemID))other->setRecordingEnabled(target.itemID,false);
                        }
                        else
                            studio.pluginStatus (result.error());
                        return;
                    }
                }));
            if (assigned && midi)
                if (auto* midiDevice = dynamic_cast<te::MidiInputDevice*> (&device))
                {
                    PopupMenu channels;
                    for (int channel = 1; channel <= 16; ++channel)
                        channels.addItem ("Channel " + String (channel), true, midiDevice->isChannelAllowed (channel),
                            trackMenuAction (id, [deviceId, channel] (StudioView&, te::AudioTrack& target)
                            {
                                for (auto* in : target.edit.getAllInputDevices())
                                    if (in->getTargets().contains (target.itemID)
                                        && in->getInputDevice().getDeviceID() == deviceId)
                                        if (auto* device = dynamic_cast<te::MidiInputDevice*> (&in->getInputDevice()))
                                        {
                                            device->setChannelAllowed (channel, ! device->isChannelAllowed (channel));
                                            return;
                                        }
                            }));
                    menu.addSubMenu (name + " MIDI channels (device-wide)", channels);
                }
        }
        if (! found) menu.addItem (1, "No enabled devices", false);
    }

    void populateOutputMenu (PopupMenu& menu, te::AudioTrack& track)
    {
        const auto id = track.itemID;
        auto& output = track.getOutput();
        menu.addSectionHeader ("Current output | " + studio::outputLabel (track));
        menu.addItem ("Default Audio (Master)", true, output.usesDefaultAudioOut(),
            trackMenuAction (id, [] (StudioView&, te::AudioTrack& target)
            {
                target.edit.getUndoManager().beginNewTransaction ("Change track output");
                target.getOutput().setOutputToDefaultDevice (false);
            }));
        auto& devices = engine.getDeviceManager();
        if (auto* midi = devices.getDefaultMidiOutDevice(); midi != nullptr && midi->isEnabled())
            menu.addItem ("Default MIDI", true, output.usesDefaultMIDIOut(),
                trackMenuAction (id, [] (StudioView& studio, te::AudioTrack& target)
                {
                    auto* device = studio.engine.getDeviceManager().getDefaultMidiOutDevice();
                    if (device == nullptr || ! device->isEnabled()) return;
                    target.edit.getUndoManager().beginNewTransaction ("Change track output");
                    target.getOutput().setOutputToDefaultDevice (true);
                }));
        for (int i = 0; i < devices.getNumOutputDevices(); ++i)
            if (auto* device = devices.getOutputDeviceAt (i); device != nullptr && device->isEnabled())
            {
                const auto deviceId = device->getDeviceID();
                menu.addItem (device->getName(), true, output.getOutputDeviceID() == deviceId,
                    trackMenuAction (id, [deviceId] (StudioView& studio, te::AudioTrack& target)
                    {
                        auto* current = studio.engine.getDeviceManager().findOutputDeviceForID (deviceId);
                        if (current == nullptr || ! current->isEnabled()) return;
                        target.edit.getUndoManager().beginNewTransaction ("Change track output");
                        target.getOutput().setOutputToDeviceID (deviceId);
                    }));
            }
    }

    void populateInsertMenu (PopupMenu& menu, te::AudioTrack& track)
    {
        const auto id = track.itemID;
        menu.addSectionHeader ("Insert chain | " + track.getName());
        bool any = false;
        for (auto* plugin : track.pluginList.getPlugins())
        {
            if (plugin == track.getVolumePlugin() || plugin == track.getLevelMeterPlugin()) continue;
            any = true;
            const auto pluginId = plugin->itemID;
            PopupMenu pluginMenu;
            pluginMenu.addItem ("Open editor", trackMenuAction (id,
                [pluginId] (StudioView& studio, te::AudioTrack& target)
                {
                    for (auto* current : target.pluginList.getPlugins())
                        if (current->itemID == pluginId)
                        {
                            if (! studio.showSpatialEffect (*current) && ! studio.showNativeInstrument (*current)) current->showWindowExplicitly();
                            break;
                        }
                }));
            // Keep internal stage/room plumbing out of destructive plug-in
            // management: those processors have dedicated Stage controls.
            const auto type = plugin->getPluginType();
            const bool managed = type == "studioStagePanV1" || type == "studioStageSourceV2" || type == "studioRoomSendV1"
                || type == "studioWetRoomV1" || dynamic_cast<te::AuxReturnPlugin*> (plugin) != nullptr
                || dynamic_cast<te::AuxSendPlugin*> (plugin) != nullptr;
            if (! managed)
                pluginMenu.addItem ("Remove...", ! edit->getTransport().isPlaying(), false,
                    trackMenuAction (id, [pluginId] (StudioView& studio, te::AudioTrack& target)
                    {
                        if (studio.ariaReviewPending || studio.edit->getTransport().isPlaying()
                            || studio.edit->getTransport().isRecording()) return;
                        auto* candidate = [&]() -> te::Plugin*
                        {
                            for (auto* current : target.pluginList.getPlugins())
                                if (current->itemID == pluginId) return current;
                            return nullptr;
                        }();
                        if (candidate == nullptr || candidate == target.getVolumePlugin()
                            || candidate == target.getLevelMeterPlugin()) return;
                        const auto name = candidate->getName();
                        const auto generation = studio.projectGeneration;
                        const auto trackId = target.itemID;
                        const auto safe = Component::SafePointer<StudioView> (&studio);
                        AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon,
                            "Remove plug-in?",
                            "Remove " + name + " from " + target.getName()
                                + "? The track and MIDI/audio regions will remain. You can Undo.",
                            "Remove", "Cancel", &studio,
                            ModalCallbackFunction::create ([safe, generation, trackId, pluginId] (int result)
                            {
                                if (result != 1 || safe == nullptr
                                    || safe->projectGeneration != generation || ! safe->canEditRegions()
                                    || safe->ariaReviewPending || safe->edit->getTransport().isPlaying()) return;
                                auto* currentTrack = safe->trackById (trackId);
                                if (currentTrack == nullptr || currentTrack->isFrozen (te::Track::anyFreeze)) return;
                                for (auto* current : currentTrack->pluginList.getPlugins())
                                    if (current->itemID == pluginId
                                        && current != currentTrack->getVolumePlugin()
                                        && current != currentTrack->getLevelMeterPlugin())
                                    {
                                        auto& undo = safe->edit->getUndoManager();
                                        undo.beginNewTransaction ("Remove " + current->getName());
                                        current->deleteFromParent();
                                        safe->instrumentWorkspace.updateSelection (safe->selectedTrack(),
                                            te::getAudioTracks (*safe->edit), true);
                                        safe->message.setText ("Plug-in removed. Use Undo to restore it.",
                                                              dontSendNotification);
                                        break;
                                    }
                            }));
                    }));
            menu.addSubMenu (plugin->getName(), pluginMenu);
        }
        if (! any) menu.addItem (10, "No instruments or effects", false);
        PopupMenu effects;
        const std::pair<const char*, const char*> builtIns[] {
            { studio::fx::name(studio::fx::Kind::equalizer), studio::fx::id(studio::fx::Kind::equalizer) },
            { studio::fx::name(studio::fx::Kind::compressor), studio::fx::id(studio::fx::Kind::compressor) },
            { studio::fx::name(studio::fx::Kind::multiband), studio::fx::id(studio::fx::Kind::multiband) },
            { studio::fx::name(studio::fx::Kind::limiter), studio::fx::id(studio::fx::Kind::limiter) },
            { studio::fx::name(studio::fx::Kind::gate), studio::fx::id(studio::fx::Kind::gate) },
            { studio::fx::name(studio::fx::Kind::deesser), studio::fx::id(studio::fx::Kind::deesser) },
            { studio::fx::name(studio::fx::Kind::delay), studio::fx::id(studio::fx::Kind::delay) },
            { studio::fx::name(studio::fx::Kind::modulation), studio::fx::id(studio::fx::Kind::modulation) },
            { studio::fx::name(studio::fx::Kind::saturation), studio::fx::id(studio::fx::Kind::saturation) },
            { studio::fx::name(studio::fx::Kind::stereo), studio::fx::id(studio::fx::Kind::stereo) },
            { studio::fx::name(studio::fx::Kind::analysis), studio::fx::id(studio::fx::Kind::analysis) },
            { "Studio Spatial", studio::spatial::SourcePlugin::xmlTypeName },
            { "Studio Reverb", studio::spatial::ReverbPlugin::xmlTypeName }
        };
        for (const auto& [label, type] : builtIns)
            effects.addItem (label, String (type) != studio::spatial::SourcePlugin::xmlTypeName
                                    || !studio::spatial::isRoomReturn(track), false,
                trackMenuAction (id, [type] (StudioView& studio, te::AudioTrack& target)
            {
                if (! studio.canInsertPlugin()) return;
                if (String (type) == studio::spatial::SourcePlugin::xmlTypeName
                    && (studio::spatial::isRoomReturn (target) || target.edit.getTransport().isPlaying()))
                {
                    studio.pluginStatus ("Stop playback and select a regular audio or instrument track.");
                    return;
                }
                studio.commitPlugin (target.edit.getPluginCache().createNewPlugin (type, {}), target.itemID, false, false);
            }));
        PopupMenu units;
        for (const auto& description : engine.getPluginManager().knownPluginList.getTypes())
            if (description.pluginFormatName == "AudioUnit")
            {
                const bool instrument = description.isInstrument || description.name.containsIgnoreCase ("ARIA Player");
                units.addItem (description.manufacturerName + " | " + description.name,
                    !instrument || instrumentTrackRestriction (&track).isEmpty(), false,
                    trackMenuAction (id, [description,instrument] (StudioView& studio, te::AudioTrack& target)
                    {
                        studio.startExternalPlugin (description, target.itemID, false, instrument);
                    }));
            }
        if (units.getNumItems() == 0) units.addItem (1, "No scanned Audio Units", false);
        menu.addSubMenu ("Add Audio Unit", units, canInsertPlugin());
        menu.addSubMenu ("Add Effect", effects, canInsertPlugin());
    }

    // JUCE can have both physical output channels active while Tracktion's
    // virtual default wave output still groups only one channel. That routes
    // instrument playback to the left output, but the JUCE hardware test still
    // plays in both ears. Expand only a mono *virtual group* when the active
    // physical device and Tracktion's description support a stereo pair.
    void ensureStereoOutputGroup()
    {
        auto& devices = engine.getDeviceManager();
        auto* hardware = devices.deviceManager.getCurrentAudioDevice();
        if (hardware == nullptr || hardware->getActiveOutputChannels().countNumberOfSetBits() < 2)
            return;
        auto* output = devices.getDefaultWaveOutDevice();
        if (output == nullptr || ! output->isEnabled() || output->getChannels().getNumChannels() != 1)
            return;
        if (devices.getPossibleChannelGroupsForDevice (*output, 2).size() < 2)
            return;
        Logger::writeToLog ("Studio: repairing mono Tracktion default output group to stereo for "
                            + output->getName());
        devices.setDeviceNumChannels (*output, 2);
    }

    bool canEditOstinato() const
    {
        return !ostinatoCursor&&edit&&canEditRegions()&&!ariaReviewPending&&!edit->getTransport().isPlaying()&&!edit->getTransport().isRecording();
    }
    te::AudioTrack* ostinatoRoute(size_t index,bool release)
    {
        if(!edit||ostinatoGeneration!=projectGeneration||index>=ostinatoRoutes.size()
            ||edit->getTransport().getCurrentPlaybackContext()!=ostinatoContext)return nullptr;
        const auto& route=ostinatoRoutes[index];
        auto* track=trackById(route.track);
        if(!track)return nullptr;
        auto* plugin=studio::findInstrument(*track);
        if(!plugin||plugin->itemID!=route.plugin)return nullptr;
        if(!release)
        {
            if(track->isFrozen(te::Track::anyFreeze)||!plugin->isEnabled())return nullptr;
            if(auto* au=dynamic_cast<te::ExternalPlugin*>(plugin);au&&(au->isInitialisingAsync()||!au->getAudioPluginInstance()))return nullptr;
        }
        return track;
    }
    std::vector<studio::ArticulationMapping> ostinatoMappings(te::AudioTrack& track)
    {
        auto* plugin=studio::findInstrument(track);
        if(!plugin)return {};
        int count=0;for(auto* p:track.pluginList)if(studio::isInstrumentPlugin(*p))++count;
        if(count!=1)return {};
        const auto text=track.state.getProperty("studioArticulationMappings").toString();
        if(text.isEmpty()||text.length()>512*1024||text.containsIgnoreCase("<!DOCTYPE")||text.containsIgnoreCase("<!ENTITY"))return {};
        auto root=parseXML(text);
        if(!root||!root->hasTagName("StudioArticulations"))return {};
        for(auto* p:root->getChildWithTagNameIterator("Instrument"))
            if(p->getStringAttribute("instance")==plugin->itemID.toString())
                return studio::readArticulations(*p);
        return {};
    }
    static bool usableOstinatoMapping(const studio::ArticulationMapping& m)
    {
        if(!studio::validArticulation(m)||m.id.length()>128)return false;
        if(m.message==studio::ArticulationMessage::keyswitch)return true;
        return m.number>0&&m.number<120&&m.number!=32&&m.number!=6&&m.number!=38
            &&!(m.number>=64&&m.number<=69)&&!(m.number>=96&&m.number<=101);
    }
    void sendOstinato(const studio::ostinato::Event& e)
    {
        auto* track=ostinatoRoute(size_t(e.route),!e.on);
        if(!track){if(e.on)ostinatoDispatchFailed=true;return;}
        auto& route=ostinatoRoutes[size_t(e.route)];
        for(const auto& entry:route.mappings)
            if(entry.second.message==studio::ArticulationMessage::keyswitch&&entry.second.channel==e.channel&&entry.second.number==e.pitch)
            {
                // Live harmony can move a musical pitch onto a reserved switch.
                // Neither its note-on nor its cleanup note-off may be emitted.
                if(e.on)ostinatoDispatchFailed=true;
                return;
            }
        auto it=route.mappings.find(e.articulation);
        const auto* mapping=it==route.mappings.end()?nullptr:&it->second;
        if(e.articulation&&!mapping){ostinatoDispatchFailed=true;return;}
        auto send=[&](const MidiMessage& m){track->injectLiveMidiMessage(m,{});};
        auto& holds=route.switchHolds[size_t(e.channel-1)];
        if(e.on)
        {
            if(mapping)
            {
                if(mapping->message==studio::ArticulationMessage::keyswitch)
                {
                    if(holds++==0)send(MidiMessage::noteOn(e.channel,mapping->number,(uint8)mapping->value));
                }
                else send(MidiMessage::controllerEvent(e.channel,mapping->number,mapping->value));
            }
            send(MidiMessage::noteOn(e.channel,e.pitch,(uint8)e.velocity));
        }
        else
        {
            send(MidiMessage::noteOff(e.channel,e.pitch));
            if(mapping&&mapping->message==studio::ArticulationMessage::keyswitch&&holds>0&&--holds==0)
                send(MidiMessage::noteOff(e.channel,mapping->number));
        }
    }
    std::shared_ptr<te::PhysicalMidiInputDevice> isolatedOstinatoDevice(const String& id)
    {
        if(!edit||followSelectedMidi||id.isEmpty())return {};
        for(auto* input:edit->getAllInputDevices())
            if(input&&input->getInputDevice().getDeviceID()==id&&!input->getTargets().isEmpty())return {};
        for(const auto& device:engine.getDeviceManager().getMidiInDevices())
            if(device&&device->getDeviceID()==id&&device->isEnabled())
                if(auto physical=std::dynamic_pointer_cast<te::PhysicalMidiInputDevice>(device))return physical;
        return {};
    }
    void chooseOstinatoHardware(Component* anchor)
    {
        if(!ostinatoWindow||!canEditOstinato())return;
        PopupMenu menu;
        const Component::SafePointer<StudioView> safe(this);
        const auto generation=projectGeneration;
        menu.addItem("On-screen controls only",true,ostinatoDevice.isEmpty(),[safe,generation]{
            if(safe&&safe->projectGeneration==generation&&safe->canEditOstinato()&&safe->ostinatoWindow)
            {safe->ostinatoDevice.clear();safe->ostinatoWindow->editor().hardwareLabel("MIDI input: Off");}
        });
        PopupMenu intensityMenu,densityMenu;
        for(int cc=0;cc<120;++cc)
        {
            auto intensity=ostinatoMapping;intensity.intensityCC=cc;
            auto density=ostinatoMapping;density.densityCC=cc;
            if(intensity.valid())intensityMenu.addItem("CC "+String(cc),true,cc==ostinatoMapping.intensityCC,[safe,generation,cc]{
                if(!safe||safe->projectGeneration!=generation||!safe->canEditOstinato()||!safe->ostinatoWindow)return;
                auto m=safe->ostinatoMapping;m.intensityCC=cc;if(!m.valid())return;
                safe->ostinatoMapping=m;safe->ostinatoWindow->editor().setConductingMapping(m);
            });
            if(density.valid())densityMenu.addItem("CC "+String(cc),true,cc==ostinatoMapping.densityCC,[safe,generation,cc]{
                if(!safe||safe->projectGeneration!=generation||!safe->canEditOstinato()||!safe->ostinatoWindow)return;
                auto m=safe->ostinatoMapping;m.densityCC=cc;if(!m.valid())return;
                safe->ostinatoMapping=m;safe->ostinatoWindow->editor().setConductingMapping(m);
            });
        }
        menu.addSubMenu("Intensity controller",intensityMenu);
        menu.addSubMenu("Density controller",densityMenu);
        menu.addItem("Restore CC1 / CC11 defaults",[safe,generation]{
            if(!safe||safe->projectGeneration!=generation||!safe->canEditOstinato()||!safe->ostinatoWindow)return;
            safe->ostinatoMapping={};safe->ostinatoWindow->editor().setConductingMapping(safe->ostinatoMapping);
        });
        menu.addSectionHeader("Dedicated conducting input (no track routing)");
        if(followSelectedMidi)menu.addItem(9000,"Turn off MIDI Keyboard Follows Selected Track first",false);
        for(const auto& device:engine.getDeviceManager().getMidiInDevices())
        {
            auto physical=std::dynamic_pointer_cast<te::PhysicalMidiInputDevice>(device);
            if(!physical||!physical->isEnabled())continue;
            const auto id=physical->getDeviceID(),name=physical->getName();
            PopupMenu channels;
            for(int ch=1;ch<=16;++ch)
                channels.addItem("Channel "+String(ch),bool(isolatedOstinatoDevice(id)),id==ostinatoDevice&&ch==ostinatoChannel,[safe,generation,id,name,ch]{
                    if(!safe||safe->projectGeneration!=generation||!safe->canEditOstinato()||!safe->ostinatoWindow||!safe->isolatedOstinatoDevice(id))return;
                    safe->ostinatoDevice=id;safe->ostinatoChannel=ch;
                    safe->ostinatoWindow->editor().hardwareLabel(name+" · Ch "+String(ch));
                });
            menu.addSubMenu(name,channels,bool(isolatedOstinatoDevice(id)));
        }
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(anchor));
    }
    void stopOstinato(const String& reason)
    {
        ostinatoTimer.stopTimer();ostinatoInput.detach();
        if(!ostinatoCursor)return;
        ostinatoCursor->stop([this](const auto& e){sendOstinato(e);});
        ostinatoCursor.reset();ostinatoRoutes.clear();ostinatoRender={};ostinatoContext=nullptr;
        if(ostinatoWindow){ostinatoWindow->editor().auditionState(false,reason);refreshOstinato();}
    }
    void tickOstinato()
    {
        if(!ostinatoCursor)return;
        if(!edit||!ostinatoWindow||!ostinatoWindow->isVisible()||busy||ariaReviewPending||pendingPlugin.has_value()
            ||edit->getTransport().isPlaying()||edit->getTransport().isRecording()
            ||edit->getTransport().getPosition()!=ostinatoPosition||edit->tempoSequence.getInternalSequence().hash()!=ostinatoTempoHash)
        {stopOstinato("Audition stopped — playback context changed.");return;}
        for(size_t i=0;i<ostinatoRoutes.size();++i)
        {
            auto* track=ostinatoRoute(i,false);
            if(!track||(!ostinatoRoutes[i].mappings.empty()&&track->state.getProperty("studioArticulationMappings").toString()!=ostinatoRoutes[i].mappingSnapshot))
            {stopOstinato("Audition stopped — instrument or articulation mapping changed.");return;}
        }
        if(ostinatoInput.attached()&&!ostinatoInput.matches(isolatedOstinatoDevice(ostinatoDevice)))
        {stopOstinato("Audition stopped — conducting input was disconnected or routed.");return;}
        auto& panel=ostinatoWindow->editor();
        const auto values=ostinatoInput.consume(panel.conducting());panel.setConducting(values);
        const double elapsed=(Time::getMillisecondCounterHiRes()-ostinatoStartMs)/1000.0;
        if(ostinatoInput.attached())
            ostinatoHarmony=ostinatoHarmonyLatch.consume(ostinatoInput.chordSnapshot(),elapsed,ostinatoHarmony);
        panel.reflectHarmony(ostinatoHarmony);
        const bool keep=ostinatoCursor->advance(elapsed,values,ostinatoHarmony,[this](const auto& e){sendOstinato(e);});
        if(!keep||ostinatoDispatchFailed)
        {
            const auto skipped=ostinatoCursor->skippedNotes();
            const String reason=!ostinatoDispatchFailed&&ostinatoCursor->completed()
                ? (skipped?"Audition complete — "+String((int)skipped)+" colliding/out-of-range notes skipped.":String("Audition complete."))
                : String("Audition stopped — timing, pitch safety or destination changed.");
            stopOstinato(reason);
        }
    }
    void startOstinato(const studio::ostinato::Pattern& p,int repeats)
    {
        using namespace studio::ostinato;
        if(!ostinatoWindow)return;
        auto fail=[this](const String& reason){ostinatoWindow->editor().auditionState(false,reason);};
        if(!canEditOstinato()||pendingPlugin.has_value()||!edit->getTransport().getCurrentPlaybackContext())
        {fail("Stop transport and wait for the audio engine and instruments to be ready.");return;}
        auto input=isolatedOstinatoDevice(ostinatoDevice);
        if(ostinatoDevice.isNotEmpty()&&!input){fail("Conducting input must be enabled, unrouted, and MIDI follow disabled. Choose Off to use sliders.");return;}
        Pattern stored;const auto payload=edit->state.getProperty("studioOstinatoPattern").toString().toStdString();
        if((!payload.empty()&&!decode(payload,stored))||stored!=p){fail("Pattern changed — reopen or refresh before audition.");return;}
        std::vector<std::string> ids;
        for(auto* t:te::getAudioTracks(*edit))if(studio::findInstrument(*t)!=nullptr)ids.push_back(t->itemID.toString().toStdString());
        Render generated;std::string error;
        if(!compile(p,ids,repeats,generated,error)){fail(String::fromUTF8(error.c_str()));return;}
        if(generated.notes.empty()){fail("No active assigned notes to audition.");return;}
        std::vector<OstinatoRoute> routes;
        for(const auto& id:generated.routes)
        {
            te::AudioTrack* target=nullptr;
            for(auto* t:te::getAudioTracks(*edit))if(t->itemID.toString().toStdString()==id){target=t;break;}
            auto* instrument=target?studio::findInstrument(*target):nullptr;
            if(!target||!instrument||target->isFrozen(te::Track::anyFreeze)||!instrument->isEnabled())
            {fail("An assigned instrument is unavailable or frozen.");return;}
            if(auto* au=dynamic_cast<te::ExternalPlugin*>(instrument);au&&(au->isInitialisingAsync()||!au->getAudioPluginInstance()))
            {fail("An assigned Audio Unit is still loading.");return;}
            OstinatoRoute route;route.track=target->itemID;route.plugin=instrument->itemID;route.mappingSnapshot=target->state.getProperty("studioArticulationMappings").toString();routes.push_back(std::move(route));
        }
        // Resolve exact saved mapping IDs only on their current instrument instance.
        for(size_t i=0;i<routes.size();++i)
        {
            auto* track=trackById(routes[i].track);
            if(!track){fail("Articulation destination removed.");return;}
            const auto available=ostinatoMappings(*track);
            for(const auto& n:generated.notes)
            {
                if(n.route!=int(i)||n.articulation==0)continue;
                const auto id=String::fromUTF8(generated.articulations[size_t(n.articulation-1)].c_str());
                const auto found=std::find_if(available.begin(),available.end(),[&](const auto& m){return m.id==id;});
                if(found==available.end()||std::count_if(available.begin(),available.end(),[&](const auto& m){return m.id==id;})!=1
                    ||found->channel!=n.channel||!usableOstinatoMapping(*found))
                {fail("Missing, unsafe or channel-mismatched articulation. Edit the saved track mapping.");return;}
                routes[i].mappings[n.articulation]=*found;
            }
            for(const auto& pair:routes[i].mappings)
                if(pair.second.message==studio::ArticulationMessage::keyswitch)
                    for(const auto& n:generated.notes)
                        if(n.route==int(i)&&n.channel==pair.second.channel&&n.pitch==pair.second.number)
                        {fail("An articulation keyswitch overlaps a musical pitch. Correct the mapping or pattern.");return;}
        }
        const auto origin=edit->getTransport().getPosition();
        const auto beat=edit->tempoSequence.toBeats(origin);
        TimedRender timed;
        if(!prepareAudition(std::move(generated),[&](Tick tick){return edit->tempoSequence.toTime(beat+te::BeatDuration::fromBeats(double(tick)/ticksPerQuarter)).inSeconds();},timed))
        {fail("Audition duration or tempo mapping is invalid (maximum ten minutes).");return;}
        piano.silencePreview();dockedKeyboard.releaseNotes();if(midiKeyboardWindow)midiKeyboardWindow->panel.releaseNotes();
        ostinatoGeneration=projectGeneration;ostinatoPosition=origin;ostinatoTempoHash=edit->tempoSequence.getInternalSequence().hash();ostinatoContext=edit->getTransport().getCurrentPlaybackContext();
        ostinatoRoutes=std::move(routes);ostinatoRender=std::move(timed);
        ostinatoHarmony=p.harmony;ostinatoHarmonyLatch={};
        ostinatoCursor=std::make_unique<AuditionCursor>(ostinatoRender);
        if(input)ostinatoInput.attach(std::move(input),ostinatoChannel,ostinatoMapping);
        ostinatoDispatchFailed=false;ostinatoStartMs=Time::getMillisecondCounterHiRes();
        ostinatoWindow->editor().auditionState(true,"Audition playing — avoid other MIDI input. Stop to edit.");
        refreshOstinato();
        ostinatoTimer.tick=[this]{tickOstinato();};ostinatoTimer.startTimer(5);tickOstinato();
    }
    Result printOstinato(const studio::ostinato::Pattern& p,int repeats,studio::ostinato::ConductingValues controls,
                         te::MidiClip::Ptr& first,int& regionCount)
    {
        using namespace studio::ostinato;
        first=nullptr;regionCount=0;
        if(!canEditOstinato()||pendingPlugin.has_value())return Result::fail("Stop playback and wait for the project to be ready.");
        Pattern stored;const auto payload=edit->state.getProperty("studioOstinatoPattern").toString().toStdString();
        if((!payload.empty()&&!decode(payload,stored))||stored!=p)return Result::fail("Pattern changed — refresh before printing.");
        std::vector<std::string> ids;
        std::map<std::string,te::AudioTrack*> byId;
        for(auto* t:te::getAudioTracks(*edit))
            if(studio::findInstrument(*t)!=nullptr&&!studio::spatial::isRoomReturn(*t))
            {auto id=t->itemID.toString().toStdString();ids.push_back(id);byId.emplace(id,t);}
        Render generated;std::string error;
        if(!compile(p,ids,repeats,generated,error))return Result::fail(String::fromUTF8(error.c_str()));
        std::vector<te::AudioTrack*> targets;
        std::vector<std::vector<studio::ArticulationMapping>> available;
        for(const auto& id:generated.routes)
        {
            auto* t=byId.at(id);targets.push_back(t);available.push_back(ostinatoMappings(*t));
        }
        std::vector<PrintMapping> mappings;
        std::set<std::tuple<int,int,int>> seen;
        for(const auto& n:generated.notes)
        {
            if(n.densityThreshold>controls.density||!n.articulation)continue;
            if(!seen.emplace(n.route,n.channel,n.articulation).second)continue;
            const auto& list=available[size_t(n.route)];
            const auto id=String::fromUTF8(generated.articulations[size_t(n.articulation-1)].c_str());
            auto found=std::find_if(list.begin(),list.end(),[&](const auto& m){return m.id==id;});
            if(found==list.end()||std::count_if(list.begin(),list.end(),[&](const auto& m){return m.id==id;})!=1||
                found->channel!=n.channel||!usableOstinatoMapping(*found))
                return Result::fail("Missing, unsafe or channel-mismatched articulation. Correct the track mapping.");
            mappings.push_back({n.route,n.articulation,n.channel,found->number,found->value,found->message==studio::ArticulationMessage::keyswitch});
        }
        PrintPlan plan;
        if(!planPrint(generated,mappings,controls,plan,error))return Result::fail(String::fromUTF8(error.c_str()));
        const auto playhead=edit->getTransport().getPosition();
        const auto origin=edit->tempoSequence.toBeats(playhead);
        const auto lead=te::BeatDuration::fromBeats(double(plan.lead)/ticksPerQuarter);
        if(origin<te::BeatPosition()+lead)return Result::fail("Move the playhead at least 1/16 beat after project start for the articulation lead-in.");
        const auto startBeat=origin-lead;
        const auto start=edit->tempoSequence.toTime(startBeat);
        const auto end=edit->tempoSequence.toTime(origin+te::BeatDuration::fromBeats(double(plan.duration)/ticksPerQuarter));
        if(start<te::TimePosition()||end<=start||end>te::Edit::getMaximumEditEnd())return Result::fail("Print range exceeds the project limits.");
        // Complete preflight before touching the edit. In particular never
        // insert over existing MIDI or audio on a destination, even if muted.
        std::set<int> checked;
        std::map<int,int> initialClipCounts,addedClipCounts;
        for(const auto& part:plan.parts)
        {
            if(!checked.insert(part.route).second)continue;
            auto* track=targets[size_t(part.route)];
            initialClipCounts[part.route]=track->getClips().size();
            auto* plugin=studio::findInstrument(*track);
            if(!plugin||track->isFrozen(te::Track::anyFreeze)||!plugin->isEnabled())
                return Result::fail("A destination instrument is disabled or frozen.");
            if(auto* au=dynamic_cast<te::ExternalPlugin*>(plugin);au&&(au->isInitialisingAsync()||!au->getAudioPluginInstance()))
                return Result::fail("A destination Audio Unit is still loading.");
            for(auto* clip:track->getClips())
                if(clip->getPosition().getStart()<end&&clip->getPosition().getEnd()>start)
                    return Result::fail("Existing region on "+track->getName()+" overlaps the print range. Choose an empty range.");
        }
        auto& undo=edit->getUndoManager();
        undo.beginNewTransaction("Print ostinato MIDI");
        auto rollback=[&]{
            undo.undoCurrentTransactionOnly();undo.beginNewTransaction();
            first=nullptr;regionCount=0;
            return Result::fail("MIDI print could not be completed. All inserted regions were rolled back.");
        };
        const auto label=String::fromUTF8(p.name.c_str());
        for(const auto& part:plan.parts)
        {
            auto* track=targets[size_t(part.route)];
            auto clip=track->insertMIDIClip(label+" · Ch "+String(part.channel),{start,end},nullptr);
            if(!clip)return rollback();
            clip->setMidiChannel(te::MidiChannel(static_cast<uint8>(part.channel)));
            auto& sequence=clip->getSequence();
            const auto beatAt=[&](Tick t){return te::BeatPosition::fromBeats(double(t+plan.lead)/ticksPerQuarter);};
            for(const auto& n:part.notes)
                sequence.addNote(n.pitch,beatAt(n.start),te::BeatDuration::fromBeats(double(n.end-n.start)/ticksPerQuarter),
                                 n.velocity,0,&undo);
            for(const auto& cc:part.controllers)
                sequence.addControllerEvent(beatAt(cc.tick),cc.number,cc.value<<7,&undo);
            if(size_t(sequence.getNotes().size())!=part.notes.size()||
               size_t(sequence.getControllerEvents().size())!=part.controllers.size())return rollback();
            if(!first)first=clip;
            ++regionCount;++addedClipCounts[part.route];
        }
        for(const auto& [route,count]:addedClipCounts)
            if(targets[size_t(route)]->getClips().size()!=initialClipCounts.at(route)+count)return rollback();
        undo.beginNewTransaction();
        return Result::ok();
    }
    void refreshOstinato()
    {
        if(!ostinatoWindow||!edit)return;
        std::vector<studio::ostinato::TrackChoice> tracks;
        for(auto* t:te::getAudioTracks(*edit))
            if(studio::findInstrument(*t)!=nullptr)
                tracks.push_back({t->itemID.toString().toStdString(),t->getName().toStdString()});
        ostinatoWindow->editor().setContext(edit->state.getProperty("studioOstinatoPattern").toString().toStdString(),std::move(tracks),canEditOstinato());
    }
    void showOstinato()
    {
        using namespace studio::ostinato;
        if(!edit||busy)return;
        if(!ostinatoWindow){ostinatoWindow=std::make_unique<MatrixWindow>();ostinatoWindow->setLookAndFeel(&style);}
        auto& panel=ostinatoWindow->editor();
        const auto generation=projectGeneration;
        const Component::SafePointer<StudioView> safe(this);
        panel.write=[safe,generation](const Pattern& before,const Pattern& after){
            if(safe==nullptr||safe->projectGeneration!=generation||!safe->canEditOstinato()||!after.valid())return false;
            Pattern current;
            const auto old=safe->edit->state.getProperty("studioOstinatoPattern").toString().toStdString();
            if((!old.empty()&&!decode(old,current))||current!=before)return false;
            // A newly selected route must still exist. Preserve an existing
            // missing destination for explicit repair instead of redirecting it.
            for(const auto& row:after.rows)
            {
                if(row.trackId.empty())continue;
                const auto prior=std::find_if(before.rows.begin(),before.rows.end(),[&](const auto& r){return r.id==row.id;});
                if(prior!=before.rows.end()&&prior->trackId==row.trackId)continue;
                bool found=false;
                for(auto* t:te::getAudioTracks(*safe->edit))
                    if(t->itemID.toString().toStdString()==row.trackId&&studio::findInstrument(*t)!=nullptr)found=true;
                if(!found)return false;
            }
            auto& undo=safe->edit->getUndoManager();
            undo.beginNewTransaction("Edit ostinato pattern");
            safe->edit->state.setProperty("studioOstinatoPattern",String::fromUTF8(encode(after).c_str()),&undo);
            undo.beginNewTransaction();
            return true;
        };
        panel.openMixer=[safe,generation]{if(safe!=nullptr&&safe->projectGeneration==generation){safe->stopOstinato("Audition stopped.");safe->ostinatoWindow->setVisible(false);safe->showWorkspace(Workspace::mix);}};
        panel.openStage=[safe,generation]{if(safe!=nullptr&&safe->projectGeneration==generation){safe->stopOstinato("Audition stopped.");safe->ostinatoWindow->setVisible(false);safe->showWorkspace(Workspace::stage);}};
        panel.openEffects=[safe,generation]{if(safe!=nullptr&&safe->projectGeneration==generation){safe->stopOstinato("Audition stopped.");safe->ostinatoWindow->setVisible(false);safe->setInspectorOpen(true);}};
        panel.articulationChoices=[safe,generation](const std::string& id,int channel){
            std::vector<std::pair<std::string,std::string>> choices;
            if(!safe||safe->projectGeneration!=generation||!safe->edit)return choices;
            for(auto* track:te::getAudioTracks(*safe->edit))
                if(track->itemID.toString().toStdString()==id)
                    for(const auto& m:safe->ostinatoMappings(*track))
                        if(m.channel==channel&&usableOstinatoMapping(m))choices.emplace_back(m.id.toStdString(),m.name.toStdString());
            return choices;
        };
        panel.setConductingMapping(ostinatoMapping);
        panel.chooseHardware=[safe,generation](Component* c){if(safe&&safe->projectGeneration==generation)safe->chooseOstinatoHardware(c);};
        panel.startAudition=[safe,generation](const Pattern& p,int repeats){if(safe!=nullptr&&safe->projectGeneration==generation)safe->startOstinato(p,repeats);};
        panel.stopAudition=[safe]{if(safe!=nullptr)safe->stopOstinato("Audition stopped.");};
        panel.printMidi=[safe,generation](const Pattern& p,int repeats,ConductingValues controls)->String{
            if(!safe||safe->projectGeneration!=generation)return "Project changed — reopen the engine.";
            te::MidiClip::Ptr first;int count=0;
            const auto result=safe->printOstinato(p,repeats,controls,first,count);
            if(result.failed())return result.getErrorMessage();
            if(first)safe->selection.selectOnly(first.get());
            safe->repaint();
            const auto status="Printed "+String(count)+" MIDI region(s). Close the engine to edit; Undo removes the whole print.";
            safe->message.setText(status,dontSendNotification);
            return status;
        };
        ostinatoWindow->onClose=panel.stopAudition;
        refreshOstinato();ostinatoWindow->setVisible(true);ostinatoWindow->toFront(true);
    }

    static te::ExternalPlugin* universalHosted(te::AudioTrack* track)
    {
        if(track==nullptr)return nullptr;
        te::Plugin* found=nullptr;
        for(auto* plugin:track->pluginList)
            if(studio::isInstrumentPlugin(*plugin)){if(found!=nullptr)return nullptr;found=plugin;}
        return dynamic_cast<te::ExternalPlugin*>(found);
    }
    std::optional<studio::designer::Profile> performanceProfileFor(te::MidiClip& clip)
    {
        auto* track=clip.getAudioTrack();auto* hosted=universalHosted(track);
        if(!track||!hosted)return {};
        auto attachment=studio::designer::Attachment::parse(track->state.getProperty("studioUniversalInstrument").toString());
        if(!attachment||!attachment->matches(hosted->itemID.toString(),hosted->desc.createIdentifierString(),hosted->desc.version))return {};
        return attachment->profile;
    }
    te::MidiClip* performanceClip(te::EditItemID trackId,te::EditItemID clipId)
    {
        if(auto* track=trackById(trackId))
            for(auto* c:track->getClips())if(c->itemID==clipId)return dynamic_cast<te::MidiClip*>(c);
        return nullptr;
    }
    bool canArmPerformanceWrite()
    {
        if(!edit||!canEditRegions()||edit->getTransport().isPlaying()||edit->getTransport().isRecording()||edit->getTransport().looping||chaseStarting)return false;
        auto selected=selection.getItemsOfType<te::MidiClip>();
        if(selected.size()!=1)return false;
        auto* c=selected.getFirst();
        return c->getAudioTrack()==workflowTrack()&&studio::designer::supportedPerformanceClip(*c)&&performanceProfileFor(*c).has_value();
    }
    void togglePerformanceWrite()
    {
        if(performanceWrite)
        {
            if(edit&&edit->getTransport().isPlaying()){message.setText("Stop playback to commit Performance Write.",dontSendNotification);return;}
            if(performanceWrite->points.empty()){discardPerformanceWrite();return;}
            finishPerformanceWrite();return;
        }
        if(!canArmPerformanceWrite()){message.setText("Select one linear profiled MIDI clip and disable cycle before arming.",dontSendNotification);return;}
        auto* c=selection.getItemsOfType<te::MidiClip>().getFirst();
        performanceWrite=PerformanceWrite{c->getAudioTrack()->itemID,c->itemID,c->getAudioTrack()->state.getProperty("studioUniversalInstrument").toString(),{},false};
        message.setText("Performance Write armed — play and use the instrument controls, then Stop.",dontSendNotification);
    }
    void discardPerformanceWrite()
    {
        performanceWrite.reset();message.setText("Pending Performance Write discarded.",dontSendNotification);
    }
    void capturePerformancePoint(const studio::designer::Element& e,int value)
    {
        if(!performanceWrite||!edit||!edit->getTransport().isPlaying()||edit->getTransport().isRecording()||edit->getTransport().looping)return;
        auto& take=*performanceWrite;
        if(take.track!=universalTrack||take.snapshot!=universalSnapshot)return;
        auto* c=performanceClip(take.track,take.clip);if(!c||!studio::designer::supportedPerformanceClip(*c))return;
        auto position=edit->getTransport().getPosition();
        if(position<c->getPosition().getStart()||position>=c->getPosition().getEnd())return;
        const auto beat=c->getContentBeatAtTime(position).inBeats();
        if(!studio::designer::fits(*c,beat))return;
        if(take.points.size()>=16384)return;
        // Coalesce repeated moves on the same control within 1/96 beat.
        if(!take.points.empty())
        {
            auto& last=take.points.back();
            if(last.element==e.id&&std::abs(last.beat-beat)<1.0/96.0&&e.binding.type!="note"){last={e.id,beat,value};return;}
        }
        take.points.push_back({e.id,beat,value});take.played=true;
    }
    void updatePerformanceWrite(bool playing,bool recording)
    {
        if(!performanceWrite||!edit)return;
        if(playing&&!recording)performanceWrite->played=true;
        if(!playing&&!recording&&!chaseStarting&&performanceWrite->played&&canEditRegions())finishPerformanceWrite();
    }
    void finishPerformanceWrite()
    {
        using namespace studio::designer;
        if(!performanceWrite||!edit||edit->getTransport().isPlaying()||edit->getTransport().isRecording()||!canEditRegions())return;
        auto take=std::move(*performanceWrite);performanceWrite.reset();
        auto* c=performanceClip(take.track,take.clip);auto* t=trackById(take.track);
        if(!c||!t||t->state.getProperty("studioUniversalInstrument").toString()!=take.snapshot||!supportedPerformanceClip(*c))
        {message.setText("Performance Write target changed — pending events were not inserted.",dontSendNotification);return;}
        auto p=performanceProfileFor(*c);if(!p)return;
        auto* undo=c->getUndoManager();if(undo)undo->beginNewTransaction("Record instrument performance");
        int written=0,rejected=0;
        for(const auto& point:take.points)
        {
            auto e=std::find_if(p->elements.begin(),p->elements.end(),[&](const auto& item){return item.id==point.element;});
            if(e!=p->elements.end()&&writePerformance(*c,*p,*e,point.beat,point.value,undo).wasOk())++written;else ++rejected;
        }
        if(undo)undo->beginNewTransaction();
        piano.refresh();message.setText("Performance Write: "+String(written)+" events saved, "+String(rejected)+" skipped.",dontSendNotification);
    }
    void cancelPerformanceChase()
    {
        ++chaseGeneration;chaseStarting=false;
        for(auto& release:chaseReleases)release();
        chaseReleases.clear();
        if(edit)for(auto* track:te::getAudioTracks(*edit))
            if(auto* native=dynamic_cast<studio::sampler::Plugin*>(studio::findInstrument(*track)))
                native->clearNoteArticulationChase();
    }
    void chaseNoteArticulations()
    {
        if(!edit)return;
        const auto position=edit->getTransport().getPosition();
        for(auto* track:te::getAudioTracks(*edit)){
            auto* native=dynamic_cast<studio::sampler::Plugin*>(studio::findInstrument(*track));
            if(!native)continue;
            native->clearNoteArticulationChase();
            if(!native->isEnabled()||track->isFrozen(te::Track::anyFreeze))continue;
            struct Prior{te::TimePosition time;int note;};
            std::array<std::optional<Prior>,16> prior;
            for(auto* item:track->getClips())
                if(auto* clip=dynamic_cast<te::MidiClip*>(item);clip&&studio::designer::supportedPerformanceClip(*clip)
                    &&clip->getPosition().getStart()<=position){
                    const int channel=clip->getMidiChannel().getChannelNumber();
                    if(channel<1||channel>16)continue;
                    const auto maps=studio::noteart::mappings(*clip);
                    for(auto* note:clip->getSequence().getNotes()){
                        const int key=native->authoredSwitchForInput(channel,note->getNoteNumber());
                        if(key<0)continue;
                        if(studio::noteart::generated(note->state)){
                            const auto* a=studio::noteart::resolve(note->state,maps);
                            if(!a||a->number!=key)continue;
                        }
                        const auto time=clip->getTimeOfContentBeat(note->getStartBeat());
                        if(time<clip->getPosition().getStart()||time>=clip->getPosition().getEnd()||time>=position)continue;
                        auto& entry=prior[static_cast<std::size_t>(channel-1)];
                        if(!entry||entry->time<=time)entry=Prior{time,key};
                    }
                }
            for(int ch=0;ch<16;++ch)if(prior[static_cast<std::size_t>(ch)])
                native->queueNoteArticulationChase(ch+1,prior[static_cast<std::size_t>(ch)]->note);
        }
    }

    void startWithPerformanceChase()
    {
        using namespace studio::designer;
        if(!edit||busy||chaseStarting||edit->getTransport().isPlaying()||edit->getTransport().isRecording())return;
        const auto pos=edit->getTransport().getPosition();
        const auto generation=projectGeneration;
        const Component::SafePointer<StudioView> safe(this);
        releaseUniversalNote();
        if(!ariaReviewPending&&!pendingPlugin.has_value()&&edit->getCurrentPlaybackContext()!=nullptr)
            for(auto* track:te::getAudioTracks(*edit))
            {
                auto* hosted=universalHosted(track);
                if(!hosted||!hosted->isEnabled()||!hosted->getAudioPluginInstance()||track->isFrozen(te::Track::anyFreeze))continue;
                auto a=Attachment::parse(track->state.getProperty("studioUniversalInstrument").toString());
                if(!a||!a->matches(hosted->itemID.toString(),hosted->desc.createIdentifierString(),hosted->desc.version))continue;
                const auto& p=a->profile;
                struct Prior{te::TimePosition time;NamedPoint point;};
                std::map<String,Prior> prior;
                for(auto* base:track->getClips())
                    if(auto* c=dynamic_cast<te::MidiClip*>(base);c&&supportedPerformanceClip(*c))
                        for(const auto& point:namedPoints(*c))
                        {
                            if(!fits(*c,point.beat))continue;
                            const auto time=c->getTimeOfContentBeat(te::BeatPosition::fromBeats(point.beat));
                            if(time>pos)continue;
                            const auto ch=c->getMidiChannel().getChannelNumber();
                            auto* e=matchingElement(p,point,ch);if(!e)continue;
                            const auto key=String(ch)+":"+(e->kind=="articulation"?"art":point.type+":"+String(point.number));
                            auto it=prior.find(key);
                            if(it==prior.end()||it->second.time<=time)prior.insert_or_assign(key,Prior{time,point});
                        }
                for(const auto& [key,previous]:prior)
                {
                    if(previous.time>=pos)continue; // native sequence owns exact start events
                    const auto& point=previous.point;
                    const Element* element=nullptr;
                    for(const auto& e:p.elements)if(e.id==point.state["studioPerformanceElement"].toString()){element=&e;break;}
                    if(!element)continue;
                    auto b=element->binding;b.value=point.value;
                    auto midi=auditionMessage(b,p.channel);if(!midi)continue;
                    track->injectLiveMidiMessage(*midi,{});
                    if(b.type=="note")
                    {
                        const auto tid=track->itemID,pid=hosted->itemID;
                        auto off=releaseMessage(b,p.channel);
                        if(off)chaseReleases.push_back([safe,tid,pid,generation,off=*off]{
                            if(safe!=nullptr&&safe->designerTarget(tid,pid,generation,true)!=nullptr)
                                if(auto* original=safe->trackById(tid))original->injectLiveMidiMessage(off,{});
                        });
                    }
                }
            }
        if(chaseReleases.empty()){chaseNoteArticulations();EngineHelpers::togglePlay(*edit);return;}
        chaseStarting=true;const auto revision=++chaseGeneration;
        Timer::callAfterDelay(100,[safe,generation,revision,pos]{
            if(safe==nullptr||safe->chaseGeneration!=revision)return;
            safe->cancelPerformanceChase();
            if(safe->edit&&safe->projectGeneration==generation&&!safe->busy
                &&!safe->edit->getTransport().isPlaying()&&!safe->edit->getTransport().isRecording()
                &&safe->edit->getTransport().getPosition()==pos)
            {
                safe->chaseNoteArticulations();
                EngineHelpers::togglePlay(*safe->edit);
            }
        });
    }

    void releaseUniversalNote()
    {
        ++universalPulse;
        if(universalRelease){auto release=std::move(universalRelease);universalRelease={};release();}
    }
    bool universalContextValid(bool allowPlaying=true)
    {
        auto* t=workflowTrack();
        auto* hosted=universalHosted(t);
        return edit!=nullptr&&t!=nullptr&&t->itemID==universalTrack&&hosted!=nullptr&&hosted->itemID==universalPlugin
            &&t->state.getProperty("studioUniversalInstrument").toString()==universalSnapshot
            &&!busy&&!ariaReviewPending&&!pendingPlugin.has_value()&&!t->isFrozen(te::Track::anyFreeze)
            &&hosted->isEnabled()&&hosted->getAudioPluginInstance()!=nullptr
            &&!edit->getTransport().isRecording()&&(allowPlaying||!edit->getTransport().isPlaying())
            &&edit->getCurrentPlaybackContext()!=nullptr;
    }
    void refreshUniversalInstrument()
    {
        auto* track=workflowTrack();auto* hosted=universalHosted(track);
        const auto tid=track!=nullptr?track->itemID:te::EditItemID{};
        const auto pid=hosted!=nullptr?hosted->itemID:te::EditItemID{};
        const auto serialized=track!=nullptr?track->state.getProperty("studioUniversalInstrument").toString():String();
        if(track!=nullptr&&serialized.isEmpty())universalStates.erase(tid.toString());
        auto* state=track!=nullptr&&!serialized.isEmpty()?&universalStates[tid.toString()]:nullptr;
        if(state&&state->serialized!=serialized){state->serialized=serialized;state->attachment=studio::designer::Attachment::parse(serialized);state->values={};}
        const bool available=state&&state->attachment&&hosted&&state->attachment->matches(pid.toString(),hosted->desc.createIdentifierString(),hosted->desc.version);
        const bool changed=tid!=universalTrack||pid!=universalPlugin||serialized!=universalSnapshot||available!=universalAvailable;
        if(changed){releaseUniversalNote();universalTrack=tid;universalPlugin=pid;universalSnapshot=serialized;universalAvailable=available;}
        const auto key=available?tid.toString()+":"+pid.toString():String();
        const auto profile=available?std::optional<studio::designer::Profile>(state->attachment->profile):std::nullopt;
        universalStrip.setProfile(key,profile,performanceMode.getSelectedId()==2);
        if(universalWindow)universalWindow->panel().setProfile(key,profile);
        const bool enabled=available&&universalContextValid();
        const bool mixerEnabled=available&&track&&!track->isFrozen(te::Track::anyFreeze)&&!busy&&!ariaReviewPending&&edit&&!edit->getTransport().isRecording();
        auto* vp=track!=nullptr?track->getVolumePlugin():nullptr;
        const studio::designer::LiveValues empty;
        const auto& values=available?state->values:empty;
        const auto seat=track?track->state.getChildWithName(studio::spatial::seatType):ValueTree{};
        const bool roomEnabled=mixerEnabled&&seat.isValid()&&studio::spatial::hasRoomSend(*track);
        const auto trim=seat.isValid()?studio::spatial::readSeat(seat).sendTrim:-60.0f;
        universalStrip.refresh(values,enabled,mixerEnabled&&vp,vp?vp->getVolumeDb():0.0,vp?vp->getPan():0.0,roomEnabled,trim);
        if(universalWindow)universalWindow->panel().refresh(values,enabled,mixerEnabled&&vp,vp?vp->getVolumeDb():0.0,vp?vp->getPan():0.0,roomEnabled,trim);
        if(changed){piano.refreshPerformanceLane();resized();}
    }
    void configureUniversalSurface(studio::designer::UniversalSurface& surface)
    {
        surface.openFull=[this]{showUniversalInstrument();};
        surface.openDesigner=[this]{showInstrumentDesigner();};
        surface.openMixer=[this]{showWorkspace(Workspace::mix);};
        surface.openRooms=[this]{showWorkspace(Workspace::rooms);};
        surface.openOriginal=[this]{if(auto* t=workflowTrack())if(auto* p=universalHosted(t))p->showWindowExplicitly();};
        surface.mixerChange=[this](bool volume,double value){
            auto* t=workflowTrack();if(!universalAvailable||!t||t->itemID!=universalTrack||!edit||busy||ariaReviewPending
                ||t->isFrozen(te::Track::anyFreeze)||edit->getTransport().isRecording()||t->state.getProperty("studioUniversalInstrument").toString()!=universalSnapshot
                ||universalHosted(t)==nullptr||universalHosted(t)->itemID!=universalPlugin)return;
            if(auto* p=t->getVolumePlugin()){if(volume)p->setVolumeDb((float)value);else p->setPan((float)value);}
        };
        surface.roomChange=[this](double value){
            auto* t=workflowTrack();if(!universalAvailable||!t||t->itemID!=universalTrack||!edit||busy||ariaReviewPending
                ||t->isFrozen(te::Track::anyFreeze)||edit->getTransport().isRecording()||t->state.getProperty("studioUniversalInstrument").toString()!=universalSnapshot
                ||universalHosted(t)==nullptr||universalHosted(t)->itemID!=universalPlugin||!studio::spatial::hasRoomSend(*t))return;
            auto tree=t->state.getChildWithName(studio::spatial::seatType);if(!tree.isValid())return;
            auto seat=studio::spatial::readSeat(tree);seat.sendTrim=juce::jlimit(-60.0f,0.0f,(float)value);
            tree.setProperty("trim",seat.sendTrim,&edit->getUndoManager());
            studio::spatial::updateRoomSend(*t,seat.position,seat.sendTrim);
        };
        surface.perform=[this](const String& id,int value){performUniversal(id,value);};
    }
    void performUniversal(const String& id,int value)
    {
        if(!universalAvailable||!universalContextValid())return;
        auto found=universalStates.find(universalTrack.toString());if(found==universalStates.end()||!found->second.attachment)return;
        auto& state=found->second;const auto& p=state.attachment->profile;
        auto item=std::find_if(p.elements.begin(),p.elements.end(),[&](const auto& e){return e.id==id;});
        if(item==p.elements.end())return;
        auto b=item->binding;b.value=value;
        auto midi=studio::designer::auditionMessage(b,p.channel);if(!midi)return;
        auto* target=trackById(universalTrack);if(!target)return;
        if(b.type=="note")
        {
            releaseUniversalNote();
            const auto trackId=universalTrack,pluginId=universalPlugin;
            const auto generation=projectGeneration;
            const Component::SafePointer<StudioView> safe(this);
            const auto off=studio::designer::releaseMessage(b,p.channel);
            if(off)universalRelease=[safe,trackId,pluginId,generation,off=*off]{
                if(safe!=nullptr&&safe->designerTarget(trackId,pluginId,generation,true)!=nullptr)
                    if(auto* original=safe->trackById(trackId))original->injectLiveMidiMessage(off,{});
            };
            const auto pulse=universalPulse;
            Timer::callAfterDelay(120,[safe,pulse]{if(safe!=nullptr&&safe->universalPulse==pulse)safe->releaseUniversalNote();});
        }
        target->injectLiveMidiMessage(*midi,{});
        capturePerformancePoint(*item,value);
        state.values.applied(*item,p.channel,value);
        refreshUniversalInstrument();
    }
    void showUniversalInstrument()
    {
        refreshUniversalInstrument();
        if(!universalAvailable)return;
        if(!universalWindow){universalWindow=std::make_unique<studio::designer::UniversalWindow>();configureUniversalSurface(universalWindow->panel());}
        refreshUniversalInstrument();universalWindow->setVisible(true);universalWindow->toFront(true);
    }
    static juce::Array<te::MidiClip*> translationClips(te::AudioTrack& track)
    {
        juce::Array<te::MidiClip*> clips;
        for(auto* c:track.getClips())if(auto* midi=dynamic_cast<te::MidiClip*>(c))clips.add(midi);
        return clips;
    }
    static bool hasNamedPerformance(te::AudioTrack& track)
    {
        for(auto* clip:translationClips(track))
        {
            if(!clip->hasValidSequence())continue;
            for(auto* n:clip->getSequence().getNotes())if(studio::designer::isNamedEvent(n->state))return true;
            for(auto* c:clip->getSequence().getControllerEvents())if(studio::designer::isNamedEvent(c->state))return true;
        }
        return false;
    }
    bool canTranslateInstrument()
    {
        auto* t=workflowTrack();
        return t&&edit&&canEditRegions()&&!ariaReviewPending&&!pendingPlugin.has_value()&&!performanceWrite&&!chaseStarting
            &&!edit->getTransport().isPlaying()&&!edit->getTransport().isRecording()&&!t->isFrozen(te::Track::anyFreeze)
            &&universalHosted(t)!=nullptr&&t->state.hasProperty("studioUniversalInstrument");
    }
    void chooseInstrumentTranslation()
    {
        using namespace studio::designer;
        if(!canTranslateInstrument())return;
        auto* t=workflowTrack();auto* hosted=universalHosted(t);
        const auto sourceXml=t->state.getProperty("studioUniversalInstrument").toString();
        const auto source=Attachment::parse(sourceXml);
        if(!source){message.setText("The source profile snapshot is missing or invalid.",dontSendNotification);return;}
        auto profiles=ProfileStore(ProfileStore::localDirectory()).list();
        PopupMenu menu;int count=0;
        for(const auto& p:profiles)
        {
            ++count;
            const bool compatible=p.instrument==source->profile.instrument&&p.pluginId==hosted->desc.createIdentifierString()
                &&p.pluginVersion==hosted->desc.version&&p.patch.trim().isNotEmpty();
            menu.addItem(count,p.name+" — "+p.library+" / "+p.patch,compatible);
        }
        if(profiles.empty()){message.setText("Create and save a destination profile first.",dontSendNotification);return;}
        const auto trackId=t->itemID,pluginId=hosted->itemID;
        const auto generation=projectGeneration;
        const Component::SafePointer<StudioView> safe(this);
        menu.showMenuAsync(PopupMenu::Options(),[safe,profiles,trackId,pluginId,generation,sourceXml](int chosen){
            if(safe==nullptr||chosen<=0||chosen>(int)profiles.size()||!safe->canTranslateInstrument()
                ||!safe->designerTarget(trackId,pluginId,generation))return;
            auto* target=safe->trackById(trackId);
            if(!target||target->state.getProperty("studioUniversalInstrument").toString()!=sourceXml)return;
            const auto source=Attachment::parse(sourceXml);if(!source)return;
            const auto p=profiles[(size_t)chosen-1];
            auto plan=planTranslation(translationClips(*target),source->profile,p);
            const auto expected=plan.fingerprint;
            const auto expectedReport=plan.report();
            String report="SOURCE: "+source->profile.name+" / "+source->profile.library+" / "+source->profile.patch+
                "\nDESTINATION: "+p.name+" / "+p.library+" / "+p.patch+
                "\nMIDI channel "+String(p.channel)+", slot "+String(p.slot)+"\n\n"+
                "Review every mapping. Matching semantic IDs do not prove that muted, solo or other patch variants sound equivalent. "
                "Confirm the destination patch is already loaded and auditioned. The original plug-in is not restored by Undo. "
                "Ordinary notes and untagged controllers are not translated. Their meaning may differ in the new library. "
                "Save a separate project copy before changing instruments.\n\n"+expectedReport;
            DialogWindow::LaunchOptions options;
            options.dialogTitle="Studio — Review instrument translation";
            options.dialogBackgroundColour=studio::colours::canvas;
            options.useNativeTitleBar=true;options.escapeKeyTriggersCloseButton=true;options.resizable=true;
            options.content.setOwned(new TranslationReview(report,plan.ready(),
                [safe,trackId,pluginId,generation,sourceXml,p,expected,expectedReport]{
                    if(safe==nullptr||!safe->canTranslateInstrument())return;
                    auto* hosted=safe->designerTarget(trackId,pluginId,generation);
                    auto* target=safe->trackById(trackId);
                    if(!hosted||!target||target->state.getProperty("studioUniversalInstrument").toString()!=sourceXml
                        ||p.pluginId!=hosted->desc.createIdentifierString()||p.pluginVersion!=hosted->desc.version)return;
                    const auto source=Attachment::parse(sourceXml);if(!source)return;
                    auto current=planTranslation(translationClips(*target),source->profile,p);
                    if(!current.ready()||current.fingerprint!=expected||current.report()!=expectedReport)
                    {safe->message.setText("Translation preview changed. Review again; no edits were made.",dontSendNotification);return;}
                    const auto xml=Attachment{p,pluginId.toString()}.serialise();if(xml.isEmpty())return;
                    safe->releaseUniversalNote();
                    auto& undo=safe->edit->getUndoManager();
                    if(auto result=applyTranslation(current,p,undo);result.failed())
                    {safe->message.setText(result.getErrorMessage(),dontSendNotification);return;}
                    target->state.setProperty("studioUniversalInstrument",xml,&undo);
                    undo.beginNewTransaction();
                    safe->universalStates.erase(trackId.toString());
                    safe->refreshUniversalInstrument();safe->piano.refresh();
                    safe->message.setText("Translated "+String((int)current.events.size())+" named events. Undo restores the original MIDI and profile, not the plug-in.",dontSendNotification);
                }));
            options.content->setSize(jmax(420,jmin(780,safe->getWidth()-40)),jmax(300,jmin(540,safe->getHeight()-70)));
            options.launchAsync();
        });
    }
    void detachUniversalProfile()
    {
        auto* t=workflowTrack();if(!t||!canEditRegions()||t->isFrozen(te::Track::anyFreeze)||performanceWrite||chaseStarting)return;
        if(hasNamedPerformance(*t)){message.setText("This track has named MIDI events. Keep the source profile or use Translate Instrument Performance.",dontSendNotification);return;}
        releaseUniversalNote();edit->getUndoManager().beginNewTransaction("Detach instrument profile");
        t->state.removeProperty("studioUniversalInstrument",&edit->getUndoManager());
        refreshUniversalInstrument();
    }
    void profileNotice(const String& detail)
    {
        message.setText(detail,dontSendNotification);
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"Saved instruments",detail);
    }
    te::ExternalPlugin* profileAttachmentTarget(te::EditItemID trackId,te::EditItemID pluginId,uint64 generation)
    {
        // Attaching metadata is not a live MIDI action: no playback context is
        // needed, but the original stopped track and loaded AU must still match.
        if(!edit||generation!=projectGeneration||!canEditRegions()||ariaReviewPending||pendingPlugin.has_value()
            ||performanceWrite||chaseStarting||edit->getTransport().isPlaying()||edit->getTransport().isRecording())return nullptr;
        auto* track=workflowTrack();
        if(!track||track->itemID!=trackId||track->isFrozen(te::Track::anyFreeze))return nullptr;
        auto* hosted=universalHosted(track);
        return hosted&&hosted->itemID==pluginId&&hosted->isEnabled()&&hosted->getAudioPluginInstance()!=nullptr?hosted:nullptr;
    }
    void chooseUniversalProfile()
    {
        auto* t=workflowTrack();auto* hosted=universalHosted(t);
        if(!t||!hosted||!profileAttachmentTarget(t->itemID,hosted->itemID,projectGeneration))
        {profileNotice("Select a stopped track with one loaded, enabled Audio Unit instrument first.");return;}
        const auto profiles=studio::designer::ProfileStore(studio::designer::ProfileStore::localDirectory()).list();
        if(profiles.empty()){profileNotice("No saved instrument profiles were found. Save a profile in Instrument Designer first.");return;}
        PopupMenu menu;int index=0,eligible=0;
        menu.addSectionHeader("Choose a saved instrument");
        for(const auto& p:profiles)
        {
            ++index;
            const bool matches=studio::designer::profileForHostedInstrument(p,hosted->desc.createIdentifierString(),hosted->desc.version).has_value();
            eligible+=matches?1:0;
            const String suffix=matches?(p.pluginId.isEmpty()?" (link to current instrument)":""):" (different plug-in or missing patch)";
            menu.addItem(index,p.name+" - "+p.patch+suffix,matches);
        }
        if(eligible==0){profileNotice("Saved profiles exist, but none match this plug-in and version or have a patch name. Open Instrument Designer to review the saved profile.");return;}
        const auto trackId=t->itemID,pluginId=hosted->itemID;const auto generation=projectGeneration;
        const Component::SafePointer<StudioView> safe(this);
        menu.showMenuAsync(PopupMenu::Options(),[safe,profiles,trackId,pluginId,generation](int result){
            if(safe==nullptr||result<=0||result>(int)profiles.size())return;
            const auto& original=profiles[(size_t)result-1];
            auto* hosted=safe->profileAttachmentTarget(trackId,pluginId,generation);
            if(!hosted){safe->profileNotice("The selected instrument changed or is not ready. Stop playback and try again.");return;}
            auto bound=studio::designer::profileForHostedInstrument(original,hosted->desc.createIdentifierString(),hosted->desc.version);
            if(!bound){safe->profileNotice("This profile no longer matches the selected instrument.");return;}
            const auto p=*bound;
            String warning;
            const String linkNotice=original.pluginId.isEmpty()?"\n\nThis standalone profile will be linked to the current plug-in in this project only. Its saved template will remain unchanged. Verify all assigned keyswitches and controllers.":String();
            if(p.catalogPatchId.isNotEmpty())
            {
                const auto& patches=safe->ariaCatalog.patches();const auto found=patches.find(p.catalogPatchId);
                if(found==patches.end()||!found->second.sourceCurrent()||p.catalogStamp!=studio::designer::patchStamp(found->second))
                    warning="\n\nThe linked local definition is missing or changed. Existing user mappings have not been modified; verify them before use.";
                else if(std::any_of(found->second.switchHints.begin(),found->second.switchHints.end(),[](const auto& h){return !h.current();}))
                    warning="\n\nAn included definition has changed. Re-scan and verify your mappings before use.";
            }
            AlertWindow::showOkCancelBox(MessageBoxIconType::QuestionIcon,"Use instrument profile",
                "Confirm the loaded instrument contains "+p.patch+" on MIDI channel "+String(p.channel)+", slot "+String(p.slot)+". Studio will save a project-local copy of the profile. No patch is loaded or changed."+linkNotice+warning,
                "Use profile","Cancel",safe.getComponent(),ModalCallbackFunction::create([safe,p,trackId,pluginId,generation](int ok){
                    if(!ok||safe==nullptr)return;
                    auto* hosted=safe->profileAttachmentTarget(trackId,pluginId,generation);
                    if(!hosted||p.pluginId!=hosted->desc.createIdentifierString()||p.pluginVersion!=hosted->desc.version)
                    {safe->profileNotice("The selected instrument changed or is no longer ready. Try again.");return;}
                    auto* target=safe->trackById(trackId);if(!target)return;
                    const auto xml=studio::designer::Attachment{p,pluginId.toString()}.serialise();if(xml.isEmpty())return;
                    if(safe->performanceWrite||safe->chaseStarting)return;
                    if(hasNamedPerformance(*target))
                    {
                        auto old=studio::designer::Attachment::parse(target->state.getProperty("studioUniversalInstrument").toString());
                        if(!old||old->profile!=p)
                        {safe->message.setText("Named MIDI events exist. Use Translate Instrument Performance to change profiles.",dontSendNotification);return;}
                    }
                    safe->releaseUniversalNote();safe->edit->getUndoManager().beginNewTransaction("Use instrument profile");
                    target->state.setProperty("studioUniversalInstrument",xml,&safe->edit->getUndoManager());
                    safe->refreshUniversalInstrument();
                    safe->message.setText("Instrument profile attached: "+p.name,dontSendNotification);
                    safe->showUniversalInstrument();
                }));
        });
    }

    // Resolve the original single hosted instrument, not whichever track
    // happens to be selected when a modal callback returns.
    te::ExternalPlugin* designerTarget(te::EditItemID trackId,te::EditItemID pluginId,uint64 generation,bool forRelease=false)
    {
        if(edit==nullptr||generation!=projectGeneration)return nullptr;
        auto* track=trackById(trackId);
        if(track==nullptr)return nullptr;
        te::Plugin* found=nullptr;
        for(auto* plugin:track->pluginList)
            if(studio::isInstrumentPlugin(*plugin))
            {
                if(found!=nullptr)return nullptr;
                found=plugin;
            }
        auto* hosted=dynamic_cast<te::ExternalPlugin*>(found);
        if(hosted==nullptr||hosted->itemID!=pluginId||hosted->getAudioPluginInstance()==nullptr)return nullptr;
        if(!forRelease && (busy||ariaReviewPending||pendingPlugin.has_value()||workflowTrack()!=track
            ||track->isFrozen(te::Track::anyFreeze)||!hosted->isEnabled()
            ||edit->getTransport().isPlaying()||edit->getTransport().isRecording()
            ||edit->getCurrentPlaybackContext()==nullptr))return nullptr;
        return hosted;
    }

    void showInstrumentDesigner()
    {
        studio::designer::SourceContext context;
        te::EditItemID trackId,pluginId;
        if (auto* track = workflowTrack())
        {
            trackId=track->itemID;context.track=track->getName();
            if(auto* external=dynamic_cast<te::ExternalPlugin*>(studio::findInstrument(*track)))
            {
                pluginId=external->itemID;
                context.pluginId=external->desc.createIdentifierString();
                context.pluginVersion=external->desc.version;
            }
        }
        if(designerWindow==nullptr)designerWindow=std::make_unique<studio::designer::DesignerWindow>(context);
        auto& panel=designerWindow->designer();
        panel.cancelLive();
        panel.setInstalledCatalog(ariaCatalog);
        panel.openLibraryScanner=[this]{if(designerWindow)showAriaCatalogMenu(designerWindow->designer());};
        const Component::SafePointer<StudioView> safe(this);
        const auto generation=projectGeneration;
        panel.beginLearn=[safe,trackId,pluginId,generation]{
            if(safe==nullptr||safe->designerTarget(trackId,pluginId,generation)==nullptr)return false;
            return safe->designerLearnInput.attach(*safe->edit,trackId,safe->engine.getDeviceManager());
        };
        panel.pollLearn=[safe,trackId,pluginId,generation]() -> std::optional<studio::designer::Binding>{
            if(safe==nullptr)return {};
            if(safe->designerTarget(trackId,pluginId,generation)==nullptr){safe->designerLearnInput.detach();return {};}
            return safe->designerLearnInput.poll();
        };
        panel.endLearn=[safe]{if(safe!=nullptr)safe->designerLearnInput.detach();};
        panel.sendAudition=[safe,trackId,pluginId,generation](const studio::designer::Profile& p,const studio::designer::Binding& b,std::function<void()>& release){
            if(safe==nullptr)return Result::fail("Studio is closing.");
            auto* hosted=safe->designerTarget(trackId,pluginId,generation);
            if(hosted==nullptr)return Result::fail("Reopen Instrument Designer on the selected stopped instrument track.");
            if(p.pluginId.isEmpty()||p.pluginId!=hosted->desc.createIdentifierString()||p.pluginVersion!=hosted->desc.version||p.patch.trim().isEmpty())
                return Result::fail("Profile plug-in identity/version or patch name is missing or different. Create a profile from this instrument.");
            auto midi=studio::designer::auditionMessage(b,p.channel);
            if(!midi)return Result::fail("Unsupported or invalid MIDI assignment.");
            auto* track=safe->trackById(trackId);
            if(track==nullptr)return Result::fail("The original track was removed.");
            if(auto off=studio::designer::releaseMessage(b,p.channel))
                release=[safe,trackId,pluginId,generation,off=*off]{
                    if(safe!=nullptr&&safe->designerTarget(trackId,pluginId,generation,true)!=nullptr)
                        if(auto* original=safe->trackById(trackId))original->injectLiveMidiMessage(off,{});
                };
            track->injectLiveMidiMessage(*midi,{});
            return Result::ok();
        };
        designerWindow->open(std::move(context));
    }

    void showStudioSettings()
    {
        DialogWindow::LaunchOptions options;
        options.dialogTitle = "Studio Settings";
        options.dialogBackgroundColour = studio::colours::canvas;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = false;
        auto panel = std::make_unique<StudioSettingsHub>();
        const Component::SafePointer<StudioView> safe (this);
        panel->openAudio = [safe] { if (safe != nullptr) safe->showAudioSettings(); };
        panel->openPlugins = [safe] { if (safe != nullptr) safe->showPlugins(); };
        panel->openMidi = [safe]
        {
            if (safe != nullptr && safe->monitorButton.onClick)
                safe->monitorButton.onClick();
        };
        panel->restoreAppearance = [safe]
        {
            if (safe != nullptr) safe->resetRecommendedAppearance();
        };
        options.content.setOwned (panel.release());
        options.content->setSize (jmin (getWidth() - 30, 510), 310);
        options.launchAsync();
    }

    void enableAudioInput()
    {
       #if JUCE_MAC
        if (busy || (edit && (edit->getTransport().isPlaying() || edit->getTransport().isRecording()))) return;
        const Component::SafePointer<StudioView> safe (this);
        studioRequestAudioInputPermission ([safe] (bool granted)
        {
            if (safe == nullptr) return;
            if (! granted)
            {
                safe->message.setText ("Audio input not enabled. Allow Studio in System Settings > Privacy & Security > Microphone, then choose Enable Audio Input.", dontSendNotification);
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Audio input unavailable",
                    "macOS has not granted Studio microphone access. You can continue composing and using MIDI normally. To record audio, allow Studio in System Settings > Privacy & Security > Microphone, then use File > Enable Audio Input.");
                return;
            }
            if (safe->busy || (safe->edit && (safe->edit->getTransport().isPlaying() || safe->edit->getTransport().isRecording())))
                return;
            auto& devices = safe->engine.getDeviceManager().deviceManager;
            auto setup = devices.getAudioDeviceSetup();
            const auto previousSetup = setup;
            if (setup.inputChannels.isZero())
            {
                if (auto* type = devices.getCurrentDeviceTypeObject())
                {
                    const auto names = type->getDeviceNames (true);
                    auto& prefs = safe->engine.getPropertyStorage().getPropertiesFile();
                    const auto remembered = parseXML (prefs.getValue (studio::audioStartup::rememberedInputKey));
                    const bool restore = remembered != nullptr
                        && remembered->getStringAttribute ("deviceType") == devices.getCurrentAudioDeviceType()
                        && names.contains (studio::audioStartup::inputName (*remembered));
                    if (restore)
                    {
                        setup.inputDeviceName = studio::audioStartup::inputName (*remembered);
                        setup.inputChannels.parseString (remembered->getStringAttribute ("audioDeviceInChans", "11"), 2);
                    }
                    else if (isPositiveAndBelow (type->getDefaultDeviceIndex (true), names.size()))
                    {
                        setup.inputDeviceName = names[type->getDefaultDeviceIndex (true)];
                        setup.inputChannels.setRange (0, 2, true);
                    }
                    if (setup.inputDeviceName.isNotEmpty() && ! setup.inputChannels.isZero())
                    {
                        setup.useDefaultInputChannels = false;
                        const auto error = devices.setAudioDeviceSetup (setup, true);
                        if (error.isNotEmpty())
                        {
                            // Restore the previously working output-only setup
                            // if an unavailable or incompatible input fails.
                            auto output = previousSetup;
                            output.inputDeviceName.clear();
                            output.inputChannels.clear();
                            output.useDefaultInputChannels = false;
                            devices.setAudioDeviceSetup (output, true);
                            safe->message.setText ("Audio input could not be opened: " + error, dontSendNotification);
                        }
                        else
                        {
                            prefs.removeValue (studio::audioStartup::rememberedInputKey);
                            safe->engine.getDeviceManager().saveSettings();
                            prefs.saveIfNeeded();
                        }
                    }
                }
            }
            safe->showAudioSettings();
        });
       #else
        showAudioSettings();
       #endif
    }

    void showAudioSettings()
    {
        DialogWindow::LaunchOptions options;
        options.dialogTitle = "Audio Settings";
        options.dialogBackgroundColour = studio::colours::canvas;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.content.setOwned (new AudioSettingsView (engine.getDeviceManager().deviceManager, studio::audioStartup::inputAuthorized()));
        options.content->setSize (jmin (getWidth() - 32, studio::appearance.span (420)),
                                  jmin (getHeight() - 60, studio::appearance.px (580)));
        options.launchAsync();
    }

    void showPlugins()
    {
        auto& manager = engine.getPluginManager();
        DialogWindow::LaunchOptions options;
        options.dialogTitle = "Studio Plugin Manager";
        options.dialogBackgroundColour = Colour (0xff172027);
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        auto scanner = std::make_unique<PluginListComponent> (manager.pluginFormatManager,
            manager.knownPluginList, engine.getTemporaryFileManager().getTempFile ("PluginScanDeadMansPedal"),
            std::addressof (engine.getPropertyStorage().getPropertiesFile()), true);
        scanner->getTableListBox().setRowHeight (studio::appearance.line (14, 7));
        scanner->getTableListBox().setHeaderHeight (studio::appearance.control (24, 12));
        scanner->getTableListBox().getViewport()->setScrollBarThickness (studio::appearance.scrollbar());
        options.content.setOwned (scanner.release());
        options.content->setSize (jmin (getWidth() - 32, studio::appearance.px (760)),
                                  jmin (getHeight() - 60, studio::appearance.px (480)));
        options.launchAsync();
    }
};

#if STUDIO_SPATIAL_TESTS
static bool hasArrangementRegion (const Component& component)
{
    if (dynamic_cast<const ClipComponent*> (&component) != nullptr) return true;
    for (const auto* child : component.getChildren())
        if (hasArrangementRegion (*child)) return true;
    return false;
}

#include "tests/AdaptiveWorkspaceReview.inc"
#include "tests/DlsPlaybackReview.inc"

int StudioView::runUnifiedStageReview (const File& output)
{
    using namespace studio::spatial;
    stopTimer();
    environmentWelcome.dismiss();
    applyAppearance (100, 100, false);
    setSize (1280, 800);
    const auto fail = [] (const char* reason)
    {
        std::fprintf (stderr, "Unified Stage review failed: %s\n", reason);
        return 1;
    };
    const auto folder = File::getSpecialLocation (File::tempDirectory).getNonexistentChildFile ("Studio Stage Review", {}, false);
    if (folder.createDirectory().failed()) return fail ("create fixture directory");
    const ScopeGuard removeFixtures { [folder] { folder.deleteRecursively(); } };
    const auto fixture = folder.getChildFile ("Chamber Session.tracktionedit");
    loadProject (fixture, true);
    if (! edit || ! browser.loadSynth || ! browser.loadSampler) return fail ("prepare instrument project");
    browser.loadSynth ("analog", true);
    auto* synth = dynamic_cast<studio::synth::Plugin*> (instrumentWorkspace.getPlugin());
    auto* legacy = synth != nullptr ? dynamic_cast<te::AudioTrack*> (synth->getOwnerTrack()) : nullptr;
    browser.loadSampler (true);
    auto* sampler = dynamic_cast<studio::sampler::Plugin*> (instrumentWorkspace.getPlugin());
    auto* unplaced = sampler != nullptr ? dynamic_cast<te::AudioTrack*> (sampler->getOwnerTrack()) : nullptr;
    if (! legacy || ! unplaced || legacy == unplaced) return fail ("create distinct Synth and Sampler tracks");
    legacy->setName ("Flute");
    unplaced->setName ("Flute");
    const auto legacyID = legacy->itemID, unplacedID = unplaced->itemID;
    const auto archived = String (R"({"version":1,"name":"Legacy Reference","seats":[]})");
    if (! studio::seating::write (*edit, archived, "Save reference")) return fail ("prepare reference data");
    const Seat savedSeat { { -0.639f, 0.389f }, Section::woodwinds, -18 };
    legacy->state.addChild (writeSeat (legacyID.toString(), savedSeat), -1, nullptr);
    legacy->getOutput().setOutputToDefaultDevice (false);
    if (setRoomSend (*legacy, true, savedSeat.position, savedSeat.sendTrim, factoryRooms[0].room).failed())
        return fail ("prepare legacy room send");
    const auto saveToDisk = [&] { return te::EditFileOperations (*edit).writeToFile (fixture, false); };
    if (! saveToDisk()) return fail ("save legacy fixture");
    loadProject (fixture, false);
    legacy = trackById (legacyID);
    unplaced = trackById (unplacedID);
    // Regression: the shared return remains a real Tracktion audio/aux
    // track and a dedicated Mixer strip, but is absent from the arrangement.
    auto* wetReturn = roomReturnTrack (*edit);
    if (wetReturn == nullptr || ! isRoomReturn (*wetReturn))
        return fail ("load the existing managed room return");
    const auto returnID = wetReturn->itemID;
    const auto pluginCount = wetReturn->pluginList.size();
    const int fullTrackCount = te::getAudioTracks (*edit).size();
    const auto waitForArrangementRows = [this] (int target)
    {
        for (int attempt = 0; attempt < 24 && editor->getVisibleTrackCount() != target; ++attempt)
            MessageManager::getInstance()->runDispatchLoopUntil (35);
        return editor->getVisibleTrackCount() == target;
    };
    setRoomReturnTrackVisible (false, false);
    if (! waitForArrangementRows (fullTrackCount - 1))
        return fail ("managed return is hidden from arrangement by default");
    mixer.refresh (te::getAudioTracks (*edit), legacy, true, true);
    if (! mixer.hasChannelForTrack (returnID))
        return fail ("hidden arrangement return still has a dedicated Mixer channel");
    setRoomReturnTrackVisible (true, false);
    if (! waitForArrangementRows (fullTrackCount))
        return fail ("View menu can reveal the managed return for inspection");
    setRoomReturnTrackVisible (false, false);
    if (! waitForArrangementRows (fullTrackCount - 1)
        || roomReturnTrack (*edit) != wetReturn
        || wetReturn->pluginList.size() != pluginCount
        || ! hasRoomSend (*legacy))
        return fail ("hiding and revealing return cannot change the aux track or sends");
    const auto read = [] (te::AudioTrack& track) { return readSeat (track.state.getChildWithName (seatType)); };
    if (! legacy || ! unplaced || read (*legacy) != savedSeat || ! hasRoomSend (*legacy)
        || unplaced->state.getChildWithName (seatType).isValid() || studio::seating::read (edit->state) != archived)
        return fail ("reopen legacy placements, routing and reference without automatic conversion");

    showWorkspace (Workspace::stage);
    setDockMode (DockMode::expanded);
    const auto refresh = [&] (te::AudioTrack* selection)
    {
        spatialWorkspace.refresh (te::getAudioTracks (*edit), selection != nullptr ? Array<te::AudioTrack*> { selection } : Array<te::AudioTrack*>(), true, true);
    };
    refresh (legacy);
    if (! spatialWorkspace.verifyMoveForInterfaceReview (*legacy)) return fail ("drag updates pan and existing send, including Undo and Redo");
    if (! spatialWorkspace.verifyInspectorForInterfaceReview (*legacy)) return fail ("trim updates the send without rounding the saved pan or depth");
    const auto moved = read (*legacy);
    if (! spatialWorkspace.verifyDropForInterfaceReview (*unplaced, { 0.48f, 0.50f }) || read (*legacy) != moved)
        return fail ("roster drop places the selected duplicate-named track without enabling audio");
    const auto placed = read (*unplaced);
    if (! edit->getUndoManager().undo() || unplaced->state.getChildWithName (seatType).isValid()
        || ! edit->getUndoManager().redo() || read (*unplaced) != placed)
        return fail ("undo and redo initial placement");
    if (selectedTrack() != unplaced) return fail ("Stage selection reaches the arrangement");
    unplaced->setName ("Clarinet");
    if (auto clip = legacy->insertMIDIClip ("Opening phrase", { {}, te::TimePosition::fromSeconds (4) }, nullptr))
        clip->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (2.0), 90, 0, nullptr);

    // Add other orchestral families through the same roster drop path for review.
    for (const auto& [name, position] : { std::pair { "Violin I", Position { -0.73f, 0.14f } },
                                        std::pair { "Violin II", Position { -0.32f, 0.15f } },
                                        std::pair { "Cellos", Position { 0.51f, 0.15f } },
                                        std::pair { "Horns", Position { -0.34f, 0.66f } },
                                        std::pair { "Timpani", Position { 0.13f, 0.83f } } })
    {
        auto* track = addTrack ("Instrument");
        if (! track) return fail ("create review track");
        track->setName (name);
        refresh (track);
        if (! spatialWorkspace.verifyDropForInterfaceReview (*track, position)) return fail ("place review track");
    }
    auto* waiting = addTrack ("Instrument");
    if (! waiting) return fail ("create an unplaced review track");
    waiting->setName ("Concert Piano");
    selection.selectOnly (legacy);
    edit->dispatchPendingUpdatesSynchronously();
    for (int i = 0; i < 12 && editor->getVisibleTrackCount() < te::getAudioTracks (*edit).size(); ++i)
        MessageManager::getInstance()->runDispatchLoopUntil (50);
    timerCallback();
    refresh (legacy);
    if (output != File() && output.createDirectory().failed()) return fail ("create screenshot directory");
    const auto capture = [&] (const String& name)
    {
        if (output == File()) return true;
        FileOutputStream file (output.getChildFile (name));
        return file.openedOk() && file.setPosition (0) && file.truncate().wasOk()
            && PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), file);
    };
    for (const auto& [mode, filename] : { std::pair { DockMode::compact, "stage-compact.png" },
                                         std::pair { DockMode::split, "stage-split.png" },
                                         std::pair { DockMode::expanded, "stage-expanded.png" } })
    {
        workspaceHeight = 410;
        setDockMode (mode);
        if (! spatialWorkspace.isVisible() || ! workspaceViewport.isVisible() || ! workspaceDivider.isVisible() || ! capture (filename))
            return fail ("present the same acoustic Stage in all three workspace modes");
    }

    setDockMode (DockMode::expanded);
    showWorkspace (Workspace::rooms);
    refresh (legacy);
    if (!spatialWorkspace.verifyAcousticComposerForReview())
        return fail ("search, select and adjust a modeled acoustic space from Composer");
    if (output != File())
    {
        auto savePanel = [&] (Component& component, const String& name)
        {
            FileOutputStream png (output.getChildFile (name));
            return png.openedOk() && png.setPosition (0) && png.truncate().wasOk()
                && PNGImageFormat().writeImageToStream (component.createComponentSnapshot (component.getLocalBounds()), png);
        };
        namespace lib = studio::acoustics::library;
        const auto root = folder.getChildFile ("Acoustic fixture");
        const ScopedValueSetter<File> useTestRegistry (convolution::testRegistryOverride, folder.getChildFile ("Acoustic registry.xml"));
        lib::Catalog catalog;
        lib::Registry registry;
        String demoId;
        if (lib::create (root, "Interface fixture", catalog).failed()
            || convolution::makeDemo (root, catalog, demoId).failed()
            || lib::registerRoot (convolution::testRegistryOverride, root, registry).failed())
            return fail ("create synthetic acoustic browser fixture");
        const auto* demo = lib::find (catalog, demoId);
        auto insertEdit = te::createEmptyEdit (engine, folder.getChildFile ("Insert review.tracktionedit"));
        if (!demo || !insertEdit) return fail ("create the separate insert project");
        auto track = insertEdit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*insertEdit), nullptr);
        auto plugin = insertEdit->getPluginCache().createNewPlugin (ReverbPlugin::xmlTypeName, {});
        auto* effect = dynamic_cast<ReverbPlugin*> (plugin.get());
        if (!track || !effect) return fail ("prepare insert review track");
        track->pluginList.insertPlugin (plugin, 0, nullptr);
        if (adoptPhysicalStage (*insertEdit).failed()
            || setRoomSend (*track, true, {}, -12, Room()).failed())
            return fail ("create the physical Stage review space");
        spatialWorkspace.setEdit (insertEdit.get());
        const ScopeGuard restoreProject { [&]
        {
            spatialWorkspace.setEdit (edit.get());
            refresh (legacy);
        } };
        spatialWorkspace.refresh (te::getAudioTracks (*insertEdit), {track.get()}, true, true);
        if (!spatialWorkspace.verifyAcousticComposerForReview()) return fail ("adjust a physical Stage room");
        for (const auto size : { Point<int>{1280,720}, Point<int>{1366,768}, Point<int>{1920,1080}, Point<int>{2240,1260} })
        {
            setSize (size.x, size.y);
            const auto suffix = String(size.x) + "x" + String(size.y) + ".png";
            spatialWorkspace.setAcousticPanelForReview (0);
            if (!capture ("acoustic-space-composer-" + suffix)) return fail ("capture Composer");
            spatialWorkspace.setAcousticPanelForReview (1);
            if (!capture ("acoustic-space-engineer-" + suffix)) return fail ("capture Engineer");
            spatialWorkspace.setAcousticPanelForReview (2);
            if (!capture ("acoustic-space-designer-" + suffix)) return fail ("capture Designer");
        }
        applyAppearance (125, 130, false);
        setSize (1366,768);
        spatialWorkspace.setAcousticPanelForReview (0);
        if (!capture ("acoustic-space-accessibility-1366x768.png")) return fail ("capture accessibility layout");
        applyAppearance (100, 100, false);
        setSize (1280,800);

        if (setStageConvolution (*insertEdit, convolution::encode ({ {catalog.id, demoId}, *demo, true })).failed())
            return fail ("load synthetic Hybrid space");
        spatialWorkspace.refresh (te::getAudioTracks (*insertEdit), {track.get()}, true, true);
        spatialWorkspace.setAcousticPanelForReview (1);
        if (!capture ("acoustic-space-hybrid-engineer.png")) return fail ("capture Hybrid controls");

        const auto captureReverb = [&](const String& file)
        {
            ReverbWindow insert ([effect]{return effect;});
            return savePanel(*insert.getContentComponent(),file);
        };
        if (!captureReverb("unified-reverb-algorithmic.png")) return fail("capture modeled insert");
        if (effect->chooseSpace(convolution::encode({{catalog.id,demoId},*demo})).failed()
            || !captureReverb("unified-reverb-convolution.png"))
            return fail("capture recorded insert");
        if (effect->chooseSpace(convolution::encode({{catalog.id,demoId},*demo,true})).failed()
            || !captureReverb("unified-reverb-hybrid.png"))
            return fail("capture hybrid insert");
        WorkshopWindow workshop ([&] { return insertEdit.get(); });
        const std::array<const char*, 3> workshopCaptures {
            "impulse-workshop-inspect.png", "impulse-workshop-prepare.png", "impulse-workshop-register.png"
        };
        for (int index = 0; index < (int) workshopCaptures.size(); ++index)
            if (!workshop.showPageForReview (index) || !savePanel (*workshop.getContentComponent(), workshopCaptures[(size_t)index]))
                return fail ("capture Workshop workflow");

    }
    spatialWorkspace.setAcousticPanelForReview (0);
    if (! saveToDisk()) return fail ("save updated project");
    loadProject (fixture, false);
    legacy = trackById (legacyID);
    unplaced = trackById (unplacedID);
    if (! legacy || ! unplaced || read (*legacy) != moved || read (*unplaced) != placed || ! hasRoomSend (*legacy)
        || hasRoomSend (*unplaced) || studio::seating::read (edit->state) != archived || roomReturnTrack (*edit) == nullptr
        || ! waitForArrangementRows (te::getAudioTracks (*edit).size() - 1))
        return fail ("restore positions, acoustic send, hidden room return and unmodified reference");
    const auto recalledRoom = edit->state.getChildWithName (sceneType).getChildWithName (roomType);
    if (recalledRoom["name"].toString() != "Stone Cathedral" || std::abs (readRoom (recalledRoom).late - .38f) > .0001f)
        return fail ("reopen Composer acoustic space and amount");
    mixer.refresh (te::getAudioTracks (*edit), legacy, true, true);
    if (! mixer.hasChannelForTrack (roomReturnTrack (*edit)->itemID))
        return fail ("reopened project keeps its Stage Reverb Mixer return");
    showWorkspace (Workspace::stage);
    refresh (unplaced);
    selection.deselectAll();
    edit->deleteTrack (unplaced);
    refresh (legacy);
    if (! spatialWorkspace.verifyDeletedTrackForInterfaceReview (unplacedID) || read (*legacy) != moved)
        return fail ("track deletion removes its marker and rejects stale drops");

    // Submix folders use Tracktion's real summing folder, never a fake
    // arrangement-only group. Check fold/unfold, fader and room-send safety.
    te::AudioTrack* sectionMate = nullptr;
    for (auto* t : te::getAudioTracks (*edit))
        if (t->getName() == "Violin I") { sectionMate = t; break; }
    if (sectionMate == nullptr) return fail ("prepare submix test section");
    std::fputs ("Unified Stage: checking submix and track height\n", stderr);
    const auto oldHeight = editor->getStudioContentHeight();
    legacy->state.setProperty ("studioTrackHeight", 124, &edit->getUndoManager());
    edit->dispatchPendingUpdatesSynchronously();
    if (editor->getStudioContentHeight() < oldHeight + 70)
        return fail ("per-track height increases arrangement content size");
    const Array<te::AudioTrack*> members { legacy, sectionMate };
    auto group = studio::tracks::createSubmix (*edit, members, "Test Section");
    // Tracktion caches FolderTrack's newly inserted fader after its pending
    // plug-in listener dispatch. Let that normal UI update finish first.
    if (group != nullptr)
        for (int attempt = 0; attempt < 12 && group->getVolumePlugin() == nullptr; ++attempt)
            MessageManager::getInstance()->runDispatchLoopUntil (25);
    if (group == nullptr || ! group->isSubmixFolder() || group->getVolumePlugin() == nullptr
        || legacy->getParentFolderTrack() != group.get()
        || sectionMate->getParentFolderTrack() != group.get() || ! hasRoomSend (*legacy))
        return fail ("real native submix folder retains members, fader and Stage routing");
    edit->dispatchPendingUpdatesSynchronously();
    mixer.refresh (te::getAudioTracks (*edit), group.get(), true, true);
    if (! mixer.hasChannelForTrack (group->itemID))
        return fail ("submix group appears as a real Mixer channel");
    // The arrangement is rebuilt by an AsyncUpdater, not by Edit's
    // dispatchPendingUpdatesSynchronously. Wait for the normal UI event
    // path and assert identities as well as counts and routing.
    const auto memberA=legacy->itemID, memberB=sectionMate->itemID;
    const int audioCount=te::getAudioTracks(*edit).size();
    const int expectedOpen=audioCount; // hidden room return, plus one visible folder
    const auto waitForFolder=[&](bool collapsed)
    {
        for(int attempt=0;attempt<40;++attempt)
        {
            const bool visibleA=editor->isStudioTrackVisible(memberA);
            const bool visibleB=editor->isStudioTrackVisible(memberB);
            if(editor->getVisibleTrackCount()==expectedOpen-(collapsed?2:0)
               &&editor->isStudioTrackVisible(group->itemID)&&visibleA==!collapsed&&visibleB==!collapsed)
                return true;
            MessageManager::getInstance()->runDispatchLoopUntil(35);
        }
        std::fprintf(stderr,"Folder rows: expected %d, actual %d, group %d, members %d/%d\\n",
                     expectedOpen-(collapsed?2:0),editor->getVisibleTrackCount(),
                     int(editor->isStudioTrackVisible(group->itemID)),
                     int(editor->isStudioTrackVisible(memberA)),int(editor->isStudioTrackVisible(memberB)));
        return false;
    };
    if(!waitForFolder(false))return fail("wait for open submix arrangement rows");
    std::fputs ("Unified Stage: open submix verified\n", stderr);
    const auto routingIntact=[&]
    {
        return te::getAudioTracks(*edit).size()==audioCount&&trackById(memberA)==legacy&&trackById(memberB)==sectionMate
            &&legacy->getParentFolderTrack()==group.get()&&sectionMate->getParentFolderTrack()==group.get()
            &&hasRoomSend(*legacy)&&group->getVolumePlugin()!=nullptr;
    };
    auto& folderUndo=edit->getUndoManager();
    folderUndo.beginNewTransaction("Review collapse folder");
    group->state.setProperty("studioFolderCollapsed",true,&folderUndo);
    folderUndo.beginNewTransaction();
    if(!waitForFolder(true)||!routingIntact()||!capture("stage-folder-collapsed.png"))
        return fail("collapsed group hides its two children only, preserves audio and mixer routing");
    if(!folderUndo.undo()||!waitForFolder(false)||!routingIntact())
        return fail("undo collapse restores original arrangement tracks");
    if(!folderUndo.redo()||!waitForFolder(true)||!routingIntact())
        return fail("redo collapse restores folder visibility only");
    folderUndo.beginNewTransaction("Review expand folder");
    group->state.setProperty("studioFolderCollapsed",false,&folderUndo);
    folderUndo.beginNewTransaction();
    if(!waitForFolder(false)||!routingIntact()||!capture("stage-folder-expanded.png"))
        return fail("expanded folder restores original arrangement tracks");
    std::fputs ("Unified Stage: collapse, undo, redo and expansion verified\n", stderr);
    const auto groupId = group->itemID;
    if (! saveToDisk()) return fail ("save native section submix");
    // FolderTrack::Ptr owns an EditItem. Release before destroying the Edit;
    // its destructor accesses the owning edit. Keep only the stable ID.
    group = nullptr;
    loadProject (fixture, false);
    group = dynamic_cast<te::FolderTrack*> (te::findTrackForID (*edit, groupId));
    legacy = trackById (legacyID);
    if (group == nullptr || legacy == nullptr || ! group->isSubmixFolder()
        || legacy->getParentFolderTrack() != group.get()
        || ! hasRoomSend (*legacy)
        || (int) legacy->state.getProperty ("studioTrackHeight") != 124)
        return fail ("reopened project retains submix, Stage send and custom track height");
    std::puts ("Unified Stage, real submix folder, height persistence and room-return tests passed.");
    return 0;
}

#include "tests/AutomationStreamReview.inc"

int StudioView::runTrackAutomationReview()
{
    stopTimer();
    environmentWelcome.dismiss();
    auto& devices = engine.getDeviceManager();
    devices.setCpuLimitBeforeMuting (1000);
    auto& hosted = devices.getHostedAudioDeviceInterface();
    hosted.initialise ({ .sampleRate = 48000, .blockSize = 256, .inputChannels = 0, .outputChannels = 2 });
    hosted.prepareToPlay (48000, 256);
    devices.dispatchPendingUpdates();
    const ScopeGuard resetDevice { [&]
    {
        detachProject ({});
        edit.reset();
        devices.deviceManager.closeAudioDevice();
        devices.removeHostedAudioDeviceInterface();
    } };
    TemporaryFile fixture (".tracktionedit");
    loadProject (fixture.getFile(), true);
    const auto fail = [] (const char* reason) { std::fprintf (stderr, "Track automation: %s\n", reason); return 1; };
    if (! edit) return fail ("create edit");
    auto tracks = te::getAudioTracks (*edit);
    if (tracks.isEmpty()) return fail ("missing track");
    auto* track = tracks.getFirst();
    using studio::automation::MixerTarget;
    using studio::automation::putPoint;
    using studio::automation::resolve;
    auto* volume = resolve (*track, MixerTarget::volume);
    auto* pan = resolve (*track, MixerTarget::pan);
    if (! volume || ! pan || volume == pan || volume->paramID == pan->paramID)
        return fail ("parameter binding");
    using te::AutomationMode;
    auto& manager = edit->getAutomationRecordManager();
    if (manager.isWritingAutomation()) return fail ("unsafe default arm");
    for (auto mode : { AutomationMode::touch, AutomationMode::latch, AutomationMode::write })
    {
        if (! studio::automation::arm (*track, MixerTarget::volume, mode)
            || ! manager.isWritingAutomation() || te::getAutomationMode (*volume) != mode
            || te::getAutomationMode (*pan) != AutomationMode::read)
            return fail ("isolated recording mode");
    }
    studio::automation::disarm (*edit);
    if (manager.isWritingAutomation() || te::getAutomationMode (*volume) != AutomationMode::read)
        return fail ("return to read");
    if (! editor) return fail ("arrangement missing");
    for (int attempt = 0; attempt < 20 && ! editor->isStudioTrackVisible (track->itemID); ++attempt)
        MessageManager::getInstance()->runDispatchLoopUntil (25);
    if (! editor->isStudioTrackVisible (track->itemID)) return fail ("missing arrangement row");
    showAutomation (false);
    const int collapsed = editor->getStudioContentHeight();
    automationButton.onClick();
    const int expanded = editor->getStudioContentHeight();
    auto& laneView = editor->getEditViewState();
    laneView.setLanes (track->itemID, 3);
    if (expanded <= collapsed || editor->getStudioContentHeight() != expanded + studio::automation::Lane::height())
        return fail ("two automation lanes");
    showAutomation (false);
    if (editor->getStudioContentHeight() != collapsed) return fail ("restore row geometry");
    const auto near = [] (float a, float b) { return std::abs (a-b) < 0.001f; };
    if (! putPoint (*track, MixerTarget::volume, 0.0, 0.2f)
        || ! putPoint (*track, MixerTarget::volume, 2.0, 0.8f)
        || ! putPoint (*track, MixerTarget::pan, 0.0, 0.0f)
        || ! putPoint (*track, MixerTarget::pan, 2.0, 1.0f)
        || putPoint (*track, MixerTarget::pan, -1.0, 0.5f))
        return fail ("point validation");
    auto& vc = volume->getCurve();
    auto& pc = pan->getCurve();
    const auto mid = te::TimePosition::fromSeconds (1.0);
    if (vc.getNumPoints() != 2 || pc.getNumPoints() != 2
        || ! near (vc.getValueAt (mid, 0.0f), 0.5f)
        || ! near (pc.getValueAt (mid, 0.0f), 0.0f))
        return fail ("independent linear curves");
    if (! putPoint (*track, MixerTarget::pan, 2.0, 0.75f)
        || pc.getNumPoints() != 2 || ! near (pc.getPointValue (1), 0.5f))
        return fail ("replace existing point");
    auto& undo = edit->getUndoManager();
    if (! undo.undo() || ! near (pc.getPointValue (1), 1.0f)
        || ! undo.redo() || ! near (pc.getPointValue (1), 0.5f))
        return fail ("undo redo");
    const auto binding = studio::automation::ParameterBinding::capture (*track, MixerTarget::pan);
    if (! binding || binding->lookup (*edit) != pan) return fail ("capture mixer identity");
    auto stale = *binding;
    stale.parameterID = volume->paramID;
    if (stale.lookup (*edit)) return fail ("unrelated parameter accepted");

    using studio::automation::movePoint;
    using studio::automation::deletePoint;
    if (putPoint (*track, MixerTarget::pan, 1, 1.1f)
        || putPoint (*track, MixerTarget::pan, 1, 0.5f, -1.1f)
        || ! putPoint (*track, MixerTarget::pan, 1, 0.5f, 0.4f)
        || movePoint (*track, MixerTarget::pan, 1, 2, 0.5f)
        || ! movePoint (*track, MixerTarget::pan, 1, 0.75, 0.6f)
        || pc.getPointTime (1) != 0.75_tp || ! near (pc.getPointValue (1), 0.2f)
        || ! near (pc.getPointCurve (1), 0.4f)
        || deletePoint (*track, MixerTarget::pan, -1)
        || ! deletePoint (*track, MixerTarget::pan, 1)
        || pc.getNumPoints() != 2 || ! undo.undo() || pc.getNumPoints() != 3
        || ! undo.redo() || pc.getNumPoints() != 2)
        return fail ("move, delete and restore");
    if (! putPoint (*track, MixerTarget::volume, 0, 0.2f, 0.4f)
        || ! (vc.getValueAt (mid, 0.0f) > 0.2f && vc.getValueAt (mid, 0.0f) < 0.5f)
        || ! putPoint (*track, MixerTarget::volume, 0, 0.2f, 1.0f)
        || ! near (vc.getValueAt (1.99_tp, 0.0f), 0.2f)
        || ! near (vc.getValueAt (2.01_tp, 0.0f), 0.8f)
        || ! putPoint (*track, MixerTarget::volume, 0, 0.2f))
        return fail ("smooth and stepped interpolation");
    if (! te::EditFileOperations (*edit).writeToFile (fixture.getFile(), false))
        return fail ("save");
    loadProject (fixture.getFile(), false);
    if (! edit) return fail ("reopen");
    tracks = te::getAudioTracks (*edit);
    if (tracks.isEmpty()) return fail ("reopen track");
    volume = resolve (*tracks.getFirst(), MixerTarget::volume);
    pan = resolve (*tracks.getFirst(), MixerTarget::pan);
    if (! volume || ! pan || volume->getCurve().getNumPoints() != 2
        || pan->getCurve().getNumPoints() != 2
        || ! near (volume->getCurve().getValueAt (mid, 0.0f), 0.5f)
        || ! near (pan->getCurve().getPointValue (1), 0.5f))
        return fail ("persistent curves");
    if (binding->lookup (*edit) != pan) return fail ("mixer identity after reopen");
    auto& sequence = edit->tempoSequence;
    const auto beat = sequence.toBeats (2_tp);
    const auto start = sequence.toBeats (0_tp);
    const double bpm = sequence.getTempoAt (start).getBpm();
    if (! studio::setTempoEvent (*edit, start, bpm > 100 ? 80 : 120))
        return fail ("change tempo");
    const auto remapped = sequence.toTime (beat).inSeconds();
    if (std::abs (remapped - 2.0) < 0.01
        || std::abs (volume->getCurve().getPointTime (1).inSeconds() - remapped) > 1e-6
        || std::abs (pan->getCurve().getPointTime (1).inSeconds() - remapped) > 1e-6)
        return fail ("tempo remapping");
    const auto between = te::BeatPosition::fromBeats (beat.inBeats() * 0.5);
    if (! studio::setTempoEvent (*edit, between, 150.0))
        return fail ("insert tempo event");
    const auto mappedEnd = sequence.toTime (beat).inSeconds();
    if (std::abs (mappedEnd - remapped) < 0.01
        || std::abs (volume->getCurve().getPointTime (1).inSeconds() - mappedEnd) > 1e-6
        || std::abs (pan->getCurve().getPointTime (1).inSeconds() - mappedEnd) > 1e-6)
        return fail ("tempo map insertion moved automation off beat");

    // Separate dry track, with wide plateaus clear of the native smoothing ramps.
    TemporaryFile source (".wav"), output (".wav");
    WavAudioFormat wav;
    {
        std::unique_ptr<OutputStream> stream = source.getFile().createOutputStream();
        auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (48000)
                                                 .withNumChannels (1).withBitsPerSample (16));
        AudioBuffer<float> tone (1, 144000);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.25f * std::sin (MathConstants<float>::twoPi * i / 120.0f));
        if (! writer || ! writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples()))
            return fail ("write tone");
    }
    auto dry = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (! dry || ! dry->insertWaveClip ("Tone", source.getFile(), { { 0_tp, 3_tp }, {} }, false)
        || ! putPoint (*dry, MixerTarget::pan, 0, 0, 1)
        || ! putPoint (*dry, MixerTarget::pan, 1, 1)
        || ! putPoint (*dry, MixerTarget::volume, 0, 0.75f, 1)
        || ! putPoint (*dry, MixerTarget::volume, 2, 0))
        return fail ("prepare automated tone");
    // The synchronous fixture does not pump Tracktion's deferred stream update.
    auto* dryPan = resolve (*dry, MixerTarget::pan);
    dryPan->updateStream();
    resolve (*dry, MixerTarget::volume)->updateStream();
    for (auto position : { 1.5_tp, 0.5_tp, 1.5_tp, 0.5_tp })
    {
        dryPan->updateFromAutomationSources (position);
        if (! near (dryPan->getCurrentValue(), position < 1_tp ? -1.0f : 1.0f))
            return fail ("automation stream repositioning");
    }
    BigInteger mask;
    mask.setBit (te::getAllTracks (*edit).indexOf (dry.get()));
    if (! te::Renderer::renderToFile ("Automation", output.getFile(), *edit, { 0_tp, 3_tp },
                                      mask, true, false, {}, false))
        return fail ("offline render");
    std::unique_ptr<AudioFormatReader> reader (wav.createReaderFor (output.getFile().createInputStream().release(), true));
    if (! reader || reader->numChannels != 2 || reader->lengthInSamples < reader->sampleRate * 2.8)
        return fail ("stereo render format");
    AudioBuffer<float> samples (2, 4096);
    for (int section = 0; section < 3; ++section)
    {
        if (! reader->read (&samples, 0, 4096, juce::roundToInt ((section + 0.5) * reader->sampleRate), true, true))
            return fail ("read render");
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto rms = samples.getRMSLevel (channel, 0, 4096);
            if (! std::isfinite (rms) || (channel == section ? rms < 0.01f : rms > 0.001f))
                return fail ("expected left, right, then silence");
        }
    }
    // Run the real playback graph on Studio's hosted device. The channel
    // checks are taken well inside each plateau, away from seek crossfades.
    auto& transport = edit->getTransport();
    edit->dispatchPendingUpdatesSynchronously();
    transport.ensureContextAllocated (true);
    AudioBuffer<float> block (2, 256);
    MidiBuffer midi;
    const auto process = [&] (int blocks)
    {
        for (int i = 0; i < blocks; ++i)
        {
            block.clear();
            midi.clear();
            hosted.processBlock (block, midi);
        }
    };
    const auto audible = [&] (int channel)
    {
        return block.getRMSLevel (channel, 0, 256) > 0.01f
            && block.getRMSLevel (1 - channel, 0, 256) < 0.001f;
    };
    transport.setLoopRange ({ 0.25_tp, 1.75_tp });
    transport.looping = true;
    transport.setPosition (0.3_tp);
    transport.play (false);
    process (40);
    if (! audible (0)) return fail ("live left channel");
    transport.setPosition (1.3_tp, 1.3_tp);
    process (40);
    if (! audible (1)) return fail ("seek right channel");
    process (90);
    if (! audible (0)) return fail ("loop back to left channel");
    transport.stop (false, false);
    process (4);
    transport.looping = false;
    auto& recorder = edit->getAutomationRecordManager();
    const auto pump = [&] { MessageManager::getInstance()->runDispatchLoopUntil (30); };
    pump();
    auto* level = resolve (*dry, MixerTarget::volume);
    for (auto mode : { AutomationMode::touch, AutomationMode::latch, AutomationMode::write })
    {
        if (! studio::automation::arm (*dry, MixerTarget::volume, mode)) return fail ("arm mixer");
        edit->getUndoManager().beginNewTransaction ("Record volume");
        transport.setPosition (0.25_tp);
        transport.play (false);
        process (12);
        pump();
        if (recorder.isParameterRecording (level) != (mode == AutomationMode::write))
            return fail ("Write should start at play, Touch and Latch should wait");
        level->parameterChangeGestureBegin();
        level->setParameter (0.35f, sendNotification);
        if (mode == AutomationMode::latch)
        {
            level->midiControllerMoved (0.45f);
            if (! near (level->getCurrentValue(), 0.45f)) return fail ("native controller gesture");
        }
        process (24);
        if (! recorder.isParameterRecording (level) || recorder.isParameterRecording (dryPan))
            return fail ("gesture capture");
        level->parameterChangeGestureEnd();
        if (recorder.isParameterRecording (level) != (mode != AutomationMode::touch))
            return fail ("gesture termination");
        process (12);
        transport.stop (false, false);
        process (4);
        pump();
        if (recorder.isRecordingAutomation() || level->getCurve().getNumPoints() <= 2
            || dryPan->getCurve().getNumPoints() != 2)
            return fail ("stop and preserve pan");
        studio::automation::disarm (*edit);
        if (! edit->getUndoManager().undo() || level->getCurve().getNumPoints() != 2)
            return fail ("undo recorded pass");
        level->updateStream();
    }
    auto phrase = dry->insertMIDIClip ("Expression", { 0_tp, 2_tp }, nullptr);
    if (! phrase) return fail ("MIDI independence fixture");
    auto& events = phrase->getSequence();
    for (int cc : { 1, 7, 11, 64, (int) te::MidiControllerEvent::pitchWheelType })
        if (! events.addControllerEvent (te::BeatPosition::fromBeats (0.5), cc, 96 << 7, nullptr))
            return fail ("MIDI expression fixture");
    const auto before = events.state.createCopy();
    if (! putPoint (*dry, MixerTarget::volume, 0, 0.65f, 1)
        || ! putPoint (*dry, MixerTarget::pan, 1, 0.8f)
        || ! before.isEquivalentTo (events.state))
        return fail ("mixer altered MIDI expression");
    const auto insertCompressor = [&]
    {
        auto plugin = edit->getPluginCache().createNewPlugin (studio::fx::id (studio::fx::Kind::compressor), {});
        if (plugin) dry->pluginList.insertPlugin (plugin, 0, nullptr);
        return plugin;
    };
    auto compressor = insertCompressor();
    if (! compressor) return fail ("create FX1 compressor");
    auto threshold = compressor->getAutomatableParameterByID ("threshold");
    if (! threshold) return fail ("find FX1 threshold");
    const auto fx = studio::automation::ParameterBinding::capture (*dry, *threshold);
    if (! fx || ! putPoint (*dry, *fx, 0.25, 0.5f)
        || ! near (threshold->getCurve().getPointValue (0), -30.0f)
        || dryPan->getCurve().getNumPoints() != 2 || level->getCurve().getNumPoints() != 2)
        return fail ("independent native FX range");
    threshold = nullptr;
    compressor->deleteFromParent();
    auto replacement = insertCompressor();
    if (! replacement || fx->lookup (*edit) || putPoint (*dry, *fx, 0.5, 0.3f))
        return fail ("stale FX binding after replacement");
    if (! before.isEquivalentTo (events.state)) return fail ("FX altered MIDI expression");
    {
        auto removed = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
        if (! removed) return fail ("deletion fixture");
        const auto old = studio::automation::ParameterBinding::capture (*removed, MixerTarget::pan);
        if (! old || ! old->lookup (*edit)) return fail ("bind before track deletion");
        edit->deleteTrack (removed.get());
        removed = nullptr;
        edit->dispatchPendingUpdatesSynchronously();
        if (old->lookup (*edit)) return fail ("stale deleted track");
    }
    if (! measureAutomationStreams (*edit)) return fail ("stream benchmark");
    const auto screenshots = SystemStats::getEnvironmentVariable ("STUDIO_INTERFACE_SCREENSHOTS", {});
    if (screenshots.isNotEmpty())
    {
        const File folder (screenshots);
        if (folder.createDirectory().failed()) return fail ("automation review directory");
        auto* first = tracks.getFirst();
        if (! putPoint (*first, MixerTarget::volume, 4.0, 0.45f, 0.4f)
            || ! putPoint (*first, MixerTarget::volume, 6.0, 0.8f)
            || ! putPoint (*first, MixerTarget::volume, 9.0, 0.3f)
            || ! putPoint (*first, MixerTarget::pan, 5.0, 0.25f, 1.0f)
            || ! putPoint (*first, MixerTarget::pan, 7.5, 0.5f))
            return fail ("automation review points");
        edit->dispatchPendingUpdatesSynchronously();
        pump();
        showAutomation (true);
        editor->getEditViewState().setLanes (first->itemID, 3);
        zoom.setSelectedId (1, sendNotificationSync);
        for (auto size : { Point<int> (1024, 640), Point<int> (1366, 768) })
        {
            setSize (size.x, size.y);
            sizeEditor();
            editor->refreshStudioLayout();
            FileOutputStream file (folder.getChildFile ("composer-automation-" + String (size.x) + ".png"));
            if (! file.openedOk() || ! file.setPosition (0) || file.truncate().failed()
                || ! PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), file))
                return fail ("capture automation editor");
        }
    }
    std::puts ("Studio track automation regression passed.");
    return 0;
}

int StudioView::runSeatingProjectReview (const File& output)
{
    stopTimer();
    environmentWelcome.dismiss();
    applyAppearance (100, 100, false);
    setSize (1360, 800);
    const auto fail = [] (const char* reason)
    {
        std::fprintf (stderr, "Orchestral seating review failed: %s\n", reason);
        return 1;
    };
    TemporaryFile fixture (".tracktionedit");
    loadProject (fixture.getFile(), true);
    if (! edit || ! studio::seating::read (edit->state).isEmpty()) return fail ("new project starts with no seating layout");
    auto tracks = te::getAudioTracks (*edit);
    if (tracks.isEmpty()) return fail ("create an audio track for the isolation test");
    const auto originalTrack = tracks.getFirst()->state.createCopy();
    auto& undo = edit->getUndoManager();
    if (studio::seating::write (*edit, "{\"version\":2,\"seats\":[]}", "Invalid layout"))
        return fail ("reject a future layout version on write");

   #if JUCE_MAC
    showWorkspace (Workspace::stage);
    if (! spatialWorkspace.onOpenSeating) return fail ("Stage opens the Seating Designer");
    spatialWorkspace.onOpenSeating();
    if (! seatingWorkspace.isVisible() || ! workspaceDivider.isVisible()) return fail ("seat editor uses the Studio workspace");
    if (output != File() && output.createDirectory().failed()) return fail ("make screenshot directory");
    const auto screenshot = [&] (const char* name) { return output == File() ? File() : output.getChildFile (name); };
    if (! seatingWorkspace.exercise (0, screenshot ("modern-symphony.png")) || ! seatingWorkspace.exercise (1, {}))
        return fail ("SwiftUI model uses project callbacks for preset, insertion, section and coordinate edits");
   #else
    ignoreUnused (output);
    if (! studio::seating::write (*edit, "{\"version\":1,\"name\":\"Orchestra & Choir\",\"seats\":[]}", "Change seating"))
        return fail ("commit seating data to the Tracktion edit");
   #endif

    const auto stored = studio::seating::read (edit->state);
    if (stored.isEmpty() || ! edit->hasChangedSinceSaved()) return fail ("seating changes mark the project dirty");
    if (! tracks.getFirst()->state.isEquivalentTo (originalTrack)) return fail ("seating leaves track and routing properties intact");
    if (! undo.undo() || studio::seating::read (edit->state) == stored || ! undo.redo() || studio::seating::read (edit->state) != stored)
        return fail ("seating actions participate in project undo and redo");
    const auto generation = projectGeneration;
    if (! te::EditFileOperations (*edit).writeToFile (fixture.getFile(), false)) return fail ("save the seating project");
    loadProject (fixture.getFile(), false);
    if (projectGeneration != generation + 1 || studio::seating::read (edit->state) != stored)
        return fail ("reopen the saved layout through Tracktion XML persistence");
   #if JUCE_MAC
    spatialWorkspace.onOpenSeating();
    if (! seatingWorkspace.exercise (2, screenshot ("restored-seating.png")))
        return fail ("SwiftUI restores the placement, section and coordinates");
    showWorkspace (Workspace::stage);
    if (seatingWorkspace.isVisible()) return fail ("leaving Seating hides the native view");
   #endif
    std::puts ("Orchestral seating project, routing isolation, undo and restoration passed.");
    return 0;
}

int StudioView::runFilmScoringReview (const File& output)
{
    stopTimer();
    environmentWelcome.dismiss();
    const ScopedValueSetter<studio::AppearanceMetrics> appearanceScope (studio::appearance, studio::appearance);
    applyAppearance (100, 100, false);
    setSize (1280, 800);
   #if JUCE_MAC
    DocumentWindow pictureReview ("Studio Picture review", studio::colours::canvas, 0);
    pictureReview.setUsingNativeTitleBar (true);
    pictureReview.setContentNonOwned (this, true);
    pictureReview.centreWithSize (1280, 800);
    pictureReview.setVisible (true);
   #endif
    const auto fail = [] (const char* message)
    {
        std::fprintf (stderr, "Film Scoring workspace review failed: %s\n", message);
        return 1;
    };
    TemporaryFile fixture (".tracktionedit");
    loadProject (fixture.getFile(), true);
    if (! edit) return fail ("create film scoring project");
    const auto tracks = te::getAudioTracks (*edit);
    const auto trackCount = tracks.size();
    auto* score = tracks.getFirst();
    if (score == nullptr) return fail ("create a score track");
    score->setName ("Opening score");
    if (score->insertMIDIClip ("Opening theme",
            { te::TimePosition(), te::TimePosition::fromSeconds (10) }, nullptr) == nullptr)
        return fail ("create an arrangement region");
    setDockMode (DockMode::expanded);
    setInspectorOpen (true, false);
    pictureButton.onClick();
    if (! filmWorkspace.isVisible() || ! workspaceViewport.isVisible()
        || workspacePanel.getRight() != inspectorDrawer.getX() || timeline.getBounds().isEmpty()
        || workspacePanel.intersects (timeline.getBounds()) || ! isWorkspaceDividerLocked()
        || performance.isVisible() || articulationStrip.isVisible())
        return fail ("Picture shares the lower dock with a separate timeline and Inspector column");

    studio::film::Project picture;
    picture.rate = studio::film::Rate::fps2997DF;
    picture.pictureStartFrame = 6;
    if (! picture.addSpot ({ "test-1", "1M1", "Door closes", "Sync exactly", 12 })
        || ! picture.addSpot ({ "test-2", "1M1", "Music ends", "Hold end", 45 }))
        return fail ("create picture-anchored hits");
    if (! picture.addCue ({ "1M1", "Opening score", "Transition", 12, 45 })
        || ! picture.addCue ({ "1M2", "Next sequence", "", 54, std::nullopt }))
        return fail ("create frame-anchored film cues");
    studio::film::store (edit->state, picture, &edit->getUndoManager());
    filmWorkspace.setEdit (nullptr);
    filmWorkspace.setEdit (edit.get());
    if (filmWorkspace.spotCount() != 2 || filmWorkspace.snapshot().cues.size() != 2
        || filmWorkspace.snapshot().pictureStartFrame != picture.pictureStartFrame
        || filmWorkspace.snapshot().rate != studio::film::Rate::fps2997DF)
        return fail ("dock reads versioned picture metadata");
    if (te::getAudioTracks (*edit).size() != trackCount)
        return fail ("spotting modified audio tracks");
    if (! edit->getUndoManager().undo()) return fail ("undo spotting metadata");
    filmWorkspace.tick();
    if (! filmWorkspace.snapshot().cues.empty() || ! filmWorkspace.snapshot().spots.empty())
        return fail ("workspace did not reconcile project Undo");
    if (! edit->getUndoManager().redo()) return fail ("redo spotting metadata");
    filmWorkspace.tick();
    if (filmWorkspace.snapshot().cues.size() != 2 || filmWorkspace.snapshot().spots.size() != 2)
        return fail ("workspace did not reconcile project Redo");

   #if JUCE_MAC
    const auto videoFixture = SystemStats::getEnvironmentVariable ("STUDIO_FILM_TEST_VIDEO", {});
    if (videoFixture.isNotEmpty() && ! filmWorkspace.testImportAndResync (File (videoFixture)))
        return fail ("import synthetic picture, float, redock and seek the native AVKit player");
   #endif

    const auto expected = edit->state.getChildWithName ("STUDIO_FILM_SCORING").createXml();
    const auto trackID = te::getAudioTracks (*edit).getFirst()->itemID.toString().toStdString();
    studio::film::saveStemAssignments (edit->state, {{ trackID, studio::film::StemFamily::strings }},
                                      &edit->getUndoManager());
    {
        te::EditFileOperations project (*edit);
        if (! project.saveTempVersion (true))
            return fail ("write recovery snapshot with Film Scoring changes");
        const auto recoveryXml = XmlDocument::parse (project.getTempVersionFile());
        project.deleteTempVersion();
        const auto* recoveryPicture = recoveryXml != nullptr
            ? recoveryXml->getChildByName ("STUDIO_FILM_SCORING") : nullptr;
        if (recoveryPicture == nullptr || ! recoveryPicture->isEquivalentTo (expected.get(), true))
            return fail ("recovery snapshot preserves Film Scoring state");
    }
    const auto saved = std::make_shared<std::optional<bool>>();
    save ([saved] (bool ok) { *saved = ok; });
    for (int i = 0; i < 100 && ! saved->has_value(); ++i)
        MessageManager::getInstance()->runDispatchLoopUntil (20);
    if (! saved->value_or (false))
        return fail ("save project with film scoring metadata");
    const auto generation = projectGeneration;
    loadProject (fixture.getFile(), false);
    if (projectGeneration != generation + 1 || edit == nullptr)
        return fail ("reopen film scoring project");
    const auto restored = edit->state.getChildWithName ("STUDIO_FILM_SCORING").createXml();
    const auto assignments = studio::film::readStemAssignments (edit->state);
    if (restored == nullptr || ! restored->isEquivalentTo (expected.get(), true)
        || assignments.size() != 1 || assignments.front().trackId != trackID
        || assignments.front().family != studio::film::StemFamily::strings)
        return fail ("restore picture scoring metadata and track stem family");
    if (filmWorkspace.spotCount() != 2 || filmWorkspace.snapshot().find ("test-1") == nullptr
        || filmWorkspace.snapshot().find ("test-1")->pictureFrame != 12
        || filmWorkspace.snapshot().findCue ("1M1") == nullptr
        || filmWorkspace.snapshot().findCue ("1M1")->endPictureFrame != 45
        || te::getAudioTracks (*edit).size() != trackCount)
        return fail ("restore exact source frame anchors without altering tracks");
    showWorkspace (Workspace::filmScoring);
    auto* restoredTrack = te::getAudioTracks (*edit).getFirst();
    if (restoredTrack == nullptr || restoredTrack->getClips().isEmpty())
        return fail ("restore the live timeline alongside picture");
    auto* restoredClip = restoredTrack->getClips().getFirst();
    selection.selectOnly (restoredClip);
    edit->dispatchPendingUpdatesSynchronously();
    MessageManager::getInstance()->runDispatchLoopUntil (50);
    timerCallback();
    if (workspace != Workspace::filmScoring || ! filmWorkspace.isVisible())
        return fail ("selecting a MIDI region does not close Picture");
    selection.selectOnly (restoredTrack);
    timerCallback();
    if (output != File())
    {
        if (output.createDirectory().failed()) return fail ("create screenshot folder");
        for (const auto width : { 1280, 1536 })
        {
            setSize (width, width == 1280 ? 800 : 960);
            FileOutputStream stream (output.getChildFile ("film-scoring-" + String (width) + ".png"));
            if (! stream.openedOk() || ! PNGImageFormat().writeImageToStream (
                    createComponentSnapshot (getLocalBounds()), stream))
                return fail ("render workspace screenshot");
        }
    }
    std::puts ("Film Scoring workspace, frame anchors, project isolation and reload passed.");
    return 0;
}

int StudioView::runInstrumentWorkspaceReview (const File& output)
{
    stopTimer();
    environmentWelcome.dismiss();
    applyAppearance (100, 100, false);
    setSize (1280, 800);
    const auto fail = [] (const char* why)
    {
        std::fprintf (stderr, "Instrument workspace review failed: %s\n", why);
        return 1;
    };
    const auto folder = File::getSpecialLocation (File::tempDirectory).getNonexistentChildFile ("Studio instruments review", {}, false);
    if (folder.createDirectory().failed()) return fail ("create fixture directory");
    const ScopeGuard removeFixtures { [folder] { folder.deleteRecursively(); } };
    auto& devices = engine.getDeviceManager();
    devices.setCpuLimitBeforeMuting (1000);
    auto& hosted = devices.getHostedAudioDeviceInterface();
    hosted.initialise ({ .sampleRate = 48000, .blockSize = 256, .inputChannels = 0, .outputChannels = 2 });
    hosted.prepareToPlay (48000, 256);
    devices.dispatchPendingUpdates();
    const ScopeGuard resetDevice { [&]
    {
        clearSamplerTransport();
        instrumentWorkspace.clear();
        piano.setClip (nullptr);
        selection.deselectAll();
        timeline.setViewedComponent (nullptr);
        editor.reset();
        mixer.setEdit (nullptr);
        resources.setEdit (nullptr);
        channelInspector.setEdit (nullptr);
        inspectorDrawer.setEdit (nullptr);
        stageWindow.reset();
        spatialWorkspace.setEdit (nullptr);
        filmWorkspace.setEdit (nullptr);
        articulation.setContext (nullptr);
        edit.reset();
        devices.deviceManager.closeAudioDevice();
        devices.removeHostedAudioDeviceInterface();
    } };
    const auto session = folder.getChildFile ("Instrument Session.tracktionedit");
    loadProject (session, true);
    if (! edit || ! browser.loadSynth || ! browser.loadSampler) return fail ("prepare instrument project");
    browser.loadSynth ("analog", true);
    auto* synth = dynamic_cast<studio::synth::Plugin*> (instrumentWorkspace.getPlugin());
    if (workspace != Workspace::instrumentEditor || synth == nullptr || instrumentWorkspace.isFloating()
        || synth->windowState->pluginWindow != nullptr)
        return fail ("Synth must open docked through the normal instrument creation workflow");

    auto snapshot = [&] (Component& component, const String& name)
    {
        if (output == File()) return true;
        if (&component == this)
        {
            edit->dispatchPendingUpdatesSynchronously();
            for (int i = 0; editor != nullptr && i < 12 && editor->getVisibleTrackCount() < te::getAudioTracks (*edit).size(); ++i)
                MessageManager::getInstance()->runDispatchLoopUntil (50);
            timerCallback();
        }
        if (output.createDirectory().failed()) return false;
        const auto originalWidth = component.getWidth(), originalHeight = component.getHeight();
        if (name.startsWith ("sampler")) studio::sampler::captureNativeScreen (component, output.getChildFile ("native-" + name + ".png"));
        if (&component == this && (component.getWidth() != originalWidth || component.getHeight() != originalHeight))
            component.setSize (originalWidth, originalHeight);
        FileOutputStream file (output.getChildFile (name + ".png"));
        return file.openedOk() && file.setPosition (0) && file.truncate().wasOk()
            && PNGImageFormat().writeImageToStream (component.createComponentSnapshot (component.getLocalBounds()), file);
    };
    auto* synthEditor = instrumentWorkspace.getEditor();
    setDockMode (DockMode::expanded);
    if (! snapshot (*this, "synth-docked")) return fail ("capture Synth Sound");
    if (! studio::synth::verifyPresetBrowser (*synthEditor, folder.getChildFile ("Workspace User Test.studiosynth")))
        return fail ("factory filters, preset selection, unsaved changes, user preset and Advanced editing");
    synthEditor->restoreView ("0,1");
    if (! snapshot (*this, "synth-preset-browser")) return fail ("capture preset browser");
    synthEditor->restoreView ("1,0");

    juce::AudioBuffer<float> audio (2, 256);
    MidiBuffer midi;
    edit->dispatchPendingUpdatesSynchronously();
    edit->getTransport().ensureContextAllocated (true);
    auto period = [&]
    {
        float level = 0;
        for (int b = 0; b < 20; ++b)
        {
            audio.clear();
            midi.clear();
            hosted.processBlock (audio, midi);
            level = jmax (level, audio.getMagnitude (0, audio.getNumSamples()));
        }
        return level;
    };
    synth->preview (48, 108);
    if (period() < .001f) return fail ("Synth audition through the track signal path");
    instrumentWorkspace.setFloating (true);
    if (! instrumentWorkspace.isFloating() || instrumentWorkspace.getEditor() != synthEditor
        || instrumentWorkspace.getPlugin() != synth || period() < .001f)
        return fail ("Float replaced the editor, instrument, or sounding voice");
    if (! snapshot (*synthEditor->getTopLevelComponent(), "synth-floating")) return fail ("capture floating Synth");
    instrumentWorkspace.setFloating (false);
    if (instrumentWorkspace.isFloating() || workspace != Workspace::instrumentEditor
        || instrumentWorkspace.getEditor() != synthEditor || period() < .001f)
        return fail ("Dock replaced the editor or interrupted playback");
    synth->preview (48, 0);

    const auto synthTrack = synth->getOwnerTrack()->itemID;
    const auto synthId = synth->itemID;
    const auto savedFactory = synth->factoryID();
    browser.loadSampler (true);
    auto* sampler = dynamic_cast<studio::sampler::Plugin*> (instrumentWorkspace.getPlugin());
    if (sampler == nullptr || instrumentWorkspace.isFloating()) return fail ("Sampler must open docked");
    const auto samplerTrack = sampler->getOwnerTrack()->itemID;
    const auto samplerID = sampler->itemID;
    {
        // Exercise the production MIDI print path using two real native
        // instruments in the isolated integration review project.
        using namespace studio::ostinato;
        Pattern source;source.name="Print review";
        source.rows[0].trackId=synthTrack.toString().toStdString();
        source.rows[0].steps[0].enabled=true;source.rows[0].steps[0].gate=500;
        if(!source.addRow())return fail("print review second row");
        source.rows[1].trackId=samplerTrack.toString().toStdString();
        source.rows[1].channel=2;source.rows[1].pitch=72;source.rows[1].steps[1].enabled=true;
        auto* a=trackById(synthTrack);auto* b=trackById(samplerTrack);
        if(!a||!b)return fail("print review tracks");
        const auto countA=a->getClips().size(),countB=b->getClips().size();
        const auto saved=edit->state.getProperty("studioOstinatoPattern");
        const bool hadPattern=edit->state.hasProperty("studioOstinatoPattern");
        edit->state.setProperty("studioOstinatoPattern",String::fromUTF8(encode(source).c_str()),nullptr);
        auto& transport=edit->getTransport();const auto oldPosition=transport.getPosition();
        const auto at=edit->tempoSequence.toTime(te::BeatPosition::fromBeats(8));
        transport.setPosition(at);
        edit->dispatchPendingUpdatesSynchronously();
        te::MidiClip::Ptr printed;int regions=0;
        auto result=printOstinato(source,2,ConductingValues{},printed,regions);
        if(result.failed()){std::fprintf(stderr,"Print review: %s\\n",result.getErrorMessage().toRawUTF8());return fail("production MIDI print");}
        edit->dispatchPendingUpdatesSynchronously();
        if(regions!=2||!printed||a->getClips().size()!=countA+1||b->getClips().size()!=countB+1)
            return fail("print creates two destination regions");
        const auto notes=printed->getSequence().getNotes();
        if(printed->getPosition().getStart()!=at||notes.size()!=2||
           notes[0]->getStartBeat()!=te::BeatPosition()||
           notes[0]->getEndBeat()-notes[0]->getStartBeat()!=te::BeatDuration::fromBeats(.125))
            return fail("print exact beat timing");
        te::MidiClip::Ptr rejected;int rejectedCount=0;
        if(printOstinato(source,2,ConductingValues{},rejected,rejectedCount).wasOk()||rejectedCount!=0)
            return fail("print must reject overlapping destination regions");
        printed=nullptr;
        auto& undo=edit->getUndoManager();
        if(!undo.undo())return fail("print undo");
        edit->dispatchPendingUpdatesSynchronously();
        if(a->getClips().size()!=countA||b->getClips().size()!=countB)return fail("print undo removes both regions");
        if(!undo.redo())return fail("print redo");
        edit->dispatchPendingUpdatesSynchronously();
        if(a->getClips().size()!=countA+1||b->getClips().size()!=countB+1)return fail("print redo restores both regions");
        if(!undo.undo())return fail("clean print fixture");
        edit->dispatchPendingUpdatesSynchronously();
        if(hadPattern)edit->state.setProperty("studioOstinatoPattern",saved,nullptr);
        else edit->state.removeProperty("studioOstinatoPattern",nullptr);
        transport.setPosition(oldPosition);
    }
    const auto makeSample = [&] (const char* name, float frequency)
    {
        const auto sample = folder.getChildFile (name);
        WavAudioFormat wav;
        std::unique_ptr<OutputStream> stream = sample.createOutputStream();
        auto wave = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (16));
        if (! wave) return false;
        juce::AudioBuffer<float> signal (1, 96000);
        for (int t = 0; t < signal.getNumSamples(); ++t)
        {
            const float second = t / 48000.0f;
            const float phase = MathConstants<float>::twoPi * frequency * second;
            const float envelope = jmin (1.0f, second * 380) * std::exp (-second * 1.85f);
            signal.setSample (0, t, envelope * (.46f * std::sin (phase) + .20f * std::sin (phase * 2.0f)));
        }
        if (! wave->writeFromAudioSampleBuffer (signal, 0, signal.getNumSamples())) return false;
        wave.reset();
        return sampler->loadSample (sample).wasOk();
    };
    if (! makeSample ("Studio Keys C4.wav", 261.626f)) return fail ("load sampler fixture");
    {
        // Verify the actual production hosts, not just the designer preview.
        // A pinned control lives in the selected track's right Inspector and a
        // separate top transport strip while the full editor owns its own
        // whole lower workspace. Switching tracks and Track Settings must
        // reclaim these surfaces without reloading the instrument.
        const auto savedDesign = sampler->instrument().design;
        auto design = savedDesign;
        studio::sampler::InstrumentDesignControl control;
        control.id = "host-review-control";
        control.label = "Dynamics";
        control.showFull = control.showDock = control.showTransport = true;
        design.controls.push_back (control);
        if (sampler->editInstrumentDesign (design).failed())
            return fail ("author a pinned sampler control");
        const auto savedInspectorOpen = inspectorOpen;
        const auto savedWidth = getWidth(), savedHeight = getHeight();
        selection.selectOnly (trackById (samplerTrack));
        setInspectorOpen (true, false);
        auto refreshHosts = [&]
        {
            timerCallback();
            timerCallback();
            resized();
        };
        refreshHosts();
        auto* fullEditor = instrumentWorkspace.getEditor();
        if (fullEditor == nullptr || instrumentWorkspace.getPlugin() != sampler)
            return fail ("full sampler editor retained");
        for (auto size : std::array<std::pair<int, int>, 2> {{ {1366, 768}, {1920, 1080} }})
        {
            setSize (size.first, size.second);
            refreshHosts();
            auto* content = fullEditor->getParentComponent();
            if (! inspectorDrawer.verifySamplerDock (sampler)
                || samplerTransportPlugin.get() != sampler || ! samplerTransportView
                || ! samplerTransportView->isVisible() || ! samplerTransportOpen.isVisible()
                || ! topBar.contains (samplerTransportView->getBounds())
                || samplerTransportView->getY() < play.getBottom()
                || samplerTransportView->getBounds().intersects (samplerTransportOpen.getBounds())
                || samplerTransportView->getBounds().intersects (inspectorDrawer.getBounds())
                || samplerTransportView->getBounds().intersects (workspacePanel)
                || content == nullptr || fullEditor != instrumentWorkspace.getEditor()
                || fullEditor->getWidth() != content->getWidth()
                || (instrumentWorkspace.hasDockedHeader() && fullEditor->getHeight() != content->getHeight()))
                return fail ("sampler views occupy three separate production hosts");
            const auto caption = String ("sampler-authored-surfaces-") + String (size.first)
                + "x" + String (size.second);
            if (! snapshot (*this, caption)) return fail ("capture real sampler surfaces");
        }
        inspectorDrawer.toggleInstrumentSurfaceForTest();
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (nullptr)
            || ! inspectorDrawer.areDetailsExpanded() || ! samplerTransportView)
            return fail ("sampler Track Settings fallback and independent transport");
        inspectorDrawer.toggleInstrumentSurfaceForTest();
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (sampler))
            return fail ("return to authored sampler Dock");
        setInspectorOpen (false, false);
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (nullptr) || ! samplerTransportView)
            return fail ("hide dock without removing the transport strip");
        setInspectorOpen (true, false);
        refreshHosts();
        selection.selectOnly (trackById (synthTrack));
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (nullptr) || samplerTransportView)
            return fail ("sampler design does not leak to another selected track");
        selection.selectOnly (trackById (samplerTrack));
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (sampler) || ! samplerTransportView)
            return fail ("authored sampler surfaces follow selected track");
        samplerTransportOpen.onClick();
        if (instrumentWorkspace.getPlugin() != sampler || instrumentWorkspace.getEditor() == nullptr
            || instrumentWorkspace.getEditor()->viewState() != "5")
            return fail ("Open panel still opens the selected sampler Play view");
        if (sampler->editInstrumentDesign (savedDesign).failed())
            return fail ("restore default sampler design");
        refreshHosts();
        if (! inspectorDrawer.verifySamplerDock (nullptr) || samplerTransportView)
            return fail ("unconfigured instruments use the ordinary Inspector");
        setInspectorOpen (savedInspectorOpen, false);
        setSize (savedWidth, savedHeight);
        refreshHosts();
    }
    instrumentWorkspace.getEditor()->restoreView ("0");
    edit->dispatchPendingUpdatesSynchronously();
    edit->getTransport().ensureContextAllocated (true);
    sampler->preview (1, 1, 60, 100);
    if (period() < .001f) return fail ("Sampler audition after opening its editor");
    if (! snapshot (*this, "sampler-docked")) return fail ("capture docked Sampler");
    instrumentWorkspace.setFloating (true);
    if (period() < .001f || ! snapshot (*instrumentWorkspace.getEditor()->getTopLevelComponent(), "sampler-floating"))
        return fail ("floating Sampler must keep sounding");
    instrumentWorkspace.setFloating (false);
    sampler->preview (1, 1, 60, 0);
    if (! makeSample ("Studio Keys C5.wav", 523.252f)) return fail ("load second sampler zone");
    auto lowZone = sampler->instrument().zones[0].mapping;
    lowZone.high = 65;
    lowZone.loop = true;
    lowZone.loopStart = 15000;
    lowZone.loopEnd = 62000;
    sampler->editZone (0, lowZone);
    auto highZone = sampler->instrument().zones[1].mapping;
    highZone.root = 72;
    highZone.low = 66;
    sampler->editZone (1, highZone);
    instrumentWorkspace.getEditor()->restoreView ("1");
    if (! snapshot (*this, "sampler-mapping")) return fail ("capture mapping");
    instrumentWorkspace.getEditor()->restoreView ("2");
    if (! snapshot (*this, "sampler-loops")) return fail ("capture loops");

    // Build real sampler articulations, then compose while following violin/horn tracks.
    auto violinModel = sampler->instrument(); violinModel.name = "Synthetic Violin"; violinModel.groups.clear();
    violinModel.zones.push_back (violinModel.zones[0]);
    const StringArray violinNames { "Sustain", "Staccato", "Pizzicato" };
    for (int i = 0; i < 3; ++i)
    {
        studio::sampler::InstrumentGroup g { i, violinNames[i] };
        g.playback.id = i; g.playback.trigger = studio::sampler::GroupTrigger::keyswitch; g.playback.key = 24 + i;
        violinModel.groups.push_back (g);
        auto& z = violinModel.zones[static_cast<std::size_t> (i)]; z.folder = i;
        z.mapping.low = 48; z.mapping.high = 84; z.mapping.oneShot = i != 0;
        if (i) { z.mapping.loop = false; z.mapping.end = i == 1 ? 12000 : 8000; }
    }
    sampler->commitImport (violinModel); sampler->getOwnerTrack()->setName ("Violin");
    auto hornTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (! hornTrack) return fail ("create French horn track");
    hornTrack->setName ("French Horn"); hornTrack->getOutput().setOutputToDefaultDevice (false);
    auto hornPlugin = edit->getPluginCache().createNewPlugin (studio::sampler::Plugin::xmlTypeName, {});
    hornTrack->pluginList.insertPlugin (hornPlugin, 0, nullptr);
    auto* hornSampler = dynamic_cast<studio::sampler::Plugin*> (hornPlugin.get());
    if (! hornSampler) return fail ("create native horn sampler");
    auto hornModel = violinModel; hornModel.name = "Synthetic French Horn";
    const StringArray hornNames { "Sustain", "Marcato", "Stopped" };
    for (int i = 0; i < 3; ++i) { hornModel.groups[static_cast<std::size_t> (i)].name = hornNames[i]; hornModel.groups[static_cast<std::size_t> (i)].playback.key = 36 + i; }
    hornSampler->commitImport (hornModel);
    edit->dispatchPendingUpdatesSynchronously(); edit->getTransport().ensureContextAllocated (true);
    auto* violinTrack = dynamic_cast<te::AudioTrack*> (sampler->getOwnerTrack());
    auto articulationFx=edit->getPluginCache().createNewPlugin(studio::fx::id(studio::fx::Kind::compressor),{});
    if(!articulationFx||studio::isInstrumentPlugin(*articulationFx))return fail("U2.4.1 native effect must not be classified as instrument");
    violinTrack->pluginList.insertPlugin(articulationFx,violinTrack->pluginList.indexOf(violinTrack->getVolumePlugin()),nullptr);
    articulationFx=nullptr;
    edit->dispatchPendingUpdatesSynchronously(); edit->getTransport().ensureContextAllocated(true);
    if(studio::findInstrument(*violinTrack)!=sampler)return fail("U2.4.1 instrument discovery with native effect");
    auto phrase = violinTrack->insertMIDIClip ("Violin articulations", { 0_tp, 2_tp }, nullptr);
    if (! phrase) return fail ("create violin phrase");
    const auto phraseId = phrase->itemID;
    phrase->setMidiChannel (te::MidiChannel (1));
    {
        auto test=violinTrack->insertMIDIClip("Note articulation fixture",{3_tp,5_tp},nullptr);
        if(!test)return fail("create per-note articulation fixture");
        test->setMidiChannel(te::MidiChannel(1));
        auto* note=test->getSequence().addNote(60,te::BeatPosition::fromBeats(.5),te::BeatDuration::fromBeats(.25),100,0,nullptr);
        const auto maps=studio::noteart::mappings(*test);
        if(!note||maps.size()!=3)return fail("per-note native mappings with FX1 insert");
        const auto aliases=sampler->keyboardSwitchNames(1);
        if(aliases[0]!="Sustain"||aliases[1]!="Staccato"||aliases[2]!="Pizzicato")return fail("U2.4.1 C-1 native articulation aliases with FX1 insert");
        studio::noteart::assign(note->state,&maps[2],nullptr);
        if(studio::noteart::rebuild(*test,nullptr).failed())return fail("compile per-note switch");
        int switches=0;
        for(auto* n:test->getSequence().getNotes())
            if(studio::noteart::generated(n->state)){
                ++switches;if(n->getNoteNumber()!=26||n->getStartBeat()!=note->getStartBeat())return fail("switch shares note onset");
            }
        if(switches!=1||studio::noteart::label(note->state)!="Pizzicato")return fail("stored note articulation");
        note->setStartAndLength(te::BeatPosition(),note->getLengthBeats(),nullptr);
        if(studio::noteart::rebuild(*test,nullptr).failed())return fail("first-beat articulation needs no lead-in");
        for(auto* n:test->getSequence().getNotes())
            if(studio::noteart::generated(n->state)&&n->getStartBeat()!=te::BeatPosition())return fail("first-beat switch position");
        note->setStartAndLength(te::BeatPosition::fromBeats(.75),note->getLengthBeats(),nullptr);
        if(studio::noteart::rebuild(*test,nullptr).failed())return fail("move assigned note");
        for(auto* n:test->getSequence().getNotes())
            if(studio::noteart::generated(n->state)&&n->getStartBeat().inBeats()<.7)return fail("switch follows note move");
        auto* conflict=test->getSequence().addNote(62,note->getStartBeat(),note->getLengthBeats(),100,0,nullptr);
        if(!conflict)return fail("create simultaneous conflict");
        studio::noteart::assign(conflict->state,&maps[0],nullptr);
        if(studio::noteart::rebuild(*test,nullptr).wasOk())return fail("reject simultaneous conflicting articulations");
        test->getSequence().removeNote(*conflict,nullptr);
        studio::noteart::assign(note->state,nullptr,nullptr);
        if(studio::noteart::rebuild(*test,nullptr).failed()||test->getSequence().getNumNotes()!=1)return fail("clear generated switch");
        test->removeFromParent();
    }
    showWorkspace (Workspace::closed); selection.selectOnly (violinTrack);
    articulation.refresh (violinTrack, phrase.get(), true);
    if (! articulation.selectReviewMapping ("Pizzicato")) return fail ("native violin mappings follow selected track");
    period();
    if (sampler->activeKeyswitch (1) != 26) return fail ("strip must deliver the verified violin keyswitch to the audio engine");
    if (sampler->activeKeyswitch (2) != 26 || sampler->activeKeyswitch (16) != 26)
        return fail ("omni native UI articulation must reach other MIDI channels");
    articulation.writeForDrawnNote (*phrase, te::BeatPosition::fromBeats (.5), 60);
    phrase->getSequence().addNote (60, te::BeatPosition::fromBeats (.5), te::BeatDuration::fromBeats (.25), 100, 0, nullptr);
    bool hasSwitch = false;
    for (const auto* n : phrase->getSequence().getNotes()) if (n->getNoteNumber() == 26) hasSwitch = true;
    if (! hasSwitch) return fail ("Piano Roll workflow inserts verified native keyswitch");
    if (! snapshot (articulationStrip, "sampler-violin-strip-closeup") || ! snapshot (*this, "sampler-violin-articulation-strip")) return fail ("capture native violin strip");
    articulationStrip.onManage();
    if (instrumentWorkspace.getPlugin() != sampler || instrumentWorkspace.getEditor()->viewState() != "4") return fail ("strip Mappings opens native group assignments");
    if (! snapshot (*this, "sampler-native-group-editor")) return fail ("capture articulation assignments");
    showWorkspace (Workspace::closed);
    edit->dispatchPendingUpdatesSynchronously();
    MessageManager::getInstance()->runDispatchLoopUntil (100);
    edit->getTransport().ensureContextAllocated (true);
    sampler->reset();
    period();
    if (sampler->activeKeyswitch (1) != -1) return fail ("reset clears the live keyswitch before clip playback");
    edit->getTransport().setPosition (0_tp); edit->getTransport().play (false);
    float phrasePeak = 0;
    for (int i = 0; i < 30 && (phrasePeak < .001f || sampler->activeKeyswitch (1) != 26); ++i)
        phrasePeak = jmax (phrasePeak, period());
    if (phrasePeak < .001f || sampler->activeKeyswitch (1) != 26) return fail ("clip playback applies its stored keyswitch and sounds");
    if (! edit->getTransport().isPlaying() || ! articulation.selectReviewMapping ("Sustain")) return fail ("select a new native articulation during playback");
    period();
    if (sampler->activeKeyswitch (1) != 24) return fail ("live articulation reaches the engine during playback");
    edit->getTransport().setPosition (1.5_tp, 1.5_tp);
    period();
    if (sampler->resourceSnapshot().activeVoices.value_or (1) != 0) return fail ("seeking beyond the phrase clears native sampler voices");
    edit->getTransport().stop (false, false);
    period();
    if (sampler->activeKeyswitch (1) != -1 || sampler->resourceSnapshot().activeVoices.value_or (1) != 0)
        return fail ("stopping clears the sampler's latched articulation and voices");
    if (! articulation.selectReviewMapping ("Pizzicato")) return fail ("restore the selected violin articulation for track switching");
    selection.selectOnly (hornTrack.get()); articulation.refresh (hornTrack.get(), nullptr, true);
    if (! articulation.selectReviewMapping ("Marcato") || articulation.reviewActiveName() != "Marcato"
        || ! snapshot (articulationStrip, "sampler-horn-strip-closeup") || ! snapshot (*this, "sampler-horn-articulation-strip")) return fail ("horn strip follows actual horn instrument");
    period();
    if (hornSampler->activeKeyswitch (1) != 37) return fail ("strip must deliver the verified horn keyswitch to the audio engine");
    hornSampler->preview (1, 1, 60, 100);
    if (period() < .001f) return fail ("horn articulation must audition");
    hornSampler->preview (1, 1, 60, 0); hornSampler->reset(); period();
    selection.selectOnly (violinTrack); articulation.refresh (violinTrack, phrase.get(), true);
    if (articulation.reviewActiveName() != "Pizzicato") return fail ("violin articulation retained after following horn");
    showWorkspace (Workspace::instrumentEditor); instrumentWorkspace.updateSelection (violinTrack, te::getAudioTracks (*edit), true);
    instrumentWorkspace.getEditor()->restoreView ("2");
    phrase = nullptr; hornPlugin = nullptr; hornTrack = nullptr;

    for (const auto scale : studio::AppearanceMetrics::interfaceOptions)
        for (const auto text : studio::AppearanceMetrics::textOptions)
        {
            setSize (1024, 640);
            applyAppearance (scale, text, false);
            setDockMode (DockMode::split);
            if (! workspaceViewport.isVisible() || workspaceDivider.getBounds().isEmpty()
                || instrumentWorkspace.getEditor()->getHeight() < instrumentWorkspace.getEditor()->minimumDockHeight())
                return fail ("Instrument editor must remain scrollable at each appearance setting");
        }

    selection.selectOnly (trackById (synthTrack));
    instrumentWorkspace.updateSelection (trackById (synthTrack), te::getAudioTracks (*edit), true);
    if (instrumentWorkspace.getPlugin() != synth || instrumentWorkspace.getEditor()->viewState() != "1,0"
        || synth->factoryID() != savedFactory)
        return fail ("selecting another track must recover its instrument and editor page");
    selection.selectOnly (trackById (samplerTrack));
    instrumentWorkspace.updateSelection (trackById (samplerTrack), te::getAudioTracks (*edit), true);
    if (instrumentWorkspace.getPlugin() != sampler || instrumentWorkspace.getEditor()->viewState() != "2"
        || sampler->instrument().zones.empty())
        return fail ("track switching must retain sampler source and loop page");

    applyAppearance (100, 100, false);
    setDockMode (DockMode::expanded);
    instrumentWorkspace.setFloating (true);
    auto* floatingEditor = instrumentWorkspace.getEditor();
    auto* floatingWindow = floatingEditor->getTopLevelComponent();
    floatingWindow->setSize (440, 340);
    applyAppearance (175, 130, false);
    if (floatingEditor->getHeight() < floatingEditor->minimumDockHeight())
        return fail ("floating editor must scroll in a compact window with enlarged text");
    applyAppearance (100, 100, false);
    if (! te::EditFileOperations (*edit).writeToFile (session, false)) return fail ("save native instruments");
    const auto generation = projectGeneration;
    {
        // Exercise the same prepared-XML Edit construction path as the
        // interactive open, not just the legacy synchronous fixture load.
        studio::sampler::ProjectSamplePreparation prepared;
        std::atomic<bool> cancelled{false};
        if(prepared.prepare(session,folder.getChildFile("unused-catalog.xml"),cancelled).failed()
            ||!prepared.matchesProject(session)||prepared.progress().total<2)
            return fail("prepare saved native instrument project");
        const auto counts=prepared.progress();
        studio::sampler::ScopedProjectSamplePreparation reuse(&prepared);
        loadProject(session,false,std::nullopt,File(),true,prepared.projectDocument());
        if(prepared.reusedCount()!=counts.total)
            return fail("prepared project must reuse every native sampler state");
    }
    auto* restored = dynamic_cast<studio::sampler::Plugin*> (instrumentWorkspace.getPlugin());
    if (projectGeneration != generation + 1 || restored == nullptr || restored->itemID != samplerID
        || restored->instrument().zones.size() != 3 || restored->instrument().groups.size() != 3
        || restored->instrument().groups[2].playback.key != 26 || ! restored->instrument().zones[0].mapping.loop
        || ! instrumentWorkspace.isFloating() || dockMode != DockMode::expanded
        || instrumentWorkspace.getEditor()->viewState() != "2" || te::findPluginForID (*edit, synthId) == nullptr)
        return fail ("reopen with the selected editor, layout, page and both instruments intact");
    auto* restoredPhrase = dynamic_cast<te::MidiClip*> (te::findClipForID (*edit, phraseId));
    if (restoredPhrase == nullptr || restoredPhrase->getMidiChannel().getChannelNumber() != 1)
        return fail ("reopened project retains the channel-1 phrase");
    const auto restoredNotes = restoredPhrase->getSequence().getNotes();
    if (std::none_of (restoredNotes.begin(), restoredNotes.end(), [] (const auto* note) { return note->getNoteNumber() == 26; }))
        return fail ("reopened phrase retains the composed keyswitch");
    setSize (1280, 800);
    instrumentWorkspace.setFloating (false);
    if (! snapshot (*this, "sampler-reopened-1280x800")) return fail ("capture reopened sampler");
    showWorkspace (Workspace::closed);
    if (! performance.isVisible() || ! snapshot (*this, "sampler-performance-1280x800")) return fail ("compact Performance without detailed editor");
    restored->deleteFromParent();
    instrumentWorkspace.updateSelection (selectedTrack(), te::getAudioTracks (*edit), true);
    if (instrumentWorkspace.getPlugin() != nullptr || instrumentWorkspace.isFloating())
        return fail ("deleting an instrument must discard its editor and floating window");
    loadProject (folder.getChildFile ("Another Project.tracktionedit"), true);
    if (instrumentWorkspace.getEditor() != nullptr || instrumentWorkspace.isFloating())
        return fail ("switching projects must clear the editor");
    // Real replacement path on a disposable project, not a mock catalogue.
    browser.loadSynth ("analog", true);
    auto* replacementTrack = workflowTrack();
    if (replacementTrack == nullptr || dynamic_cast<studio::synth::Plugin*> (studio::findInstrument (*replacementTrack)) == nullptr)
        return fail ("prepare replacement fixture");
    const auto replacementId = replacementTrack->itemID;
    const auto trackCount = te::getAudioTracks (*edit).size();
    const auto before = studio::findInstrument (*replacementTrack)->itemID;
    auto replacementClip = replacementTrack->insertMIDIClip ("Keep phrase",
        { te::TimePosition::fromSeconds (0), te::TimePosition::fromSeconds (2) }, nullptr);
    auto effect = edit->getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {});
    if (replacementClip == nullptr || effect == nullptr) return fail ("prepare clip and effect");
    const auto clipId = replacementClip->itemID;
    replacementTrack->pluginList.insertPlugin (effect, 1, nullptr);
    const auto effectId = effect->itemID;
    setLibraryOpen (true);
    browser.loadSampler (false);
    auto* currentTrack = trackById (replacementId);
    if (currentTrack == nullptr || te::getAudioTracks (*edit).size() != trackCount
        || dynamic_cast<studio::sampler::Plugin*> (studio::findInstrument (*currentTrack)) == nullptr
        || te::findPluginForID (*edit, before) != nullptr || te::findPluginForID (*edit, effectId) == nullptr
        || te::findClipForID (*edit, clipId) == nullptr)
        return fail ("replace instrument without losing track, MIDI or effects");
    replacementClip = nullptr; effect = nullptr;
    setLibraryOpen (false);
    // Hardware correction coverage through the production Studio dock, not a standalone editor rectangle.
    edit->getTransport().stop(false,false);
    browser.loadSynth("obsidian",true);
    auto* obsidian=dynamic_cast<studio::obsidian::Plugin*>(instrumentWorkspace.getPlugin());
    if(!obsidian||workspace!=Workspace::instrumentEditor)return fail("Obsidian browser insertion into native workspace");
    auto* obsidianEditor=instrumentWorkspace.getEditor();
    for(int theme:{studio::themes::deepBlackIndex,studio::themes::graphiteIndex}){
        studio::installTheme(theme);
        for(int text:{100,130}){
            applyAppearance(100,text,false);
            for(auto dimensions:{Point<int>(1024,640),Point<int>(1280,800)}){
                if(auto* window=dynamic_cast<DocumentWindow*>(getTopLevelComponent()))window->setContentComponentSize(dimensions.x,dimensions.y);
                setSize(dimensions.x,dimensions.y);
                for(auto mode:{DockMode::compact,DockMode::split,DockMode::expanded}){
                    setDockMode(mode);instrumentWorkspace.appearanceChanged();
                    // Compact is Studio's intentional collapsed header, not a small open editor.
                    if(instrumentWorkspace.getEditor()!=obsidianEditor||instrumentWorkspace.getPlugin()!=obsidian||obsidianEditor->isShowing()!=(mode!=DockMode::compact))return fail("Obsidian dock identity/visibility");
                    if(mode!=DockMode::compact)for(auto* child:obsidianEditor->getChildren())if(auto* key=dynamic_cast<MidiKeyboardComponent*>(child))
                        if(!obsidianEditor->getLocalBounds().contains(key->getBounds())||key->getHeight()<40
                            ||!workspaceViewport.getLocalBounds().contains(workspaceViewport.getLocalArea(key,key->getLocalBounds())))return fail("Obsidian production dock keyboard clipped");
                    if(!snapshot(*this,"obsidian-studio-"+String(dimensions.x)+"-text"+String(text)+"-theme"+String(theme)+"-dock"+String(int(mode))))return fail("Obsidian Studio layout capture");
                }
            }
        }
    }
    if(obsidian->selectFactory(1).failed())return fail("Obsidian Organic factory");
    obsidian->preview(48,100);edit->dispatchPendingUpdatesSynchronously();edit->getTransport().ensureContextAllocated(true);
    if(period()<.00001f)return fail("Obsidian track audio");
    instrumentWorkspace.setFloating(true);
    if(!instrumentWorkspace.isFloating()||instrumentWorkspace.getEditor()!=obsidianEditor||period()<.00001f)return fail("Obsidian float interrupted audio or identity");
    if(!snapshot(*obsidianEditor->getTopLevelComponent(),"obsidian-studio-floating"))return fail("Obsidian Studio floating capture");
    instrumentWorkspace.setFloating(false);obsidian->preview(48,0);
    if(instrumentWorkspace.isFloating()||instrumentWorkspace.getEditor()!=obsidianEditor)return fail("Obsidian production redock");
    applyAppearance(100,100,false);
    std::puts ("Native instrument workspace, playback, preset browser, appearance, restoration and replacement passed.");
    return 0;
}

int StudioView::runNativeProjectReview()
{
    environmentWelcome.dismiss();
    const auto root = File::getSpecialLocation (File::tempDirectory).getChildFile ("studio-project-" + Uuid().toString());
    const auto fail = [] (const char* reason) { std::fprintf (stderr, "Native project review: %s\n", reason); return 1; };
    if (root.createDirectory().failed()) return fail ("create fixture root");
    // Keep the fixture on failure for diagnosis, remove only after successful close.
    const auto package = nativeProjectDestination (root.getChildFile ("Chamber Project.tracktionedit.studio"));
    if (package != root.getChildFile ("Chamber Project.studio")
        || nativeProjectDestination (root.getChildFile ("Cue 1.2")) != root.getChildFile ("Cue 1.2.studio")
        || nativeProjectDestination (File()) != File()) return fail ("normalize native project destination");
    loadProject (package, true, studio::environments::TemplateId::chamber);
    if (! edit || projectDocument != package || projectFile != package.getChildFile ("Project/Session.tracktionedit")
        || ! projectPackage::inspect (projectPath (package))) return fail ("create actual package");
    auto tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || activeActivity != studio::Activity::compose) return fail ("factory template");
    auto midi = tracks[0]->insertMIDIClip ("Phrase", { 0_tp, 2_tp }, nullptr);
    if (! midi) return fail ("insert MIDI");
    midi->getSequence().addNote (60, 0_bp, 1_bd, 100, 0, nullptr);
    auto& behaviour = engine.getEngineBehaviour();
    const auto media = behaviour.getFileForNewAudioRecording (*tracks[1], ".wav");
    const auto second = behaviour.getFileForNewAudioRecording (*tracks[1], ".wav");
    if (media.getParentDirectory() != package.getChildFile ("Audio") || media == second)
        return fail ("recording destination");
    {
        WavAudioFormat wav;
        std::unique_ptr<OutputStream> stream = media.createOutputStream();
        auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (48000)
            .withNumChannels (1).withBitsPerSample (16));
        AudioBuffer<float> signal (1, 4800);
        signal.clear();
        if (! writer || ! writer->writeFromAudioSampleBuffer (signal, 0, signal.getNumSamples())) return fail ("write audio fixture");
    }
    auto wave = tracks[1]->insertWaveClip ("Recorded fixture", media, { { 0_tp, 0.1_tp }, {} }, false);
    if (! wave) return fail ("insert audio");
    const auto source = wave->state[te::IDs::source].toString();
    if (File::isAbsolutePath (source)) return fail ("owned audio must be relative");

    // Exercise the arrangement-to-dock callback used by a region double-click.
    const auto waveId = wave->itemID;
    const auto wavePath = wave->getOriginalFile();
    const auto originalHash = SHA256 (wavePath);
    const auto command = [this, waveId] (StudioAudioEditor::Command value, te::TimeRange range)
    {
        performAudioEditorCommand (value, waveId, range);
    };
    editor->getEditViewState().openStudioAudioEditor (waveId);
    if (workspace != Workspace::audioEditor || ! audioEditor.isVisible() || ! selection.isSelected (wave.get()))
        return fail ("open Audio Editor from arrangement region");
    setDockMode (DockMode::compact);
    if (audioEditor.isVisible()) return fail ("collapse Audio Editor");
    setDockMode (DockMode::expanded);
    if (! audioEditor.isVisible()) return fail ("expand Audio Editor");

    const auto time = [] (int frame) { return te::TimePosition::fromSeconds (frame / 48000.0); };
    const auto close = [] (double a, double b) { return std::abs (a - b) < 1e-9; };
    command (StudioAudioEditor::Command::seek, { time (1001), time (1001) });
    if (! close (edit->getTransport().getPosition().inSeconds(), time (1001).inSeconds()))
        return fail ("sample-accurate seek from Audio Editor");
    command (StudioAudioEditor::Command::copyRange, { time (1001), time (2999) });
    if (regionClipboard.size() != 1 || tracks[1]->getClips().size() != 1)
        return fail ("copy range without modifying source region");
    {
        const auto& state = regionClipboard.front().copy.getState();
        if (! close (double (state[te::IDs::start]), time (1001).inSeconds())
            || ! close (double (state[te::IDs::offset]), time (1001).inSeconds())
            || ! close (double (state[te::IDs::length]), (time (2999) - time (1001)).inSeconds()))
            return fail ("clipboard range preserves source alignment");
    }
    regionClipboard.clear(); audioRangeClipboard = false;
    command (StudioAudioEditor::Command::cutRange, { time (1001), time (2999) });
    if (! audioRangeClipboard || regionClipboard.size() != 1 || tracks[1]->getClips().size() != 2
        || ! close (wave->getPosition().getEnd().inSeconds(), time (1001).inSeconds()))
        return fail ("cut interior audio range and retain clipboard");
    edit->undo();
    if (tracks[1]->getClips().size() != 1 || ! close (wave->getPosition().getEnd().inSeconds(), 0.1))
        return fail ("undo audio cut in one transaction");
    openAudioEditor (waveId);
    edit->getTransport().setPosition (time (4800));
    command (StudioAudioEditor::Command::pasteRange, { time (0), time (0) });
    auto* pastedRange = selection.getItemsOfType<te::WaveAudioClip>().getFirst();
    if (tracks[1]->getClips().size() != 2 || pastedRange == nullptr || pastedRange == wave.get()
        || ! close (pastedRange->getPosition().getStart().inSeconds(), 0.1)
        || ! close (pastedRange->getPosition().getOffset().inSeconds(), time (1001).inSeconds())
        || ! close (pastedRange->getPosition().getLength().inSeconds(), (time (2999)-time (1001)).inSeconds())
        || pastedRange->getOriginalFile() != wavePath)
        return fail ("paste audio range at playhead retains source alignment");
    edit->undo();
    if (tracks[1]->getClips().size() != 1) return fail ("undo audio range paste");
    openAudioEditor (waveId);
    regionClipboard.clear(); audioRangeClipboard = false;
    const float initialGain = wave->getGainDB();
    command (StudioAudioEditor::Command::gainDown, { time (0), time (0) });
    if (! close (wave->getGainDB(), juce::jmax (-100.0f, initialGain - 3.0f)))
        return fail ("audio clip gain");
    edit->undo();
    if (! close (wave->getGainDB(), initialGain)) return fail ("undo audio clip gain");
    edit->redo();
    if (! close (wave->getGainDB(), juce::jmax (-100.0f, initialGain - 3.0f)))
        return fail ("redo audio clip gain");
    edit->undo();
    command (StudioAudioEditor::Command::fadeInRange, { time (0), time (1001) });
    if (! close (wave->getFadeIn().inSeconds(), time (1001).inSeconds()))
        return fail ("range based fade in");
    edit->undo();
    if (wave->getFadeIn() != 0_td) return fail ("undo audio fade");
    command (StudioAudioEditor::Command::edgeFades, { time (0), time (0) });
    if (! close (wave->getFadeIn().inSeconds(), 0.03) || ! close (wave->getFadeOut().inSeconds(), 0.03))
        return fail ("short manual edge fades");
    const auto originalCurve = wave->getFadeInType();
    command (StudioAudioEditor::Command::fadeSCurve, { time (0), time (0) });
    if (wave->getFadeInType() != te::AudioFadeCurve::sCurve || wave->getFadeOutType() != te::AudioFadeCurve::sCurve)
        return fail ("native fade curves");
    edit->undo();
    if (wave->getFadeInType() != originalCurve) return fail ("undo fade curve");
    const auto originalOutCurve = wave->getFadeOutType();
    command (StudioAudioEditor::Command::fadeInConcave, { time (0), time (0) });
    if (wave->getFadeInType() != te::AudioFadeCurve::concave || wave->getFadeOutType() != originalOutCurve)
        return fail ("fade-in curve leaves fade-out unchanged");
    command (StudioAudioEditor::Command::fadeOutConvex, { time (0), time (0) });
    if (wave->getFadeOutType() != te::AudioFadeCurve::convex || wave->getFadeInType() != te::AudioFadeCurve::concave)
        return fail ("independent native edge curves");
    edit->undo();
    if (wave->getFadeOutType() != originalOutCurve || wave->getFadeInType() != te::AudioFadeCurve::concave)
        return fail ("undo one fade edge independently");
    edit->redo();
    if (wave->getFadeOutType() != te::AudioFadeCurve::convex) return fail ("redo fade-out curve");
    edit->undo();
    edit->undo();
    if (wave->getFadeInType() != originalCurve) return fail ("undo independent fade-in curve");
    command (StudioAudioEditor::Command::clearFades, { time (0), time (0) });
    if (wave->getFadeIn() != 0_td || wave->getFadeOut() != 0_td || SHA256 (wavePath) != originalHash)
        return fail ("clear fades without changing source media");
    command (StudioAudioEditor::Command::splitRange, { time (1001), time (2999) });
    if (tracks[1]->getClips().size() != 3) return fail ("split at both sample boundaries");
    const auto* middle = selection.getItemsOfType<te::WaveAudioClip>().getFirst();
    if (middle == nullptr || middle->getOriginalFile() != media
        || ! close (middle->getPosition().getStart().inSeconds(), time (1001).inSeconds())
        || ! close (middle->getPosition().getEnd().inSeconds(), time (2999).inSeconds())
        || ! close (middle->getPosition().getOffset().inSeconds(), time (1001).inSeconds()))
        return fail ("split preserves timing, source and offset");
    edit->undo();
    if (tracks[1]->getClips().size() != 1) return fail ("undo both audio splits in one transaction");
    openAudioEditor (waveId);
    command (StudioAudioEditor::Command::deleteRange, { time (1001), time (2999) });
    if (tracks[1]->getClips().size() != 2
        || ! close (wave->getPosition().getEnd().inSeconds(), time (1001).inSeconds()))
        return fail ("delete interior audio range leaves a gap");
    const auto* right = selection.getItemsOfType<te::WaveAudioClip>().getFirst();
    if (right == nullptr || right->getOriginalFile() != media
        || ! close (right->getPosition().getStart().inSeconds(), time (2999).inSeconds())
        || ! close (right->getPosition().getOffset().inSeconds(), time (2999).inSeconds()))
        return fail ("deleting audio range preserves the right side's timing and offset");
    edit->undo();
    if (tracks[1]->getClips().size() != 1) return fail ("undo audio range deletion in one transaction");
    openAudioEditor (waveId);
    command (StudioAudioEditor::Command::trimRange, { time (1001), time (2999) });
    if (! close (wave->getPosition().getOffset().inSeconds(), time (1001).inSeconds()))
        return fail ("trim preserves source alignment");
    const auto beforeSlip = wave->getPosition();
    command (StudioAudioEditor::Command::slipLater, { time (1001), time (1001) });
    if (wave->getPosition().time != beforeSlip.time
        || ! close (wave->getPosition().getOffset().inSeconds(), time (1002).inSeconds()))
        return fail ("sample slip preserves region placement");
    edit->undo();
    if (! close (wave->getPosition().getOffset().inSeconds(), time (1001).inSeconds()))
        return fail ("undo sample slip");
    edit->undo();
    if (! close (wave->getPosition().getEnd().inSeconds(), 0.1)) return fail ("undo audio trim");
    edit->redo();
    if (! close (wave->getPosition().getEnd().inSeconds(), time (2999).inSeconds())
        || SHA256 (wavePath) != originalHash)
        return fail ("redo audio trim without writing to the source");
    command (StudioAudioEditor::Command::fadeInConcave, { time (1001), time (1001) });
    command (StudioAudioEditor::Command::fadeOutConvex, { time (1001), time (1001) });
    for (int i = 0; i < 3; ++i)
    {
        auto saved = std::make_shared<std::optional<bool>>();
        save ([saved] (bool ok) { *saved = ok; });
        // save() posts completion to the message thread; wait only in test code.
        for (int j = 0; j < 100 && ! saved->has_value(); ++j)
            MessageManager::getInstance()->runDispatchLoopUntil (10);
        if (! saved->value_or (false)) return fail ("repeat save");
    }
    midi = nullptr;
    wave = nullptr;
    loadProject (package, false);
    if (! edit || projectDocument != package) return fail ("reopen package");
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || tracks[0]->getClips().size() != 1 || tracks[1]->getClips().size() != 1)
        return fail ("reopen tracks and clips");
    auto notes = dynamic_cast<te::MidiClip*> (tracks[0]->getClips()[0]);
    auto audio = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips()[0]);
    if (! notes || notes->getSequence().getNotes().size() != 1 || ! audio || audio->getOriginalFile() != media
        || ! close (audio->getPosition().getStart().inSeconds(), time (1001).inSeconds())
        || ! close (audio->getPosition().getEnd().inSeconds(), time (2999).inSeconds())
        || ! close (audio->getPosition().getOffset().inSeconds(), time (1001).inSeconds())
        || audio->getFadeInType() != te::AudioFadeCurve::concave
        || audio->getFadeOutType() != te::AudioFadeCurve::convex)
        return fail ("MIDI and edited audio timing persisted");

    {
        using namespace studio::audio;
        const auto fixture = root.getChildFile ("Four-channel test.wav");
        {
            WavAudioFormat wav;
            std::unique_ptr<OutputStream> stream = fixture.createOutputStream();
            auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (96000)
                .withNumChannels (4).withBitsPerSample (24));
            AudioBuffer<float> signal (4, 960);
            signal.clear();
            signal.setSample (0, 100, -0.25f);
            signal.setSample (1, 100, 0.5f);
            signal.setSample (2, 100, -0.625f);
            signal.setSample (3, 100, 0.875f);
            if (! writer || ! writer->writeFromAudioSampleBuffer (signal, 0, signal.getNumSamples()))
                return fail ("write multichannel waveform fixture");
        }
        ThreadPool pool (1);
        WaveformRequest waveformRequest;
        const auto awaitResult = [&]
        {
            for (int i = 0; i < 500; ++i)
            {
                auto result = waveformRequest.result();
                if (result.status != WaveformResult::Status::loading) return result;
                Thread::sleep (2);
            }
            return waveformRequest.result();
        };
        waveformRequest.start (pool, fixture, { 95, 105 });
        const auto result = awaitResult();
        if (result.status != WaveformResult::Status::ready || result.channels != 4 || result.frames != 960
            || result.sampleRate != 96000 || result.bits != 24 || result.envelope == nullptr
            || result.envelope->frames != FrameRange { 95, 105 } || result.envelope->stride != 1)
            return fail ("background decode preserves multichannel metadata and viewport bounds");
        for (int channel = 0; channel < 4; ++channel)
        {
            constexpr float samples[] { -0.25f, 0.5f, -0.625f, 0.875f };
            const auto peak = result.envelope->query (channel, { 100, 101 });
            if (std::abs (peak.high - samples[channel]) > 1e-6f || peak.high != peak.low)
                return fail ("exact decoded sample in each channel");
        }
        const auto fixtureHash = SHA256 (fixture);
        waveformRequest.start (pool, fixture, { 95, 105 }, WaveformRequest::Purpose::levels);
        const auto analysed = awaitResult();
        if (analysed.status != WaveformResult::Status::ready || analysed.levels == nullptr
            || analysed.envelope != nullptr || analysed.analysedRange != FrameRange { 95, 105 }
            || analysed.levels->channels.size() != 4)
            return fail ("bounded source range level analysis without waveform allocation");
        for (int channel = 0; channel < 4; ++channel)
        {
            constexpr double peaks[] { 0.25, 0.5, 0.625, 0.875 };
            const auto& levels = analysed.levels->channels[(std::size_t) channel];
            if (levels.samples != 10 || levels.nonFinite != 0
                || std::abs (levels.peak - peaks[channel]) > 1e-6
                || std::abs (levels.rms() - peaks[channel] / std::sqrt (10.0)) > 1e-6)
                return fail ("per-channel decoded peak/RMS calibration and half-open range");
        }
        waveformRequest.start (pool, fixture, { 200, 400 }, WaveformRequest::Purpose::levels);
        const auto silence = awaitResult();
        if (silence.levels == nullptr || silence.levels->channels[0].peak != 0)
            return fail ("level analysis excludes samples outside its range");
        waveformRequest.start (pool, fixture, { 1000, 2000 }, WaveformRequest::Purpose::levels);
        if (awaitResult().status != WaveformResult::Status::unreadable)
            return fail ("empty source analysis fails rather than analysing another range");
        if (! fixture.setLastModificationTime (fixture.getLastModificationTime() + RelativeTime::seconds (2)))
            return fail ("change fixture identity for stale analysis regression");
        waveformRequest.start (pool, fixture, { 95, 105 }, WaveformRequest::Purpose::levels, analysed.sourceIdentity);
        if (awaitResult().status != WaveformResult::Status::unreadable)
            return fail ("analysis rejects a source changed since waveform mapping was decoded");
        waveformRequest.start (pool, fixture);
        const auto overviewAfterAnalysis = awaitResult();
        if (overviewAfterAnalysis.envelope == nullptr || overviewAfterAnalysis.levels != nullptr
            || overviewAfterAnalysis.envelope->frames != FrameRange { 0, 960 }
            || SHA256 (fixture) != fixtureHash)
            return fail ("analysis keeps source immutable and waveform cache isolated");
        waveformRequest.start (pool, fixture, {}, WaveformRequest::Purpose::levels);
        waveformRequest.start (pool, root.getChildFile ("Missing.wav"));
        if (awaitResult().status != WaveformResult::Status::missing)
            return fail ("missing media result survives cancellation of the previous job");
    }
    const auto legacy = root.getChildFile ("Legacy.tracktionedit");
    loadProject (legacy, true);
    if (projectDocument != legacy || ! legacy.existsAsFile()) return fail ("legacy project support");
    if (behaviour.getFileForNewAudioRecording (*te::getAudioTracks (*edit)[0], ".wav") != File())
        return fail ("legacy recording behaviour");
    const auto moved = root.getChildFile ("Moved.studio");
    if (! package.moveFileTo (moved)) return fail ("move closed package");
    loadProject (moved, false);
    if (! edit || projectDocument != moved) return fail ("reopen relocated package");
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || tracks[1]->getClips().size() != 1) return fail ("relocated track and clip");
    audio = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips()[0]);
    if (! audio || audio->getOriginalFile() != moved.getChildFile ("Audio").getChildFile (media.getFileName()))
        return fail ("relocated audio resolution");
    const auto originalBytes = projectFile.loadFileAsString();
    const auto independent = root.getChildFile ("Independent.studio");
    const auto owned = moved.getChildFile ("Audio").getChildFile (media.getFileName());
    const auto copyResult = createProjectCopy (*edit, moved, independent, false);
    if (! copyResult || projectFile.loadFileAsString() != originalBytes || projectDocument != moved)
        return fail ("Save As must preserve original edit and identity");
    const auto independentAudio = independent.getChildFile ("Audio").getChildFile (media.getFileName());
    if (! independentAudio.existsAsFile() || independentAudio.getSize() != owned.getSize())
        return fail ("independent copy must include owned audio");
    if (createProjectCopy (*edit, moved, independent, false))
        return fail ("existing copy must not be overwritten");
    loadProject (independent, false);
    if (! edit || projectDocument != independent) return fail ("open independent copy");
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || tracks[1]->getClips().size() != 1) return fail ("copy track and clip");
    audio = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips()[0]);
    if (! audio || audio->getOriginalFile() != independentAudio) return fail ("copy media resolves independently");
    // Test missing audio without deleting the original project.
    const auto parked = independentAudio.getSiblingFile ("parked.wav");
    if (! independentAudio.moveFileTo (parked)) return fail ("park copied fixture");
    const auto rejected = root.getChildFile ("Missing.studio");
    const auto missingResult = createProjectCopy (*edit, independent, rejected, false);
    if (! parked.moveFileTo (independentAudio)) return fail ("restore copied fixture");
    if (missingResult || rejected.exists()) return fail ("missing source must not publish copy");
    loadProject (moved, false);
    if (projectDocument != moved) return fail ("return to original");
    const auto invalid = root.getChildFile ("Invalid.studio");
    if (invalid.createDirectory().failed()) return fail ("invalid fixture");
    loadProject (invalid, false);
    if (projectDocument != moved) return fail ("invalid package must not replace current edit");
    loadProject (moved.getChildFile ("Project/Session.tracktionedit"), false);
    if (projectDocument != moved) return fail ("internal edit must not open as legacy");
    loadProject (legacy, false);
    if (! edit || projectDocument != legacy) return fail ("return to legacy");
    const auto legacyTrack = te::getAudioTracks (*edit)[0];
    auto legacyWave = legacyTrack->insertWaveClip ("Legacy audio", owned, { { 0_tp, 0.1_tp }, {} }, false);
    if (! legacyWave) return fail ("legacy audio fixture");
    legacyWave = nullptr;
    const auto legacyBytes = legacy.loadFileAsString();
    const auto converted = root.getChildFile ("Converted.studio");
    if (! createProjectCopy (*edit, legacy, converted, true) || legacy.loadFileAsString() != legacyBytes || ! owned.existsAsFile())
        return fail ("legacy conversion preserves original");
    loadProject (converted, false);
    if (! edit || projectDocument != converted) return fail ("open converted project");
    tracks = te::getAudioTracks (*edit);
    if (tracks.isEmpty() || tracks[0]->getClips().size() != 1) return fail ("converted arrangement");
    audio = dynamic_cast<te::WaveAudioClip*> (tracks[0]->getClips()[0]);
    if (! audio || ! audio->getOriginalFile().isAChildOf (converted.getChildFile ("Audio"))
        || ! audio->getOriginalFile().existsAsFile()) return fail ("collected legacy audio");
    // Exercise the actual parser and single-edit request queue without Finder.
    const auto quoted = package.getFullPathName().quoted() + " " + independent.getFullPathName().quoted()
                        + " " + independent.getFullPathName().quoted() + " --studio-test-native-project";
    const auto parsed = studio::documents::parse (quoted);
    if (parsed.size() != 2 || parsed[0] != package || parsed[1] != independent)
        return fail ("quoted document requests and duplicate filtering");
    if (! studio::documents::parse ("--studio-interface-review relative.studio https://example.invalid/a.studio").isEmpty())
        return fail ("ignore non-document arguments");
    edit->resetChangedStatus(); // This queue test exercises the clean-save path, not a modal choice.
    environmentWelcome.open (false);
    {
        const ScopedValueSetter<bool> busyGuard (busy, true);
        queueDocumentOpen (independent);
        queueDocumentOpen (independent);
        queueDocumentOpen (moved); // Do not replace first outstanding request.
        processPendingDocument();
        if (pendingDocument != independent || projectDocument != converted)
            return fail ("busy document queue preserves first request");
    }
    processPendingDocument();
    for (int attempt = 0; attempt < 100 && (externalOpenInProgress || projectDocument != independent); ++attempt)
        MessageManager::getInstance()->runDispatchLoopUntil (10);
    if (projectDocument != independent || environmentWelcome.isVisible() || externalOpenInProgress)
        return fail ("protected document opening bypasses welcome");
    const auto openedGeneration = projectGeneration;
    queueDocumentOpen (independent);
    processPendingDocument();
    if (projectGeneration != openedGeneration || pendingDocument != File())
        return fail ("current document must not reload");
    // A recovery snapshot is a detached version, not a normal save.
    if (! edit || projectDocument != independent) return fail ("recovery fixture");
    const auto savedXml = projectFile.loadFileAsString();
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4) return fail ("recovery track fixture");
    tracks[0]->setName ("Recovered first violin");
    edit->markAsChanged();
    createRecoverySnapshot (true);
    const auto recovery = independent.getChildFile ("Backups/Recovery.tracktionedit");
    if (! recovery.existsAsFile() || projectFile.loadFileAsString() != savedXml)
        return fail ("recovery does not overwrite saved project");
    loadProject (independent, false, std::nullopt, recovery);
    if (! recoveryInMemory || projectFile.loadFileAsString() != savedXml)
        return fail ("restore snapshot without overwriting primary");
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || tracks[0]->getName() != "Recovered first violin"
        || tracks[0]->getClips().size() != 1 || tracks[1]->getClips().size() != 1)
        return fail ("recover MIDI and arrangement");
    audio = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips()[0]);
    if (! audio || audio->getOriginalFile() != independentAudio)
        return fail ("restored media path uses original edit directory");
    auto savedRecovery = std::make_shared<std::optional<bool>>();
    save ([savedRecovery] (bool ok) { *savedRecovery = ok; });
    for (int attempt = 0; attempt < 100 && ! savedRecovery->has_value(); ++attempt)
        MessageManager::getInstance()->runDispatchLoopUntil (10);
    if (! savedRecovery->value_or (false) || recoveryInMemory || recovery.exists()
        || projectFile.loadFileAsString() == savedXml || projectPackage::versions (projectPath (independent)).empty())
        return fail ("explicit recovered save and previous version protection");
    // Real template snapshot and independent new composition, using only
    // temporary test directories rather than the user's template library.
    const auto templatePackage = root.getChildFile ("Personal Template.studio");
    const auto templateResult = createProjectCopy (*edit, independent, templatePackage, true);
    if (! templateResult || projectDocument != independent) return fail ("save template without switching");
    const auto templateEdit = templatePackage.getChildFile ("Project/Session.tracktionedit");
    const auto templateXml = templateEdit.loadFileAsString();
    const auto newComposition = root.getChildFile ("New Composition.studio");
    if (! studio::templates::instantiate (templatePackage, newComposition)
        || studio::templates::instantiate (templatePackage, newComposition)
        || templateEdit.loadFileAsString() != templateXml)
        return fail ("independent template instantiation and no overwrite");
    loadProject (newComposition, false);
    if (! edit || projectDocument != newComposition) return fail ("open composition from template");
    tracks = te::getAudioTracks (*edit);
    if (tracks.size() != 4 || tracks[0]->getName() != "Recovered first violin" || tracks[1]->getClips().size() != 1)
        return fail ("template retained arrangement");
    audio = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips()[0]);
    if (! audio || ! audio->getOriginalFile().isAChildOf (newComposition.getChildFile ("Audio")))
        return fail ("template audio is independently owned");
    edit->resetChangedStatus();
    closeProject();
    for (int attempt = 0; attempt < 100 && edit; ++attempt)
        MessageManager::getInstance()->runDispatchLoopUntil (10);
    if (edit || projectDocument != File() || editor != nullptr || ! environmentWelcome.isVisible()
        || templateEdit.loadFileAsString() != templateXml)
        return fail ("close project releases arrangement and retains template");
    environmentWelcome.dismiss();
    loadProject (newComposition, false);
    if (! edit || projectDocument != newComposition) return fail ("reopen after close");
    // U2.4.1 combined native package regression: exercise the same internal
    // file/base directory used by the asynchronous normal-open path.
    const auto combined=root.getChildFile("Combined.studio");
    loadProject(combined,true,studio::environments::TemplateId::empty);
    auto combinedTracks=te::getAudioTracks(*edit);
    if(combinedTracks.isEmpty())return fail("combined native track");
    auto* combinedTrack=combinedTracks[0];
    auto native=edit->getPluginCache().createNewPlugin(studio::sampler::Plugin::xmlTypeName,{});
    auto processor=edit->getPluginCache().createNewPlugin(studio::fx::id(studio::fx::Kind::compressor),{});
    if(!native||!processor)return fail("combined native plugins");
    combinedTrack->pluginList.insertPlugin(native,0,nullptr);
    combinedTrack->pluginList.insertPlugin(processor,combinedTrack->pluginList.indexOf(combinedTrack->getVolumePlugin()),nullptr);
    auto* combinedSampler=dynamic_cast<studio::sampler::Plugin*>(native.get());
    if(!combinedSampler||combinedSampler->loadSample(independentAudio).failed())return fail("combined sample");
    const auto nativeId=native->itemID,fxId=processor->itemID;
    auto mixedMidi=combinedTrack->insertMIDIClip("MIDI and audio on same track",{0_tp,1_tp},nullptr);
    auto mixedWave=combinedTrack->insertWaveClip("Audio alongside MIDI",independentAudio,{{1_tp,1.1_tp},{}},false);
    if(!mixedMidi||!mixedWave)return fail("hybrid clip coexistence");
    mixedMidi->getSequence().addNote(60,0_bp,1_bd,100,0,nullptr);
    auto combinedSave=std::make_shared<std::optional<bool>>();
    save([combinedSave](bool ok){*combinedSave=ok;});
    for(int attempt=0;attempt<300&&!combinedSave->has_value();++attempt)MessageManager::getInstance()->runDispatchLoopUntil(10);
    if(!combinedSave->value_or(false))return fail("combined package save");
    native=nullptr;processor=nullptr;mixedMidi=nullptr;mixedWave=nullptr;
    {
        studio::sampler::ProjectSamplePreparation prepared;
        std::atomic<bool> cancelled{false};
        const auto internal=projectFile;
        if(prepared.prepare(internal,root.getChildFile("unused-catalog.xml"),cancelled).failed()
           ||prepared.progress().total!=1)return fail("prepare combined package");
        studio::sampler::ScopedProjectSamplePreparation reuse(&prepared);
        loadProject(combined,false,std::nullopt,File(),false,prepared.projectDocument());
        if(prepared.reusedCount()!=1||prepared.directoryMissCount()!=0||prepared.stateMissCount()!=0)
            return fail("combined package must consume prepared sampler exactly once");
    }
    combinedTracks=te::getAudioTracks(*edit);
    if(projectDocument!=combined||combinedTracks.isEmpty()||combinedTracks[0]->getClips().size()!=2
        ||!te::findPluginForID(*edit,nativeId)||!te::findPluginForID(*edit,fxId))
        return fail("combined package retains both clip types and native FX");
    // The active edit still owns its file; retain fixture until application teardown.
    std::puts ("Native project lifecycle, recovery, templates and document-request review passed.");
    return 0;
}

int StudioView::runInterfaceReview (const File& output)
{
    if (! browser.reviewLibraryFilters())
        { std::fprintf (stderr, "Instrument library source/family filter review failed\n"); return 1; }
    if (! studio::audioStartup::review())
        { std::fprintf (stderr, "Audio startup XML privacy review failed\n"); return 1; }
    // All vector assets must be drawable, including newly introduced variants.
    for (int i=0;i<(int)studio::InstrumentIcon::count;++i)
    {
        const auto& path=studio::instrumentIconPath(static_cast<studio::InstrumentIcon>(i));
        if(path.isEmpty() || !Rectangle<float>(0,0,64,64).contains(path.getBounds()))
            { std::fprintf(stderr,"Instrument vector bounds failed: %d\n",i); return 1; }
    }
    using Icon=studio::InstrumentIcon;
    if(studio::instrumentIcon("Bass Clarinet","Woodwinds")!=Icon::bassClarinet
        || studio::instrumentIcon("Contrabass Flute","Woodwinds")!=Icon::contrabassFlute
        || studio::instrumentIcon("Piccolo Trumpet","Brass")!=Icon::piccoloTrumpet
        || studio::instrumentIcon("Bass Drum","Percussion")!=Icon::bassDrum
        || studio::instrumentIcon("Harpsichord","Keyboards")!=Icon::harpsichord
        || studio::instrumentIcon("Cello","Orchestral Strings")!=Icon::cello
        || studio::instrumentIcon("Alto Clarinet")!=Icon::altoClarinet
        || studio::instrumentIcon("Contrabass Saxophone")!=Icon::contrabassSax
        || studio::instrumentIcon("Flute")!=Icon::flute
        || studio::instrumentIcon("Hammered Dulcimer")!=Icon::hammeredDulcimer
        || studio::instrumentIcon("Viola da Gamba")!=Icon::violaDaGamba
        || studio::instrumentIcon("Female Choir")!=Icon::femaleChoir
        || studio::instrumentIcon("Bell Tree")!=Icon::bellTree
        || studio::instrumentIcon("Thunder Sheet")!=Icon::thunderSheet
        || studio::instrumentIcon("Contrabass Tuba")!=Icon::contrabassTuba
        || studio::instrumentIcon("Contrabass Clarinet")!=Icon::contrabassClarinet
        || studio::instrumentIcon("Cornett")!=Icon::cornett
        || studio::instrumentIcon("Soprano Recorder")!=Icon::sopranoRecorder
        || studio::instrumentIcon("Woodwind Quintet")!=Icon::woodwindQuintet
        || studio::instrumentIcon("Prepared Piano")!=Icon::preparedPiano
        || (int)Icon::count!=242)
        { std::fprintf(stderr,"Instrument icon identity failed\n"); return 1; }
    stopTimer();
    environmentWelcome.dismiss();
    const ScopedValueSetter<studio::AppearanceMetrics> appearanceScope (studio::appearance, studio::appearance);
    const int previousTheme=studio::activeTheme;
    const ScopeGuard restoreTheme { [this,previousTheme] { applyTheme(previousTheme,false); } };
    for (int i=0; i<(int)studio::themes::palettes.size(); ++i)
    {
        applyTheme(i,false);
        if (studio::activeTheme!=i || studio::colours::panel.getARGB()!=studio::themes::palettes[(size_t)i].argb[studio::themes::panel])
            { std::fprintf(stderr,"Theme application failed: %d\n",i); return 1; }
    }
    applyTheme(previousTheme,false);
    const auto fail = [] (const char* reason)
    {
        std::fprintf (stderr, "Studio interface review failed: %s\n", reason);
        return 1;
    };
    TemporaryFile fixture (".tracktionedit");
    loadProject (fixture.getFile(), true);
    if (edit == nullptr || editor == nullptr) return fail ("create temporary project");
    {
        studio::ostinato::MatrixEditor probe;probe.setSize(920,510);
        if(!probe.verifyEditor())return fail("ostinato matrix editor and row timing");
        showOstinato();
        if(!ostinatoWindow||!ostinatoWindow->editor().reviewToggleFirstStep())return fail("ostinato project write");
        const auto payload=edit->state.getProperty("studioOstinatoPattern").toString();
        studio::ostinato::Pattern p;
        if(!studio::ostinato::decode(payload.toStdString(),p)||!p.rows[0].steps[0].enabled)return fail("ostinato persisted step");
        auto& undo=edit->getUndoManager();
        if(!undo.undo()||edit->state.hasProperty("studioOstinatoPattern"))return fail("ostinato project undo");
        if(!undo.redo()||edit->state.getProperty("studioOstinatoPattern").toString()!=payload)return fail("ostinato project redo");
        refreshOstinato();ostinatoWindow->setVisible(false);
    }
    // Each macOS menu category must expose at least one real command; keep
    // menu generation platform-neutral so Linux CI can verify its structure.
    for (int category = 0; category < 10; ++category)
        if (applicationMenu (category).getNumItems() == 0)
            return fail ("native application menu has no commands");
    {
        auto folder=File::getSpecialLocation(File::tempDirectory).getNonexistentChildFile("StudioDesignerReview","",false);
        studio::designer::DesignerPanel designer({},folder);
        const bool verified=designer.verifyDesigner();
        folder.deleteRecursively();
        if(!verified) return fail("instrument designer profile creation and recall");
    }
    {
        using namespace studio::designer;
        Profile p;p.instrument="flutes.concert-flute";p.name="Fixture flute";
        Element a{Uuid().toString(),"wind.flutter-tongue","Flutter","articulation","button",true,true,Binding{"note",0,40,100}};
        Element c{Uuid().toString(),"dynamics","Dynamics","control","fader",true,true,Binding{"cc",0,1,64}};
        Element extra{Uuid().toString(),"release","Release","control","knob",false,true,Binding{}};
        p.elements={a,c,extra};
        UniversalSurface compact(true),full(false);compact.setSize(480,66);full.setSize(660,300);
        compact.setProfile("fixture",p);full.setProfile("fixture",p);
        if(compact.visibleElementCount()!=2||full.visibleElementCount()!=3)return fail("universal layout visibility");
        LiveValues values;int messages=0;
        compact.perform=[&](const String& id,int value){if(id==c.id){values.applied(c,p.channel,value);++messages;}};
        compact.refresh(values,true,false,0,0);full.refresh(values,true,false,0,0);
        if(messages!=0||!compact.exercise(c.id,91))return fail("universal control action");
        full.refresh(values,true,false,0,0);
        if(messages!=1||full.displayedValue(c.id)!=91||full.exercise(extra.id,0))return fail("universal shared state or unassigned guard");
        compact.setProfile("fixture",p,true);
        if(compact.visibleElementCount()!=1)return fail("universal articulation-only mode");
    }
    constexpr std::array names { "First Violins", "Violas", "Cellos", "Flute", "Clarinet", "French Horn", "Timpani", "Piano" };
    auto existing = te::getAudioTracks (*edit);
    for (size_t i = 0; i < names.size(); ++i)
    {
        auto* track = i < (size_t) existing.size() ? existing[(int) i] : addTrack ("Instrument");
        if (track == nullptr) return fail ("create fixture tracks");
        track->setName (names[i]);
        if (auto clip = track->insertMIDIClip (i < 3 ? "Opening theme" : "Orchestral cue",
                { te::TimePosition::fromSeconds ((double) i * 0.6), te::TimePosition::fromSeconds ((double) i * 0.6 + 5.0) },
                nullptr))
            for (int note = 0; note < 8; ++note)
                clip->getSequence().addNote (60 + (note * 3) % 12 + (int) i,
                    te::BeatPosition::fromBeats (0.75 * note), te::BeatDuration::fromBeats (0.5),
                    (uint8) (60 + 6 * note), 0, nullptr);
    }
    edit->dispatchPendingUpdatesSynchronously();
    auto tracks = te::getAudioTracks (*edit);
    title.setText ("Studio 0.2  /  Chamber Session", dontSendNotification);
    message.setText ("Chamber Session", dontSendNotification);
    selection.selectOnly (tracks[0]);
    // The production editor builds its rows and regions on the message loop.
    // Wait for those updates so review images show the actual arrangement.
    const auto arrangementReady = [&] { return editor->getVisibleTrackCount() >= tracks.size() && hasArrangementRegion (*editor); };
    for (int attempt = 0; attempt < 12 && ! arrangementReady(); ++attempt)
        MessageManager::getInstance()->runDispatchLoopUntil (50);
    if (! arrangementReady()) return fail ("arrangement rows and regions did not load");
    timerCallback();
    // A compact composer rail must expose only distinct destinations.
    // Stage sub-pages, instrument detail, and diagnostics remain reachable
    // through their owning workspace or View, never a duplicate More menu.
    if (railContent.getNumChildComponents() != (int) railItems().size() + 3
        || ostinatoButton.getBounds().isEmpty()
        || deskButton.getBounds().isEmpty() || journalButton.getBounds().isEmpty())
        return fail ("composer navigation destinations missing or redundant");
    // Desk and journal actions must keep the current edit and workspace alive.
    auto* navigationEdit = edit.get();
    const auto navigationWorkspace = workspace;
    deskButton.onClick();
    if (! environmentWelcome.isVisible() || edit.get() != navigationEdit || workspace != navigationWorkspace)
        return fail ("Desk navigation changed the current edit");
    // Parent paint-over-children must not leak arrangement ticks onto the Desk.
    {
        Image overlay (Image::ARGB, jmax (1, getWidth()), jmax (1, getHeight()), true);
        Graphics graphics (overlay);
        paintOverChildren (graphics);
        for (int y = 0; y < overlay.getHeight(); ++y)
            for (int x = 0; x < overlay.getWidth(); ++x)
                if (overlay.getPixelAt (x, y).getAlpha() != 0)
                    return fail ("Arrangement overlay leaked onto Composer's Desk");
    }
    environmentWelcome.dismiss();
    if (isShowing())
    {
        journalButton.onClick();
        if (! environmentWelcome.journalOpenInStudio() || environmentWelcome.isVisible()
            || edit.get() != navigationEdit || workspace != navigationWorkspace)
            return fail ("Journal navigation changed the current edit");
        if (! environmentWelcome.closeStudioJournal()) return fail ("close shared journal");
    }
    setDockMode (DockMode::split);
    showWorkspace (Workspace::stage);
    const int expectedStageHeight = jmax (studio::appearance.defaultWorkspaceHeight (getHeight()), getHeight() * 55 / 100);
    if (dockMode != DockMode::split || workspaceHeight != expectedStageHeight
        || ! stageButton.getToggleState() || ! spatialWorkspace.isVisible()
        || contextLinks()[0].destination != Workspace::stage
        || contextLinks()[1].destination != Workspace::rooms
        || contextLinks()[2].destination != Workspace::microphones)
        return fail ("Stage opens at its larger default and exposes Acoustic Space and Microphones");
    // Switching acoustic pages must preserve a custom split height and the
    // expanded view instead of resetting to the standard workspace dock.
    const int customStageHeight = jlimit (jmin (studio::appearance.px (minimumSplitHeight), splitLimit),
                                          splitLimit, expectedStageHeight - studio::appearance.px (24));
    workspaceHeight = customStageHeight;
    resized();
    for (auto target : { Workspace::rooms, Workspace::microphones })
    {
        showWorkspace (target);
        if (! stageButton.getToggleState() || ! spatialWorkspace.isVisible()
            || workspaceTitle.getText().isEmpty() || dockMode != DockMode::split
            || workspaceHeight != customStageHeight)
            return fail ("Stage subview preserves split height and navigation");
    }
    setDockMode (DockMode::expanded);
    showWorkspace (Workspace::stage);
    if (dockMode != DockMode::expanded || ! spatialWorkspace.isVisible())
        return fail ("Acoustic subview preserves expanded mode");
    setDockMode (DockMode::split);
   #if JUCE_MAC
    showWorkspace (Workspace::stage);
    if (! spatialWorkspace.onOpenSeating)
        return fail ("Arrangement Reference remains available from Stage");
    spatialWorkspace.onOpenSeating();
    if (! stageButton.getToggleState() || ! seatingWorkspace.isVisible())
        return fail ("Arrangement Reference stays within Stage");
   #endif
    showWorkspace (Workspace::instrumentEditor);
    if (! instrumentsButton.getToggleState() || workspaceTitle.getText() != "Instrument Editor")
        return fail ("Instrument Editor stays under Instruments");
    if (resources.onOpen)
        resources.onOpen();
    if (! resources.isVisible() || workspaceTitle.getText() != "Resource Inspector"
        || stageButton.getToggleState())
        return fail ("Resource Inspector remains available from View");
    monitorButton.onClick();
    if (! monitor.isVisible() || workspaceTitle.getText() != "MIDI Monitor")
        return fail ("MIDI Monitor remains available from View");
    showWorkspace (Workspace::closed);
    // Command launcher routes to actual existing tools, with no project edits.
    runWorkflowCommand (studio::WorkflowCommand::rooms);
    if (workspace != Workspace::rooms || ! spatialWorkspace.isVisible()) return fail ("command launcher Acoustic Space");
    runWorkflowCommand (studio::WorkflowCommand::microphones);
    if (workspace != Workspace::microphones || ! spatialWorkspace.isVisible()) return fail ("command launcher Microphones");
    runWorkflowCommand (studio::WorkflowCommand::browser);
    if (! libraryOpen || ! browser.isVisible() || workspace != Workspace::microphones
        || browser.getRight() > timeline.getX()) return fail ("independent left Instrument Library");
    setLibraryOpen (false);
    showWorkspace (Workspace::closed);
    // Exercise the real activity buttons; none may start recording or add tracks.
    const auto originalTracks = te::getAudioTracks (*edit).size();
    auto* originalSelection = workflowTrack();
    for (size_t i = 0; i < studio::activities.size(); ++i)
    {
        activityButtons[i].onClick();
        if (activeActivity != studio::activities[i].activity || ! activityButtons[i].getToggleState()
            || te::getAudioTracks (*edit).size() != originalTracks || workflowTrack() != originalSelection
            || edit->getTransport().isRecording() || edit->getTransport().isPlaying())
            return fail ("musical activity selection changed project or transport");
        using A = studio::Activity;
        switch (studio::activities[i].activity)
        {
            case A::compose: if (workspace != Workspace::piano || ! piano.isVisible()) return fail ("Compose workspace"); break;
            case A::perform: if (workspace != Workspace::closed) return fail ("Perform workspace"); break;
            case A::record: if (workspace != Workspace::closed) return fail ("Record workspace"); break;
            case A::design: if (workspace != Workspace::instrumentEditor && ! libraryOpen) return fail ("Design workspace"); break;
            case A::mix: if (workspace != Workspace::mix || ! mixer.isVisible()) return fail ("Mix workspace"); break;
            case A::score: if (workspace != Workspace::filmScoring || dockMode != DockMode::split) return fail ("Score workspace"); break;
        }
    }
    showWorkspace (Workspace::closed);
    setInspectorOpen (false, false);
    for (auto scale : studio::AppearanceMetrics::interfaceOptions)
        for (auto text : studio::AppearanceMetrics::textOptions)
        {
            applyAppearance (scale, text, false);
            for (const auto size : { juce::Point<int> (1024, 640), juce::Point<int> (1280, 800), juce::Point<int> (1536, 960) })
            {
                setSize (size.x, size.y);
                Rectangle<int> lastActivity;
                int visibleActivities = 0;
                for (auto& button : activityButtons)
                    if (button.isVisible())
                    {
                        if (button.getBounds().isEmpty() || ! topBar.contains (button.getBounds())
                            || lastActivity.intersects (button.getBounds()))
                            return fail ("activity buttons overlap or clip");
                        lastActivity = button.getBounds();
                        ++visibleActivities;
                    }
                if (visibleActivities != 0 && visibleActivities != (int) studio::activities.size())
                    return fail ("partial activity navigation");
                if (visibleActivities == 0 && (! activityMenuButton.isVisible()
                    || activityMenuButton.getBounds().isEmpty() || ! topBar.contains (activityMenuButton.getBounds())))
                    return fail ("compact activity selector unavailable");
                auto previous = Rectangle<int>();
                for (auto* key : { &rewind, &stop, &play, &record })
                {
                    if (key->getBounds().isEmpty() || ! topBar.contains (key->getBounds())
                        || previous.intersects (key->getBounds()))
                        return fail ("transport controls overlap or clip");
                    previous = key->getBounds();
                }
                setInspectorOpen (true, false);
                showWorkspace (Workspace::mix);
                setDockMode (DockMode::compact);
                if (! workspaceSummary.isVisible() || mixer.isVisible()) return fail ("compact Mixer");
                setDockMode (DockMode::split);
                const int contentRight = inspectorOpen ? inspectorDrawer.getX() : getWidth();
                if (! workspaceViewport.isVisible() || ! mixer.isVisible() || ruler.isEmpty()
                    || timeline.getRight() != contentRight || workspacePanel.getRight() != contentRight
                    || ! rulerRow.contains (ruler) || timeline.getBounds().intersects (workspacePanel))
                    return fail ("split arrangement and Mixer");
                if (performance.isVisible() || articulationStrip.isVisible())
                    return fail ("Mixer cannot share lower space with instrument or articulation panels");
                // Exercise actual pointer and keyboard resizing. Merely
                // selecting Split does not catch a divider that stops moving
                // once Split is already the active mode.
                const int minDock = jmin (studio::appearance.px (minimumSplitHeight), splitLimit);
                if (splitLimit - minDock > studio::appearance.px (32))
                {
                    workspaceHeight = minDock + (splitLimit - minDock) / 2;
                    resized();
                    const int beforeDrag = workspacePanel.getHeight();
                    const int distance = jmin (studio::appearance.px (24), splitLimit - beforeDrag);
                    const auto start = workspaceDivider.getLocalBounds().getCentre().toFloat();
                    const auto end = start.translated (0.0f, (float) -distance);
                    const auto time = Time::getCurrentTime();
                    const auto source = Desktop::getInstance().getMainMouseSource();
                    const auto event = [&] (juce::Point<float> point, int flags, bool moved)
                    {
                        return MouseEvent (source, point, ModifierKeys (flags), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                           &workspaceDivider, &workspaceDivider, time, start, time, 1, moved);
                    };
                    workspaceDivider.mouseDown (event (start, ModifierKeys::leftButtonModifier, false));
                    workspaceDivider.mouseDrag (event (end, ModifierKeys::leftButtonModifier, true));
                    workspaceDivider.mouseUp (event (end, 0, true));
                    if (workspacePanel.getHeight() != beforeDrag + distance)
                        return fail ("Split divider pointer drag does not resize");
                    const int afterDrag = workspacePanel.getHeight();
                    if (! workspaceDivider.keyPressed (KeyPress (KeyPress::downKey)) || workspacePanel.getHeight() >= afterDrag)
                        return fail ("Split divider keyboard resize does not resize");
                }
                setDockMode (DockMode::expanded);
                if (workspaceViewport.getHeight() == 0 || mixer.getWidth() != workspaceBody.getWidth()
                    || mixer.getWidth() < workspaceViewport.getWidth() - workspaceViewport.getScrollBarThickness())
                    return fail ("expanded mixer uses the available workspace width");
                setInspectorOpen (false, false);
                if (timeline.getRight() != getWidth() || workspacePanel.getRight() != getWidth()
                    || mixer.getWidth() <= 2 * studio::appearance.mixerStripWidth (mixer.getWidth()))
                    return fail ("closing Inspector restores the full arrangement and Mixer widths");
                showWorkspace (Workspace::closed);
                if (workspaceViewport.isVisible()) return fail ("hide workspace");
            }
        }
    applyAppearance (100, 100, false);
    setSize (1280, 800);
    showWorkspace (Workspace::mix);
    setDockMode (DockMode::expanded);
    trackActions.selectTrack (tracks[1]->itemID);
    if (selectedTrack() != tracks[1]) return fail ("Mixer and arrangement selection");
    mixer.refresh (tracks, selectedTrack(), true, true);

    const bool writeImages = output != File();
    if (writeImages && output.createDirectory().failed()) return fail ("create screenshot directory");
    const auto capture = [&] (const char* name, Component* component = nullptr)
    {
        if (! writeImages) return true;
        auto& content = component != nullptr ? *component : *this;
        const auto image = content.createComponentSnapshot (content.getLocalBounds());
        FileOutputStream stream (output.getChildFile (name));
        return stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
            && PNGImageFormat().writeImageToStream (image, stream);
    };
    // Capture the real JUCE Cinematic Atelier keyboard component at its
    // docked size. No concept artwork or mocked control image is involved.
    if (writeImages)
    {
        studio::AuditionKeyboardPanel keyboardReview;
        keyboardReview.setSize (1080, 228);
        keyboardReview.setSelectedInstrument ("Concert Violin - Chamber Ensemble");
        std::bitset<128> activeNotes;
        for (const int pitch : { 60, 64, 67 })
            activeNotes.set (static_cast<std::size_t> (pitch));
        keyboardReview.displayActivity (activeNotes);
        studio::KeyboardPerformanceValues gestures;
        gestures.changed = (1u << 6) - 1;
        gestures.bend = 9800;
        gestures.mod = 78;
        gestures.expr = 102;
        gestures.vol = 93;
        gestures.tone = 75;
        gestures.reverb = 38;
        keyboardReview.reflectPerformance (gestures);
        keyboardReview.setDocked (true);
        if (! keyboardReview.isDocked()
            || ! capture ("atelier-keyboard-docked-1080x228.png", &keyboardReview))
            return fail ("capture docked Cinematic Atelier performance keyboard");
        keyboardReview.setDocked (false);
        if (keyboardReview.isDocked()
            || ! capture ("atelier-keyboard-floating-1080x228.png", &keyboardReview))
            return fail ("capture floating Cinematic Atelier performance keyboard");
    }

    // Capture the actual dock within the arrangement, including the
    // continuous piano casing in the side margins and no redundant header.
    if (writeImages)
    {
        setSize (1536, 900);
        setKeyboardDocked (true);
        if (! dockedKeyboard.isDocked()
            || ! keyboardDockSurround.isVisible()
            || dockedKeyboard.getWidth() >= keyboardDockSurround.getWidth())
            return fail ("Studio keyboard remains centered in slate dock");
        if (! capture ("studio-keyboard-slate-1536x900.png"))
            return fail ("capture Atelier keyboard embedded in arrangement");
        hideAuditionKeyboard();
        setSize (1280, 800);
    }

    if (performance.isVisible() || articulationStrip.isVisible())
        return fail ("expanded Mixer must be the only visible lower workspace");
    if (! capture ("mixer-1280x800.png")) return fail ("write Mixer screenshot");
    // New M14 dialog snapshots come from real JUCE components at native
    // logical sizes; these are not concept mockups or older M13 captures.
    if (writeImages)
    {
        StudioCommandReference reference;
        reference.setSize (580, 440);
        if (! capture ("m14-command-reference-580x440.png", &reference))
            return fail ("capture M14 searchable command reference");
        StudioSettingsHub settings;
        settings.setSize (510, 310);
        if (! capture ("m14-settings-510x310.png", &settings))
            return fail ("capture M14 Studio Settings panel");
    }
    // Visual-regression capture for the small projects that previously left a
    // distracting empty gulf between the last channel and pinned Master.
    Array<te::AudioTrack*> smallMixer { tracks[0], tracks[1], tracks[2] };
    mixer.refresh (smallMixer, tracks[1], true, true);
    if (! capture ("mixer-three-tracks-1280x800.png")) return fail ("write three-track Mixer screenshot");
    mixer.refresh (tracks, selectedTrack(), true, true);
    setDockMode (DockMode::split);
    mixer.refresh (tracks, selectedTrack(), true, true);
    if (! capture ("mixer-split-1280x800.png")) return fail ("write compact Mixer screenshot");
    // M39A explicitly adopts a shorter consistent dock. Require the complete
    // console to remain reachable in its scrolling viewport, not an oversized dock.
    if (workspaceHeight != studio::appearance.defaultWorkspaceHeight (getHeight())
        || dockMode != DockMode::split || ! workspaceViewport.isVisible()
        || mixer.getHeight() < mixer.minimumContentHeight()
        || (mixer.getHeight() > workspaceViewport.getHeight() && ! workspaceViewport.getVerticalScrollBar().isVisible())
        || performance.isVisible() || articulationStrip.isVisible())
        return fail ("standard Split height and complete scrollable Mixer");
    if (! capture ("mixer-focused-1280x800.png"))
        return fail ("write Mixer-first arrangement screenshot");
    setDockMode (DockMode::expanded);
    // The Inspector owns a right-hand column instead of covering either
    // arrangement or lower workspace. Closing returns the full available width.
    setInspectorOpen (false, false);
    const auto unclippedRuler = ruler;
    const int timelineRightBefore = timeline.getRight();
    setInspectorOpen (true, false);
    timerCallback();
    timerCallback();
    if (! inspectorDrawer.isVisible() || inspectorDrawer.getWidth() < studio::appearance.span (225)
        || inspectorDrawer.inspectedTrack() != tracks[1]->itemID
        || timeline.getRight() > inspectorDrawer.getX()
        || workspacePanel.getRight() > inspectorDrawer.getX()
        || timeline.getRight() >= timelineRightBefore || ruler == unclippedRuler)
        return fail ("right Inspector owns a column without covering timeline or lower workspace");
    if (! capture ("right-inspector-1280x800.png")) return fail ("write right Inspector screenshot");
    inspectorDrawer.setDetailsExpanded (true);
    if (! inspectorDrawer.areDetailsExpanded())
        return fail ("Inspector advanced track settings expand");
    if (! capture ("right-inspector-track-settings-1280x800.png"))
        return fail ("write expanded Inspector settings screenshot");
    inspectorDrawer.setDetailsExpanded (false);
    selection.selectOnly (tracks[2]);
    timerCallback();
    timerCallback();
    if (inspectorDrawer.inspectedTrack() != tracks[2]->itemID)
        return fail ("right Inspector follows arrangement selection");
    setSize (1024, 640);
    if (! inspectorDrawer.isVisible() || ! getLocalBounds().contains (inspectorDrawer.getBounds()))
        return fail ("right Inspector fits compact MacBook");
    if (! capture ("right-inspector-1024x640.png")) return fail ("write compact Inspector screenshot");
    setSize (1280, 800);
    setInspectorOpen (false, false);
    if (inspectorDrawer.isVisible() || ! inspectorDrawer.getBounds().isEmpty()
        || ruler != unclippedRuler || timeline.getRight() != timelineRightBefore)
        return fail ("hiding Inspector restores full-width arrangement");
    setSize (1280, 800);
    trackActions.selectTrack (tracks[1]->itemID);
    showWorkspace (Workspace::mix);

    const auto seconds = [] (double value) { return te::TimePosition::fromSeconds (value); };
    if (! studio::setTempoEvent (*edit, te::BeatPosition::fromBeats (8), 94)
        || ! studio::setMeterEvent (*edit, te::BeatPosition::fromBeats (8), 3, 4)
        || studio::addCueMarker (*edit, seconds (4), "Bridge") == nullptr
        || ! studio::setCycle (*edit, { seconds (2), seconds (8) }))
        return fail ("set up Composer timeline review");
    showWorkspace (Workspace::closed);
    zoom.setSelectedId (1, sendNotificationSync);
    timerCallback();
    if (! capture ("composer-arrangement-1280x800.png")) return fail ("write Composer arrangement screenshot");
    showWorkspace (Workspace::instruments);
    timerCallback();
    if (! libraryOpen || ! browser.isVisible() || browser.getRight() > timeline.getX()
        || ! capture ("m14-instrument-browser-1280x800.png"))
        return fail ("capture left Instrument Library");
    setLibraryOpen (false);
    showWorkspace (Workspace::closed);
    if (writeImages)
    {
        studio::bounce::showOptions (*this, *edit, { tracks[1]->itemID }, [] (Result, studio::bounce::Options) {});
        auto* dialog = Component::getCurrentlyModalComponent();
        if (dialog == nullptr || ! capture ("composer-wav-options.png", dialog)) return fail ("write WAV options screenshot");
        dialog->exitModalState (0);
        MessageManager::getInstance()->runDispatchLoopUntil (20);
    }

    environmentWelcome.selectForReview (1);
    if (! environmentWelcome.reviewTemplateCards()) return fail ("Welcome template card bindings and background independence");
    environmentWelcome.open (false);
    if (! environmentWelcome.essentialControlsFit()) return fail ("Welcome controls at 1280 x 800");
    if (! capture ("studio-welcome-1280x800.png")) return fail ("write Welcome screenshot");
    environmentWelcome.dismiss();

    showWorkspace (Workspace::stage);
    spatialWorkspace.refresh (tracks, { tracks[1] }, true, true);
    using studio::spatial::Seating;
    for (const auto [layout, filename] : { std::pair { Seating::concert, "stage-concert-1280x800.png" },
                                          std::pair { Seating::chamber, "stage-chamber-1280x800.png" },
                                          std::pair { Seating::scoring, "stage-scoring-1280x800.png" } })
    {
        spatialWorkspace.arrangeForInterfaceReview (layout);
        if (! capture (filename)) return fail ("write Stage screenshot");
    }
    if (! spatialWorkspace.verifyMoveForInterfaceReview (*tracks[1])) return fail ("Stage seat move, undo and redo");
    edit->getUndoManager().beginNewTransaction ("Review physical Stage");
    if (auto adoption = studio::spatial::adoptPhysicalStage (*edit); adoption.failed()) return fail ("adopt physical Stage");
    spatialWorkspace.refresh (tracks, { tracks[1] }, true, true);
    if (! capture ("physical-stage-1280x800.png")) return fail ("capture physical Stage");
    showFloatingStage();
    if (! stageWindow || ! capture ("physical-stage-floating.png", stageWindow->getContentComponent()))
        return fail ("capture floating Stage");
    stageWindow->setVisible (false);
    setSize (1024, 640);
    applyAppearance (175, 130, false);
    setDockMode (DockMode::expanded);
    spatialWorkspace.refresh (tracks, { tracks[1] }, true, true);
    if (! capture ("physical-stage-1024x640-largest-text.png")) return fail ("capture scaled physical Stage");
    applyAppearance (100, 100, false);
    setSize (1280, 800);
    auto* clip = dynamic_cast<te::MidiClip*> (tracks[0]->getClips()[0]);
    if (clip == nullptr) return fail ("fixture MIDI clip");
    {
        using namespace studio::designer;
        clip->setMidiChannel(te::MidiChannel(1));
        Profile p;p.instrument="bowed-strings.violin";
        Element art{Uuid().toString(),"bowed.pizzicato","Pizzicato","articulation","button",true,true,Binding{"note",0,24,100}};
        Element cc{Uuid().toString(),"dynamics","Dynamics","control","fader",true,true,Binding{"cc",0,1,64}};
        p.elements={art,cc};
        auto* undo=clip->getUndoManager();if(undo)undo->beginNewTransaction("M50 fixture");
        const auto beat=clip->getContentBeatAtTime(clip->getPosition().getStart()).inBeats()+0.25;
        if(writePerformance(*clip,p,art,beat,100,undo).failed()||writePerformance(*clip,p,cc,beat+0.5,95,undo).failed())return fail("write native named MIDI");
        const auto points=namedPoints(*clip);
        if(points.size()!=2||points[0].number!=24||points[1].value!=95||!matchingElement(p,points[0],1))return fail("named MIDI metadata and chase match");
        auto other=art;other.id=Uuid().toString();
        if(writePerformance(*clip,p,other,beat,100,undo).wasOk())return fail("reject overlapping keyswitch");
        if(undo)undo->beginNewTransaction();
        auto destination=p.duplicate();destination.elements[0].id=Uuid().toString();
        destination.elements[0].binding={"note",0,27,90};
        destination.elements[1].id=Uuid().toString();destination.elements[1].binding={"cc",0,11,80};
        juce::Array<te::MidiClip*> candidates{clip};
        const auto before=clip->state.toXmlString();
        auto plan=planTranslation(candidates,p,destination);
        if(!plan.ready()||plan.events.size()!=2||clip->state.toXmlString()!=before)return fail("dry-run translation is non-mutating");
        auto invalid=destination;invalid.elements[0].binding.number=60; // fixture includes middle C
        if(planTranslation(candidates,p,invalid).ready())return fail("reject ordinary note at destination switch");
        if(!undo||applyTranslation(plan,destination,*undo).failed())return fail("apply native translation");
        undo->beginNewTransaction();
        auto translated=namedPoints(*clip);
        if(translated.size()!=2||translated[0].number!=27||translated[0].value!=90||translated[1].number!=11||translated[1].value!=95
           ||!matchingElement(destination,translated[0],1)||!matchingElement(destination,translated[1],1))return fail("translated note and expression values");
        if(!undo->undo())return fail("undo native translation");
        auto restored=namedPoints(*clip);
        if(restored.size()!=2||restored[0].number!=24||restored[1].number!=1||!matchingElement(p,restored[0],1))return fail("restore original named MIDI");
        if(!undo->redo())return fail("redo native translation");
        translated=namedPoints(*clip);
        if(translated.size()!=2||translated[0].number!=27)return fail("redo translated MIDI");
        if(!removeNamed(*clip,translated[0].state,undo)||!removeNamed(*clip,translated[1].state,undo)||!namedPoints(*clip).empty())return fail("remove named events");
        if(undo)undo->beginNewTransaction();
    }
    selection.selectOnly (clip);
    piano.setClip (clip);
    setDockMode (DockMode::split);
    showWorkspace (Workspace::piano);
    setSize (1024, 640);
    if (! capture ("piano-arrangement-1024x640.png")) return fail ("write Piano Roll screenshot");
    applyAppearance (175, 130, false);
    if (! capture ("piano-arrangement-1024x640-largest-text.png")) return fail ("write scaled Piano Roll screenshot");
    environmentWelcome.open (false);
    if (! environmentWelcome.essentialControlsFit()) return fail ("Welcome controls at 1024 x 640 largest text");
    if (! capture ("studio-welcome-1024x640-largest-text.png")) return fail ("write scaled Welcome screenshot");
    environmentWelcome.dismiss();

    {
        const ScopedValueSetter<bool> reviewRequired (ariaReviewPending, true);
        timerCallback();
        chooseWavExport();
        if (exportWav.isEnabled() || Component::getCurrentlyModalComponent() != nullptr)
            return fail ("unconfirmed ARIA must block export before opening destination controls");
    }
    const auto original = studio::spatial::readSeat (tracks[1]->state.getChildWithName (studio::spatial::seatType));
    const auto beforeReopen = projectGeneration;
    save();
    loadProject (fixture.getFile(), false);
    tracks = te::getAudioTracks (*edit);
    if (projectGeneration != beforeReopen + 1 || tracks.size() < 2 || tracks[0]->getClips().isEmpty()
        || studio::spatial::readSeat (tracks[1]->state.getChildWithName (studio::spatial::seatType)) != original)
        return fail ("restore project with MIDI and Stage positions");
    studio::ostinato::Pattern reopenedOstinato;
    if(!studio::ostinato::decode(edit->state.getProperty("studioOstinatoPattern").toString().toStdString(),reopenedOstinato)
        ||!reopenedOstinato.rows[0].steps[0].enabled||ostinatoWindow)return fail("restore saved ostinato without stale editor");
    // Exercise the real new-project template path and reload saved metadata.
    applyAppearance (100, 100, false);
    for (const auto& p : studio::environments::templates)
    {
        TemporaryFile templateFixture (".tracktionedit");
        loadProject (templateFixture.getFile(), true, p.id);
        if (projectFile != templateFixture.getFile() || edit == nullptr
            || edit->state.getProperty (Identifier ("studioEnvironmentTemplate")).toString() != p.key)
            return fail ("create environment template");
        auto verifyTemplate = [&]
        {
            const auto created = te::getAudioTracks (*edit);
            if (created.size() != p.count) return false;
            for (int i = 0; i < created.size(); ++i)
                if (created[i]->getName() != p.tracks[i].name
                    || studio::findInstrument (*created[i]) != nullptr
                    || studio::spatial::hasRoomSend (*created[i])
                    || created[i]->state.getChildWithName (studio::spatial::seatType).isValid() != p.tracks[i].stage)
                    return false;
            if (p.room >= 0)
            {
                const auto root = edit->state.getChildWithName (studio::spatial::sceneType);
                if (root.getChildWithName (studio::spatial::roomType).getProperty ("name").toString()
                    != studio::spatial::factoryRooms[(size_t) p.room].name) return false;
            }
            return true;
        };
        if (! verifyTemplate() || activeActivity != p.activity || edit->getTransport().isRecording())
            return fail ("environment template contents or startup workspace");
        save();
        loadProject (templateFixture.getFile(), false);
        if (! verifyTemplate()) return fail ("environment template save and reopen");
    }
    // C10.1: real component geometry and representative captures at the
    // permanent nominal logical display sizes. No project or audio changes.
    showWorkspace(Workspace::closed);
    const auto savedProfile=workspaceProfileOverride;
    const auto savedHeight=keyboardPreferredHeight;
    workspaceProfileOverride=studio::WorkspaceProfile::automatic;
    keyboardPreferredHeight=0;
    setLibraryOpen(true);setInspectorOpen(true,false);setKeyboardDocked(true);
    for(const auto& size:std::array<std::array<int,2>,6>{{{1280,720},{1366,768},{1440,900},{1920,1080},{2560,1440},{3840,2160}}})
    {
        for(int text:{100,130})
        {
            const auto start=Time::getMillisecondCounterHiRes();
            applyAppearance(studio::recommendedInterfaceScale(size[0],size[1]),text,false);
            setSize(size[0],size[1]);resized();
            const auto elapsed=Time::getMillisecondCounterHiRes()-start;
            const auto timelineBounds=timeline.getBounds();
            if(!getLocalBounds().contains(timelineBounds)||timelineBounds.isEmpty()||
               !getLocalBounds().contains(inspectorDrawer.getBounds())||!getLocalBounds().contains(browser.getBounds())||
               timelineBounds.intersects(inspectorDrawer.getBounds())||timelineBounds.intersects(browser.getBounds())||
               !dockedKeyboard.isVisible()||dockedKeyboard.getBounds().isEmpty()||
               timelineBounds.intersects(dockedKeyboard.getBounds()))
                return fail("C10.1 simultaneous panel geometry");
            std::printf("C10.1,%dx%d,text=%d,arrangement=%dx%d,keyboard=%d,layout_ms=%.3f\\n",
                        size[0],size[1],text,timelineBounds.getWidth(),timelineBounds.getHeight(),dockedKeyboard.getHeight(),elapsed);
            const auto filename=String("c101-")+String(size[0])+"x"+String(size[1])+"-text"+String(text)+".png";
            if(!capture(filename.toRawUTF8()))return fail("C10.1 display matrix screenshot");
        }
    }
    // Explicit small-scale captures using the reference Mac mini layout.
    for(int scale:{50,75})for(int text:{100,130})
    {
        applyAppearance(scale,text,false);setSize(1366,768);resized();
        if(!browser.isVisible()||!inspectorDrawer.isVisible()||!dockedKeyboard.isVisible()
           ||timeline.getBounds().isEmpty()||timeline.getBounds().intersects(browser.getBounds())
           ||timeline.getBounds().intersects(inspectorDrawer.getBounds())
           ||timeline.getBounds().intersects(dockedKeyboard.getBounds()))
            return fail("C10.1 compact magnification simultaneous panel geometry");
        const auto filename=String("c101-1366x768-scale")+String(scale)+"-text"+String(text)+".png";
        if(!capture(filename.toRawUTF8()))return fail("C10.1 compact magnification screenshot");
    }
    hideAuditionKeyboard();setLibraryOpen(false);setInspectorOpen(false,false);
    workspaceProfileOverride=savedProfile;keyboardPreferredHeight=savedHeight;
    applyAppearance(100,100,false);
    setSize(1280,800);
    std::puts ("Studio interface review passed at 63 size and appearance combinations plus C10.1 display matrix.");
    return 0;
}

namespace studio::instrumentimport { int runLibraryTest(); int runUniversalImportTest(); }
namespace studio::spatial { int runSpatialRoutingTest(); int runFxHostedTest(); }
namespace studio { int runComposerTransportTest(); int runComposerMidiTest(); int runComposerBounceTest (const File&); }
#endif

// Native macOS system menu bar, with a safe pointer to the current window.
class StudioApplicationMenu final : public MenuBarModel
{
public:
    Component::SafePointer<StudioView> target;
    StringArray getMenuBarNames() override
    {
        return { "File", "Edit", "Track", "Navigate", "Record", "Mix", "View", "Window", "Instruments", "Help" };
    }
    PopupMenu getMenuForIndex (int index, const String&) override
    {
        return target != nullptr ? target->applicationMenu (index) : PopupMenu();
    }
    void menuItemSelected (int id, int) override
    {
        if (target != nullptr) target->applicationMenuSelected (id);
    }
};

class StudioApplication final : public JUCEApplication
{
    class Window final : public DocumentWindow
    {
    public:
        explicit Window (bool showWelcome = true) : DocumentWindow ("Studio", studio::colours::canvas, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setResizable (true, false);
            setResizeLimits (920, 500, 3840, 2160);
            setContentOwned (new StudioView (showWelcome), true);
            if (const auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            {
                const auto area = displayClientArea (*this, *display);
                setBounds (getBounds().withCentre (area.getCentre()).constrainedWithin (area));
            }
            setVisible (true);
        }

        void enterStartupFullScreen()
        {
            // Native full-screen applies to the single main window: neither
            // Welcome nor project transitions resize it. The macOS green
            // button remains available to return to the normal window.
            setFullScreen (true);
            static_cast<StudioView*>(getContentComponent())->enableAdaptiveAppearance();
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

public:
    const String getApplicationName() override { return isSamplerBundle() ? studio::sampler::authoring::name : "Studio"; }
    const String getApplicationVersion() override { return "0.2.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise (const String& commandLine) override
    {
       #if STUDIO_SPATIAL_TESTS
        if (commandLine == "--studio-test-standalone-sampler" || commandLine == "--studio-test-sampler-bundle")
        {
            setApplicationReturnValue (commandLine == "--studio-test-sampler-bundle" && ! isSamplerBundle()
                ? 9 : studio::sampler::authoring::roundTripTest());
            quit();
            return;
        }
       #endif
        if (isSamplerBundle() || commandLine == "--studio-sampler")
        {
            samplerWindow = std::make_unique<studio::sampler::authoring::Window>();
            return;
        }
       #if STUDIO_SPATIAL_TESTS
        #if JUCE_MAC
        if (commandLine == "--studio-test-dls-playback")
        {
            StudioView view;
            setApplicationReturnValue (view.runDlsPlaybackReview());
            quit();
            return;
        }
        #endif
        if (commandLine == "--studio-test-universal-import")
        {
            setApplicationReturnValue (studio::instrumentimport::runUniversalImportTest());
            quit();
            return;
        }
        if (commandLine == "--studio-test-garritan-library")
        {
            setApplicationReturnValue (studio::instrumentimport::runLibraryTest());
            quit();
            return;
        }
        if (commandLine == "--studio-test-film-scoring-workspace")
        {
            StudioView view;
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_FILM_SCORING_SCREENSHOTS", {});
            setApplicationReturnValue (view.runFilmScoringReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-test-unified-stage")
        {
            StudioView view;
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_UNIFIED_STAGE_SCREENSHOTS", {});
            setApplicationReturnValue (view.runUnifiedStageReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-test-track-automation")
        {
            StudioView view;
            setApplicationReturnValue (view.runTrackAutomationReview());
            quit();
            return;
        }
        if (commandLine == "--studio-test-seating-project")
        {
           #if JUCE_MAC
            Window reviewWindow;
            auto& view = *static_cast<StudioView*> (reviewWindow.getContentComponent());
           #else
            StudioView view;
           #endif
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_SEATING_SCREENSHOTS", {});
            setApplicationReturnValue (view.runSeatingProjectReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-test-composer-bounce")
        {
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_COMPOSER_AUDIO", {});
            setApplicationReturnValue (studio::runComposerBounceTest (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-test-native-project")
        {
            StudioView view;
            setApplicationReturnValue (view.runNativeProjectReview());
            quit();
            return;
        }
        if (commandLine == "--studio-test-composer-midi")
        {
            setApplicationReturnValue (studio::runComposerMidiTest());
            quit();
            return;
        }
        if (commandLine == "--studio-test-composer-transport")
        {
            setApplicationReturnValue (studio::runComposerTransportTest());
            quit();
            return;
        }
        if (commandLine == "--studio-test-fx-hosted")
        {
            setApplicationReturnValue(studio::spatial::runFxHostedTest());quit();return;
        }
        if (commandLine == "--studio-test-spatial-routing")
        {
            setApplicationReturnValue (studio::spatial::runSpatialRoutingTest());
            quit();
            return;
        }
        if (commandLine == "--studio-test-soundfont")
        {
            setApplicationReturnValue(studio::soundfont::runIntegrationTest());quit();return;
        }
        if(commandLine == "--studio-test-obsidian") {setApplicationReturnValue(studio::obsidian::runObsidianIntegrationTest());quit();return;}
        if (commandLine == "--studio-test-synth")
        {
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_SYNTH_SCREENSHOTS", {});
            setApplicationReturnValue (studio::synth::runSynthIntegrationTest (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-test-sampler")
        {
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_SAMPLER_SCREENSHOTS", {});
            setApplicationReturnValue (studio::sampler::runSamplerIntegrationTest (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-adaptive-workspace-review")
        {
            Window reviewWindow;
            auto& view = *static_cast<StudioView*> (reviewWindow.getContentComponent());
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_M9_SCREENSHOTS", {});
            setApplicationReturnValue (view.runAdaptiveWorkspaceReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-instrument-workspace-review")
        {
            Window reviewWindow;
            auto& view = *static_cast<StudioView*> (reviewWindow.getContentComponent());
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_INSTRUMENT_SCREENSHOTS", {});
            setApplicationReturnValue (view.runInstrumentWorkspaceReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
        if (commandLine == "--studio-interface-review")
        {
            StudioView view;
            const auto path = SystemStats::getEnvironmentVariable ("STUDIO_INTERFACE_SCREENSHOTS", {});
            setApplicationReturnValue (view.runInterfaceReview (path.isEmpty() ? File() : File (path)));
            quit();
            return;
        }
       #else
        ignoreUnused (commandLine);
       #endif
        window = std::make_unique<Window> (false);
        window->enterStartupFullScreen();
        auto* view = static_cast<StudioView*> (window->getContentComponent());
        for (const auto& file : startupDocuments) view->queueDocumentOpen (file);
        startupDocuments.clear();
        for (const auto& file : studio::documents::parse (commandLine)) view->queueDocumentOpen (file);
        // Let the initial macOS open-document event arrive before showing artwork.
        Timer::callAfterDelay (500, [safe = Component::SafePointer<StudioView> (view)]
        { if (safe != nullptr) safe->showStartupWelcome(); });
       #if JUCE_MAC
        appMenu.target = static_cast<StudioView*> (window->getContentComponent());
        MenuBarModel::setMacMainMenu (&appMenu);
       #endif
    }
    void anotherInstanceStarted (const String& commandLine) override
    {
        if (samplerWindow != nullptr)
        {
            samplerWindow->setMinimised (false);
            samplerWindow->toFront (true);
            return;
        }
        const auto files = studio::documents::parse (commandLine);
        for (const auto& file : files)
        {
            if (window != nullptr)
                static_cast<StudioView*> (window->getContentComponent())->queueDocumentOpen (file);
            else startupDocuments.addIfNotAlreadyThere (file);
        }
        if (window != nullptr && ! files.isEmpty())
        {
            window->setMinimised (false);
            window->toFront (true);
        }
    }
    void shutdown() override
    {
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (nullptr);
        appMenu.target = nullptr;
       #endif
        const auto started=Time::getMillisecondCounterHiRes();
        samplerWindow.reset();
        window.reset();
        workflowTiming("Close: full window, Edit and engine destruction",started);
    }
    void systemRequestedQuit() override
    {
        if (samplerWindow != nullptr)
            samplerWindow->requestQuit();
        else if (window != nullptr)
            static_cast<StudioView*> (window->getContentComponent())->requestQuit();
    }

private:
    static bool isSamplerBundle()
    {
        return File::getSpecialLocation (File::currentExecutableFile).getFileNameWithoutExtension()
            == studio::sampler::authoring::executable;
    }

    std::unique_ptr<studio::sampler::authoring::Window> samplerWindow;
    StudioApplicationMenu appMenu;
    Array<File> startupDocuments;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (StudioApplication)
