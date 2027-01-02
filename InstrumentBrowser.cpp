#include "GarritanProfiles.h"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InstrumentBrowser.h"
#include "InstrumentImportWindow.h"
#include "StudioSynth.h"
#include "StudioSoundFont.h"
#include "StudioGeneralMidi.h"
#include "StudioUI.h"
#include "StudioInstrumentIcons.h"
#include "StudioLibraryManager.h"
#include "AlchemyBatch.h"
#include <algorithm>
#include <map>
#include <optional>
#include <set>

using namespace juce;

namespace studio
{
namespace
{
bool isAria (const PluginDescription& plugin)
{
    return plugin.name.containsIgnoreCase ("ARIA Player")
        || (plugin.manufacturerName.containsIgnoreCase ("Garritan") && plugin.name.containsIgnoreCase ("ARIA"));
}

// Source and format are metadata, not competing musical families.
String browserFamily (const String& family)
{
    if (family.equalsIgnoreCase ("Keys") || family.equalsIgnoreCase ("Keyboards") || family.equalsIgnoreCase ("Pianos"))
        return "Keyboards";
    if (family.equalsIgnoreCase ("Flutes & Pipes") || family.equalsIgnoreCase ("Reeds") || family.equalsIgnoreCase ("Woodwind"))
        return "Woodwinds";
    if (family.equalsIgnoreCase ("Guitars") || family.equalsIgnoreCase ("Harp"))
        return "Guitars & Plucked";
    if (family.equalsIgnoreCase ("Ensembles & Choir") || family.equalsIgnoreCase ("Voices") || family.equalsIgnoreCase ("Choir"))
        return "Voices & Ensembles";
    if (family.equalsIgnoreCase ("Organs")) return "Keyboards";
    if (family.equalsIgnoreCase ("Electronic")) return "Synthesizers";
    if (family.equalsIgnoreCase ("Guitars & plucked")) return "Guitars & Plucked";
    if (family.equalsIgnoreCase ("Strings") || family.equalsIgnoreCase ("Orchestral Strings"))
        return "Strings";
    if (family.equalsIgnoreCase ("Chromatic Percussion") || family.equalsIgnoreCase ("Percussion"))
        return "Percussion";
    if (family.equalsIgnoreCase ("Synth") || family.equalsIgnoreCase ("Synth Sounds") || family.equalsIgnoreCase ("Synth Effects") || family.equalsIgnoreCase ("Synth Pads"))
        return "Synthesizers";
    if (family.equalsIgnoreCase ("Studio") || family.equalsIgnoreCase ("Audio Units") || family.equalsIgnoreCase ("Apple Sounds") || family.equalsIgnoreCase ("SoundFonts"))
        return "Engines & Plug-ins";
    return family;
}

// Presentation only: original names, IDs, filenames and comparison keys stay intact.
String garritanOrdinal (const String& name)
{
    return name.length() > 3 && name.substring (0, 2).containsOnly ("0123456789")
        && name[2] == ' ' && name.substring (0, 2) != "00"
        ? name.substring (0, 2) : String();
}
String nativeSourceLabel (const String& id)
{
    if (id == nativeLibrary::gpo4.id) return "Garritan Personal Orchestra 4";
    if (id == nativeLibrary::gpo5.id) return "Garritan Personal Orchestra 5";
    if (id == nativeLibrary::gos.id) return "Garritan Orchestral Strings";
    if (id == nativeLibrary::io.id) return "Garritan Instant Orchestra";
    if (id == nativeLibrary::jabb.id) return "Garritan Jazz & Big Band 3";
    if (id == nativeLibrary::comb.id) return "Garritan Concert & Marching Band 2";
    if (id == nativeLibrary::world.id) return "Garritan World Instruments";
    if (id == nativeLibrary::harps.id) return "Garritan Harps";
    return {};
}
String nativeSourceShortLabel (const String& id)
{
    if (id == nativeLibrary::gpo4.id) return "GPO4";
    if (id == nativeLibrary::gpo5.id) return "GPO5";
    if (id == nativeLibrary::gos.id) return "GOS";
    if (id == nativeLibrary::io.id) return "Instant Orchestra";
    if (id == nativeLibrary::jabb.id) return "Jazz & Big Band";
    if (id == nativeLibrary::comb.id) return "Concert & Marching Band";
    if (id == nativeLibrary::world.id) return "World Instruments";
    if (id == nativeLibrary::harps.id) return "Garritan Harps";
    return {};
}
String exsSourceLabel (const File& folder, const String& fallback)
{
    // The import report identifies the original definition root, not the
    // potentially identical "Sampler Instruments" folder name.
    const auto report = folder.getChildFile ("EXS Import Report.txt");
    if (report.existsAsFile() && ! report.isSymbolicLink())
    {
        FileInputStream stream (report);
        if (stream.openedOk())
        {
            const auto signature = stream.readNextLine();
            const auto definitions = stream.readNextLine();
            if (signature.startsWith ("EXS") && definitions.startsWith ("Definitions: "))
            {
                const auto path = definitions.fromFirstOccurrenceOf ("Definitions: ", false, false).trim();
                if (path.startsWith ("/Library/Application Support/Logic/")) return "EXS: Logic Pro";
                if (path.startsWith ("/Library/Application Support/GarageBand/")) return "EXS: GarageBand";
            }
        }
    }
    return "EXS: " + fallback;
}

void drawInstrument (Graphics& g, Rectangle<float> bounds, const String& name, const String& family, bool effect, Colour colour)
{
    drawInstrumentIcon(g,bounds,effect?InstrumentIcon::effect:instrumentIcon(name,family),colour);
}
}

InstrumentBrowser::InstrumentBrowser (KnownPluginList& source, PropertiesFile* prefs, File registeredCatalog)
    : known (source), preferences (prefs),
      registeredCatalogFile (registeredCatalog == File() ? library::directory().getChildFile("Catalog.xml") : registeredCatalog)
{
    if (preferences != nullptr)
    {
        importedDirectory = preferences->getFile().getSiblingFile ("Imported Instruments");
        const auto external = preferences->getValue ("studio.recoveryContentFolder");
        if (File::isAbsolutePath (external)) externalRecoveryDirectory = File (external);
        preferredDetailsWidth = jlimit (180, 420, preferences->getIntValue ("studio.browserDetailsWidth", 258));
        const auto parsed = JSON::parse (preferences->getValue ("studio.browserFavourites", "[]"));
        if (auto* array = parsed.getArray())
            for (const auto& value : *array)
                if (value.isString())
                    favouriteKeys.addIfNotAlreadyThere (value.toString());
    }
    for (auto* list : { &familyList, &typeList, &resultList })
    {
        list->setColour (ListBox::backgroundColourId, colours::canvas);
        addAndMakeVisible (*list);
    }
    familyList.setName ("Instrument families");
    typeList.setName ("Instrument types");
    resultList.setName ("Instrument results");
    familyList.setModel (&familyRows);
    typeList.setModel (&typeRows);
    resultList.setModel (&resultRows);
    for (Component* item : std::initializer_list<Component*> {
             &search, &compactFamily, &compactType, &libraryView, &sourceView, &manage, &libraryManager, &detailsTitle, &instrumentName, &vendor,
             &explanation, &status, &count, &load, &add, &programs, &favourite, &favouritesFilter, &ariaTools, &importLibrary, &close })
        addAndMakeVisible (*item);
    search.setTitle ("Search instruments");
    search.setTextToShowWhenEmpty ("Search instruments, formats or makers", colours::secondary);
    search.setColour (TextEditor::backgroundColourId, colours::control);
    search.setColour (TextEditor::outlineColourId, colours::divider);
    search.onTextChange = [this] { rebuildResults(); };
    libraryView.setTitle ("Instrument library source");
    libraryView.setTooltip ("Choose native sounds, Apple plug-ins, or all sources.");
    libraryManager.setTooltip ("Open the sample library manager");
    libraryManager.onClick = [this]
    {
            if(libraryWindow){libraryWindow->toFront(true);return;}
            DialogWindow::LaunchOptions options;
            options.dialogTitle="Studio Universal Instrument Library";
            options.dialogBackgroundColour=colours::panel;
            options.useNativeTitleBar=true;options.resizable=true;options.componentToCentreAround=this;
            const auto safe=Component::SafePointer<InstrumentBrowser>(this);
            auto* manager=new library::Manager([safe](sampler::Instrument instrument,library::Presentation presentation)
            {
                if(safe&&safe->loadLibraryInstrument)safe->loadLibraryInstrument(std::move(instrument),std::move(presentation));
            });
            manager->onCatalogChanged=[safe]{if(safe)safe->rebuildCatalog();};
            options.content.setOwned(manager);
            libraryWindow=options.launchAsync();
    };
    libraryView.onChange = [this]
    {
        const int id=libraryView.getSelectedId();
        nativeOnly=id==1||id==9;
        packageFilter=id==9?String("allVersions"):String();
        collection=id==2?Collection::appleSounds:id==3?Collection::appleEffects:Collection::instruments;
        sourceFilter.clear();
        family = "All Instruments";
        type = "All Types";
        rebuildCatalog();
    };
    sourceView.setTitle ("Source library");
    sourceView.setTooltip ("Choose a library.");
    sourceView.onChange = [this]
    {
        if (refreshing) return;
        const auto index = sourceView.getSelectedItemIndex();
        if (! isPositiveAndBelow (index, sources.size())) return;
        sourceFilter = index == 0 ? String() : sources[index];
        family = "All Instruments"; type = "All Types";
        rebuildFamilies();
    };
    compactFamily.setTitle ("Instrument family");
    compactFamily.onChange = [this]
    {
        const auto index = compactFamily.getSelectedItemIndex();
        if (! refreshing && isPositiveAndBelow (index, families.size()))
        {
            family = families[index]; type = "All Types";
            rebuildTypes();
        }
    };
    compactType.setTitle ("Instrument type");
    compactType.onChange = [this]
    {
        const auto index = compactType.getSelectedItemIndex();
        if (isPositiveAndBelow (index, types.size()))
            typeList.selectRow (index);
    };
    detailsTitle.setText ("INSTRUMENT DETAILS", dontSendNotification);
    detailsTitle.setFont (FontOptions (10.5f, Font::bold));
    instrumentName.setFont (FontOptions (14.0f, Font::bold));
    for (auto* label : { &detailsTitle, &vendor, &explanation, &status, &count })
        label->setColour (Label::textColourId, colours::secondary);
    explanation.setMinimumHorizontalScale (1.0f);
    status.setMinimumHorizontalScale (1.0f);
    vendor.setMinimumHorizontalScale (1.0f);
    instrumentName.setMinimumHorizontalScale (1.0f);
    count.setJustificationType (Justification::centredRight);
    load.setColour (TextButton::buttonColourId, colours::action);
    load.setColour (TextButton::textColourOffId, colours::rail);
    load.setTooltip ("Load the selected instrument on the selected track");
    add.setTooltip ("Create a track with the selected instrument");
    load.onClick = [this] { loadSelected (false); };
    add.onClick = [this] { loadSelected (true); };
    programs.setTooltip ("Select a sound program exposed by the Apple Audio Unit installed on this track");
    programs.onClick = [this]
    {
        if (const auto* entry = selected(); entry != nullptr && entry->apple && ! entry->effect
            && entry->plugin.createIdentifierString() == hostedAppleIdentifier && browseApplePrograms)
            browseApplePrograms (entry->plugin, programs);
    };

    importLibrary.setEnabled (importedDirectory != File());
    importLibrary.onClick = [this]
    {
        if (! importer)
        {
            importer = std::make_unique<instrumentimport::ImportWindow> (importedDirectory, externalRecoveryDirectory);
            importer->onCatalogChanged = [this] { rebuildCatalog(); };
            importer->onRecoveryDirectoryChanged = [this] (const File& folder)
            {
                externalRecoveryDirectory = folder;
                if (preferences)
                {
                    preferences->setValue ("studio.recoveryContentFolder", folder.getFullPathName());
                    preferences->saveIfNeeded();
                }
                rebuildCatalog();
            };
        }
        rebuildCatalog();
        importer->setVisible (true);
        importer->toFront (true);
    };
    manage.onClick = [this] { if (openPluginManager) openPluginManager(); };
    close.onClick = [this] { if (onClose) onClose(); };
    ariaTools.setTooltip ("Discover Garritan/ARIA instruments and register presets");
    ariaTools.onClick = [this] { if (openAriaCatalog) openAriaCatalog (ariaTools); };
    favourite.setTooltip ("Mark this instrument as a favorite or remove its favorite");
    favourite.onClick = [this]
    {
        if (const auto* entry = selected())
        {
            if (favouriteKeys.contains (entry->key))
                favouriteKeys.removeString (entry->key);
            else
                favouriteKeys.addIfNotAlreadyThere (entry->key);
            saveFavourites();
            rebuildResults();
        }
    };
    favouritesFilter.setClickingTogglesState (true);
    favouritesFilter.setTooltip ("Show only favorite instruments");
    favouritesFilter.onClick = [this]
    {
        favouritesOnly = favouritesFilter.getToggleState();
        rebuildResults();
    };
    appearanceChanged();
    known.addChangeListener (this);
    soundfont::libraryChanges().addChangeListener(this);
    alchemy::presetChanges().addChangeListener(this);
    rebuildCatalog();
}

InstrumentBrowser::~InstrumentBrowser()
{
    if(libraryWindow)libraryWindow->exitModalState(0);
    known.removeChangeListener (this);
    soundfont::libraryChanges().removeChangeListener(this);
    alchemy::presetChanges().removeChangeListener(this);
    for (auto* list : { &familyList, &typeList, &resultList })
        list->setModel (nullptr);
}

void InstrumentBrowser::saveFavourites()
{
    if (preferences == nullptr) return;
    Array<var> keys;
    for (const auto& key : favouriteKeys)
        keys.add (var (key));
    preferences->setValue ("studio.browserFavourites", JSON::toString (var (keys), true));
    preferences->saveIfNeeded();
}

void InstrumentBrowser::changeListenerCallback (ChangeBroadcaster*) { rebuildCatalog(); }

void InstrumentBrowser::setAriaCatalog (const aria::Catalog& catalog)
{
    ariaCatalog = &catalog;
    rebuildCatalog();
}

std::optional<aria::Patch> InstrumentBrowser::selectedAriaPatch() const
{
    if (const auto* item = selected(); item != nullptr && item->patch != nullptr
        && item->patch->canCapture())
        return *item->patch;
    return {};
}

int InstrumentBrowser::librarySelectionId() const
{
    if(collection!=Collection::instruments)return static_cast<int>(collection)+1;
    if(packageFilter=="allVersions")return 9;
    return nativeOnly?1:5;
}
bool InstrumentBrowser::matchesPackage(const Entry& e) const
{
    if(packageFilter.isEmpty()||packageFilter=="allVersions")return true;
    if(packageFilter=="other")return e.packageId.isNotEmpty()&&e.packageId!=nativeLibrary::gpo4.id&&e.packageId!=nativeLibrary::gpo5.id&&e.packageId!=nativeLibrary::gos.id&&e.packageId!=nativeLibrary::io.id&&e.packageId!=nativeLibrary::jabb.id&&e.packageId!=nativeLibrary::comb.id&&e.packageId!=nativeLibrary::world.id&&e.packageId!=nativeLibrary::harps.id;
    return e.packageId==packageFilter;
}
void InstrumentBrowser::rebuildLibraryChoices()
{
    libraryView.clear (dontSendNotification);
    libraryView.addItem ("Native Studio", 1);
    libraryView.addItem ("Apple Sounds", 2);
    libraryView.addItem ("Apple Effects", 3);
    libraryView.addItem ("All Sources", 5);
    libraryView.addSeparator();
    libraryView.addItem ("All Native Versions", 9);
    libraryView.setSelectedId (librarySelectionId(), dontSendNotification);
}

void InstrumentBrowser::rebuildCatalog()
{
    entries.clear();
    if (!nativeOnly)
    {
    bool hasAria = false;
    std::optional<PluginDescription> dls;
    Array<PluginDescription> ariaUnits;
    for (const auto& plugin : known.getTypes())
    {
        if (plugin.pluginFormatName != "AudioUnit") continue;
        const bool aria = isAria (plugin);
        hasAria |= aria;
        if (aria) ariaUnits.add (plugin);
        const bool apple = ! aria && plugin.manufacturerName.containsIgnoreCase ("Apple");
        const bool effect = apple && ! plugin.isInstrument;
        if (apple && plugin.isInstrument && plugin.name.containsIgnoreCase ("DLSMusicDevice"))
            dls = plugin;
        if (! plugin.isInstrument && ! aria && ! effect) continue;
        const String type = plugin.category.isNotEmpty()
            ? plugin.category : effect ? "Audio Effect" : "Instrument";
        entries.push_back ({ plugin.createIdentifierString(), plugin.name,
            effect ? "Apple Effects" : aria ? "Orchestral" : apple ? "Apple Sounds" : "Audio Units",
            aria ? "Sample Player" : type, plugin.manufacturerName + " | Audio Unit",
            effect ? "Apple effect. Add it to an instrument or audio track, then edit its real parameters."
              : aria ? "Choose library patches in the hosted ARIA editor."
              : apple ? "Apple sound device. Load it and browse the programs the AU actually exposes."
                      : "Scanned Audio Unit instrument.",
            plugin, true, effect, apple });
    }
    // DLSMusicDevice is a General MIDI sound bank, not just a generic
    // AU editor. Offer its real 128 GM1 program numbers as library entries.
    // These are named GM slots in the standard Apple bank; they are not
    // claims about patches in custom SF2/DLS files.
    if (dls.has_value())
        for (int index = 0; index < 128; ++index)
            entries.push_back ({ "apple-dls-gm-" + String (index),
                String (gm::displayNumber (index)).paddedLeft ('0', 3) + "  " + gm::name (index),
                gm::family (index), gm::family (index), "Apple DLSMusicDevice | General MIDI",
                "GM program " + String (gm::displayNumber (index))
                    + " on MIDI channel 1. Load through the installed Apple DLSMusicDevice.",
                *dls, true, false, true, index });

    if (! hasAria)
        entries.push_back ({ "missing-aria", "ARIA Player", "Orchestral", "Sample Player", "Garritan | Audio Unit",
                             "Install and scan the ARIA Audio Unit in Plug-ins.", {}, false });
    if (ariaCatalog != nullptr)
        for (const auto& [id, patch] : ariaCatalog->patches())
        {
            if (patch.kind == "original") continue;
            const auto capture = ariaCatalog->preset (patch);
            PluginDescription unit;
            for (const auto& candidate : ariaUnits)
            {
                if (capture.state.isNotEmpty()
                    && (candidate.createIdentifierString() != capture.pluginId
                        || candidate.version != capture.pluginVersion))
                    continue;
                unit = candidate;
                if (candidate.name.equalsIgnoreCase ("ARIA Player")) break;
            }
            const bool available = unit.name.isNotEmpty() && patch.present
                && (patch.kind == "sfz" || capture.state.isNotEmpty());
            const auto description = capture.state.isNotEmpty() && ! available
                ? String ("Requires the ARIA Audio Unit version used to capture this preset.")
                : ariaCatalog->status (patch);
            const auto patchStatus = ! available && patch.present && patch.kind == "snapshot" && capture.state.isEmpty()
                ? "Possible ensemble" : ! available ? "Unavailable" : capture.state.isNotEmpty() ? "Recall preset"
                : patch.missingSamples > 0 ? "Check samples in ARIA" : "Choose patch in ARIA";
            const auto separator = String::fromUTF8 (" — ");
            entries.push_back ({ "aria:" + id, patch.name + separator + patch.library + separator + "ARIA",
                patch.family, patch.library, "ARIA Player required",
                description + " | " + patch.health + " | " + patch.source.getFullPathName(),
                unit, available, false, false, -1, {}, &patch, patchStatus });
        }
    }
    entries.push_back({"studio-synth-obsidian", "Studio Obsidian", "Synth", "Obsidian", "Studio | Native instrument", "Unified native synth workstation. Four-source graph, live signal display and blend field. Simple engines remain available in Obsidian Simple Modes.", {}, true});
    for (int i = 0; i < 7; ++i)
    {
        const auto engine = static_cast<synth::Family> (i);
        const auto title = synth::familyName (engine);
        entries.push_back ({ "studio-synth-" + synth::familyKey (engine), "Obsidian Simple | " + title, "Synth", title,
                            "Studio | Native instrument", "Open " + title + " factory sounds and edit the instrument.", {}, true });
    }
    for (const auto& sound : synth::catalog().sounds)
        entries.push_back ({ "studio-preset-" + sound.id, sound.name, "Synth Sounds",
                             synth::familyName (sound.family), "Obsidian | " + sound.category,
                             sound.summary, {}, true });
    for(const auto& preset:obsidian::alchemyBatch::entries()){
        Entry e;
        e.key=preset.id;e.name=preset.name;e.family=preset.category;e.type="Obsidian";
        e.vendor="Alchemy (Native) | "+preset.pack;e.source="Alchemy (Native)";
        e.description=preset.pack+" / "+preset.relative+" | Native approximation; audition before use.";
        e.preset=preset.file;e.available=true;entries.push_back(std::move(e));
    }
    if (!nativeOnly)
    for(const auto& bank : soundfont::recentLibrary())
        for(const auto& p : bank)
        {
            Entry e;
            e.sfBank=int(p.getProperty("bank"));e.sfProgram=int(p.getProperty("program"));e.sfFingerprint=bank.getProperty("fingerprint").toString();
            e.key="sf:"+e.sfFingerprint+":"+String(e.sfBank)+":"+String(e.sfProgram);
            e.name=p.getProperty("name").toString();e.family="SoundFonts";e.type=e.sfBank==128?"Percussion":"SoundFont";
            e.vendor="Studio SoundFont";e.preset=File(bank.getProperty("path").toString());
            e.description=e.preset.getFileName()+" | Bank "+String(e.sfBank)+" Program "+String(e.sfProgram);e.available=true;
            entries.push_back(std::move(e));
        }
    entries.push_back ({ "studio-soundfont", "Studio SoundFont", "Studio", "SoundFont", "Studio | Native instrument", "Play SF2 and SF3 banks directly with FluidSynth. Open a bank in the instrument editor.", {}, true });
    entries.push_back ({ "studio-sampler", "Studio Sampler", "Studio", "Sampler", "Studio | Native instrument",
                         "Play WAV and AIFF samples, edit the sound, and build multisample instruments.", {}, true });
    // EXS batch presets live in their own hierarchy. Include them in Native
    // Studio as well as the universal browser; use relative paths as identities.
    const auto exsRoot = importedDirectory.getChildFile ("EXS Libraries");
    if (exsRoot.isDirectory() && ! exsRoot.isSymbolicLink())
        for (const auto& libraryFolder : RangedDirectoryIterator (exsRoot, false, "*", File::findDirectories, File::FollowSymlinks::no))
        {
            const auto folder = libraryFolder.getFile();
            const auto stem = folder.getFileName();
            const auto suffix = stem.fromLastOccurrenceOf ("-", false, false);
            if (suffix.length() != 16 || ! suffix.containsOnly ("0123456789abcdef")) continue;
            const auto label = stem.upToLastOccurrenceOf ("-", false, false);
            const auto sourceLabel = exsSourceLabel (folder, label);
            for (const auto& item : RangedDirectoryIterator (folder, true, "*.studiosampler", File::findFiles, File::FollowSymlinks::no))
            {
                const auto file = item.getFile();
                const auto name = file.getFileNameWithoutExtension();
                entries.push_back ({ "imported:" + file.getRelativePathFrom (importedDirectory), name,
                    "Imported Libraries", "Studio Sampler", "EXS | " + label,
                    "EXS native preset | " + file.getRelativePathFrom (folder), {}, true, false, false, -1, file });
                entries.back().source = sourceLabel;
            }
        }
    if (!nativeOnly)
    {
    if (importedDirectory.isDirectory())
        for (const auto& item : RangedDirectoryIterator (importedDirectory, false, "*.studiosampler",
                 File::findFiles, File::FollowSymlinks::no))
        {
            const auto file = item.getFile();
            const auto stem = file.getFileNameWithoutExtension();
            const auto suffix = stem.fromLastOccurrenceOf ("-", false, false);
            const auto display = suffix.length() == 16 && suffix.containsOnly ("0123456789abcdef")
                ? stem.upToLastOccurrenceOf ("-", false, false) : stem;
            entries.push_back ({ "imported:" + file.getFileName(), display,
                "Imported Libraries", "Studio Sampler", "Studio | Imported instrument",
                "Native preset using samples in the original library folder.", {}, true, false, false, -1, file });
        }
    std::map<String, File> recoveredInstruments;
    // Previously selected per-profile content roots are also registered,
    // without a new source conversion. Offline roots are simply skipped.
    std::set<File> recoveryRoots{importedDirectory,externalRecoveryDirectory};
    const auto locations=importedDirectory.getSiblingFile("Garritan Import Locations.xml");
    for(const auto& p:recovery::profiles){
        const auto saved=recovery::readLocations(locations,p.id);
        if(saved.destination!=File())recoveryRoots.insert(saved.destination);
    }
    for (const auto& root : recoveryRoots)
    {
        if (root == File()) continue;
        const auto recovered = root.getChildFile ("Recovered");
        if (! recovered.isDirectory() || recovered.isSymbolicLink()) continue;
        for (const auto& item : RangedDirectoryIterator (recovered, false, "*", File::findDirectories, File::FollowSymlinks::no))
        {
            const auto identity = item.getFile();
            const auto id = identity.getFileName();
            if (id.length() != 64 || ! id.containsOnly ("0123456789abcdef")) continue;
            auto& latest = recoveredInstruments[id];
            for (const auto& revision : RangedDirectoryIterator (identity, false, "*", File::findDirectories, File::FollowSymlinks::no))
            {
                const auto folder = revision.getFile();
                const auto version = folder.getFileName();
                if (version.length() != 64 || ! version.containsOnly ("0123456789abcdef")) continue;
                for (const auto& preset : RangedDirectoryIterator (folder, false, "*.studiosampler",
                        File::findFiles, File::FollowSymlinks::no))
                    if (latest == File() || latest.getLastModificationTime() < preset.getFile().getLastModificationTime()
                        || (latest.getLastModificationTime() == preset.getFile().getLastModificationTime() && latest < preset.getFile()))
                        latest = preset.getFile();
            }
        }
    }
    for (const auto& [id, latest] : recoveredInstruments)
        if (latest != File())
        {
            const auto sourceName = latest.getFileNameWithoutExtension();
            const auto family = library::suggestedFamily (sourceName);
            const auto name = sourceName.equalsIgnoreCase ("Steinway Piano")
                ? String ("Concert Grand Piano") : sourceName;
            String provenance=sourceName, sourceLibrary="Recovered Libraries";
            const auto manifest=latest.getSiblingFile("Manifest.xml");
            if(manifest.existsAsFile()&&manifest.getSize()<8*1024*1024){
                auto xml=XmlDocument::parse(manifest);
                if(xml&&xml->hasTagName("STUDIO_RECOVERED_INSTRUMENT")&&xml->getStringAttribute("profile").isNotEmpty())
                {
                    sourceLibrary=String(recovery::profile(xml->getStringAttribute("profile")).name);
                    provenance=sourceLibrary+" / "+sourceName;
                }
            }
            entries.push_back ({ "recovered:" + id, name,
                family == "Unclassified" ? String ("Imported Libraries") : family,
                "Studio Sampler", "Studio | Recovered instrument",
                "Recovered from " + provenance + ". See Compatibility.txt alongside the preset.", {}, true,
                false, false, -1, latest });
            entries.back().source = sourceLibrary + " (Native)";
            }
    }
    library::Catalog registered;
    if(library::read(registeredCatalogFile,registered).wasOk())
        for(const auto& instrument:registered.entries)
            if(instrument.packageId.isNotEmpty()){
                entries.push_back({"native-library:"+instrument.instrumentId,instrument.name,instrument.family,
                    "Studio Sampler",instrument.hierarchy,instrument.report,{},instrument.available,false,false,-1,instrument.source});
                auto& added=entries.back();
                added.packageId=instrument.packageId;added.libraryLabel=library::packageLabel(instrument.packageId);
                added.source=nativeSourceLabel(instrument.packageId);
                if(added.source.isEmpty())added.source=added.libraryLabel;
                added.shortSource=nativeSourceShortLabel(instrument.packageId);
                added.vendor=added.libraryLabel+" | "+instrument.hierarchy;
                if(packageFilter==nativeLibrary::gos.id&&instrument.packageId==nativeLibrary::gos.id)
                    added.family=instrument.hierarchy.upToFirstOccurrenceOf("/",false,false);
                if(instrument.available)
                    added.comparisonKey=library::nativeDuplicateKey(instrument.comparisonSignature,instrument.name,instrument.family);
            }
    for (auto& entry : entries)
    {
        if (entry.source.isEmpty())
        {
            if (entry.patch != nullptr) entry.source = entry.patch->library + " (ARIA)";
            else if (entry.sfBank >= 0) entry.source = "SoundFont: " + entry.preset.getFileNameWithoutExtension();
            else if (entry.key.startsWith ("native-library:")) entry.source = entry.description.upToFirstOccurrenceOf (" | ", false, false);
            else if (entry.key.startsWith ("imported:")) entry.source = "Imported Native Instruments";
            else if (entry.key.startsWith ("studio-preset-")) entry.source = "Studio Factory Sounds";
            else if (entry.key.startsWith ("studio-synth-") && entry.key != "studio-synth-obsidian") entry.source = "Obsidian Simple Modes";
            else if (entry.key.startsWith ("studio-")) entry.source = "Studio Engines";
            else if (entry.gmProgram >= 0) entry.source = "Apple General MIDI";
            else if (entry.apple) entry.source = "Apple Audio Units";
            else if (entry.key == "missing-aria" || isAria (entry.plugin)) entry.source = "Garritan ARIA";
            else entry.source = entry.plugin.manufacturerName.isNotEmpty()
                ? entry.plugin.manufacturerName + " (Audio Units)" : String ("Audio Units");
        }
        if (! entry.effect)
        {
            // Classify playable SoundFont programs by their name when possible.
            // Do not classify an unknown recording as a different instrument.
            if (entry.sfProgram >= 0)
            {
                const auto suggested = library::suggestedFamily (entry.name);
                if (entry.sfBank == 128) entry.family = "Percussion";
                else if (suggested != "Unclassified" && suggested.isNotEmpty()) entry.family = suggested;
                else entry.family = "Other Sounds";
            }
            if (entry.key.startsWith ("imported:"))
            {
                const auto suggested = library::suggestedFamily (entry.name);
                if (suggested != "Unclassified") entry.family = suggested;
            }
            if (entry.key == "missing-aria" || (entry.patch == nullptr && isAria (entry.plugin)))
                entry.family = "Engines & Plug-ins";
            entry.family = browserFamily (entry.family);
        }
    }
    // Strip bank order numbers only for the known native Garritan libraries.
    // Retain them as suffixes for names that would otherwise be ambiguous.
    std::map<std::pair<String, String>, int> displayCounts;
    for (auto& entry : entries)
    {
        const auto ordinal = nativeSourceLabel (entry.packageId).isNotEmpty() ? garritanOrdinal (entry.name) : String();
        entry.displayName = ordinal.isNotEmpty() ? entry.name.substring (3) : entry.name;
        if (entry.shortSource.isEmpty()) entry.shortSource = entry.source;
        ++displayCounts[{entry.packageId, entry.displayName.toLowerCase()}];
    }
    for (auto& entry : entries)
        if (entry.displayName != entry.name
            && displayCounts[{entry.packageId, entry.displayName.toLowerCase()}] > 1)
            entry.displayName += " (" + garritanOrdinal (entry.name) + ")";
    std::stable_sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b)
    {
        if (a.available != b.available) return a.available;
        const auto byName=a.displayName.compareNatural(b.displayName);
        if(byName!=0)return byName<0;
        if(a.packageId!=b.packageId)return a.packageId>b.packageId;
        return a.key<b.key;
    });
    rebuildLibraryChoices();
    rebuildSources();
}

