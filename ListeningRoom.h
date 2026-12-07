// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "ListeningRoomModel.h"
#include <vector>

namespace studio
{
class ListeningRoom final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit ListeningRoom (juce::PropertiesFile&);
    ~ListeningRoom() override;
    void open();
    void leaveWelcome();
    void setWelcomeActive (bool);
    bool reviewCatalog() const;
    struct NowPlaying
    {
        juce::String title, artist, album, source, status, elapsed;
        bool active = false, paused = false, local = false;
        double progress = 0, volume = 0;
    };
    struct Preset { juce::String id, name; };
    NowPlaying nowPlaying() const;
    std::vector<Preset> quickPresets() const;
    void playPreset (const juce::String&);
    void miniToggle();
    void miniStop() { stop(); }
    void miniStep (int);
    void miniVolume (double value) { volume.setValue (value, juce::sendNotificationSync); }
    void miniSeek (double);
    std::function<void()> onPlayerUpdated, onCatalogChanged;
    void hideBrowser() { closePanel(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void(bool)> onPlayingChanged;

private:
    struct Station { juce::String id, name, genre, description, homepage; juce::StringArray streams; };
    enum class View { radio, library, works };
    enum class Choose { catalog, audio };
    void timerCallback() override;
    int getNumRows() override;
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void selectedRowsChanged (int) override;
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override;
    void returnKeyPressed (int) override;
    bool readCatalog (const juce::String&, std::vector<Station>&) const;
    void rebuildGenres();
    void rebuildRows();
    void selectionChanged();
    void setView (View);
    void playSelected();
    void playRow (int);
    bool startEndpoint();
    void advanceEndpoint();
    void stop (const juce::String& message = "Stopped");
    void step (int);
    void toggleFavorite();
    void chooseFiles (Choose);
    void loadPreferences();
    void savePaths (View);
    void updateStatus (const juce::String&);
    void closePanel();
    const juce::StringArray& paths (View) const;
    juce::StringArray& paths (View);
    juce::String selectedTitle (int) const;
    static juce::String clockText (double);

    juce::PropertiesFile& prefs;
    std::vector<Station> stations;
    std::vector<int> rows;
    juce::StringArray favourites, library, works;
    View view = View::radio, playingView = View::radio;
    juce::String playingId, playingTitle, playingPath, metadataTitle, metadataArtist, metadataAlbum;
    juce::StringArray endpoints;
    listening::Failover failover;
    bool welcomeActive = false, playing = false, playingLocal = false, everPlayed = false, adjustingSeek = false, paused = false;
    double deadline = 0;
    void* native = nullptr;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComboBox mode, genre;
    juce::TextEditor search;
    juce::ListBox list { "Listening Room catalog", nullptr };
    juce::Label title, detail, status, time, volumeLabel;
    juce::Slider volume, seek;
    juce::TextButton close { "Close" }, play { "Play" }, stopButton { "Stop" },
                     previous { "Previous" }, next { "Next" }, favorite { "Favorite" },
                     favoritesOnly { "Favorites only" }, import { "Import JWC catalog..." },
                     addFiles { "Add audio files..." }, remove { "Remove reference" };
};
}
