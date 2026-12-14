// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioEnvironments.h"
#include "StudioProjectTemplates.h"
#include "DailyPreludeCatalog.h"
#include "StudioUI.h"
#include "StudioInstrumentIcons.h"
#include <StudioEnvironmentData.h>

#include <algorithm>
#include <array>

namespace studio
{
#if JUCE_MAC
bool deskMotionAllowed();
bool deskOnACPower();
extern "C" void* studioDeskVideoCreate (const char*);
extern "C" void studioDeskVideoDestroy (void*);
extern "C" int studioDeskVideoPoll (void*, void*, void (*)(void*, int, int, const unsigned char*, size_t));
#endif
using namespace juce;

namespace
{
struct SceneInfo { const char* title; const char* subtitle; const char* resource; const char* id; };
constexpr std::array<SceneInfo, environments::sceneCount> scenes {{
    { "Blue-Hour Study", "A quiet evening with the score.", "BlueHourStudy_jpg", "studio.factory.blue-hour-study" },
    { "Midnight Film Scoring", "Where stories find their music.", "MidnightScoring_jpg", "studio.factory.midnight-film-scoring" },
    { "Orchestral Stage", "A room waiting for its first downbeat.", "OrchestralStage_jpg", "studio.factory.orchestral-stage" },
    { "The Composer's Desk", "A place for the next idea.", "ComposerDesk_jpg", "studio.factory.composers-desk" },
    { "Modern Scoring Studio", "Your orchestra, at your fingertips.", "ModernStudio_jpg", "studio.factory.modern-scoring-studio" }
}};

constexpr auto showKey = "studio.environments.showAtStartup";
constexpr auto lastKey = "studio.environments.lastScene";
constexpr auto rotationKey = "studio.environments.rotation";
constexpr auto cycleKey = "studio.environments.cycle";
constexpr auto favouritesKey = "studio.environments.favourites";
constexpr auto selectionKey = "studio.environments.selectionV2";
constexpr auto favoriteIdsKey = "studio.environments.favoritesV2";
constexpr auto liveKey = "studio.environments.liveEnabled";
constexpr auto qualityKey = "studio.environments.animationQuality";
constexpr auto snowfallKey = "studio.environments.snowfallIntensity";
constexpr auto batteryKey = "studio.environments.pauseOnBattery";
constexpr auto motionKey = "studio.environments.followReduceMotion";
constexpr auto recentKey = "studio.projects.recent";
constexpr auto preludeKey = "studio.environments.dailyPrelude";
constexpr double fadeDuration = 850.0;

Rectangle<float> cropToFill (const Image& image, Rectangle<float> destination)
{
    auto source = image.getBounds().toFloat();
    if (source.isEmpty() || destination.isEmpty()) return source;
    const auto ratio = destination.getWidth() / destination.getHeight();
    const auto sourceRatio = source.getWidth() / source.getHeight();
    if (sourceRatio > ratio)
        source = source.withSizeKeepingCentre (source.getHeight() * ratio, source.getHeight());
    else
        source = source.withSizeKeepingCentre (source.getWidth(), source.getWidth() / ratio);
    return source;
}

void drawCover (Graphics& graphics, const Image& image, Rectangle<float> destination)
{
    if (! image.isValid() || destination.isEmpty()) return;
    const auto target = destination.getSmallestIntegerContainer();
    const auto source = cropToFill (image, destination).getSmallestIntegerContainer();
    graphics.drawImage (image, target.getX(), target.getY(), target.getWidth(), target.getHeight(),
                        source.getX(), source.getY(), source.getWidth(), source.getHeight());
}

// A low-resolution resample acts as a soft-focus filter. Cache once per
// decoded scene, never generate blur per frame or alter the original image.
// Render using the same full-window crop so artwork remains spatially aligned.
Image soften (const Image& image)
{
    if (! image.isValid()) return {};
    const int longest = jmax (image.getWidth(), image.getHeight());
    const float scale = jmin (1.0f, 180.0f / (float) longest);
    return image.rescaled (jmax (1, roundToInt (image.getWidth() * scale)),
                           jmax (1, roundToInt (image.getHeight() * scale)),
                           Graphics::highResamplingQuality);
}

String fromText (std::string_view text)
{
    return String::fromUTF8 (text.data(), static_cast<int> (text.size()));
}

void drawPanel (Graphics& g, Rectangle<int> panel)
{
    if (panel.isEmpty()) return;
    g.setColour (Colour (0xc2191719));
    g.fillRoundedRectangle (panel.toFloat(), 8.0f);
    g.setColour (Colour (0x706e563c));
    g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.0f);
}

void fitted (Graphics& g, const String& text, Rectangle<int> area, float height,
             Colour colour, int lines = 1, bool serif = false, int style = Font::plain,
             Justification alignment = Justification::centredLeft)
{
    if (area.isEmpty() || text.isEmpty()) return;
    g.setColour (colour);
    g.setFont (serif ? FontOptions ("Georgia", jmax (1.0f, height), style)
                     : FontOptions (jmax (1.0f, height), style));
    g.drawFittedText (text, area, alignment, lines, 0.82f);
}

environments::Rotation currentRotation (int mode)
{
    switch (mode)
    {
        case 2: return environments::Rotation::sequential;
        case 3: return environments::Rotation::fixed;
        default: return environments::Rotation::random;
    }
}
}

StudioEnvironmentWelcome::SceneTile::SceneTile() : Button ("Project template")
{
    setWantsKeyboardFocus (true);
    setClickingTogglesState (false);
}

void StudioEnvironmentWelcome::SceneTile::setTemplate (environments::TemplateId templateId, String title, String detail)
{
    id = templateId;
    caption = std::move (title);
    subtitle = std::move (detail);
    setTitle (caption);
    setDescription ("Create a new project from " + caption + ". " + subtitle);
    setTooltip (getDescription());
}

void StudioEnvironmentWelcome::SceneTile::paintButton (Graphics& g, bool hovered, bool pressed)
{
    using T = environments::TemplateId;
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Colour (pressed ? 0xf52c3039 : hovered ? 0xf0272b34 : 0xe51a1e26));
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (hovered || hasKeyboardFocus (true) ? Colour (0xffdfc28b) : Colour (0xff64616a));
    g.drawRoundedRectangle (bounds, 7.0f, hovered || hasKeyboardFocus (true) ? 2.0f : 1.0f);
    auto content = getLocalBounds().reduced (8);
    const auto textHeight = jmin (content.getHeight(), appearance.line (14, 1) * 2 + appearance.line (11, 1));
    auto text = content.removeFromBottom (textHeight);
    const auto iconBounds = content.toFloat().reduced (3.0f);
    const auto iconArea = iconBounds.withSizeKeepingCentre (jmin (iconBounds.getWidth(), 76.0f),
                                                            jmin (iconBounds.getHeight(), 58.0f));
    if (! iconArea.isEmpty())
    {
        auto icon = InstrumentIcon::other;
        switch (id)
        {
            case T::empty: icon = InstrumentIcon::piano; break;
            case T::symphony: icon = InstrumentIcon::symphonyOrchestra; break;
            case T::film: icon = InstrumentIcon::ensemble; break;
            case T::jazz: icon = InstrumentIcon::saxophone; break;
            case T::electronic: icon = InstrumentIcon::analogSynth; break;
            case T::chamber: icon = InstrumentIcon::stringQuartet; break;
        }
        if (id == T::film)
        {
            // A small film frame, distinct from the orchestral template.
            const auto side = jmin (iconArea.getWidth(), iconArea.getHeight());
            auto r = iconArea.withSizeKeepingCentre (side, side * 0.74f);
            g.setColour (Colour (0xffdfc28b));
            g.drawRoundedRectangle (r, 3.0f, 1.5f);
            for (int i = 0; i < 4; ++i)
            {
                const float y = r.getY() + r.getHeight() * (i + 0.3f) / 4.0f;
                g.fillRect (r.getX() + 3.0f, y, 3.0f, 2.5f);
                g.fillRect (r.getRight() - 6.0f, y, 3.0f, 2.5f);
            }
            drawInstrumentIcon (g, r.reduced (9.0f, 4.0f), icon, Colour (0xffdfc28b));
        }
        else drawInstrumentIcon (g, iconArea, icon, Colour (0xffdfc28b));
    }
    g.setColour (Colour (0xfff4eee4));
    g.setFont (uiFont (14.0f, Font::bold));
    g.drawFittedText (caption, text.removeFromTop (jmin (text.getHeight(), appearance.line (14, 1) * 2)),
                      Justification::centred, 2, 1.0f);
    g.setColour (Colour (0xffd2c9bb));
    g.setFont (uiFont (11.0f));
    g.drawFittedText (subtitle, text, Justification::centred, 1);
}

