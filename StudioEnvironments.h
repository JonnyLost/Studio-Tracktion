// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>

#include "EnvironmentSelection.h"
#include "LiveEnvironment.h"
#include "EnvironmentTemplates.h"
#include "DailyPreludeWeather.h"
#include "ListeningRoom.h"
#include "ListeningRoomMini.h"
#include "ComposerJournal.h"

namespace studio
{
// Artwork rotation is independent of an explicit project-template choice.
// The welcome screen requests creation; only the project owner changes the Edit.
class StudioEnvironmentWelcome final : public juce::Component, private juce::Timer
{
public:
    explicit StudioEnvironmentWelcome (juce::PropertiesFile&);
    ~StudioEnvironmentWelcome() override;

    std::function<void(environments::TemplateId)> onNewProject;
    std::function<void()> onOpenProject, onContinue;
    std::function<void(const juce::File&)> onOpenRecent, onCustomTemplate;
    std::function<void(bool)> onWelcomeVisibility;
    void rememberProject (const juce::File&);

    bool showAtLaunch() const;
    void open (bool chooseNextArtwork);
    void dismiss();
    void openJournalInStudio (juce::Component& host);
    void layoutJournalInStudio (juce::Component& host);
    bool journalOpenInStudio();
    bool closeStudioJournal();
    void selectForReview (int index);
    int selectedScene() const { return scene; }
    bool essentialControlsFit() const;
    bool reviewTemplateCards();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class SceneTile final : public juce::Button
    {
    public:
        SceneTile();
        void setTemplate (environments::TemplateId, juce::String, juce::String);
        void paintButton (juce::Graphics&, bool hovered, bool pressed) override;

    private:
        environments::TemplateId id = environments::TemplateId::empty;
        juce::String caption, subtitle;
    };

    void timerCallback() override;
    void visibilityChanged() override;
    void scanEnvironments (bool chooseNext);
    void importEnvironment (bool package);
    void applyScene (int, juce::Image, live::Scene, bool);
    int nextScene (int previous) const;
    void reconcileAnimation();
    void stopDeskVideo();
    void tickDeskVideo();
    void selectScene (int, bool persist);
    void advanceScene();
    void showBackgroundSettings();
    void showCustomTemplates();
    void refreshRecents();
    void refreshPrelude();
    void tickWeather();
    void chooseWeatherCity();
    void paintIdentity (juce::Graphics&);
    void paintPrelude (juce::Graphics&);
    void stepScene (int direction);
    void chooseRotation (int mode);
    void updateRotationTimer();
    void persistPreferences();
    juce::Image loadArtwork (int) const;

    juce::PropertiesFile& preferences;
    PreludeWeather weather;
    ListeningRoom listeningRoom;
    ListeningRoomMini listeningMini;
    ComposerJournal journal;
    bool listeningEnabled = true, journalEnabled = true;
    std::array<std::unique_ptr<SceneTile>, environments::templates.size()> tiles;
    juce::RecentlyOpenedFilesList recentProjects;
    std::array<juce::TextButton, 3> recentButtons;
    std::array<juce::File, 3> recentFiles;
    juce::Image artwork, previousArtwork, softenedArtwork, previousSoftenedArtwork;
    double fadeStarted = 0, nextRotationAt = 0, nextPreludeAt = 0;
    bool launchEnabled = true, cycleEnabled = true, preludeEnabled = true;
    juce::String preludeDate, preludeTime, historyTitle, historyDetail, historySource;
    juce::String weatherSummary, weatherAttribution;
    std::array<juce::String, 3> calendarLines;
    int rotationId = 1;
    juce::Rectangle<int> templateHeading, recentHeading, recentEmpty, sceneCaption, recentPanel, identityPanel, preludePanel;
    int scene = 0;
    juce::StringArray favourites;
    std::vector<live::Entry> personalScenes;
    live::Scene liveScene;
    void* deskVideo = nullptr;
    bool videoAttempted = false;
    juce::String preferredScene;
    juce::String sceneId (int) const;
    juce::String sceneName (int) const;
    int sceneCount() const;
    std::unique_ptr<juce::FileChooser> environmentChooser;
    juce::ThreadPool environmentWorker { 1 };
    std::shared_ptr<std::atomic<unsigned>> environmentRequest = std::make_shared<std::atomic<unsigned>> (0);
    bool loadingEnvironment = false, restoreInitialScene = true;
    struct AnimationTimer final : juce::Timer
    {
        explicit AnimationTimer (StudioEnvironmentWelcome& desk) : owner (desk) {}
        void timerCallback() override;
        StudioEnvironmentWelcome& owner;
    } animationTimer { *this };
    double animationElapsed = 0, animationTick = 0;
    int animationQuality = 1, snowfallIntensity = 1;
    bool liveEnabled = true, pauseOnBattery = true, reduceMotion = true;

    juce::TextButton openProject { "Open Project..." }, continueButton { "Continue to Studio" },
                     settings { "Settings..." }, customTemplates { "My Templates..." }, listeningButton { "Listening Room..." };
};
}
