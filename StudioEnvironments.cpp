// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioEnvironments.h"
#include "StudioProjectTemplates.h"
#include "StudioUI.h"
#include "StudioInstrumentIcons.h"
#include <StudioEnvironmentData.h>

#include <algorithm>
#include <array>

namespace studio
{
using namespace juce;

namespace
{
struct SceneInfo { const char* title; const char* subtitle; const char* resource; };
constexpr std::array<SceneInfo, environments::sceneCount> scenes {{
    { "Blue-Hour Study", "A quiet evening with the score.", "BlueHourStudy_jpg" },
    { "Midnight Film Scoring", "Where stories find their music.", "MidnightScoring_jpg" },
    { "Orchestral Stage", "A room waiting for its first downbeat.", "OrchestralStage_jpg" },
    { "The Composer's Desk", "A place for the next idea.", "ComposerDesk_jpg" },
    { "Modern Scoring Studio", "Your orchestra, at your fingertips.", "ModernStudio_jpg" }
}};

constexpr auto showKey = "studio.environments.showAtStartup";
constexpr auto lastKey = "studio.environments.lastScene";
constexpr auto rotationKey = "studio.environments.rotation";
constexpr auto cycleKey = "studio.environments.cycle";
constexpr auto favouritesKey = "studio.environments.favourites";
constexpr auto recentKey = "studio.projects.recent";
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

StudioEnvironmentWelcome::StudioEnvironmentWelcome (PropertiesFile& prefs) : preferences (prefs)
{
    setWantsKeyboardFocus (true);
    setTitle ("Studio welcome screen");
    setDescription ("Choose a musical starting point, recent project, or background settings.");
    setOpaque (true);
    favourites = environments::eligibleMask (preferences.getIntValue (favouritesKey, environments::allScenesMask));
    launchEnabled = preferences.getBoolValue (showKey, true);
    cycleEnabled = preferences.getBoolValue (cycleKey, true);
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
    for (auto* button : { &openProject, &continueButton, &settings, &customTemplates }) addAndMakeVisible (*button);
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
    settings.setTooltip ("Choose background, favourites, rotation and startup behaviour");
    openProject.onClick = [this] { dismiss(); if (onOpenProject) onOpenProject(); };
    continueButton.onClick = [this] { dismiss(); if (onContinue) onContinue(); };
    settings.onClick = [this] { showBackgroundSettings(); };
    customTemplates.onClick = [this] { showCustomTemplates(); };
    customTemplates.setTooltip ("Create from your saved project templates");
    selectScene (jlimit (0, environments::sceneCount - 1, preferences.getIntValue (lastKey, 0)), false);
    setVisible (false);
}
StudioEnvironmentWelcome::~StudioEnvironmentWelcome() { stopTimer(); }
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
    if (chooseNextArtwork)
        selectScene (environments::nextScene (preferences.getIntValue (lastKey, -1), favourites,
                      currentRotation (rotationId), (std::uint32_t) Random::getSystemRandom().nextInt()), false);
    refreshRecents();
    setVisible (true);
    if (onWelcomeVisibility) onWelcomeVisibility (true);
    resized();
    toFront (false);
    grabKeyboardFocus();
    updateRotationTimer();
    repaint();
}
void StudioEnvironmentWelcome::dismiss()
{
    const bool wasVisible = isVisible();
    stopTimer();
    previousArtwork = Image();
    setVisible (false);
    persistPreferences();
    if (wasVisible && onWelcomeVisibility) onWelcomeVisibility (false);
}
void StudioEnvironmentWelcome::selectForReview (int index) { selectScene (index, false); }

bool StudioEnvironmentWelcome::essentialControlsFit() const
{
    const auto inside = [this] (const Component& c)
    { return ! c.getBounds().isEmpty() && getLocalBounds().contains (c.getBounds()); };
    for (const Component* c : std::array<const Component*, 4> { &openProject, &continueButton, &settings, &customTemplates })
        if (! inside (*c)) return false;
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
    return true;
}

// Exercise the same callbacks as the real cards without creating projects.
bool StudioEnvironmentWelcome::reviewTemplateCards()
{
    auto original = std::move (onNewProject);
    const auto initialScene = scene;
    bool valid = true;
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

void StudioEnvironmentWelcome::selectScene (int next, bool persist)
{
    if (! isPositiveAndBelow (next, environments::sceneCount)) return;
    if (next != scene || ! artwork.isValid())
    {
        auto decoded = loadArtwork (next);
        if (decoded.isValid())
        {
            previousArtwork = isVisible() ? artwork : Image();
            fadeStarted = Time::getMillisecondCounterHiRes();
            artwork = std::move (decoded);
            scene = next;
        }
    }
    updateRotationTimer();
    repaint();
    if (persist) persistPreferences();
}
void StudioEnvironmentWelcome::stepScene (int direction)
{
    selectScene ((scene + direction + environments::sceneCount) % environments::sceneCount, true);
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
    for (int i = 0; i < environments::sceneCount; ++i)
    {
        backgrounds.addItem (scenes[(size_t) i].title, true, i == scene,
                             [safe, i] { if (safe != nullptr) safe->selectScene (i, true); });
        favoriteMenu.addItem (scenes[(size_t) i].title, true, (favourites & (1 << i)) != 0,
            [safe, i]
            {
                if (safe == nullptr) return;
                auto candidate = safe->favourites ^ (1 << i);
                if (candidate != 0) safe->favourites = candidate;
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
    menu.addItem ("Cycle while open", true, cycleEnabled, [safe]
    { if (safe != nullptr) { safe->cycleEnabled = ! safe->cycleEnabled; safe->updateRotationTimer(); safe->persistPreferences(); } });
    menu.addItem ("Show at startup", true, launchEnabled, [safe]
    { if (safe != nullptr) { safe->launchEnabled = ! safe->launchEnabled; safe->persistPreferences(); } });
    menu.addSeparator();
    menu.addItem ("Previous background", [safe] { if (safe != nullptr) safe->stepScene (-1); });
    menu.addItem ("Next background", [safe] { if (safe != nullptr) safe->stepScene (1); });
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&settings));
}
void StudioEnvironmentWelcome::persistPreferences()
{
    preferences.setValue (showKey, launchEnabled);
    preferences.setValue (cycleKey, cycleEnabled);
    preferences.setValue (rotationKey, rotationId);
    preferences.setValue (lastKey, scene);
    preferences.setValue (favouritesKey, favourites);
    preferences.saveIfNeeded();
}
void StudioEnvironmentWelcome::updateRotationTimer()
{
    stopTimer();
    if (! isVisible()) return;
    const bool rotate = cycleEnabled && currentRotation (rotationId) != environments::Rotation::fixed;
    nextRotationAt = rotate ? Time::getMillisecondCounterHiRes() + 12000.0 : 0.0;
    if (previousArtwork.isValid()) startTimerHz (30);
    else if (rotate) startTimer (1000);
}
void StudioEnvironmentWelcome::advanceScene()
{
    selectScene (environments::nextScene (scene, favourites, currentRotation (rotationId),
                               (std::uint32_t) Random::getSystemRandom().nextInt()), false);
}
void StudioEnvironmentWelcome::timerCallback()
{
    if (! isVisible()) { stopTimer(); return; }
    const auto now = Time::getMillisecondCounterHiRes();
    if (previousArtwork.isValid())
    {
        if (now - fadeStarted >= fadeDuration)
        {
            previousArtwork = Image();
            if (nextRotationAt > 0) startTimer (1000); else stopTimer();
        }
        repaint();
    }
    if (nextRotationAt > 0 && now >= nextRotationAt) advanceScene();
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
    if (key == KeyPress::escapeKey) { continueButton.triggerClick(); return true; }
    if (key == KeyPress::leftKey) { stepScene (-1); return true; }
    if (key == KeyPress::rightKey) { stepScene (1); return true; }
    return false;
}
void StudioEnvironmentWelcome::paint (Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll (Colour (0xff11151c));
    if (previousArtwork.isValid())
    {
        drawCover (g, previousArtwork, bounds.toFloat());
        Graphics::ScopedSaveState state (g);
        const auto t = jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() - fadeStarted) / fadeDuration);
        g.setOpacity ((float) (t * t * (3.0 - 2.0 * t)));
        drawCover (g, artwork, bounds.toFloat());
    }
    else drawCover (g, artwork, bounds.toFloat());
    // Keep the middle of the cinematic image unobstructed. Scrims are
    // localized to the title, recent-project panel and lower template shelf.
    const float shelfTop = (float) jmax (0, templateHeading.getY() - appearance.px (26));
    g.setGradientFill (ColourGradient (Colour (0xee11151d), 0.0f, (float) getHeight(),
                                       Colour (0x0011151d), 0.0f, shelfTop, false));
    g.fillRect (Rectangle<float> (0.0f, shelfTop, (float) getWidth(), (float) getHeight() - shelfTop));
    const float headerHeight = (float) jmax (1, settings.getBottom() + appearance.px (16));
    g.setGradientFill (ColourGradient (Colour (0x9011151d), 0.0f, 0.0f,
                                       Colour (0x0011151d), 0.0f, headerHeight, false));
    g.fillRect (Rectangle<float> (0.0f, 0.0f, (float) getWidth(), headerHeight));
    g.setColour (Colour (0xc411151d));
    g.fillRoundedRectangle (recentPanel.toFloat(), 7.0f);
    g.setColour (Colour (0xfff3eee5));
    g.setFont (uiFont (28.0f, Font::bold));
    auto header = bounds.reduced (appearance.px (12)).removeFromTop (jmin (appearance.line (30, 6), getHeight() / 7));
    header.setRight (settings.getX() - 8);
    g.drawFittedText ("STUDIO", header, Justification::centredLeft, 1);
    g.setFont (uiFont (15.0f, Font::bold));
    g.drawFittedText ("New project", templateHeading, Justification::centredLeft, 1);
    g.drawFittedText ("Recent projects", recentHeading, Justification::centredLeft, 1);
    g.setFont (uiFont (11.0f));
    if (! recentButtons.front().isVisible())
        g.drawFittedText ("Your recent compositions will appear here.", recentEmpty, Justification::centredLeft, 2);
    g.drawFittedText (scenes[(size_t) scene].title, sceneCaption, Justification::centredRight, 1);
}
void StudioEnvironmentWelcome::resized()
{
    const auto& m = appearance;
    const int margin = jmin (m.px (20), jmax (8, getHeight() / 20));
    const int gap = jmax (5, jmin (m.px (8), getHeight() / 45));
    auto area = getLocalBounds().reduced (margin);
    auto head = area.removeFromTop (jmin (m.line (30, 6), getHeight() / 7));
    settings.setBounds (head.removeFromRight (jmin (m.span (210), head.getWidth() / 2)));
    auto footer = area.removeFromBottom (jmin (m.control (42, 14), getHeight() / 9));
    auto buttonWidth = jmin (m.span (190), jmax (1, (footer.getWidth() - 2 * gap) / 3));
    openProject.setBounds (footer.removeFromLeft (buttonWidth));
    footer.removeFromLeft (gap);
    continueButton.setBounds (footer.removeFromLeft (buttonWidth));
    footer.removeFromLeft (gap);
    customTemplates.setBounds (footer.removeFromLeft (jmin (buttonWidth, footer.getWidth())));
    sceneCaption = footer.reduced (gap, 0);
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
    // Small upper-right recent list below Background Settings, rather than
    // a full-height sidebar. Reserve room only for visible documents.
    area.removeFromTop (gap);
    auto recent = area.removeFromRight (jmin (m.span (255), area.getWidth() / 3));
    const int count = (int) std::count_if (recentButtons.begin(), recentButtons.end(),
                                         [] (const auto& button) { return button.isVisible(); });
    const int pad = jmax (4, gap);
    const int rows = jmax (1, count);
    const int rowHeight = jmax (1, jmin (m.control (34, 10),
                                      (recent.getHeight() - headingHeight - 2 * pad - rows * gap) / rows));
    const int panelHeight = jmin (recent.getHeight(), headingHeight + 2 * pad
                                  + rows * (rowHeight + gap));
    recentPanel = recent.removeFromTop (panelHeight);
    recent = recentPanel.reduced (pad);
    recentHeading = recent.removeFromTop (headingHeight);
    recentEmpty = recent;
    for (auto& button : recentButtons)
    {
        if (button.isVisible())
        {
            recent.removeFromTop (gap);
            button.setBounds (recent.removeFromTop (rowHeight));
        }
        else button.setBounds (Rectangle<int>());
    }
}
}