StudioEnvironmentWelcome::StudioEnvironmentWelcome (PropertiesFile& prefs) : preferences (prefs), weather (prefs), listeningRoom (prefs), listeningMini (listeningRoom), journal (prefs)
{
    setWantsKeyboardFocus (true);
    setTitle ("The Composer's Desk");
    setDescription ("The Composer's Desk: project templates, recent projects, Listening Room, Daily Prelude and journal.");
    setOpaque (true);
    if (preferences.containsKey (selectionKey))
    {
        preferredScene = preferences.getValue (selectionKey);
        favourites = StringArray::fromTokens (preferences.getValue (favoriteIdsKey), ",", "");
    }
    else
    {
        const int legacy = environments::eligibleMask (preferences.getIntValue (favouritesKey, environments::allScenesMask));
        for (int i = 0; i < environments::sceneCount; ++i)
            if ((legacy & (1 << i)) != 0) favourites.add (sceneId (i));
        preferredScene = sceneId (jlimit (0, environments::sceneCount - 1, preferences.getIntValue (lastKey, 0)));
        preferences.setValue (favoriteIdsKey, favourites.joinIntoString (","));
        preferences.setValue (selectionKey, preferredScene);
        preferences.saveIfNeeded();
    }
    liveEnabled = preferences.getBoolValue (liveKey, true);
    animationQuality = jlimit (0, 2, preferences.getIntValue (qualityKey, 1));
    snowfallIntensity = jlimit (0, 3, preferences.getIntValue (snowfallKey, 1));
    pauseOnBattery = preferences.getBoolValue (batteryKey, true);
    reduceMotion = preferences.getBoolValue (motionKey, true);
    launchEnabled = preferences.getBoolValue (showKey, true);
    cycleEnabled = preferences.getBoolValue (cycleKey, true);
    preludeEnabled = preferences.getBoolValue (preludeKey, true);
    listeningEnabled = preferences.getBoolValue ("studio.listening.enabled", true);
    journalEnabled = preferences.getBoolValue ("studio.journal.enabled", true);
    rotationId = jlimit (1, 3, preferences.getIntValue (rotationKey, 1));
    recentProjects.setMaxNumberOfItems (8);
    recentProjects.restoreFromString (preferences.getValue (recentKey));
    for (size_t i = 0; i < environments::templates.size(); ++i)
    {
        const auto& p = environments::templates[i];
        auto tile = std::make_unique<SceneTile>();
        tile->setTemplate (p.id, p.name, String (p.count) + (p.count == 1 ? " track" : " tracks"));
        tile->onClick = [this, id = p.id]
        {
            dismiss();
            if (onNewProject) onNewProject (id);
        };
        addAndMakeVisible (*tile);
        tiles[i] = std::move (tile);
    }
    for (auto* button : { &openProject, &continueButton, &settings, &customTemplates, &listeningButton }) addAndMakeVisible (*button);
    listeningButton.setVisible (listeningEnabled);
    listeningButton.setTooltip ("Open JWC Radio and your local audio collections");
    addChildComponent (listeningMini);
    addChildComponent (journal);
    addChildComponent (listeningRoom);
    addChildComponent (journal.editorComponent());
    listeningMini.onBrowse = [this] { if (listeningEnabled && journal.closeEditor()) listeningRoom.open(); };
    journal.onOpen = [this] { listeningRoom.hideBrowser(); };
    listeningButton.onClick = listeningMini.onBrowse;
    listeningRoom.onPlayerUpdated = [this] { listeningMini.refresh(); };
    listeningRoom.onCatalogChanged = [this] { listeningMini.refresh (true); };
    listeningRoom.onPlayingChanged = [this] (bool active)
    { listeningButton.setButtonText (active ? "Listening Room (On)" : "Listening Room..."); };
    for (size_t i = 0; i < recentButtons.size(); ++i)
    {
        auto& button = recentButtons[i];
        addChildComponent (button);
        button.onClick = [this, i]
        {
            if (recentFiles[i].exists() && onOpenRecent) onOpenRecent (recentFiles[i]);
        };
    }
    openProject.setTooltip ("Open an existing Studio project");
    continueButton.setTooltip ("Return to the arrangement");
    settings.setTitle ("Composer's Desk settings");
    settings.setTooltip ("Choose background, favourites, rotation, Daily Prelude and startup behaviour");
    openProject.onClick = [this] { dismiss(); if (onOpenProject) onOpenProject(); };
    continueButton.onClick = [this] { dismiss(); if (onContinue) onContinue(); };
    settings.onClick = [this] { showBackgroundSettings(); };
    customTemplates.onClick = [this] { showCustomTemplates(); };
    customTemplates.setTooltip ("Create from your saved project templates");
    int initial = 0;
    for (int i = 0; i < environments::sceneCount; ++i)
        if (sceneId (i) == preferredScene) initial = i;
    selectScene (initial, false);
    setVisible (false);
}
StudioEnvironmentWelcome::~StudioEnvironmentWelcome()
{
    stopTimer();
    animationTimer.stopTimer();
    stopDeskVideo();
    environmentChooser.reset();
    ++(*environmentRequest);
    environmentWorker.removeAllJobs (true, -1);
    listeningRoom.onPlayingChanged = nullptr;
    listeningRoom.onPlayerUpdated = nullptr;
    listeningRoom.onCatalogChanged = nullptr;
    listeningRoom.leaveWelcome();
    journal.leaveWelcome();
}
bool StudioEnvironmentWelcome::showAtLaunch() const { return launchEnabled; }

