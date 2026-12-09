// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "UnifiedAcousticSpace.h"
#include "StudioUI.h"

namespace studio::spatial
{
namespace spaces = acoustics::library;

class SpaceArtwork final : public juce::Component
{
public:
    void show(const spaces::LocatedPreset* item)
    {
        artwork = {};
        if (item != nullptr && item->preset.artworkHash.isNotEmpty())
        {
            const auto file = spaces::artworkFile(item->root, item->preset);
            juce::String digest;
            if (spaces::digest(file, spaces::maxArtwork, digest).wasOk()
                && digest == item->preset.artworkHash && spaces::validateArtworkHeader(file).wasOk())
                artwork = juce::ImageFileFormat::loadFrom(file);
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(colours::well);
        g.fillRoundedRectangle(bounds, 6);
        if (artwork.isValid())
        {
            g.drawImage(artwork, bounds.reduced(3), juce::RectanglePlacement::centred);
            return;
        }

        // A simple perspective drawing stands in for spaces without photography.
        auto room = bounds.reduced(bounds.getWidth() * .10f, bounds.getHeight() * .14f);
        auto back = room.withSizeKeepingCentre(room.getWidth() * .46f, room.getHeight() * .54f);
        g.setColour(colours::secondary.withAlpha(.6f));
        g.drawRect(back, 1);
        for (auto [front, rear] : { std::pair { room.getTopLeft(), back.getTopLeft() },
             std::pair { room.getTopRight(), back.getTopRight() },
             std::pair { room.getBottomLeft(), back.getBottomLeft() },
             std::pair { room.getBottomRight(), back.getBottomRight() } })
            g.drawLine({front, rear}, 1);
        g.setColour(colours::divider);
        for (float t : {.22f, .49f, .76f})
        {
            const auto lerp = [t](auto a, auto b) { return a + (b-a)*t; };
            g.drawLine({lerp(room.getBottomLeft(), back.getBottomLeft()),
                        lerp(room.getBottomRight(), back.getBottomRight())}, 1);
        }
    }
private:
    juce::Image artwork;
};

class AcousticSpaceBrowser final : public juce::Component
{
public:
    AcousticSpaceBrowser()
    {
        using namespace juce;
        for (Component* c : std::initializer_list<Component*> { &art, &search, &category, &collection, &list, &details })
            addAndMakeVisible(*c);
        search.setTitle("Search acoustic spaces");
        search.setTextToShowWhenEmpty("Search acoustic spaces", colours::secondary);
        category.setTitle("Acoustic space category");
        category.addItem("All categories", 1);
        category.addItemList(spaces::categories(), 2);
        category.setSelectedId(1, dontSendNotification);
        collection.setTitle("Acoustic library collection");
        collection.addItemList({"All libraries", "Factory", "Recovered", "User", "Favorites"}, 1);
        collection.setSelectedId(1, dontSendNotification);
        list.setTitle("Acoustic space");
        search.onTextChange = [this] { filter(); };
        category.onChange = collection.onChange = [this] { filter(); };
        list.onChange = [this]
        {
            auto* item = selected();
            if (item != nullptr) candidate = item->ref;
            refreshCard();
            if (item != nullptr && onChoose) onChoose(*item);
        };
    }

    void setModeled(std::vector<spaces::LocatedPreset> rows)
    {
        modeled = std::move(rows);
        refresh();
    }

    void refresh()
    {
        spaces::Registry registry;
        const auto result = spaces::readRegistry(convolution::registryLocation(), registry);
        error = result.getErrorMessage();
        juce::StringArray offline;
        catalog = result.wasOk() ? spaces::browse(registry, {}, {}, {}, false, &offline) : std::vector<spaces::LocatedPreset>();
        catalog.insert(catalog.end(), modeled.begin(), modeled.end());
        std::sort(catalog.begin(), catalog.end(), [](const auto& a, const auto& b)
        {
            const auto cmp = a.preset.name.compareNatural(b.preset.name);
            return cmp != 0 ? cmp < 0 : std::tie(a.ref.libraryId, a.ref.presetId) < std::tie(b.ref.libraryId, b.ref.presetId);
        });
        const auto currentCategory = category.getText();
        auto categories = spaces::categories();
        for (const auto& item : catalog) categories.addIfNotAlreadyThere(item.preset.category);
        category.clear(juce::dontSendNotification);
        category.addItem("All categories", 1);
        category.addItemList(categories, 2);
        category.setSelectedId(juce::jmax(1,categories.indexOf(currentCategory)+2), juce::dontSendNotification);
        if (error.isEmpty() && !offline.isEmpty()) error = juce::String(offline.size()) + " acoustic libraries are offline.";
        artworkLoaded = false;
        filter();
    }

    void setActive(const spaces::Reference& ref)
    {
        if (same(active, ref) && same(candidate, ref)) return;
        active = candidate = ref;
        filter();
    }

    const spaces::LocatedPreset* selected() const
    {
        const auto index = list.getSelectedId() - 1;
        return juce::isPositiveAndBelow(index, int(matches.size())) ? matches[size_t(index)] : nullptr;
    }