bool InstrumentBrowser::matchesCollection (const Entry& entry) const
{
    return (collection == Collection::appleEffects) == entry.effect
        && (collection != Collection::appleSounds || entry.apple) && matchesPackage(entry);
}

bool InstrumentBrowser::matchesSource (const Entry& entry) const
{
    if(entry.source=="Obsidian Simple Modes" && sourceFilter.isEmpty())
        return entry.key==selectedKey || favouriteKeys.contains(entry.key) || search.getText().trim().isNotEmpty();
    return sourceFilter.isEmpty() || entry.source == sourceFilter;
}

void InstrumentBrowser::rebuildSources()
{
    sources.clear();
    for (const auto& entry : entries)
        if (matchesCollection (entry)) sources.addIfNotAlreadyThere (entry.source);
    sources.sortNatural();
    if (! sources.contains (sourceFilter)) sourceFilter.clear();
    sources.insert (0, "All Libraries");
    {
        ScopedValueSetter<bool> updating (refreshing, true);
        sourceView.clear (dontSendNotification);
        sourceView.addItemList (sources, 1);
        sourceView.setSelectedItemIndex (sourceFilter.isEmpty() ? 0 : sources.indexOf (sourceFilter), dontSendNotification);
    }
    rebuildFamilies();
}

void InstrumentBrowser::rebuildFamilies()
{
    families.clear();
    families.add ("All Instruments");
    for (const auto& entry : entries)
        if (matchesCollection (entry) && matchesSource (entry))
            families.addIfNotAlreadyThere (entry.family);
    families.sortNatural();
    families.removeString ("All Instruments");
    families.insert (0, "All Instruments");
    if (! families.contains (family) || family.isEmpty()) family = "All Instruments";
    {
        ScopedValueSetter<bool> updating (refreshing, true);
        familyList.updateContent();
        familyList.selectRow (families.indexOf (family));
        compactFamily.clear (dontSendNotification);
        compactFamily.addItemList (families, 1);
        compactFamily.setSelectedItemIndex (families.indexOf (family), dontSendNotification);
    }
    rebuildTypes();
    resized();
}