void StudioEnvironmentWelcome::rememberProject (const File& file)
{
    if (! file.exists()) return;
    recentProjects.addFile (file);
    preferences.setValue (recentKey, recentProjects.toString());
    preferences.saveIfNeeded();
    if (isVisible()) { refreshRecents(); resized(); repaint(); }
}
void StudioEnvironmentWelcome::refreshRecents()
{
    int displayed = 0;
    for (int i = 0; i < recentProjects.getNumFiles() && displayed < (int) recentButtons.size(); ++i)
    {
        const auto file = recentProjects.getFile (i);
        if (! file.exists()) continue;
        auto& button = recentButtons[(size_t) displayed];
        recentFiles[(size_t) displayed++] = file;
        button.setButtonText (file.getFileNameWithoutExtension());
        button.setTooltip (file.getFullPathName());
        button.setTitle (file.getFileNameWithoutExtension());
        button.setVisible (true);
    }
    for (int i = displayed; i < (int) recentButtons.size(); ++i)
    {
        recentFiles[(size_t) i] = File();
        recentButtons[(size_t) i].setVisible (false);
    }
}
void StudioEnvironmentWelcome::open (bool chooseNextArtwork)
{
    auto& editor = journal.editorComponent();
    if (editor.getParentComponent() != this)
    {
        if (editor.isVisible() && ! journal.closeEditor()) return;
        addChildComponent (editor);
    }
    scanEnvironments (chooseNextArtwork);
    refreshRecents();
    refreshPrelude();
    setVisible (true);
    listeningRoom.setWelcomeActive (listeningEnabled);
    listeningMini.refresh (true);
    if (journalEnabled) journal.refresh();
    if (preludeEnabled && getPeer() != nullptr) weather.start();
    if (onWelcomeVisibility) onWelcomeVisibility (true);
    resized();
    toFront (false);
    grabKeyboardFocus();
    updateRotationTimer();
    reconcileAnimation();
    repaint();
}
void StudioEnvironmentWelcome::dismiss()
{
    const bool wasVisible = isVisible();
    stopTimer();
    animationTimer.stopTimer();
    stopDeskVideo();
    environmentChooser.reset();
    ++(*environmentRequest);
    loadingEnvironment = false;
    weather.stop();
    listeningRoom.leaveWelcome();
    journal.leaveWelcome();
    previousArtwork = Image();
    previousSoftenedArtwork = Image();
    setVisible (false);
    if (wasVisible && onWelcomeVisibility) onWelcomeVisibility (false);
}
// The same journal instance (including its live draft) serves both views.
void StudioEnvironmentWelcome::openJournalInStudio (Component& host)
{
    if (isVisible() || ! host.isShowing()) return;
    auto& editor = journal.editorComponent();
    if (editor.getParentComponent() != &host) host.addChildComponent (editor);
    journal.refresh();
    layoutJournalInStudio (host);
    journal.open (false);
}
void StudioEnvironmentWelcome::layoutJournalInStudio (Component& host)
{
    auto& editor = journal.editorComponent();
    if (editor.getParentComponent() != &host) return;
    auto area = host.getLocalBounds().reduced (20);
    editor.setBounds (area.withSizeKeepingCentre (jmin (area.getWidth(), 920), jmin (area.getHeight(), 570)));
    if (editor.isVisible()) editor.toFront (false);
}
bool StudioEnvironmentWelcome::journalOpenInStudio()
{
    auto& editor = journal.editorComponent();
    return editor.getParentComponent() != this && editor.isVisible();
}
bool StudioEnvironmentWelcome::closeStudioJournal()
{
    return ! journalOpenInStudio() || journal.closeEditor();
}
void StudioEnvironmentWelcome::selectForReview (int index)
{
    restoreInitialScene = false;
    if (isPositiveAndBelow (index, environments::sceneCount)) selectScene (index, false);
}

bool StudioEnvironmentWelcome::essentialControlsFit() const
{
    const auto inside = [this] (const Component& c)
    { return ! c.getBounds().isEmpty() && getLocalBounds().contains (c.getBounds()); };
    for (const Component* c : std::array<const Component*, 4> { &openProject, &continueButton, &settings, &customTemplates })
        if (! inside (*c)) return false;
    if (listeningEnabled && (! inside (listeningButton) || listeningButton.getBounds().intersects (settings.getBounds())
        || listeningButton.getBounds().intersects (openProject.getBounds())
        || listeningButton.getBounds().intersects (continueButton.getBounds())
        || listeningButton.getBounds().intersects (customTemplates.getBounds()))) return false;
    for (const auto& tile : tiles) if (! inside (*tile)) return false;
    for (const auto& button : recentButtons) if (button.isVisible() && ! inside (button)) return false;
    // All six factory cards must stay on one bottom shelf, including at
    // the largest interface and text settings used by the review.
    const auto first = tiles.front()->getBounds();
    const auto footerY = openProject.getY();
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        const auto card = tiles[i]->getBounds();
        if (card.getY() != first.getY() || card.getHeight() != first.getHeight()
            || card.getBottom() > footerY || card.getHeight() > getHeight() / 3
            || card.getY() < getHeight() / 2 || card.intersects (recentPanel)) return false;
        for (size_t j = i + 1; j < tiles.size(); ++j)
            if (card.intersects (tiles[j]->getBounds())) return false;
    }
    if (templateHeading.getBottom() > first.getY() || recentPanel.intersects (settings.getBounds())) return false;
    if (identityPanel.isEmpty() || ! getLocalBounds().contains (identityPanel)
        || identityPanel.intersects (recentPanel) || identityPanel.getBottom() > templateHeading.getY()
        || recentPanel.getBottom() > templateHeading.getY()
        || settings.getBounds().intersects (openProject.getBounds())
        || settings.getBounds().intersects (continueButton.getBounds())
        || settings.getBounds().intersects (customTemplates.getBounds())) return false;
    if (preludeEnabled && (preludePanel.isEmpty() || ! getLocalBounds().contains (preludePanel)
        || preludePanel.intersects (identityPanel) || preludePanel.intersects (recentPanel)
        || preludePanel.getBottom() > templateHeading.getY())) return false;
    for (const auto& button : recentButtons)
        if (button.isVisible() && ! recentPanel.contains (button.getBounds())) return false;
    for (const Component* panel : std::array<const Component*, 2> { &listeningMini, &journal })
        if (panel->isVisible())
        {
            const auto r = panel->getBounds();
            if (! inside (*panel) || r.getBottom() > templateHeading.getY() || r.intersects (identityPanel)
                || r.intersects (recentPanel) || r.intersects (preludePanel)) return false;
        }
    if (listeningMini.isVisible() && journal.isVisible() && listeningMini.getBounds().intersects (journal.getBounds())) return false;
    return true;
}

// Exercise the same callbacks as the real cards without creating projects.
bool StudioEnvironmentWelcome::reviewTemplateCards()
{
    auto original = std::move (onNewProject);
    const auto initialScene = scene;
    bool valid = listeningRoom.reviewCatalog() && JournalStore::review();
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        bool called = false;
        onNewProject = [&] (environments::TemplateId selected)
        {
            called = selected == environments::templates[i].id;
        };
        open (false);
        if (tiles[i]->onClick) tiles[i]->onClick();
        valid = valid && called && scene == initialScene && ! isVisible();
    }
    onNewProject = std::move (original);
    return valid;
}