    static int height() { return 2 * appearance.control(28) + appearance.control(70) + 3 * appearance.px(5); }

    void resized() override
    {
        auto b = getLocalBounds();
        const auto rowHeight = appearance.control(28);
        const auto gap = appearance.px(5);
        search.setBounds(b.removeFromTop(rowHeight));
        b.removeFromTop(gap);
        auto row = b.removeFromTop(rowHeight);
        category.setBounds(row.removeFromLeft(row.getWidth()/2).withTrimmedRight(gap));
        collection.setBounds(row);
        b.removeFromTop(gap);
        art.setBounds(b.removeFromLeft(juce::jmin(b.getWidth()/3, appearance.px(105))).withTrimmedRight(gap));
        list.setBounds(b.removeFromTop(rowHeight));
        details.setBounds(b.withTrimmedTop(gap));
    }

    std::function<void(const spaces::LocatedPreset&)> onChoose;

private:
    SpaceArtwork art;
    juce::TextEditor search;
    juce::ComboBox category, collection, list;
    juce::Label details;
    std::vector<spaces::LocatedPreset> catalog, modeled;
    std::vector<const spaces::LocatedPreset*> matches;
    spaces::Reference active, candidate;
    juce::String error;
    bool artworkLoaded = false;
    juce::String lastArtworkHash;

    static bool same(const spaces::Reference& a, const spaces::Reference& b)
    {
        return a.libraryId == b.libraryId && a.presetId == b.presetId;
    }

    void filter()
    {
        using namespace juce;
        const auto query = search.getText().trim();
        const auto group = category.getSelectedId() > 1 ? category.getText() : String();
        const auto set = collection.getSelectedId() > 1 && collection.getSelectedId() < 5 ? collection.getText().toLowerCase() : String();
        matches.clear();
        for (const auto& item : catalog)
            if (spaces::matches(item.preset, query, group, set, collection.getSelectedId() == 5))
                matches.push_back(&item);
        list.clear(dontSendNotification);
        for (size_t i = 0; i < matches.size(); ++i)
        {
            const auto& item = *matches[i];
            const bool isActive = same(item.ref, active);
            list.addItem(convolution::displayName(item.preset) + (isActive ? " (active)" : ""), int(i+1));
            if (item.ref.libraryId != acoustic::modeledLibrary && double(item.preset.frames) / item.preset.rate > 4.) list.setItemEnabled(int(i+1), false);
            if (same(item.ref, candidate)) list.setSelectedId(int(i+1), dontSendNotification);
        }
        list.setTextWhenNothingSelected(catalog.empty() ? "No registered spaces" : matches.empty() ? "No matching spaces" : "Choose an acoustic space");
        refreshCard();
    }

    void refreshCard()
    {
        using namespace juce;
        const auto* item = selected();
        if (item == nullptr && active.presetId.isNotEmpty())
        {
            const auto cursor = std::find_if(catalog.begin(), catalog.end(), [this](const auto& space) { return same(space.ref, active); });
            if (cursor != catalog.end()) item = &*cursor;
        }
        const auto hash = item != nullptr ? item->preset.artworkHash : String();
        if (!artworkLoaded || hash != lastArtworkHash)
        {
            artworkLoaded = true;
            lastArtworkHash = hash;
            art.show(item);
        }
        auto text = error.isNotEmpty() ? error : catalog.empty() ? String("Open Library options to install or register spaces.") : String("Search by name or acoustic character.");
        if (item != nullptr)
        {
            const auto& p = item->preset;
            text = item->ref.libraryId == acoustic::modeledLibrary ? String("Algorithmic  |  ") + spaces::collectionName(p.collection)
                : String(p.preferHybrid ? "Hybrid  |  " : "Convolution  |  ") + String(double(p.frames)/p.rate, 2)
                    + " s  |  " + spaces::layoutName(p.room.layout);
            if (p.description.isNotEmpty()) text << "\n" << p.description;
            if (selected() == nullptr) text = "Active: " + p.name + "\n" + text;
        }
        details.setFont(uiFont(12.f));
        details.setText(text, dontSendNotification);
        details.setTooltip(text);
    }
};
template <typename Editor>
class AcousticEditorViewport final : public juce::Viewport
{
public:
    template <typename Resolve>
    explicit AcousticEditorViewport(Resolve resolve) : editor(std::move(resolve))
    {
        setViewedComponent(&editor, false);
        setScrollOnDragMode(ScrollOnDragMode::never);
    }

    ~AcousticEditorViewport() override { setViewedComponent(nullptr); }

    void resized() override
    {
        setScrollBarThickness(appearance.scrollbar());
        const auto minimum = editor.minimumSize();
        const int scrollbar = appearance.scrollbar();
        const bool tall = minimum.y > getHeight();
        const bool wide = minimum.x > getWidth() - (tall ? scrollbar : 0);
        editor.setSize(juce::jmax(minimum.x, getWidth() - (tall ? scrollbar : 0)),
                       juce::jmax(minimum.y, getHeight() - (wide ? scrollbar : 0)));
        Viewport::resized();
    }

    void paint(juce::Graphics& g) override { g.fillAll(colours::canvas); }
    Editor editor;
};
}