void InstrumentBrowser::rebuildTypes()
{
    types.clear();
    types.add ("All Types");
    for (const auto& entry : entries)
        if (matchesCollection (entry) && matchesSource (entry)
            && (family == "All Instruments" || entry.family == family))
            types.addIfNotAlreadyThere (entry.type);
    types.sortNatural();
    if (! types.contains (type) || type.isEmpty()) type = "All Types";
    {
        ScopedValueSetter<bool> updating (refreshing, true);
        typeList.updateContent();
        typeList.selectRow (types.indexOf (type));
        compactType.clear (dontSendNotification);
        compactType.addItemList (types, 1);
        compactType.setSelectedItemIndex (types.indexOf (type), dontSendNotification);
    }
    rebuildResults();
}

bool InstrumentBrowser::reviewLibraryFilters()
{
    const auto oldCollection = collection;
    const auto oldNativeOnly = nativeOnly;
    const auto oldSource = sourceFilter, oldPackage = packageFilter, oldFamily = family, oldType = type, oldKey = selectedKey;
    const auto oldSearch = search.getText();
    const auto oldFavourites = favouritesOnly;
    collection = Collection::instruments;
    sourceFilter.clear(); packageFilter.clear(); family = "All Instruments"; type = "All Types";
    search.setText ({}, false); favouritesOnly = false;
    rebuildCatalog();
    const int factory = sources.indexOf ("Studio Factory Sounds");
    bool ok = factory > 0 && sources[0] == "All Libraries" && families[0] == "All Instruments"
        && libraryView.getNumItems() == 5
        && garritanOrdinal ("01 3 Violins Grp 1 KS") == "01"
        && garritanOrdinal ("12 Brush Drum Kit") == "12"
        && garritanOrdinal ("808 Bass").isEmpty()
        && garritanOrdinal ("3 Violins").isEmpty()
        && nativeSourceLabel (nativeLibrary::gpo5.id) == "Garritan Personal Orchestra 5";
    const int engines=sources.indexOf("Studio Engines"), simple=sources.indexOf("Obsidian Simple Modes");
    ok=ok&&engines>0&&simple>0;
    if(engines>0&&simple>0){
        sourceView.setSelectedItemIndex(engines,dontSendNotification);sourceView.onChange();
        ok=ok&&std::count_if(filtered.begin(),filtered.end(),[this](size_t i){return entries[i].key.startsWith("studio-synth-");})==1;
        sourceView.setSelectedItemIndex(simple,dontSendNotification);sourceView.onChange();
        ok=ok&&filtered.size()==7;
    }
    if (factory > 0)
    {
        sourceView.setSelectedItemIndex (factory, dontSendNotification);
        sourceView.onChange();
        ok = ok && sourceFilter == "Studio Factory Sounds" && ! filtered.empty()
            && std::all_of (filtered.begin(), filtered.end(), [this] (size_t i)
               { return entries[i].source == "Studio Factory Sounds" && entries[i].key.startsWith ("studio-preset-"); });
        const int synth = families.indexOf ("Synthesizers");
        ok = ok && synth > 0;
        if (synth > 0)
        {
            compactFamily.setSelectedItemIndex (synth, dontSendNotification);
            compactFamily.onChange();
            ok = ok && ! filtered.empty() && std::all_of (filtered.begin(), filtered.end(), [this] (size_t i)
                { return entries[i].family == "Synthesizers" && entries[i].source == "Studio Factory Sounds"; });
        }
        search.setText ("studio-test-impossible-query-03218", false);
        rebuildResults();
        ok = ok && filtered.empty();
    }
    collection = oldCollection; nativeOnly = oldNativeOnly; sourceFilter = oldSource; packageFilter = oldPackage; family = oldFamily;
    type = oldType; selectedKey = oldKey;
    search.setText (oldSearch, false); favouritesOnly = oldFavourites;
    rebuildCatalog();
    return ok;
}