int StudioEnvironmentWelcome::sceneCount() const
{
    return environments::sceneCount + int (personalScenes.size());
}
String StudioEnvironmentWelcome::sceneId (int index) const
{
    return index < environments::sceneCount ? scenes[size_t (index)].id
        : personalScenes[size_t (index - environments::sceneCount)].id;
}
String StudioEnvironmentWelcome::sceneName (int index) const
{
    return index < environments::sceneCount ? scenes[size_t (index)].title
        : personalScenes[size_t (index - environments::sceneCount)].name;
}
void StudioEnvironmentWelcome::applyScene (int next, Image decoded, live::Scene animated, bool persist)
{
    if (! decoded.isValid()) return;
    previousArtwork = isVisible() ? artwork : Image();
    previousSoftenedArtwork = isVisible() ? softenedArtwork : Image();
    fadeStarted = Time::getMillisecondCounterHiRes();
    softenedArtwork = soften (decoded);
    artwork = std::move (decoded);
    stopDeskVideo();
    liveScene = std::move (animated);
    scene = next;
    updateRotationTimer();
    reconcileAnimation();
    repaint();
    if (persist)
    {
        preferredScene = sceneId (scene);
        persistPreferences();
    }
}
void StudioEnvironmentWelcome::selectScene (int next, bool persist)
{
    if (! isPositiveAndBelow (next, sceneCount())) return;
    loadingEnvironment = false;
    const auto request = ++(*environmentRequest);
    if (next == scene && artwork.isValid() && (next < environments::sceneCount || liveScene.entry.id == sceneId (next)))
    {
        if (persist)
        {
            preferredScene = sceneId (scene);
            persistPreferences();
        }
        updateRotationTimer();
        return;
    }
    if (next < environments::sceneCount)
    {
        applyScene (next, loadArtwork (next), {}, persist);
        return;
    }
    loadingEnvironment = true;
    const auto entry = personalScenes[size_t (next - environments::sceneCount)];
    const SafePointer<StudioEnvironmentWelcome> safe (this);
    environmentWorker.addJob ([safe, request, generation = environmentRequest, entry, next, persist]
    {
        if (generation->load() != request) return;
        auto result = live::load (entry.folder);
        MessageManager::callAsync ([safe, request, entry, next, persist, result = std::move (result)] () mutable
        {
            if (safe == nullptr || safe->environmentRequest->load() != request) return;
            safe->loadingEnvironment = false;
            if (result.base.isValid() && result.entry.id == entry.id)
            {
                auto base = result.base;
                safe->applyScene (next, std::move (base), std::move (result), persist);
            }
            else if (persist && safe->isShowing())
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Environment unavailable",
                    result.error.isNotEmpty() ? result.error : "The package identity changed.");
        });
    });
}
void StudioEnvironmentWelcome::scanEnvironments (bool chooseNext)
{
    const auto request = ++(*environmentRequest);
    loadingEnvironment = true;
    const SafePointer<StudioEnvironmentWelcome> safe (this);
    environmentWorker.addJob ([safe, request, generation = environmentRequest, chooseNext]
    {
        if (generation->load() != request) return;
        auto entries = live::scan();
        MessageManager::callAsync ([safe, request, chooseNext, entries = std::move (entries)] () mutable
        {
            if (safe == nullptr || safe->environmentRequest->load() != request) return;
            safe->loadingEnvironment = false;
            const auto current = safe->sceneId (safe->scene);
            safe->personalScenes = std::move (entries);
            auto find = [&] (const String& id)
            {
                for (int i = 0; i < safe->sceneCount(); ++i)
                    if (safe->sceneId (i) == id) return i;
                return -1;
            };
            const int currentIndex = find (current);
            safe->scene = jmax (0, currentIndex);
            if (currentIndex < 0)
                safe->applyScene (0, safe->loadArtwork (0), {}, false);
            int preferred = find (safe->preferredScene);
            const bool missing = preferred < 0;
            if (missing)
            {
                for (int i = 0; i < environments::sceneCount; ++i)
                    if (safe->favourites.contains (safe->sceneId (i))) { preferred = i; break; }
            }
            const bool restore = std::exchange (safe->restoreInitialScene, false);
            if (chooseNext && (! restore || ! missing))
                safe->selectScene (safe->nextScene (restore ? preferred : safe->scene), false);
            else if (restore) safe->selectScene (jmax (0, preferred), false);
        });
    });
}
int StudioEnvironmentWelcome::nextScene (int previous) const
{
    std::vector<int> eligible;
    for (int i = 0; i < sceneCount(); ++i)
        if (favourites.contains (sceneId (i))) eligible.push_back (i);
    return environments::nextEligibleScene (previous, sceneCount(), eligible, currentRotation (rotationId),
                                          std::uint32_t (Random::getSystemRandom().nextInt()));
}
void StudioEnvironmentWelcome::stepScene (int direction)
{
    selectScene ((scene + direction + sceneCount()) % sceneCount(), true);
}
void StudioEnvironmentWelcome::importEnvironment (bool package)
{
    environmentChooser = std::make_unique<FileChooser> (
        package ? "Import a .studioenv package folder" : "Add a JPEG or PNG background",
        File(), package ? "*" : "*.png;*.jpg;*.jpeg", true, package, this);
    const SafePointer<StudioEnvironmentWelcome> safe (this);
    environmentChooser->launchAsync (FileBrowserComponent::openMode
        | (package ? FileBrowserComponent::canSelectDirectories : FileBrowserComponent::canSelectFiles),
        [safe, package] (const FileChooser& chooser)
    {
        if (safe == nullptr || chooser.getResults().isEmpty()) return;
        const auto file = chooser.getResult();
        const auto request = ++(*safe->environmentRequest);
        safe->loadingEnvironment = true;
        safe->environmentWorker.addJob ([safe, request, generation = safe->environmentRequest, file, package]
        {
            auto result = live::install (file, package, live::personalFolder(),
                                         [generation, request] { return generation->load() != request; });
            MessageManager::callAsync ([safe, request, result = std::move (result)] () mutable
            {
                if (safe == nullptr || safe->environmentRequest->load() != request) return;
                safe->loadingEnvironment = false;
                if (! result.base.isValid())
                {
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Import failed", result.error);
                    return;
                }
                auto& entries = safe->personalScenes;
                const auto insertAt = std::lower_bound (entries.begin(), entries.end(), result.entry.id,
                    [] (const live::Entry& entry, const String& id) { return entry.id < id; });
                const auto index = environments::sceneCount + int (std::distance (entries.begin(), insertAt));
                entries.insert (insertAt, result.entry);
                auto image = result.base;
                safe->applyScene (index, std::move (image), std::move (result), true);
            });
        });
    });
}
void StudioEnvironmentWelcome::chooseRotation (int mode)
{
    rotationId = jlimit (1, 3, mode);
    updateRotationTimer();
    persistPreferences();
}
void StudioEnvironmentWelcome::showCustomTemplates()
{
    const auto files = studio::templates::available();
    PopupMenu menu;
    for (int i = 0; i < files.size(); ++i)
    {
        const auto image = ImageFileFormat::loadFrom (studio::templates::thumbnail (files[i]));
        menu.addItem (i + 1, files[i].getFileNameWithoutExtension(), true, false, image);
    }
    if (files.isEmpty()) menu.addItem (1, "Save a project as a template from the File menu", false);
    const Component::SafePointer<StudioEnvironmentWelcome> safe (this);
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&customTemplates), [safe, files] (int choice)
    {
        if (safe != nullptr && choice > 0 && choice <= files.size() && safe->onCustomTemplate)
        {
            safe->dismiss();
            safe->onCustomTemplate (files[choice - 1]);
        }
    });
}

