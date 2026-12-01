// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>
#include <memory>

#include "EnvironmentSelection.h"
#include "EnvironmentTemplates.h"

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
    void selectScene (int, bool persist);
    void advanceScene();
    void showBackgroundSettings();
    void showCustomTemplates();
    void refreshRecents();
    void stepScene (int direction);
    void chooseRotation (int mode);
    void updateRotationTimer();
    void persistPreferences();
    juce::Image loadArtwork (int) const;

    juce::PropertiesFile& preferences;
    std::array<std::unique_ptr<SceneTile>, environments::templates.size()> tiles;
    juce::RecentlyOpenedFilesList recentProjects;
    std::array<juce::TextButton, 3> recentButtons;
    std::array<juce::File, 3> recentFiles;
    juce::Image artwork, previousArtwork;
    double fadeStarted = 0, nextRotationAt = 0;
    bool launchEnabled = true, cycleEnabled = true;
    int rotationId = 1;
    juce::Rectangle<int> templateHeading, recentHeading, recentEmpty, sceneCaption, recentPanel;
    int scene = 0;
    int favourites = environments::allScenesMask;

    juce::TextButton openProject { "Open Project..." }, continueButton { "Continue to Studio" },
                     settings { "Background Settings..." }, customTemplates { "My Templates..." };
};
}