void InstrumentBrowser::rebuildResults()
{
    ScopedValueSetter<bool> updating (refreshing, true);
    filtered.clear();
    const auto query = search.getText().trim();
    int row = -1;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries[i];
        if (! matchesCollection (e) || ! matchesSource (e)
            || (family != "All Instruments" && family != e.family)
            || (type != "All Types" && type != e.type)
            || (favouritesOnly && ! favouriteKeys.contains (e.key)))
            continue;
        if (query.isNotEmpty() && ! (e.name + " " + e.displayName + " " + e.family + " " + e.type + " " + e.vendor + " " + e.source + " " + e.shortSource + " " + e.description).containsIgnoreCase (query))
            continue;
        filtered.push_back (i);
    }
    // Collapse only in the default native view, only among currently
    // visible/available verified counterparts. Never lose a favorite or
    // the currently selected (potentially loaded) older version.
    int consolidated=0;
    if(collection==Collection::instruments&&nativeOnly&&packageFilter.isEmpty()){
        std::set<String> preferred;
        for(auto i:filtered){
            const auto& e=entries[i];
            if(e.available&&e.packageId==nativeLibrary::gpo5.id&&e.comparisonKey.isNotEmpty())
                preferred.insert(e.comparisonKey);
        }
        const auto before=filtered.size();
        std::erase_if(filtered,[&](size_t i){
            const auto& e=entries[i];
            return e.available&&e.packageId==nativeLibrary::gpo4.id&&e.comparisonKey.isNotEmpty()
                &&preferred.count(e.comparisonKey)&&e.key!=selectedKey&&!favouriteKeys.contains(e.key);
        });
        consolidated=int(before-filtered.size());
    }
    for(size_t i=0;i<filtered.size();++i)if(entries[filtered[i]].key==selectedKey){row=int(i);break;}
    if (row < 0 && ! filtered.empty()) row = 0;
    selectedKey = row >= 0 ? entries[filtered[(size_t) row]].key : String();
    resultList.updateContent();
    resultList.selectRow (row);
    if (row < 0) resultList.deselectAllRows();
    familyList.repaint();
    typeList.repaint();
    resultList.repaint();
    count.setText (filtered.empty() ? "No matching instruments" : String (filtered.size()) + " results"
        +(consolidated>0?" ("+String(consolidated)+" identical versions hidden)":String()), dontSendNotification);
    updateDetails();
}