void StudioEnvironmentWelcome::showBackgroundSettings()
{
    auto safe = Component::SafePointer<StudioEnvironmentWelcome> (this);
    PopupMenu menu, backgrounds, rotation, favoriteMenu;
    for (int i = 0; i < sceneCount(); ++i)
    {
        backgrounds.addItem (sceneName (i), true, i == scene,
                             [safe, i] { if (safe != nullptr) safe->selectScene (i, true); });
        favoriteMenu.addItem (sceneName (i), true, favourites.contains (sceneId (i)),
            [safe, id = sceneId (i)]
            {
                if (safe == nullptr) return;
                if (safe->favourites.contains (id)) safe->favourites.removeString (id);
                else safe->favourites.add (id);
                safe->updateRotationTimer();
                safe->persistPreferences();
            });
    }
    const char* modes[] { "Shuffle", "In Order", "Keep Selected" };
    for (int i = 1; i <= 3; ++i)
        rotation.addItem (modes[i - 1], true, rotationId == i,
                          [safe, i] { if (safe != nullptr) safe->chooseRotation (i); });
    menu.addSubMenu ("Choose Background", backgrounds);
    menu.addSubMenu ("Favorites", favoriteMenu);
    menu.addSubMenu ("Rotation", rotation);
    menu.addItem ("Add Backgrounds...", [safe] { if (safe != nullptr) safe->importEnvironment (false); });
    menu.addItem ("Import Live Environment...", [safe] { if (safe != nullptr) safe->importEnvironment (true); });
    menu.addItem ("Open Environments Folder", []
    {
        const auto folder = live::personalFolder();
        if (folder.createDirectory().wasOk()) folder.revealToUser();
    });
    menu.addItem ("Enable Live Environments", true, liveEnabled, [safe]
    {
        if (safe == nullptr) return;
        safe->liveEnabled = ! safe->liveEnabled;
        safe->updateRotationTimer();
        safe->persistPreferences();
        safe->reconcileAnimation();
    });
    PopupMenu quality;
    const char* qualityNames[] { "Eco", "Balanced", "Cinematic" };
    for (int i = 0; i < 3; ++i)
        quality.addItem (qualityNames[i], true, animationQuality == i, [safe, i]
        {
            if (safe == nullptr) return;
            safe->animationQuality = i;
            safe->persistPreferences();
            safe->reconcileAnimation();
        });
    menu.addSubMenu ("Animation Quality", quality);
    PopupMenu snowfall;
    const char* snowfallNames[] { "Light", "Normal", "Heavy", "Off" };
    for (int i = 0; i < 4; ++i)
        snowfall.addItem (snowfallNames[i], true, snowfallIntensity == i, [safe, i]
        {
            if (safe == nullptr) return;
            safe->snowfallIntensity = i;
            safe->persistPreferences();
            safe->repaint();
        });
    menu.addSubMenu ("Snowfall Intensity", snowfall);
    menu.addItem ("Pause on Battery", true, pauseOnBattery, [safe]
    {
        if (safe == nullptr) return;
        safe->pauseOnBattery = ! safe->pauseOnBattery;
        safe->persistPreferences();
        safe->reconcileAnimation();
    });
    menu.addItem ("Honor Reduce Motion", true, reduceMotion, [safe]
    {
        if (safe == nullptr) return;
        safe->reduceMotion = ! safe->reduceMotion;
        safe->persistPreferences();
        safe->reconcileAnimation();
    });
    menu.addItem ("Cycle while open", true, cycleEnabled, [safe]
    { if (safe != nullptr) { safe->cycleEnabled = ! safe->cycleEnabled; safe->updateRotationTimer(); safe->persistPreferences(); } });
    menu.addItem ("Show at startup", true, launchEnabled, [safe]
    { if (safe != nullptr) { safe->launchEnabled = ! safe->launchEnabled; safe->persistPreferences(); } });
    menu.addItem ("Show Listening Room", true, listeningEnabled, [safe]
    {
        if (safe == nullptr) return;
        safe->listeningEnabled = ! safe->listeningEnabled;
        safe->listeningButton.setVisible (safe->listeningEnabled);
        safe->listeningRoom.setWelcomeActive (safe->listeningEnabled && safe->isVisible());
        safe->preferences.setValue ("studio.listening.enabled", safe->listeningEnabled);
        safe->preferences.saveIfNeeded();
        safe->resized();
        safe->repaint();
    });
    menu.addItem ("Open Composer's Journal...", true, false, [safe]
    { if (safe != nullptr && safe->isShowing()) safe->journal.open (false); });
    menu.addItem ("Show journal on the Desk", true, journalEnabled, [safe]
    {
        if (safe == nullptr) return;
        safe->journalEnabled = ! safe->journalEnabled;
        if (! safe->journalEnabled) safe->journal.leaveWelcome();
        else safe->journal.refresh();
        safe->preferences.setValue ("studio.journal.enabled", safe->journalEnabled);
        safe->preferences.saveIfNeeded();
        safe->resized(); safe->repaint();
    });
    menu.addItem ("Show Daily Prelude", true, preludeEnabled, [safe]
    {
        if (safe == nullptr) return;
        safe->preludeEnabled = ! safe->preludeEnabled;
        if (safe->preludeEnabled && safe->getPeer() != nullptr) safe->weather.start(); else safe->weather.stop();
        safe->refreshPrelude();
        safe->resized();
        safe->updateRotationTimer();
        safe->persistPreferences();
        safe->repaint();
    });
   #if JUCE_MAC
    PopupMenu weatherMenu;
    using Mode = PreludeWeather::Mode;
    weatherMenu.addItem ("Off", true, weather.selectedMode() == Mode::off, [safe]
    { if (safe != nullptr) { safe->weather.turnOff(); safe->tickWeather(); } });
    weatherMenu.addItem ("Use Current Location...", true, weather.selectedMode() == Mode::current, [safe]
    {
        if (safe == nullptr || ! safe->preludeEnabled || ! safe->isShowing()) return;
        AlertWindow::showOkCancelBox (MessageBoxIconType::InfoIcon, "Local weather",
            "Use macOS Location Services? Studio sends only approximate coordinates to Open-Meteo for weather while the Composer's Desk is open. No location history is stored.",
            "Use Current Location", "Cancel", safe.getComponent(), ModalCallbackFunction::create ([safe] (int result)
            {
                if (result != 1 || safe == nullptr || ! safe->preludeEnabled || ! safe->isShowing()) return;
                safe->weather.start();
                safe->weather.currentLocation();
                safe->tickWeather();
            }));
    });
    weatherMenu.addItem ("Choose City...", true, weather.selectedMode() == Mode::city,
        [safe] { if (safe != nullptr) safe->chooseWeatherCity(); });
    weatherMenu.addItem ("Refresh Weather", weather.selectedMode() != Mode::off, false,
        [safe] { if (safe != nullptr && safe->isShowing()) { safe->weather.refresh(); safe->tickWeather(); } });
    weatherMenu.addSeparator();
    weatherMenu.addItem ("Fahrenheit", true, weather.usesFahrenheit(),
        [safe] { if (safe != nullptr) { safe->weather.setFahrenheit (true); safe->tickWeather(); } });
    weatherMenu.addItem ("Celsius", true, ! weather.usesFahrenheit(),
        [safe] { if (safe != nullptr) { safe->weather.setFahrenheit (false); safe->tickWeather(); } });
    weatherMenu.addItem ("Weather data: Open-Meteo", []
        { URL ("https://open-meteo.com/").launchInDefaultBrowser(); });
    menu.addSubMenu ("Local Weather", weatherMenu, preludeEnabled);
   #endif
    if (preludeEnabled && historySource.isNotEmpty())
        menu.addItem ("Read today's history source...", [safe]
        {
            if (safe != nullptr && safe->historySource.startsWith ("https://"))
                URL (safe->historySource).launchInDefaultBrowser();
        });
    menu.addSeparator();
    menu.addItem ("Previous background", [safe] { if (safe != nullptr) safe->stepScene (-1); });
    menu.addItem ("Next background", [safe] { if (safe != nullptr) safe->stepScene (1); });
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&settings));
}
void StudioEnvironmentWelcome::persistPreferences()
{
    preferences.setValue (showKey, launchEnabled);
    preferences.setValue (cycleKey, cycleEnabled);
    preferences.setValue (preludeKey, preludeEnabled);
    preferences.setValue (rotationKey, rotationId);
    preferences.setValue (selectionKey, preferredScene);
    preferences.setValue (favoriteIdsKey, favourites.joinIntoString (","));
    preferences.setValue (liveKey, liveEnabled);
    preferences.setValue (qualityKey, animationQuality);
    preferences.setValue (snowfallKey, snowfallIntensity);
    preferences.setValue (batteryKey, pauseOnBattery);
    preferences.setValue (motionKey, reduceMotion);
    preferences.saveIfNeeded();
}
void StudioEnvironmentWelcome::updateRotationTimer()
{
    stopTimer();
    if (! isVisible()) return;
    const bool rotate = cycleEnabled && currentRotation (rotationId) != environments::Rotation::fixed;
    nextRotationAt = rotate ? Time::getMillisecondCounterHiRes() + 12000.0 : 0.0;
    if (previousArtwork.isValid()) startTimerHz (30);
    else if (! liveScene.layers.empty() && liveEnabled) startTimer (250);
    else if (rotate || preludeEnabled) startTimer (1000);
}
void StudioEnvironmentWelcome::advanceScene()
{
    selectScene (nextScene (scene), false);
}
void StudioEnvironmentWelcome::timerCallback()
{
    if (! isVisible()) { stopTimer(); weather.stop(); listeningRoom.leaveWelcome(); journal.leaveWelcome(); return; }
    const auto now = Time::getMillisecondCounterHiRes();
    if (preludeEnabled && now >= nextPreludeAt) { refreshPrelude(); tickWeather(); }
    if (previousArtwork.isValid())
    {
        if (now - fadeStarted >= fadeDuration)
        {
            previousArtwork = Image();
            previousSoftenedArtwork = Image();
            if (! liveScene.layers.empty() && liveEnabled) startTimer (250);
            else if (nextRotationAt > 0 || preludeEnabled) startTimer (1000);
            else stopTimer();
        }
        repaint();
    }
    reconcileAnimation();
    if (nextRotationAt > 0 && now >= nextRotationAt && ! loadingEnvironment)
    {
        nextRotationAt = now + 12000.0;
        advanceScene();
    }
}
void StudioEnvironmentWelcome::visibilityChanged()
{
    reconcileAnimation();
}

