// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include <vector>
#include "StudioUI.h"

namespace studio
{
class JournalStore final
{
public:
    struct Entry { juce::String id, title, body; juce::int64 created = 0, updated = 0; };
    explicit JournalStore (juce::File directory) : root (std::move (directory)) {}
    std::vector<Entry> entries() const;
    bool save (Entry&) const;
    bool saveDraft (const Entry&, const juce::String& name) const;
    Entry draft (const juce::String& name) const;
    bool clearDraft (const juce::String& name) const;
    juce::File directory() const { return root; }
    static bool review();
private:
    juce::File root;
    static bool validId (const juce::String&);
    static Entry read (const juce::File&);
    bool write (const juce::File&, const Entry&) const;
};

class ComposerJournal final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit ComposerJournal (juce::PropertiesFile&);
    ~ComposerJournal() override;
    juce::Component& editorComponent() { return editor; }
    void open (bool newEntry);
    std::function<void()> onOpen;
    void leaveWelcome();
    void refresh();
    bool editorVisible() const { return editor.isVisible(); }
    bool closeEditor();
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
private:
    class EditorPanel final : public juce::Component
    {
    public:
        std::function<void()> layout;
        void resized() override { if (layout) layout(); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff17191e));
            g.setColour (juce::Colour (0xff9c8153));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8, 1);
        }
    };
    void timerCallback() override;
    int getNumRows() override { return (int) filtered.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void selectedRowsChanged (int) override;
    void rebuildList();
    void loadEntry (JournalStore::Entry);
    void beginNew();
    void saveCurrent();
    void discardDraft();
    void saveQuick();
    bool persistDrafts();
    void layoutEditor();
    void changed();
    static juce::String inferredTitle (const juce::String&);

    JournalStore store;
    std::vector<JournalStore::Entry> saved;
    std::vector<int> filtered;
    JournalStore::Entry current;
    bool dirty = false, quickDirty = false, loading = false;
    juce::Rectangle<int> heading, excerpt, recentArea;
    EditorPanel editor;
    juce::TextEditor quick, search, entryTitle, body;
    juce::TextButton quickSave { "Save note" }, newNote { "New entry" }, browse { "Open journal..." },
        add { "New entry" }, save { "Save entry" }, close { "Close" }, folder { "Journal files..." }, discard { "Discard draft" };
    juce::Label status, editorHeading;
    juce::ListBox list { "Journal entries", nullptr };
};
}