const InstrumentBrowser::Entry* InstrumentBrowser::selected() const
{
    const auto i = std::find_if (entries.begin(), entries.end(), [this] (const Entry& e) { return e.key == selectedKey; });
    return i == entries.end() ? nullptr : &*i;
}

void InstrumentBrowser::setLoadContext (bool ready, String name, String restriction,
                                         bool samplerOnTrack, bool synthOnTrack,
                                         bool effectReady, String loadedAppleId, int selectedGmProgram)
{
    if (canCreate == ready && targetName == name && targetRestriction == restriction
        && samplerOnTarget == samplerOnTrack && synthOnTarget == synthOnTrack
        && canInsertEffect == effectReady && hostedAppleIdentifier == loadedAppleId
        && currentGmProgram == selectedGmProgram) return;
    canCreate = ready;
    samplerOnTarget = samplerOnTrack;
    synthOnTarget = synthOnTrack;
    canInsertEffect = effectReady;
    hostedAppleIdentifier = std::move (loadedAppleId);
    currentGmProgram = selectedGmProgram;
    targetName = std::move (name);
    targetRestriction = std::move (restriction);
    updateDetails();
}

void InstrumentBrowser::browseAppleEffects()
{
    nativeOnly = false; packageFilter.clear();
    collection = Collection::appleEffects;
    sourceFilter.clear();
    libraryView.setSelectedId (3, dontSendNotification);
    family = "All Instruments";
    type = "All Types";
    rebuildCatalog();
}