void StudioEnvironmentWelcome::reconcileAnimation()
{
    bool allowed = liveEnabled && isShowing() && ! previousArtwork.isValid() && ! liveScene.layers.empty();
    if (auto* peer = getPeer()) allowed = allowed && ! peer->isMinimised() && Process::isForegroundProcess();
    else allowed = false;
   #if JUCE_MAC
    if (allowed && reduceMotion) allowed = deskMotionAllowed();
    if (allowed && pauseOnBattery) allowed = deskOnACPower();
   #else
    if (reduceMotion || pauseOnBattery) allowed = false;
   #endif
    if (! allowed)
    {
        stopDeskVideo();
        if (animationTimer.isTimerRunning())
        {
            animationTimer.stopTimer();
            repaint();
        }
        return;
    }
    constexpr int intervals[] { 100, 50, 34 };
    const int interval = intervals[animationQuality];
    if (! animationTimer.isTimerRunning())
    {
        animationElapsed = 0;
        animationTick = Time::getMillisecondCounterHiRes();
    }
    if (animationTimer.getTimerInterval() != interval) animationTimer.startTimer (interval);
}

void StudioEnvironmentWelcome::stopDeskVideo()
{
   #if JUCE_MAC
    if (deskVideo != nullptr) studioDeskVideoDestroy (deskVideo);
   #endif
    deskVideo = nullptr;
    videoAttempted = false;
    for (auto& layer : liveScene.layers)
        if (layer.videoResource.isNotEmpty()) layer.image = Image();
}

void StudioEnvironmentWelcome::tickDeskVideo()
{
   #if JUCE_MAC
    for (auto& layer : liveScene.layers)
    {
        if (layer.videoResource.isEmpty()) continue;
        if (! videoAttempted)
        {
            videoAttempted = true;
            deskVideo = studioDeskVideoCreate (liveScene.entry.folder.getChildFile (layer.videoResource)
                                                .getFullPathName().toRawUTF8());
        }
        if (deskVideo != nullptr)
        {
            const auto status = studioDeskVideoPoll (deskVideo, &layer,
                [] (void* context, int w, int h, const unsigned char* bytes, size_t stride)
                {
                    auto& output = static_cast<live::Layer*> (context)->image;
                    if (! output.isValid() || output.getWidth() != w || output.getHeight() != h)
                        output = Image (Image::ARGB, w, h, true, SoftwareImageType());
                    Image::BitmapData target (output, Image::BitmapData::writeOnly);
                    for (int y = 0; y < h; ++y)
                    {
                        auto* row = reinterpret_cast<PixelARGB*> (target.getLinePointer (y));
                        const auto* src = bytes + size_t (y) * stride;
                        for (int x = 0; x < w; ++x, src += 4)
                            row[x].setARGB (255, src[2], src[1], src[0]);
                    }
                });
            if (status < 0)
            {
                studioDeskVideoDestroy (deskVideo);
                deskVideo = nullptr;
                layer.image = Image();
                Logger::writeToLog ("Studio environment video rejected or failed: " + layer.videoResource);
            }
        }
        break;
    }
   #endif
}

void StudioEnvironmentWelcome::AnimationTimer::timerCallback()
{
    owner.reconcileAnimation();
    if (! isTimerRunning()) return;
    owner.tickDeskVideo();
    const auto now = Time::getMillisecondCounterHiRes();
    owner.animationElapsed += jlimit (0.0, 100.0, now - owner.animationTick);
    owner.animationTick = now;
    const auto bounds = owner.getLocalBounds();
    owner.repaint (live::animatedArea (owner.liveScene,
        cropToFill (owner.artwork, bounds.toFloat()).getSmallestIntegerContainer(), bounds));
}

