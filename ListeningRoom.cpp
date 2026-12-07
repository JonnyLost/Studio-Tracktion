// SPDX-License-Identifier: GPL-3.0-or-later
#include "ListeningRoom.h"
#include "StudioUI.h"
#include <StudioListeningData.h>
#include <algorithm>
#include <cmath>
#include <set>

#if JUCE_MAC
extern "C" void* studioListeningCreate();
extern "C" void studioListeningDestroy (void*);
extern "C" bool studioListeningPlay (void*, const char*, bool, float);
extern "C" void studioListeningStop (void*);
extern "C" void studioListeningVolume (void*, float);
extern "C" int studioListeningState (void*);
extern "C" double studioListeningPosition (void*);
extern "C" double studioListeningDuration (void*);
extern "C" void studioListeningSeek (void*, double);
extern "C" void studioListeningPause (void*, bool);
extern "C" const char* studioListeningMetadata (void*);
#endif

namespace studio
{
using namespace juce;
namespace
{
constexpr auto catalogKey = "studio.listening.catalog";
constexpr auto favoritesKey = "studio.listening.favorites";
constexpr auto libraryKey = "studio.listening.library";
constexpr auto worksKey = "studio.listening.works";
constexpr auto volumeKey = "studio.listening.volume";
constexpr auto catalogLimit = 2 * 1024 * 1024;
bool validLink (const String& value)
{
    const auto raw = value.toStdString();
    return listening::httpsStream (raw);
}
StringArray readArray (PropertiesFile& prefs, const char* key)
{
    StringArray result;
    const auto parsed = JSON::parse (prefs.getValue (key));
    if (const auto* array = parsed.getArray())
        for (const auto& value : *array)
            if (value.isString() && result.size() < 5000)
                result.addIfNotAlreadyThere (value.toString());
    return result;
}
void writeArray (PropertiesFile& prefs, const char* key, const StringArray& values)
{
    Array<var> array;
    for (const auto& value : values) array.add (value);
    prefs.setValue (key, JSON::toString (var (array), true));
    prefs.saveIfNeeded();
}
}

ListeningRoom::ListeningRoom (PropertiesFile& properties) : prefs (properties)
{
    setTitle ("The Listening Room");
    setDescription ("JWC Radio and local audio. Playback stops when leaving Welcome.");
    setWantsKeyboardFocus (true);
    setOpaque (true);
    for (Component* component : std::array<Component*, 18> { &mode, &genre, &search, &list, &title,
        &detail, &status, &time, &volumeLabel, &volume, &seek, &close, &play, &stopButton,
        &previous, &next, &favorite, &favoritesOnly }) addAndMakeVisible (*component);
    for (auto* button : { &import, &addFiles, &remove }) addAndMakeVisible (*button);
    title.setText ("THE LISTENING ROOM  /  JWC RADIO", dontSendNotification);
    title.setColour (Label::textColourId, Colour (0xffdfc28b));
    title.setFont (FontOptions ("Georgia", 22.0f, Font::plain));
    for (auto* label : { &detail, &status, &time, &volumeLabel })
    {
        label->setFont (FontOptions (14.0f));
        label->setColour (Label::textColourId, Colour (0xfff5eee0));
    }
    mode.addItem ("Radio", 1); mode.addItem ("Music Library", 2); mode.addItem ("My Works", 3);
    mode.setSelectedId (1, dontSendNotification);
    mode.onChange = [this] { setView (static_cast<View> (jlimit (1, 3, mode.getSelectedId()) - 1)); };
    genre.onChange = [this] { rebuildRows(); };
    search.setTextToShowWhenEmpty ("Search stations, composers or recordings", Colour (0xffb7b1a7));
    search.setTitle ("Search listening library");
    search.onTextChange = [this] { rebuildRows(); };
    list.setModel (this);
    list.setRowHeight (34);
    list.setColour (ListBox::backgroundColourId, Colour (0xff17191e));
    list.setMultipleSelectionEnabled (false);
    volume.setRange (0.0, 1.0, 0.01);
    volume.setSliderStyle (Slider::LinearHorizontal);
    volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    volume.setTitle ("Listening volume");
    volumeLabel.setText ("Volume", dontSendNotification);
    volume.onValueChange = [this]
    {
       #if JUCE_MAC
        if (native) studioListeningVolume (native, (float) volume.getValue());
       #endif
        prefs.setValue (volumeKey, volume.getValue());
        if (onPlayerUpdated) onPlayerUpdated();
    };
    seek.setRange (0.0, 1.0, 0.001);
    seek.setSliderStyle (Slider::LinearHorizontal);
    seek.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    seek.setTitle ("Local audio playback position");
    seek.setEnabled (false);
    seek.onDragStart = [this] { adjustingSeek = true; };
    seek.onDragEnd = [this] { adjustingSeek = false; };
    seek.onValueChange = [this]
    {
       #if JUCE_MAC
        if (native && playing && playingLocal)
            studioListeningSeek (native, seek.getValue() * studioListeningDuration (native));
       #endif
    };
    close.onClick = [this] { closePanel(); };
    play.onClick = [this] { if (paused) miniToggle(); else playSelected(); };
    stopButton.onClick = [this] { stop(); };
    previous.onClick = [this] { step (-1); };
    next.onClick = [this] { step (1); };
    favorite.onClick = [this] { toggleFavorite(); };
    favoritesOnly.setClickingTogglesState (true);
    favoritesOnly.onClick = [this] { rebuildRows(); };
    import.onClick = [this] { chooseFiles (Choose::catalog); };
    addFiles.onClick = [this] { chooseFiles (Choose::audio); };
    remove.onClick = [this]
    {
        const auto row = list.getSelectedRow();
        if (view == View::radio || ! isPositiveAndBelow (row, (int) rows.size())) return;
        auto& files = paths (view);
        const int index = rows[(std::size_t) row];
        if (files[index] == playingPath) stop();
        files.remove (index); savePaths (view); rebuildRows();
        updateStatus ("Reference removed. Original file unchanged.");
    };
    loadPreferences();
    setView (View::radio);
    updateStatus ("Choose a station. Playback is never automatic.");
    setVisible (false);
}
ListeningRoom::~ListeningRoom()
{
    leaveWelcome();
    list.setModel (nullptr);
   #if JUCE_MAC
    if (native) studioListeningDestroy (native);
   #endif
}
void ListeningRoom::setWelcomeActive (bool active)
{
    if (! active) { leaveWelcome(); return; }
    welcomeActive = true;
}
void ListeningRoom::open()
{
    if (! welcomeActive || getPeer() == nullptr) return;
    setVisible (true); resized(); toFront (false); grabKeyboardFocus();
}
void ListeningRoom::closePanel()
{
    // Listening can continue on Welcome while the browser is collapsed.
    setVisible (false);
    chooser.reset();
}
void ListeningRoom::leaveWelcome()
{
    welcomeActive = false;
    stop();
    closePanel();
    prefs.saveIfNeeded();
}
bool ListeningRoom::keyPressed (const KeyPress& key)
{
    if (key == KeyPress::escapeKey) { closePanel(); return true; }
    return false;
}
bool ListeningRoom::readCatalog (const String& json, std::vector<Station>& result) const
{
    if (json.isEmpty() || json.getNumBytesAsUTF8() > catalogLimit) return false;
    const auto doc = JSON::parse (json);
    const auto version = doc.getProperty ("version", {});
    if (! doc.isObject() || doc.getProperty ("format", {}).toString() != "studio.radio.catalog"
        || ! version.isInt() || (int) version != 1) return false;
    const auto value = doc.getProperty ("stations", {});
    const auto* list = value.getArray();
    if (list == nullptr || list->isEmpty() || list->size() > (int) listening::maximumStations) return false;
    std::vector<Station> parsed;
    std::set<String> ids, primary;
    parsed.reserve ((std::size_t) list->size());
    for (const auto& row : *list)
    {
        if (! row.isObject()) return false;
        Station station;
        station.id = row.getProperty ("id", {}).toString().trim();
        station.name = row.getProperty ("name", {}).toString().trim();
        station.genre = row.getProperty ("genre", {}).toString().trim();
        station.description = row.getProperty ("description", {}).toString();
        station.homepage = row.getProperty ("homepage", {}).toString();
        if (station.id.isEmpty() || station.id.length() > 120 || station.name.isEmpty() || station.name.length() > 256
            || station.genre.isEmpty() || station.genre.length() > 120 || station.description.length() > 1024
            || ! ids.insert (station.id).second) return false;
        if (! validLink (station.homepage)) station.homepage.clear();
        const auto links = row.getProperty ("streams", {});
        const auto* urls = links.getArray();
        if (urls == nullptr || urls->isEmpty() || urls->size() > (int) listening::maximumStreams) return false;
        for (const auto& url : *urls)
        {
            if (! url.isString() || ! validLink (url.toString())) return false;
            station.streams.addIfNotAlreadyThere (url.toString());
        }
        if (! primary.insert (station.streams[0]).second) return false;
        parsed.push_back (std::move (station));
    }
    result = std::move (parsed);
    return true;
}
bool ListeningRoom::reviewCatalog() const
{
    std::vector<Station> fixture;
    const auto* bytes = StudioListeningData::JwcRadioStarter_json;
    const auto size = StudioListeningData::JwcRadioStarter_jsonSize;
    if (! readCatalog (String::fromUTF8 (bytes, size), fixture) || fixture.size() != 49) return false;
    if (readCatalog ("{\"format\":\"studio.radio.catalog\",\"version\":1,\"stations\":[]}", fixture)
        || fixture.size() != 49) return false;
    if (readCatalog ("{\"format\":\"studio.radio.catalog\",\"version\":1,\"stations\":[{\"id\":\"bad\",\"name\":\"Bad\",\"genre\":\"Test\",\"streams\":[\"file:///tmp/audio.wav\"]}]}", fixture)
        || fixture.size() != 49) return false;
    const auto found = std::find_if (fixture.begin(), fixture.end(), [] (const Station& station)
        { return station.id == "broadcast-wqxr"; });
    return found != fixture.end() && found->streams.size() == 2 && native == nullptr && ! playing;
}
void ListeningRoom::loadPreferences()
{
    favourites = readArray (prefs, favoritesKey);
    library = readArray (prefs, libraryKey);
    works = readArray (prefs, worksKey);
    volume.setValue (jlimit (0.0, 1.0, prefs.getDoubleValue (volumeKey, 0.35)), dontSendNotification);
    if (! readCatalog (prefs.getValue (catalogKey), stations))
    {
        const auto* bytes = StudioListeningData::JwcRadioStarter_json;
        const auto size = StudioListeningData::JwcRadioStarter_jsonSize;
        readCatalog (String::fromUTF8 (bytes, size), stations);
    }
}
const StringArray& ListeningRoom::paths (View selected) const { return selected == View::works ? works : library; }
StringArray& ListeningRoom::paths (View selected) { return selected == View::works ? works : library; }
void ListeningRoom::savePaths (View selected)
{ writeArray (prefs, selected == View::works ? worksKey : libraryKey, paths (selected)); }
void ListeningRoom::setView (View selected)
{
    view = selected;
    search.clear();
    const bool radio = view == View::radio;
    genre.setVisible (radio); favoritesOnly.setVisible (radio); favorite.setVisible (radio);
    import.setVisible (radio); addFiles.setVisible (! radio); remove.setVisible (! radio);
    rebuildGenres(); rebuildRows(); resized();
}
void ListeningRoom::rebuildGenres()
{
    genre.clear (dontSendNotification);
    genre.addItem ("All stations", 1);
    StringArray genres;
    for (const auto& station : stations) genres.addIfNotAlreadyThere (station.genre);
    genres.sort (true);
    for (int i = 0; i < genres.size(); ++i) genre.addItem (genres[i], i + 2);
    genre.setSelectedId (1, dontSendNotification);
}
void ListeningRoom::rebuildRows()
{
    rows.clear();
    const auto query = search.getText().trim();
    if (view == View::radio)
    {
        for (std::size_t i = 0; i < stations.size(); ++i)
        {
            const auto& station = stations[i];
            if (genre.getSelectedId() > 1 && station.genre != genre.getText()) continue;
            if (favoritesOnly.getToggleState() && ! favourites.contains (station.id)) continue;
            if (query.isNotEmpty() && ! (station.name + " " + station.genre + " " + station.description).containsIgnoreCase (query)) continue;
            rows.push_back ((int) i);
        }
    }
    else
    {
        const auto& files = paths (view);
        for (int i = 0; i < files.size(); ++i)
            if (query.isEmpty() || File (files[i]).getFileName().containsIgnoreCase (query)) rows.push_back (i);
    }
    list.deselectAllRows(); list.updateContent();
    if (! rows.empty()) list.selectRow (0);
    else selectionChanged();
    list.repaint();
}
int ListeningRoom::getNumRows() { return (int) rows.size(); }
String ListeningRoom::selectedTitle (int row) const
{
    if (! isPositiveAndBelow (row, (int) rows.size())) return {};
    const auto index = rows[(std::size_t) row];
    return view == View::radio ? stations[(std::size_t) index].name : File (paths (view)[index]).getFileNameWithoutExtension();
}
void ListeningRoom::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    if (! isPositiveAndBelow (row, (int) rows.size())) return;
    const auto index = rows[(std::size_t) row];
    if (selected) g.fillAll (Colour (0xff424044));
    else if ((row & 1) != 0) g.fillAll (Colour (0xff202329));
    String suffix, name = selectedTitle (row);
    if (view == View::radio)
    {
        const auto& station = stations[(std::size_t) index];
        if (favourites.contains (station.id)) name = String::charToString (0x2605) + "  " + name;
        suffix = station.genre;
    }
    else suffix = File (paths (view)[index]).getFileExtension().toUpperCase();
    auto area = Rectangle<int> (0, 0, width, height).reduced (8, 2);
    g.setColour (Colour (0xffcdbb9a)); g.setFont (FontOptions (12.0f));
    g.drawFittedText (suffix, area.removeFromRight (jmin (180, width / 3)), Justification::centredRight, 1);
    g.setColour (Colour (0xfff5eee0)); g.setFont (FontOptions (14.0f));
    g.drawFittedText (name, area, Justification::centredLeft, 1);
}
void ListeningRoom::selectedRowsChanged (int) { selectionChanged(); }
void ListeningRoom::listBoxItemDoubleClicked (int row, const MouseEvent&) { playRow (row); }
void ListeningRoom::returnKeyPressed (int row) { playRow (row); }
void ListeningRoom::selectionChanged()
{
    const auto row = list.getSelectedRow();
    const bool valid = isPositiveAndBelow (row, (int) rows.size());
    play.setEnabled (valid); favorite.setEnabled (valid); remove.setEnabled (valid);
    previous.setEnabled (! rows.empty()); next.setEnabled (! rows.empty());
    if (! valid) { detail.setText (view == View::radio ? "No matching stations" : "Add audio files to this collection", dontSendNotification); return; }
    const auto index = rows[(std::size_t) row];
    if (view == View::radio)
    {
        const auto& station = stations[(std::size_t) index];
        detail.setText (station.name + "  /  " + station.description, dontSendNotification);
        favorite.setButtonText (favourites.contains (station.id) ? "Unfavorite" : "Favorite");
    }
    else detail.setText (paths (view)[index], dontSendNotification);
}
void ListeningRoom::playSelected() { playRow (list.getSelectedRow()); }
void ListeningRoom::playRow (int row)
{
    if (! welcomeActive || getParentComponent() == nullptr || ! getParentComponent()->isShowing()
        || ! isPositiveAndBelow (row, (int) rows.size())) return;
    stop();
    playingView = view;
    playingLocal = view != View::radio;
    playingTitle = selectedTitle (row);
    const auto index = rows[(std::size_t) row];
    if (playingLocal)
    {
        playingPath = paths (view)[index];
        if (! File (playingPath).existsAsFile()) { updateStatus ("Audio file missing. Re-add its new location."); return; }
        endpoints.add (playingPath);
    }
    else
    {
        const auto& station = stations[(std::size_t) index];
        playingId = station.id;
        endpoints = station.streams;
    }
    failover.reset ((std::size_t) endpoints.size());
    playing = true;
    if (onPlayingChanged) onPlayingChanged (true);
    if (! startEndpoint()) advanceEndpoint();
    if (playing) startTimer (250);
}
bool ListeningRoom::startEndpoint()
{
    if (! welcomeActive || ! playing || failover.index >= (std::size_t) endpoints.size()) return false;
   #if JUCE_MAC
    if (! native) native = studioListeningCreate();
    if (! native) return false;
    everPlayed = false;
    paused = false;
    metadataTitle.clear(); metadataArtist.clear(); metadataAlbum.clear();
    deadline = Time::getMillisecondCounterHiRes() + listening::connectTimeoutMs;
    updateStatus ("Connecting: " + playingTitle + (failover.index == 0 ? String() : " (alternate stream)"));
    return studioListeningPlay (native, endpoints[(int) failover.index].toRawUTF8(), playingLocal, (float) volume.getValue());
   #else
    return false;
   #endif
}
void ListeningRoom::advanceEndpoint()
{
    while (! playingLocal && failover.advance())
        if (startEndpoint()) return;
    stop ("Playback unavailable. Try another station or file.");
}
void ListeningRoom::stop (const String& message)
{
    stopTimer();
   #if JUCE_MAC
    if (native) studioListeningStop (native);
   #endif
    const bool wasPlaying = playing;
    playing = playingLocal = everPlayed = paused = false;
    metadataTitle.clear(); metadataArtist.clear(); metadataAlbum.clear();
    endpoints.clear(); playingId.clear(); playingTitle.clear(); playingPath.clear();
    seek.setValue (0.0, dontSendNotification); seek.setEnabled (false);
    time.setText ({}, dontSendNotification);
    updateStatus (message);
    if (wasPlaying && onPlayingChanged) onPlayingChanged (false);
}
void ListeningRoom::timerCallback()
{
    if (! welcomeActive || ! playing || getParentComponent() == nullptr || ! getParentComponent()->isShowing())
    { stop(); return; }
   #if JUCE_MAC
    const int state = studioListeningState (native);
    const auto now = Time::getMillisecondCounterHiRes();
    if (paused) { if (onPlayerUpdated) onPlayerUpdated(); return; }
    if (state == -1 || state == 3) { advanceEndpoint(); return; }
    if (state == 2)
    {
        // Ended local recording, not a synthetic live-stream duration.
        if (playingLocal) stop ("Finished: " + playingTitle);
        else advanceEndpoint();
        return;
    }
    if (const char* raw = studioListeningMetadata (native))
    {
        const auto meta = JSON::parse (String::fromUTF8 (raw));
        metadataTitle = meta.getProperty ("title", {}).toString();
        metadataArtist = meta.getProperty ("artist", {}).toString();
        metadataAlbum = meta.getProperty ("album", {}).toString();
    }
    else { metadataTitle.clear(); metadataArtist.clear(); metadataAlbum.clear(); }
    if (state == 1)
    {
        everPlayed = true; deadline = now + listening::connectTimeoutMs;
        updateStatus (String (playingLocal ? "Playing: " : "Live: ") + playingTitle);
    }
    else
    {
        if (now >= deadline) { advanceEndpoint(); return; }
        updateStatus (String (everPlayed ? "Buffering: " : "Connecting: ") + playingTitle);
    }
    if (playingLocal)
    {
        const auto duration = studioListeningDuration (native);
        const auto position = studioListeningPosition (native);
        seek.setEnabled (duration > 0);
        if (! adjustingSeek && duration > 0) seek.setValue (jlimit (0.0, 1.0, position / duration), dontSendNotification);
        time.setText (clockText (position) + (duration > 0 ? " / " + clockText (duration) : String()), dontSendNotification);
    }
    else time.setText ("LIVE", dontSendNotification);
    if (onPlayerUpdated) onPlayerUpdated();
   #endif
}
String ListeningRoom::clockText (double seconds)
{
    const auto value = (int) jlimit (0.0, 359999.0, seconds);
    return String (value / 60) + ":" + String (value % 60).paddedLeft ('0', 2);
}
void ListeningRoom::step (int delta)
{
    if (rows.empty()) return;
    const auto row = (list.getSelectedRow() + delta + (int) rows.size()) % (int) rows.size();
    list.selectRow (row); playRow (row);
}
void ListeningRoom::toggleFavorite()
{
    if (view != View::radio) return;
    const auto row = list.getSelectedRow();
    if (! isPositiveAndBelow (row, (int) rows.size())) return;
    const auto id = stations[(std::size_t) rows[(std::size_t) row]].id;
    if (favourites.contains (id)) favourites.removeString (id);
    else favourites.add (id);
    writeArray (prefs, favoritesKey, favourites);
    if (favoritesOnly.getToggleState()) rebuildRows();
    else { selectionChanged(); list.repaint(); }
    if (onCatalogChanged) onCatalogChanged();
}
ListeningRoom::NowPlaying ListeningRoom::nowPlaying() const
{
    NowPlaying state;
    state.active = playing; state.paused = paused; state.local = playingLocal;
    state.title = playing ? (metadataTitle.isNotEmpty() ? metadataTitle : playingTitle) : "Nothing playing";
    state.artist = metadataArtist;
    state.album = metadataAlbum;
    state.source = playing ? (playingLocal ? (playingView == View::works ? "My Works" : "Music Library") : playingTitle)
                           : "Choose a station or open your music library";
    state.status = status.getText(); state.elapsed = time.getText();
    state.progress = seek.getValue(); state.volume = volume.getValue();
    return state;
}
std::vector<ListeningRoom::Preset> ListeningRoom::quickPresets() const
{
    std::vector<Preset> result;
    auto add = [&] (const Station& station)
    {
        if (result.size() >= 4) return;
        if (std::none_of (result.begin(), result.end(), [&] (const auto& p) { return p.id == station.id; }))
            result.push_back ({ station.id, station.name });
    };
    for (const auto& id : favourites)
    {
        if (result.size() >= 4) break;
        for (const auto& station : stations) if (station.id == id) { add (station); break; }
    }
    for (const auto* name : { "CINEMIX", "John Williams", "Beethoven", "Jazz24" })
        for (const auto& station : stations)
            if (station.name.containsIgnoreCase (name)) { add (station); break; }
    for (const auto& station : stations) { if (result.size() >= 4) break; add (station); }
    return result;
}
void ListeningRoom::playPreset (const String& id)
{
    if (! welcomeActive) return;
    mode.setSelectedId (1, dontSendNotification);
    favoritesOnly.setToggleState (false, dontSendNotification);
    setView (View::radio);
    for (int i = 0; i < (int) rows.size(); ++i)
        if (stations[(std::size_t) rows[(std::size_t) i]].id == id)
        { list.selectRow (i); playRow (i); return; }
}
void ListeningRoom::miniToggle()
{
    if (! welcomeActive || getParentComponent() == nullptr || ! getParentComponent()->isShowing()) return;
    if (! playing) { playSelected(); return; }
   #if JUCE_MAC
    if (! native) return;
    paused = ! paused;
    studioListeningPause (native, paused);
    deadline = Time::getMillisecondCounterHiRes() + listening::connectTimeoutMs;
    updateStatus (String (paused ? "Paused: " : "Resuming: ") + playingTitle);
   #endif
}
void ListeningRoom::miniStep (int delta)
{
    if (! welcomeActive) return;
    if (playing)
    {
        const auto sourceId = playingId, sourcePath = playingPath;
        mode.setSelectedId ((int) playingView + 1, dontSendNotification);
        favoritesOnly.setToggleState (false, dontSendNotification);
        setView (playingView);
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const int index = rows[(std::size_t) i];
            if (view == View::radio ? stations[(std::size_t) index].id == sourceId : paths (view)[index] == sourcePath)
            { list.selectRow (i); break; }
        }
    }
    step (delta);
}
void ListeningRoom::miniSeek (double fraction)
{
   #if JUCE_MAC
    if (native && playing && playingLocal)
        studioListeningSeek (native, jlimit (0.0, 1.0, fraction) * studioListeningDuration (native));
   #else
    (void) fraction;
   #endif
}
void ListeningRoom::chooseFiles (Choose kind)
{
    if (! welcomeActive || ! isShowing()) return;
    const auto targetView = view;
    const bool catalog = kind == Choose::catalog;
    chooser = std::make_unique<FileChooser> (catalog ? "Import JWC Radio catalog JSON" : "Add existing audio files",
        File(), catalog ? "*.json" : "*.mp3;*.m4a;*.aac;*.wav;*.aif;*.aiff;*.flac;*.caf");
    const SafePointer<ListeningRoom> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles
                        | (catalog ? 0 : FileBrowserComponent::canSelectMultipleItems),
        [safe, catalog, targetView] (const FileChooser& dialog)
        {
            if (safe == nullptr || ! safe->welcomeActive || ! safe->isShowing()) return;
            if (catalog)
            {
                const auto file = dialog.getResult();
                if (! file.existsAsFile()) return;
                std::vector<Station> imported;
                if (file.getSize() > catalogLimit) { safe->updateStatus ("Catalog too large."); return; }
                const auto json = file.loadFileAsString();
                if (! safe->readCatalog (json, imported))
                { safe->updateStatus ("Invalid catalog. Existing stations retained."); return; }
                safe->stop();
                safe->stations = std::move (imported);
                safe->prefs.setValue (catalogKey, json);
                safe->prefs.saveIfNeeded();
                safe->rebuildGenres(); safe->rebuildRows();
                if (safe->onCatalogChanged) safe->onCatalogChanged();
                safe->updateStatus ("Imported " + String ((int) safe->stations.size()) + " radio stations.");
            }
            else
            {
                if (targetView == View::radio) return;
                auto& files = safe->paths (targetView);
                for (const auto& file : dialog.getResults())
                    if (file.existsAsFile() && files.size() < 5000) files.addIfNotAlreadyThere (file.getFullPathName());
                safe->savePaths (targetView); safe->rebuildRows();
                safe->updateStatus ("Audio references added. No files copied.");
            }
        });
}
void ListeningRoom::updateStatus (const String& message)
{
    if (status.getText() != message) status.setText (message, dontSendNotification);
    stopButton.setEnabled (playing);
    if (onPlayerUpdated) onPlayerUpdated();
}
void ListeningRoom::paint (Graphics& g)
{
    g.fillAll (Colour (0xff17191e));
    g.setColour (Colour (0xff9c8153)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f, 1.0f);
}
void ListeningRoom::resized()
{
    auto area = getLocalBounds().reduced (12);
    const int rowH = jmax (24, jmin (34, getHeight() / 12));
    const int gap = 5;
    auto heading = area.removeFromTop (rowH);
    close.setBounds (heading.removeFromRight (80));
    title.setBounds (heading);
    area.removeFromTop (gap);
    auto tools = area.removeFromTop (rowH);
    mode.setBounds (tools.removeFromLeft (jmin (155, tools.getWidth() / 4)));
    tools.removeFromLeft (gap);
    if (view == View::radio)
    {
        genre.setBounds (tools.removeFromLeft (jmin (170, tools.getWidth() / 3)));
        tools.removeFromLeft (gap);
        favoritesOnly.setBounds (tools.removeFromRight (jmin (116, tools.getWidth() / 3)));
        tools.removeFromRight (gap);
    }
    search.setBounds (tools);
    area.removeFromTop (gap);
    auto commands = area.removeFromBottom (rowH);
    if (view == View::radio)
    {
        favorite.setBounds (commands.removeFromLeft (110));
        commands.removeFromLeft (gap);
        import.setBounds (commands.removeFromLeft (jmin (180, commands.getWidth())));
    }
    else
    {
        addFiles.setBounds (commands.removeFromLeft (jmin (170, commands.getWidth() / 2)));
        commands.removeFromLeft (gap);
        remove.setBounds (commands.removeFromLeft (jmin (160, commands.getWidth())));
    }
    area.removeFromBottom (gap);
    auto transport = area.removeFromBottom (rowH);
    for (auto* button : { &previous, &play, &stopButton, &next })
    {
        button->setBounds (transport.removeFromLeft (jmin (80, transport.getWidth() / 5)));
        transport.removeFromLeft (gap);
    }
    volumeLabel.setBounds (transport.removeFromLeft (jmin (70, transport.getWidth() / 3)));
    volume.setBounds (transport);
    area.removeFromBottom (gap);
    auto timeline = area.removeFromBottom (rowH);
    time.setBounds (timeline.removeFromRight (jmin (120, timeline.getWidth() / 3)));
    seek.setBounds (timeline);
    status.setBounds (area.removeFromBottom (rowH));
    detail.setBounds (area.removeFromBottom (rowH));
    list.setBounds (area);
}
}