void InstrumentBrowser::browseGeneralMidi()
{
    nativeOnly = false; packageFilter.clear();
    collection = Collection::appleSounds;
    sourceFilter.clear();
    libraryView.setSelectedId (2, dontSendNotification);
    family = "All Instruments";
    type = "All Types";
    rebuildCatalog();
}

void InstrumentBrowser::browseAllSounds()
{
    if (collection == Collection::instruments && nativeOnly && sourceFilter.isEmpty() && packageFilter.isEmpty()) return;
    nativeOnly = true; packageFilter.clear();
    collection = Collection::instruments;
    sourceFilter.clear();
    libraryView.setSelectedId (1, dontSendNotification);
    family = "All Instruments"; type = "All Types"; rebuildCatalog();
}

void InstrumentBrowser::syncLoadedSound (String key)
{
    if (key.isEmpty() || key == selectedKey || collection == Collection::appleEffects) return;
    auto found = std::find_if (entries.begin(), entries.end(), [&] (const Entry& e) { return e.key == key; });
    if (found == entries.end() && nativeOnly && (key.startsWith ("aria:") || key.startsWith ("recovered:") || key.startsWith ("imported:") || key.startsWith ("sf:")))
    {
        nativeOnly = false; collection = Collection::instruments; sourceFilter.clear(); packageFilter.clear();
        libraryView.setSelectedId (5, dontSendNotification);
        rebuildCatalog();
        found = std::find_if (entries.begin(), entries.end(), [&] (const Entry& e) { return e.key == key; });
    }
    if (found == entries.end()) return;
    ScopedValueSetter<bool> guard (refreshing, true);
    if (! matchesSource (*found)) sourceFilter.clear();
    if (!matchesPackage(*found)) { packageFilter.clear(); libraryView.setSelectedId(librarySelectionId(),dontSendNotification); }
    family = found->family; type = "All Types"; selectedKey = key;
    search.setText ({}, false); favouritesOnly = false;
    favouritesFilter.setToggleState (false, dontSendNotification);
    if (collection != Collection::instruments) { nativeOnly = false; packageFilter.clear(); collection = Collection::instruments; libraryView.setSelectedId (5, dontSendNotification); }
    rebuildCatalog();
}

void InstrumentBrowser::setStatus (const String& message)
{
    statusMessage = message;
    updateDetails();
}