Image StudioEnvironmentWelcome::loadArtwork (int index) const
{
    if (! isPositiveAndBelow (index, environments::sceneCount)) return {};
    int length = 0;
    const char* bytes = StudioEnvironmentData::getNamedResource (scenes[(size_t) index].resource, length);
    if (bytes == nullptr || length <= 0) return {};
    return ImageFileFormat::loadFrom (bytes, (size_t) length);
}
bool StudioEnvironmentWelcome::keyPressed (const KeyPress& key)
{
    if (journal.editorVisible() && key == KeyPress::escapeKey) return journal.closeEditor();
    if (listeningRoom.isVisible() && key == KeyPress::escapeKey) return listeningRoom.keyPressed (key);
    if (key == KeyPress::escapeKey) { continueButton.triggerClick(); return true; }
    if (key == KeyPress::leftKey) { stepScene (-1); return true; }
    if (key == KeyPress::rightKey) { stepScene (1); return true; }
    return false;
}
void StudioEnvironmentWelcome::chooseWeatherCity()
{
    if (! preludeEnabled || ! isShowing() || getPeer() == nullptr) return;
    auto* window = new AlertWindow ("Choose weather city",
        "Search for a city or town. The name you enter is sent to Open-Meteo's geocoding service; no location permission is required.",
        MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("city", {}, "City / region");
    window->addButton ("Search", 1, KeyPress (KeyPress::returnKey));
    window->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    const SafePointer<StudioEnvironmentWelcome> safe (this);
    window->enterModalState (true, ModalCallbackFunction::create ([safe, window] (int result)
    {
        if (result != 1 || safe == nullptr || ! safe->preludeEnabled || ! safe->isShowing()) return;
        const auto query = window->getTextEditorContents ("city").trim();
        if (query.length() < 2) return;
        safe->weather.start();
        safe->weather.searchCity (query);
        safe->tickWeather();
    }), true);
}

void StudioEnvironmentWelcome::tickWeather()
{
    if (! preludeEnabled || ! isVisible() || getPeer() == nullptr) return;
    weather.tick();
    auto summary = weather.summary(), attribution = weather.attribution();
    if (summary != weatherSummary || attribution != weatherAttribution)
    {
        weatherSummary = std::move (summary);
        weatherAttribution = std::move (attribution);
        repaint (preludePanel);
    }
    Array<PreludeWeather::City> choices;
    if (weather.takeCityChoices (choices))
    {
        PopupMenu cities;
        const SafePointer<StudioEnvironmentWelcome> safe (this);
        for (int i = 0; i < choices.size(); ++i)
            cities.addItem (i + 1, choices[i].name);
        cities.showMenuAsync (PopupMenu::Options().withTargetComponent (&settings), [safe, choices] (int result)
        {
            if (safe == nullptr || ! safe->preludeEnabled || ! safe->isShowing()) return;
            if (result > 0 && result <= choices.size()) safe->weather.selectCity (choices[result - 1]);
            else safe->weather.cancelCitySelection();
            safe->tickWeather();
        });
    }
}

void StudioEnvironmentWelcome::refreshPrelude()
{
    nextPreludeAt = Time::getMillisecondCounterHiRes() + 1000.0;
    if (! preludeEnabled) return;
    const auto now = Time::getCurrentTime();
    const auto date = now.formatted ("%A, %B %d, %Y");
    const auto clock = now.formatted ("%I:%M %p").trimCharactersAtStart ("0");
    if (date == preludeDate && clock == preludeTime) return;
    if (date != preludeDate)
    {
        const prelude::Date civil { now.getYear(), now.getMonth() + 1, now.getDayOfMonth() };
        if (auto* item = prelude::today (civil))
        {
            historyTitle = String (item->year) + "  /  " + fromText (item->title);
            historyDetail = fromText (item->detail);
            historySource = fromText (item->sourceUrl);
        }
        else
        {
            historyTitle = "The musical almanac";
            historyDetail = "No verified entry for this date yet.";
            historySource.clear();
        }
        constexpr const char* months[] { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
        auto dates = prelude::upcoming (civil);
        for (std::size_t i = 0; i < dates.size(); ++i)
        {
            const auto& row = dates[i];
            calendarLines[i] = row.entry == nullptr ? String()
                : String (months[row.date.month - 1]) + " " + String (row.date.day)
                  + "  /  " + fromText (row.entry->title) + " (" + String (row.entry->year) + ")";
        }
    }
    preludeDate = date;
    preludeTime = clock;
    String description = "Choose a project or background. Daily Prelude: " + date + ", " + clock
                       + ". " + historyTitle + ". " + historyDetail;
    for (const auto& line : calendarLines)
        if (line.isNotEmpty()) description += ". " + line;
    description += ". " + weather.summary() + ". " + weather.attribution();
    setDescription (description);
    if (isVisible() && ! preludePanel.isEmpty()) repaint (preludePanel);
}

void StudioEnvironmentWelcome::paintIdentity (Graphics& g)
{
    if (identityPanel.isEmpty()) return;
    drawPanel (g, identityPanel);
    auto area = identityPanel.reduced (jmin (appearance.px (14), 15));
    const auto height = (float) area.getHeight();
    const auto width = (float) area.getWidth();
    const auto gold = Colour (0xffdfc28b), cream = Colour (0xfff5eee0);
    const auto centered = Justification::centred;
    auto top = area.removeFromTop (roundToInt (height * 0.17f));
    auto main = area.removeFromTop (roundToInt (height * 0.32f));
    fitted (g, "THE COMPOSER'S", top, jmin (appearance.fontSize (21.0f), width / 13.0f, (float) top.getHeight() * 0.88f),
            gold, 1, true, Font::plain, centered);
    fitted (g, "DESK", main, jmin (appearance.fontSize (57.0f), width / 4.6f, (float) main.getHeight() * 0.98f),
            cream, 1, true, Font::plain, centered);
    g.setColour (Colour (0xffaa8a56));
    g.fillRect (area.getX() + area.getWidth() / 8, area.getY(), area.getWidth() * 3 / 4, 1);
    area.removeFromTop (2);
    auto motto = area.removeFromTop (roundToInt (height * 0.17f));
    fitted (g, "Where imagination becomes music.", motto, jmin (appearance.fontSize (15.0f),
            (float) motto.getHeight() * 0.85f, width / 17.0f), gold, 1, true, Font::italic, centered);
    fitted (g, "A private space for composition, orchestration, recording and musical discovery. Bring your music to life, from first idea to finished performance.",
            area, jmin (appearance.fontSize (14.0f), (float) area.getHeight() / 3.3f),
            cream, 4, false, Font::plain, centered);
}

void StudioEnvironmentWelcome::paintPrelude (Graphics& g)
{
    if (! preludeEnabled || preludePanel.isEmpty()) return;
    drawPanel (g, preludePanel);
    auto area = preludePanel.reduced (jmin (appearance.px (12), 14));
    const auto height = (float) area.getHeight();
    const auto width = (float) area.getWidth();
    const auto gold = Colour (0xffdfc28b), cream = Colour (0xfff5eee0), muted = Colour (0xffd2c9bb);
    const auto centered = Justification::centred;
    auto take = [&] (float proportion) { return area.removeFromTop (roundToInt (height * proportion)); };
    auto section = [&] (const String& text, float proportion, float font)
    {
        auto row = take (proportion);
        fitted (g, text, row, jmin (appearance.fontSize (font), (float) row.getHeight() * 0.88f), gold, 1, false, Font::bold, centered);
    };
    auto separator = [&]
    {
        auto row = take (0.021f);
        g.setColour (Colour (0x9eaa8a56));
        g.fillRect (row.getX(), row.getCentreY(), row.getWidth(), 1);
    };
    auto name = take (0.083f);
    fitted (g, "THE DAILY PRELUDE", name, jmin (appearance.fontSize (18.0f), width / 12.0f, (float) name.getHeight() * 0.93f),
            gold, 1, true, Font::plain, centered);
    auto date = take (0.071f);
    fitted (g, preludeDate, date, jmin (appearance.fontSize (14.0f), (float) date.getHeight() * 0.9f),
            cream, 1, false, Font::plain, centered);
    auto time = take (0.129f);
    fitted (g, preludeTime, time, jmin (appearance.fontSize (43.0f), (float) time.getHeight() * 0.95f),
            cream, 1, true, Font::plain, centered);
    auto weatherRow = take (0.105f);
    auto conditions = weatherRow.removeFromTop (weatherRow.getHeight() * 56 / 100);
    fitted (g, weatherSummary.isEmpty() ? weather.summary() : weatherSummary, conditions,
            jmin (appearance.fontSize (13.0f), (float) conditions.getHeight() * 0.89f), cream, 1, false, Font::plain, centered);
    fitted (g, weatherAttribution, weatherRow,
            jmin (appearance.fontSize (10.0f), (float) weatherRow.getHeight() * 0.85f), muted, 1, false, Font::plain, centered);
    separator();
    section ("ON THIS DAY IN MUSIC", 0.072f, 13.0f);
    auto event = take (0.080f);
    fitted (g, historyTitle, event, jmin (appearance.fontSize (14.0f), (float) event.getHeight() * 0.9f),
            cream, 1, false, Font::bold, Justification::centredLeft);
    auto detail = take (0.152f);
    fitted (g, historyDetail, detail, jmin (appearance.fontSize (13.0f), (float) detail.getHeight() / 3.25f),
            cream, 4);
    separator();
    section ("COMPOSER'S CALENDAR", 0.07f, 13.0f);
    const int count = (int) std::count_if (calendarLines.begin(), calendarLines.end(),
                                         [] (const auto& line) { return line.isNotEmpty(); });
    if (count == 0)
        fitted (g, "No upcoming entries in the current catalog.", area,
                jmin (appearance.fontSize (12.0f), (float) area.getHeight() / 2.3f), muted, 2);
    else
        for (const auto& line : calendarLines)
            if (line.isNotEmpty())
            {
                auto row = area.removeFromTop (jmin (area.getHeight(), roundToInt (height * 0.066f)));
                fitted (g, line, row, jmin (appearance.fontSize (12.0f), (float) row.getHeight() * 0.94f),
                        cream, 1);
            }
}

void StudioEnvironmentWelcome::paint (Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll (Colour (0xff11151c));
    const auto fade = previousArtwork.isValid()
        ? jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() - fadeStarted) / fadeDuration) : 1.0;
    const auto alpha = (float) (fade * fade * (3.0 - 2.0 * fade));
    auto drawScene = [&] (const Image& current, const Image& previous)
    {
        if (previous.isValid()) drawCover (g, previous, bounds.toFloat());
        Graphics::ScopedSaveState state (g);
        g.setOpacity (previous.isValid() ? alpha : 1.0f);
        drawCover (g, current, bounds.toFloat());
    };
    drawScene (artwork, previousArtwork);
    if (animationTimer.isTimerRunning())
    {
        constexpr int caps[] { 16, 48, 96 };
        constexpr float density[] { 0.35f, 0.75f, 1.0f, 0.0f };
        live::draw (g, liveScene, cropToFill (artwork, bounds.toFloat()).getSmallestIntegerContainer(),
                    bounds, animationElapsed, roundToInt (caps[animationQuality] * density[snowfallIntensity]));
    }
    for (auto panel : { identityPanel, recentPanel, preludePanel, listeningMini.getBounds(), journal.getBounds() })
    {
        if (panel.isEmpty() || ! softenedArtwork.isValid()) continue;
        Graphics::ScopedSaveState state (g);
        Path clip;
        clip.addRoundedRectangle (panel.toFloat(), 8.0f);
        g.reduceClipRegion (clip);
        g.setImageResamplingQuality (Graphics::highResamplingQuality);
        drawScene (softenedArtwork, previousSoftenedArtwork);
    }
    // Keep the middle of the cinematic image unobstructed. Scrims are
    // localized to the title, recent-project panel and lower template shelf.
    const float shelfTop = (float) jmax (0, templateHeading.getY() - appearance.px (26));
    g.setGradientFill (ColourGradient (Colour (0xee11151d), 0.0f, (float) getHeight(),
                                       Colour (0x0011151d), 0.0f, shelfTop, false));
    g.fillRect (Rectangle<float> (0.0f, shelfTop, (float) getWidth(), (float) getHeight() - shelfTop));
    paintIdentity (g);
    paintPrelude (g);
    drawPanel (g, recentPanel);
    g.setColour (Colour (0xfff3eee5));
    g.setFont (uiFont (15.0f, Font::bold));
    g.drawFittedText ("New project", templateHeading, Justification::centredLeft, 1);
    g.drawFittedText ("Recent projects", recentHeading, Justification::centredLeft, 1);
    g.setFont (uiFont (11.0f));
    if (! recentButtons.front().isVisible())
        g.drawFittedText ("Your recent compositions will appear here.", recentEmpty, Justification::centredLeft, 2);
    g.drawFittedText (sceneName (scene), sceneCaption, Justification::centredRight, 1);
}
void StudioEnvironmentWelcome::resized()
{
    const auto& m = appearance;
    const int margin = jmin (m.px (20), jmax (8, getHeight() / 20));
    const int gap = jmax (5, jmin (m.px (8), getHeight() / 45));
    auto area = getLocalBounds().reduced (margin);
    auto footer = area.removeFromBottom (jmin (m.control (42, 14), getHeight() / 9));
    settings.setBounds (footer.removeFromRight (jmin (m.span (112), footer.getWidth() / 5)));
    footer.removeFromRight (gap);
    if (listeningEnabled)
    {
        listeningButton.setBounds (footer.removeFromRight (jmin (m.span (160), footer.getWidth() / 4)));
        footer.removeFromRight (gap);
    }
    else listeningButton.setBounds (Rectangle<int>());
    auto buttonWidth = jmin (m.span (190), jmax (1, (footer.getWidth() - 2 * gap) / 3));
    openProject.setBounds (footer.removeFromLeft (buttonWidth));
    footer.removeFromLeft (gap);
    continueButton.setBounds (footer.removeFromLeft (buttonWidth));
    footer.removeFromLeft (gap);
    customTemplates.setBounds (footer.removeFromLeft (jmin (buttonWidth, footer.getWidth())));
    sceneCaption = footer.reduced (gap, 0);
    listeningRoom.setBounds (getLocalBounds().withSizeKeepingCentre (jmin (getWidth() - 2 * margin, 920),
        jmin (getHeight() - 2 * margin, 570)));
    if (journal.editorComponent().getParentComponent() == this)
        journal.editorComponent().setBounds (listeningRoom.getBounds());
    area.removeFromBottom (gap);
    // One compact six-card shelf across the full width, leaving the
    // central artwork clear. Bound its height even with enlarged text.
    const int headingHeight = jmin (m.line (15, 6), jmax (1, area.getHeight() / 10));
    const int cardHeight = jmax (1, jmin (m.control (112, 35), getHeight() / 4,
                                        jmax (1, area.getHeight() / 2 - headingHeight - gap)));
    auto shelf = area.removeFromBottom (cardHeight);
    templateHeading = area.removeFromBottom (headingHeight);
    area.removeFromBottom (gap);
    const int tileGap = jmin (gap, jmax (0, (shelf.getWidth() - (int) tiles.size()) / ((int) tiles.size() - 1)));
    const int widthForCards = shelf.getWidth() - tileGap * ((int) tiles.size() - 1);
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        const int left = (int) i * widthForCards / (int) tiles.size();
        const int right = ((int) i + 1) * widthForCards / (int) tiles.size();
        tiles[i]->setBounds (shelf.getX() + left + (int) i * tileGap, shelf.getY(),
                             jmax (1, right - left), cardHeight);
    }
    // Two independent side columns over a full-window image. About four
    // inches in nominal desktop points, with room for the center artwork.
    const int sideWidth = jmax (1, jmin (m.span (376), area.getWidth() * 35 / 100));
    auto left = area.removeFromLeft (sideWidth);
    auto right = area.removeFromRight (sideWidth);
    const int identityHeight = jmax (1, jmin (m.px (230), left.getHeight() * 57 / 100));
    identityPanel = left.removeFromTop (identityHeight);
    left.removeFromTop (gap);
    auto recent = left;
    const bool roomForJournal = journalEnabled && right.getHeight() >= 450;
    const int preludeLimit = roomForJournal ? jmin (m.px (424), right.getHeight() - 122 - gap) : right.getHeight();
    preludePanel = preludeEnabled
        ? right.removeFromTop (jmin (m.px (424), preludeLimit)) : Rectangle<int>();
    if (preludeEnabled) right.removeFromTop (gap);
    const bool showJournal = journalEnabled && right.getHeight() >= 122;
    journal.setBounds (showJournal ? right.removeFromTop (jmin (m.px (260), right.getHeight())) : Rectangle<int>());
    journal.setVisible (showJournal);
    const int count = (int) std::count_if (recentButtons.begin(), recentButtons.end(),
                                         [] (const auto& button) { return button.isVisible(); });
    const int pad = jmin (jmax (4, gap), jmax (1, recent.getHeight() / 12));
    const int rows = jmax (1, count);
    const int recentTitleHeight = jmax (1, jmin (headingHeight, recent.getHeight() / 4));
    const int rowGap = jmin (gap, jmax (1, recent.getHeight() / 16));
    // At ordinary laptop sizes reserve space for the mini-player, reducing
    // recent-project rows only when they can still be at least 20 points tall.
    const int minimumMini = 190;
    const int recentBudget = recent.getHeight() - minimumMini - gap;
    const int minimumRecent = recentTitleHeight + 2 * pad + rows * (20 + rowGap);
    const int availableRecent = listeningEnabled && recentBudget >= minimumRecent ? recentBudget : recent.getHeight();
    const int rowHeight = jmax (1, jmin (m.control (34, 10),
                                      (availableRecent - recentTitleHeight - 2 * pad - rows * rowGap) / rows));
    const int panelHeight = jmin (availableRecent, recentTitleHeight + 2 * pad
                                  + rows * (rowHeight + rowGap));
    recentPanel = recent.removeFromTop (panelHeight);
    recent.removeFromTop (gap);
    const bool showMini = listeningEnabled && recent.getHeight() >= minimumMini;
    listeningMini.setBounds (showMini ? recent.removeFromTop (jmin (m.px (350), recent.getHeight())) : Rectangle<int>());
    listeningMini.setVisible (showMini);
    recent = recentPanel.reduced (pad);
    recentHeading = recent.removeFromTop (recentTitleHeight);
    recentEmpty = recent;
    for (auto& button : recentButtons)
    {
        if (button.isVisible())
        {
            recent.removeFromTop (rowGap);
            button.setBounds (recent.removeFromTop (rowHeight));
        }
        else button.setBounds (Rectangle<int>());
    }
}
}