void InstrumentBrowser::loadSelected (bool newTrack)
{
    const auto* entry = selected();
    if (entry == nullptr || ! entry->available) return;
    if (! newTrack && ! entry->effect && (! canCreate || targetRestriction.isNotEmpty())) return;
    if (entry->key.startsWith("alchemy-a9:"))
    {
        if (loadSynth) loadSynth("obsidian-file:"+entry->preset.getFullPathName(),newTrack);
    }
    else if (entry->preset != File() && entry->sfBank < 0)
    {
        if (loadImportedSampler) loadImportedSampler (entry->preset, newTrack);
    }
    else if (entry->sfBank >= 0)
    {
        if(loadSoundFontPreset)loadSoundFontPreset(entry->preset,entry->sfBank,entry->sfProgram,entry->sfFingerprint,newTrack);
    }
    else if (entry->gmProgram >= 0)
    {
        if (loadGeneralMidi) loadGeneralMidi (entry->plugin, entry->gmProgram, newTrack);
    }
    else if (entry->effect)
    {
        if (! newTrack && canInsertEffect && insertAppleEffect)
            insertAppleEffect (entry->plugin);
    }
    else if (! newTrack && entry->apple && entry->plugin.createIdentifierString() == hostedAppleIdentifier)
    {
        if (openLoadedAppleEditor) openLoadedAppleEditor (entry->plugin);
    }
    else if (entry->key == "studio-soundfont")
    {
        if (loadSoundFont) loadSoundFont (newTrack);
    }
    else if (entry->key == "studio-sampler")
    {
        if (! newTrack && samplerOnTarget && openSampler) openSampler();
        else if (loadSampler) loadSampler (newTrack);
    }
    else if (entry->key.startsWith ("studio-preset-"))
    {
        if (loadSynth) loadSynth ("preset:" + entry->key.fromFirstOccurrenceOf ("studio-preset-", false, false), newTrack);
    }
    else if (entry->key.startsWith ("studio-synth-"))
    {
        if (loadSynth) loadSynth (entry->key.fromFirstOccurrenceOf ("studio-synth-", false, false), newTrack);
    }
    else if (entry->patch != nullptr && loadAriaPatch)
        loadAriaPatch (*entry->patch, entry->plugin, newTrack);
    else if (loadInstrument)
        loadInstrument (entry->plugin, newTrack);
}

void InstrumentBrowser::updateDetails()
{
    const auto* e = selected();
    const bool available = e != nullptr && e->available;
    instrumentName.setText (e != nullptr ? e->displayName : "No results", dontSendNotification);
    favourite.setEnabled (e != nullptr);
    favourite.setButtonText (e != nullptr && favouriteKeys.contains (e->key)
                             ? "Favorited" : "Favorite");
    vendor.setText (e != nullptr ? e->source : String(), dontSendNotification);
    vendor.setTooltip (vendor.getText());
    instrumentName.setTooltip (e != nullptr ? e->name : instrumentName.getText());
    explanation.setText (e != nullptr ? e->description : "Change the search or filters.", dontSendNotification);
    explanation.setTooltip (explanation.getText());
    const bool appleHosted = available && e->apple && ! e->effect
        && e->plugin.createIdentifierString() == hostedAppleIdentifier;
    const bool gmEntry = available && e->gmProgram >= 0;
    const bool gmOnTrack = gmEntry && appleHosted;
    const bool gmSelected = gmOnTrack && currentGmProgram == e->gmProgram;
    const bool openNative = available && ((e->key == "studio-sampler" && samplerOnTarget)
        || (e->key.startsWith ("studio-synth-") && synthOnTarget));
    const bool effect = available && e->effect;
    load.setButtonText (effect ? "Insert Apple Effect"
                               : gmSelected ? "Reselect GM Sound"
                               : gmOnTrack ? "Select GM Sound"
                               : gmEntry ? "Load GM Sound" : appleHosted ? "Open Apple AU"
                               : openNative ? "Open Instrument" : "Load on Selected Track");
    load.setEnabled (effect ? canInsertEffect : gmOnTrack
                      ? canCreate : appleHosted || openNative
                      || (available && canCreate && targetRestriction.isEmpty()));
    add.setVisible (! effect);
    add.setEnabled (! effect && available && canCreate);
    programs.setVisible (e != nullptr && e->apple && ! e->effect && e->gmProgram < 0);
    programs.setEnabled (appleHosted);
    programs.setTooltip (appleHosted ? "Browse programs supported by this hosted Apple Audio Unit"
                        : "Load this Apple sound device on the selected track first");
    load.setTooltip (effect ? (canInsertEffect ? "Add Apple AU effect after existing inserts, before the track fader"
                                             : "Select an unfrozen track and stop recording")
                    : gmEntry ? (gmOnTrack ? "Change DLSMusicDevice to this GM program"
                          : "Load this sound in Apple DLSMusicDevice on a compatible track")
                    : appleHosted ? "Open the original Apple instrument editor" : openNative
                    ? "Open the native instrument on " + targetName
                    : targetRestriction.isEmpty() ? "Load on " + targetName : targetRestriction);
    load.setTitle (load.getTooltip());
    add.setTooltip (available ? "Create a track and load the selected instrument" : "The selected instrument is unavailable");
    status.setText (statusMessage.isNotEmpty() ? statusMessage
                   : gmSelected ? "GM " + String (gm::displayNumber (e->gmProgram)) 
                                    + " selected | " + targetName
                   : gmOnTrack ? "DLSMusicDevice ready | " + targetName
                   : effect ? (canInsertEffect ? "Apple effect target | " + targetName
                          : "Select an unfrozen track and stop recording to insert an effect")
                   : targetRestriction.isNotEmpty() ? targetRestriction : "Selected track | " + targetName,
                   dontSendNotification);
    status.setTooltip (status.getText());
    resized();
    repaint (detailPanel);
}

int InstrumentBrowser::Rows::getNumRows()
{
    return kind == families ? browser.families.size() : kind == types ? browser.types.size() : (int) browser.filtered.size();
}

String InstrumentBrowser::Rows::getNameForRow (int row)
{
    if (! isPositiveAndBelow (row, getNumRows())) return {};
    if (kind != results) return (kind == families ? browser.families : browser.types)[row];
    const auto& entry = browser.entries[browser.filtered[(size_t) row]];
    if (entry.patch != nullptr)
        return entry.name + ", " + entry.vendor + ", " + entry.patchStatus;
    return (browser.favouriteKeys.contains (entry.key) ? "Favorite: " : String())
             + entry.displayName + ", " + entry.source + ", " + entry.type + ", " + (entry.available ? "available"
             : entry.key.startsWith ("studio-") ? "planned" : "unavailable");
}

void InstrumentBrowser::Rows::paintListBoxItem (int row, Graphics& g, int w, int h, bool selectedRow)
{
    if (! isPositiveAndBelow (row, getNumRows())) return;
    auto bounds = Rectangle<int> (0, 0, w, h).reduced (3, 1);
    g.setColour (selectedRow ? colours::selected : kind == results ? colours::control : colours::canvas);
    g.fillRoundedRectangle (bounds.toFloat(), 4.0f);
    if (selectedRow)
    {
        g.setColour (colours::focus.withAlpha (0.7f));
        g.fillRoundedRectangle (bounds.reduced (1).withWidth (appearance.px (2)).toFloat(), 1.0f);
    }
    bounds.reduce (appearance.px (6), 0);
    g.setColour (colours::text);
    g.setFont (uiFont (12.0f, selectedRow ? Font::bold : Font::plain));
    if (kind != results)
    {
        g.drawFittedText ((kind == families ? browser.families : browser.types)[row], bounds, Justification::centredLeft, 1, 1.0f);
        return;
    }
    const auto& entry = browser.entries[browser.filtered[(size_t) row]];
    drawInstrument (g, bounds.removeFromLeft (appearance.px (25)).reduced (appearance.px (2)).toFloat(), entry.name, entry.family, entry.effect, colours::action);
    bounds.removeFromLeft (appearance.px (4));
    g.drawFittedText (entry.displayName, bounds.removeFromTop (appearance.line (12, 0)), Justification::centredLeft, 1, 1.0f);
    g.setFont (uiFont (10.5f));
    const bool activeGm = entry.gmProgram >= 0
        && entry.plugin.createIdentifierString() == browser.hostedAppleIdentifier
        && entry.gmProgram == browser.currentGmProgram;
    g.setColour (activeGm ? colours::focus : entry.available ? colours::secondary
                           : entry.key.startsWith ("studio-") ? colours::secondary : colours::warning);
    const auto state = activeGm ? String ("Selected on track")
                    : entry.patch != nullptr ? entry.patchStatus
                    : entry.effect ? String ("Insert Effect")
                    : entry.available ? String() : entry.key.startsWith ("studio-") ? String ("Planned") : String ("Unavailable");
    g.drawFittedText (entry.shortSource + (state.isNotEmpty() ? " | " + state : String()),
                      bounds, Justification::centredLeft, 1, 1.0f);
}

void InstrumentBrowser::activateRow (int row)
{
    if (refreshing || ! isPositiveAndBelow (row, (int) filtered.size())) return;
    selectedKey = entries[filtered[(size_t) row]].key;
    updateDetails();
    loadSelected (false);
}

void InstrumentBrowser::Rows::listBoxItemClicked (int row, const MouseEvent& event)
{
    if (kind == results && ! event.mods.isPopupMenu() && event.getNumberOfClicks() == 1)
        browser.activateRow (row);
}
void InstrumentBrowser::Rows::listBoxItemDoubleClicked (int, const MouseEvent&) {}
void InstrumentBrowser::Rows::returnKeyPressed (int row)
{
    if (kind == results) browser.activateRow (row);
}

void InstrumentBrowser::Rows::selectedRowsChanged (int row)
{
    if (browser.refreshing || ! isPositiveAndBelow (row, getNumRows())) return;
    if (kind == families)
    {
        browser.family = browser.families[row];
        browser.compactFamily.setSelectedItemIndex (row, dontSendNotification);
        browser.type = "All Types";
        browser.rebuildTypes();
    }
    else if (kind == types)
    {
        browser.type = browser.types[row];
        browser.compactType.setSelectedItemIndex (row, dontSendNotification);
        browser.rebuildResults();
    }
    else
    {
        browser.selectedKey = browser.entries[browser.filtered[(size_t) row]].key;
        browser.setStatus ({});
        browser.updateDetails();
    }
}

void InstrumentBrowser::appearanceChanged()
{
    const auto& m = appearance;
    familyList.setRowHeight (m.control (24, 12));
    typeList.setRowHeight (m.control (24, 12));
    resultList.setRowHeight (m.line (12, 2) + m.line (11, 2));
    for (auto* list : { &familyList, &typeList, &resultList })
        list->getViewport()->setScrollBarThickness (m.scrollbar());
    search.setFont (uiFont (13.0f));
    search.applyFontToAllText (uiFont (13.0f));
    if (importer) importer->appearanceChanged();
    resized();
    repaint();
}

int InstrumentBrowser::minimumContentHeight (int width) const
{
    const auto& m = appearance;
    const int details = m.line (11) + m.px (35) + 2 * m.line (14, 1) + 2 * m.line (13, 1)
        + 2 * m.line (13, 1) + 4 * m.control (25) + m.px (10);
    const int list = 3 * (m.line (12, 2) + m.line (11, 2));
    const bool stacked = m.stackedBrowserDetails (width);
    const bool stackedFilters = m.browserFilterRow (width);
    return m.control (30) * (stackedFilters ? 5 : 4) + 2 * m.line (13, 2) + m.px (6)
        + (stacked ? details + list + m.px (5) : jmax (details, list));
}

void InstrumentBrowser::resized()
{
    const auto& m = appearance;
    auto area = getLocalBounds().reduced (m.px (6), m.px (4));
    area.removeFromRight (m.px (5)); // sidebar resize handle
    auto header = area.removeFromTop (m.control (27));
    close.setBounds (header.removeFromRight (jmin (header.getWidth(), m.span (55))));
    detailsTitle.setText ("Instrument Library", dontSendNotification);
    detailsTitle.setBounds (header);
    auto artwork = area.removeFromTop (jmin (m.px (100), area.getHeight() / 5));
    art = artwork.reduced (m.px (4));
    instrumentName.setBounds (area.removeFromTop (m.line (14, 3)));
    search.setBounds (area.removeFromTop (m.control (28)).reduced (0, 1));
    auto filters = area.removeFromTop (m.control (27));
    favouritesFilter.setBounds (filters.removeFromRight (jmin (filters.getWidth()/2, m.span (85))).reduced (1));
    libraryView.setBounds (filters.reduced (1));
    // Independent filters above a full-width instrument list. No narrow
    // scrolling category column and no truncation of musical family names.
    compact = true;
    sourceView.setBounds (area.removeFromTop (m.control (27)).reduced (1));
    compactFamily.setVisible (true);
    compactFamily.setBounds (area.removeFromTop (m.control (27)).reduced (1));
    familyList.setVisible (false);
    compactType.setVisible (false); typeList.setVisible (false);
    count.setVisible (true); vendor.setVisible (false); explanation.setVisible (false);
    count.setBounds (area.removeFromTop (m.line (11, 2)).reduced (2, 0));
    manage.setVisible (false); add.setVisible (false);
    load.setVisible (collection == Collection::appleEffects);
    if (load.isVisible()) load.setBounds (area.removeFromBottom (m.control (26)));
    auto libraryActions = area.removeFromBottom (m.control (26));
    ariaTools.setVisible (!nativeOnly);
    if (ariaTools.isVisible()) ariaTools.setBounds (libraryActions.removeFromRight (m.span (68)).reduced (1));
    importLibrary.setBounds (libraryActions.reduced (1));
    status.setBounds (area.removeFromBottom (2 * m.line (12, 2)));
    auto actions = area.removeFromBottom (m.control (26));
    if (programs.isVisible()) programs.setBounds (actions.removeFromLeft (actions.getWidth()/2).reduced (1));
    libraryManager.setBounds (actions.removeFromRight (jmin (actions.getWidth()/2, m.span (100))).reduced (1));
    favourite.setBounds (actions.reduced (1));
    resultList.setBounds (area.reduced (1));
    detailPanel = artwork;
}

MouseCursor InstrumentBrowser::getMouseCursor()
{
    return getMouseXYRelative().x >= getWidth() - appearance.px (10)
        ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor;
}
void InstrumentBrowser::mouseDown (const MouseEvent& e)
{
    resizingDetails = e.x >= getWidth() - appearance.px (10);
    if (resizingDetails) { resizeStartX = e.getScreenPosition().x; resizeStartWidth = getWidth(); }
}
void InstrumentBrowser::mouseDrag (const MouseEvent& e)
{
    if (resizingDetails && onWidthChanged) onWidthChanged (resizeStartWidth + e.getScreenPosition().x - resizeStartX);
}
void InstrumentBrowser::mouseUp (const MouseEvent&) { resizingDetails = false; }

void InstrumentBrowser::paint (Graphics& g)
{
    const auto detail = detailPanel.toFloat().reduced (0.5f);
    g.fillAll (colours::panel);
    g.setColour (colours::divider);
    g.fillRect (getWidth() - appearance.px (5), 0, appearance.px (2), getHeight());
    g.setColour (colours::control);
    g.fillRoundedRectangle (detail, (float) appearance.px (5));
    g.setColour (colours::divider);
    g.drawRoundedRectangle (detail, (float) appearance.px (5), 0.75f);
    if (const auto* e = selected(); e && art.getHeight() > 8)
    {
        g.setColour (colours::well);
        g.fillRoundedRectangle (art.toFloat(), (float) appearance.px (4));
        drawInstrument (g, art.toFloat().reduced (2.0f), e->name, e->family, e->effect, colours::action);
    }
}
}

