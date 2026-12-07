// SPDX-License-Identifier: GPL-3.0-or-later
#include "ComposerJournal.h"
#include <algorithm>
#include <set>

namespace studio
{
using namespace juce;
namespace
{
constexpr int maxBody = 100000, maxTitle = 200, maxFile = 1024 * 1024;
}
bool JournalStore::validId (const String& id)
{
    return id.length() == 32 && id.containsOnly ("0123456789abcdef");
}
JournalStore::Entry JournalStore::read (const File& file)
{
    if (! file.existsAsFile() || file.getSize() > maxFile) return {};
    const auto value = JSON::parse (file.loadFileAsString());
    if (! value.isObject() || value.getProperty ("format", {}).toString() != "studio.composer-journal"
        || (int) value.getProperty ("version", 0) != 1) return {};
    Entry e;
    e.id = value.getProperty ("id", {}).toString();
    e.title = value.getProperty ("title", {}).toString();
    e.body = value.getProperty ("body", {}).toString();
    e.created = (int64) value.getProperty ("created", (int64) 0);
    e.updated = (int64) value.getProperty ("updated", (int64) 0);
    if ((! e.id.isEmpty() && ! validId (e.id)) || e.title.length() > maxTitle || e.body.length() > maxBody) return {};
    return e;
}
bool JournalStore::write (const File& target, const Entry& e) const
{
    if (e.title.length() > maxTitle || e.body.length() > maxBody || ! root.createDirectory().wasOk()) return false;
    auto* object = new DynamicObject;
    object->setProperty ("format", "studio.composer-journal");
    object->setProperty ("version", 1);
    object->setProperty ("id", e.id);
    object->setProperty ("title", e.title);
    object->setProperty ("body", e.body);
    object->setProperty ("created", e.created);
    object->setProperty ("updated", e.updated);
    const auto text = JSON::toString (var (object));
    if (text.getNumBytesAsUTF8() > maxFile) return false;
    TemporaryFile staged (target);
    if (! staged.getFile().replaceWithText (text)) return false;
    return staged.overwriteTargetFileWithTemporary();
}
std::vector<JournalStore::Entry> JournalStore::entries() const
{
    std::vector<Entry> result;
    for (const auto& file : root.findChildFiles (File::findFiles, false, "*.json"))
    {
        const auto id = file.getFileNameWithoutExtension();
        if (! validId (id)) continue;
        auto entry = read (file);
        if (entry.id != id || entry.created <= 0 || entry.updated < entry.created) continue;
        result.push_back (std::move (entry));
    }
    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
        { return a.updated != b.updated ? a.updated > b.updated : a.id < b.id; });
    return result;
}
bool JournalStore::save (Entry& entry) const
{
    auto e = entry;
    if (e.title.trim().isEmpty() || e.body.trim().isEmpty()) return false;
    if (e.id.isEmpty())
    {
        do { e.id = Uuid().toString().toLowerCase(); }
        while (root.getChildFile (e.id + ".json").exists());
        e.created = Time::currentTimeMillis();
    }
    else if (! validId (e.id) || e.created <= 0) return false;
    const auto target = root.getChildFile (e.id + ".json");
    if (entry.id.isNotEmpty())
    {
        // Refuse to overwrite an externally changed, malformed or removed entry.
        const auto existing = read (target);
        if (existing.id != entry.id || existing.updated != entry.updated) return false;
    }
    e.updated = jmax (e.created, e.updated + 1, Time::currentTimeMillis());
    if (! write (target, e)) return false;
    entry = std::move (e);
    return true;
}
bool JournalStore::saveDraft (const Entry& e, const String& name) const
{
    if (name != "quick" && name != "editor") return false;
    return write (root.getChildFile (name + ".draft"), e);
}
JournalStore::Entry JournalStore::draft (const String& name) const
{
    if (name != "quick" && name != "editor") return {};
    return read (root.getChildFile (name + ".draft"));
}
bool JournalStore::clearDraft (const String& name) const
{
    if (name != "quick" && name != "editor") return false;
    const auto file = root.getChildFile (name + ".draft");
    return ! file.exists() || file.deleteFile();
}
bool JournalStore::review()
{
    const auto fixture = File::getSpecialLocation (File::tempDirectory).getNonexistentChildFile ("StudioJournalTest", {});
    JournalStore store (fixture);
    Entry e { {}, "Orchestration idea", "Cellos and horns", 0, 0 };
    bool ok = store.save (e);
    const auto first = e;
    ok = ok && store.entries().size() == 1 && store.entries().front().body == e.body;
    e.body = "Cellos and clarinets";
    ok = ok && store.save (e);
    const auto edited = store.entries();
    ok = ok && edited.size() == 1 && edited.front().body == e.body;
    auto stale = first; stale.body = "Stale edit";
    ok = ok && ! store.save (stale);
    Entry draft { {}, "Draft", "Unfinished idea", 0, 0 };
    ok = ok && store.saveDraft (draft, "editor") && store.draft ("editor").body == draft.body
        && store.entries().size() == 1;
    ok = ok && store.clearDraft ("editor") && store.draft ("editor").body.isEmpty();
    fixture.deleteRecursively();
    return ok;
}

ComposerJournal::ComposerJournal (PropertiesFile& prefs)
    : store (prefs.getFile().getParentDirectory().getChildFile ("Composer Journal"))
{
    setTitle ("The Composer's Journal");
    setDescription ("Private local notes and musical ideas");
    for (Component* c : std::array<Component*, 4> { &quick, &quickSave, &newNote, &browse }) addAndMakeVisible (*c);
    for (Component* c : std::array<Component*, 11> { &search, &entryTitle, &body, &add, &save, &close, &folder, &status, &editorHeading, &list, &discard })
        editor.addAndMakeVisible (*c);
    editor.setOpaque (true); editor.setTitle ("Composer's Journal editor"); editor.setWantsKeyboardFocus (true);
    editor.layout = [this] { layoutEditor(); };
    editor.setVisible (false);
    quick.setMultiLine (true); quick.setReturnKeyStartsNewLine (true); quick.setInputRestrictions (maxBody);
    quick.setTextToShowWhenEmpty ("Capture an idea...", Colour (0xffb7b1a7));
    quick.setTitle ("Quick journal note");
    quick.setColour (TextEditor::backgroundColourId, Colour (0xff242328));
    quick.setColour (TextEditor::textColourId, Colour (0xfff5eee0));
    quick.onTextChange = [this] { quickDirty = true; changed(); };
    quickSave.onClick = [this] { saveQuick(); };
    newNote.onClick = [this] { open (true); };
    browse.onClick = [this] { open (false); };
    search.setTextToShowWhenEmpty ("Search entries...", Colour (0xffb7b1a7));
    search.onTextChange = [this] { rebuildList(); };
    entryTitle.setInputRestrictions (maxTitle); entryTitle.setTextToShowWhenEmpty ("Entry title", Colour (0xffb7b1a7));
    entryTitle.setTitle ("Journal entry title"); entryTitle.onTextChange = [this] { if (! loading) { dirty = true; changed(); } };
    body.setMultiLine (true); body.setReturnKeyStartsNewLine (true); body.setInputRestrictions (maxBody);
    body.setTextToShowWhenEmpty ("Your thoughts, musical discoveries and creative plans...", Colour (0xffb7b1a7));
    body.setTitle ("Journal entry body"); body.onTextChange = entryTitle.onTextChange;
    for (auto* text : { &entryTitle, &body, &search })
    {
        text->setColour (TextEditor::backgroundColourId, Colour (0xff242328));
        text->setColour (TextEditor::textColourId, Colour (0xfff5eee0));
    }
    editorHeading.setText ("THE COMPOSER'S JOURNAL", dontSendNotification);
    editorHeading.setFont (FontOptions ("Georgia", 21.0f, Font::plain));
    editorHeading.setColour (Label::textColourId, Colour (0xffdfc28b));
    status.setColour (Label::textColourId, Colour (0xfff5eee0));
    list.setModel (this); list.setRowHeight (42);
    list.setColour (ListBox::backgroundColourId, Colour (0xff17191e));
    add.onClick = [this] { beginNew(); };
    save.onClick = [this] { saveCurrent(); };
    discard.onClick = [this] { discardDraft(); };
    close.onClick = [this] { closeEditor(); };
    folder.onClick = [this] { if (store.directory().createDirectory().wasOk()) store.directory().revealToUser(); };
    const auto draft = store.draft ("quick");
    quick.setText (draft.body, false);
    current = store.draft ("editor");
    if (current.title.isNotEmpty() || current.body.isNotEmpty())
    {
        loadEntry (current);
        dirty = true;
    }
    refresh();
}
ComposerJournal::~ComposerJournal()
{
    stopTimer();
    persistDrafts();
    list.setModel (nullptr);
    editor.layout = nullptr;
}
void ComposerJournal::refresh()
{
    saved = store.entries();
    rebuildList();
    repaint();
}
String ComposerJournal::inferredTitle (const String& content)
{
    return content.trim().upToFirstOccurrenceOf ("\n", false, false).trim().substring (0, 100);
}
void ComposerJournal::changed()
{
    if (isShowing() || editor.isShowing()) startTimer (1200);
}
void ComposerJournal::timerCallback()
{
    stopTimer();
    persistDrafts();
}
bool ComposerJournal::persistDrafts()
{
    bool ok = true;
    if (quickDirty)
    {
        if (quick.getText().trim().isEmpty()) { quickDirty = ! store.clearDraft ("quick"); ok = ! quickDirty; }
        else
        {
            JournalStore::Entry draft { {}, inferredTitle (quick.getText()), quick.getText(), 0, 0 };
            if (store.saveDraft (draft, "quick")) quickDirty = false;
            else { ok = false; quickSave.setButtonText ("Retry save"); status.setText ("Quick note draft could not be saved.", dontSendNotification); }
        }
    }
    if (dirty)
    {
        auto draft = current;
        draft.title = entryTitle.getText(); draft.body = body.getText();
        if (! store.saveDraft (draft, "editor"))
        {
            ok = false;
            status.setText ("Draft could not be saved. Keep the editor open and retry.", dontSendNotification);
        }
    }
    return ok;
}
void ComposerJournal::leaveWelcome()
{
    stopTimer(); persistDrafts(); editor.setVisible (false);
}
bool ComposerJournal::closeEditor()
{
    if (! persistDrafts()) return false;
    editor.setVisible (false);
    return true;
}
void ComposerJournal::open (bool newEntry)
{
    if (editor.getParentComponent() == nullptr || ! editor.getParentComponent()->isShowing()) return;
    if (onOpen) onOpen();
    if (newEntry && ! dirty) beginNew();
    if (! dirty && current.id.isEmpty() && body.getText().isEmpty() && ! saved.empty() && ! newEntry) loadEntry (saved.front());
    if (dirty) status.setText ("Unfinished entry restored. Save entry to keep it in your journal.", dontSendNotification);
    editor.setVisible (true); editor.toFront (false); editor.resized(); body.grabKeyboardFocus();
}
void ComposerJournal::loadEntry (JournalStore::Entry entry)
{
    loading = true;
    current = std::move (entry);
    entryTitle.setText (current.title, false); body.setText (current.body, false);
    loading = false; dirty = false;
}
void ComposerJournal::beginNew()
{
    if (dirty) { status.setText ("Save the current entry before starting another.", dontSendNotification); return; }
    loadEntry ({});
    status.setText ("New entry. Draft saved locally as you write.", dontSendNotification);
}
void ComposerJournal::saveCurrent()
{
    auto entry = current;
    entry.title = entryTitle.getText().trim(); entry.body = body.getText();
    if (entry.title.isEmpty()) entry.title = inferredTitle (entry.body);
    if (! store.save (entry))
    {
        status.setText ("Entry not saved. Enter text, or check storage / external changes.", dontSendNotification);
        persistDrafts(); return;
    }
    loadEntry (entry); const bool cleared = store.clearDraft ("editor"); refresh();
    status.setText (cleared ? "Saved locally  /  " + Time (entry.updated).formatted ("%b %d, %I:%M %p")
                            : "Entry saved, but old draft could not be removed.", dontSendNotification);
}
void ComposerJournal::discardDraft()
{
    if (! dirty) { status.setText ("No unfinished editor draft.", dontSendNotification); return; }
    const SafePointer<ComposerJournal> safe (this);
    const auto expectedTitle = entryTitle.getText(), expectedBody = body.getText(), expectedId = current.id;
    AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Discard unfinished journal draft?",
        "This discards only the unsaved editor changes. Previously saved journal entries remain unchanged.",
        "Discard draft", "Cancel", &editor, ModalCallbackFunction::create ([safe, expectedTitle, expectedBody, expectedId] (int result)
        {
            if (result != 1 || safe == nullptr || ! safe->editor.isShowing() || ! safe->dirty
                || safe->entryTitle.getText() != expectedTitle || safe->body.getText() != expectedBody
                || safe->current.id != expectedId) return;
            if (! safe->store.clearDraft ("editor"))
            {
                safe->status.setText ("Draft could not be removed.", dontSendNotification);
                return;
            }
            safe->loadEntry ({});
            safe->refresh();
            safe->status.setText ("Draft discarded. Saved entries are unchanged.", dontSendNotification);
        }));
}
void ComposerJournal::saveQuick()
{
    const auto text = quick.getText();
    if (text.trim().isEmpty()) return;
    JournalStore::Entry entry { {}, inferredTitle (text), text, 0, 0 };
    if (! store.save (entry))
    {
        quick.setTooltip ("Note not saved. Check available storage.");
        quickSave.setButtonText ("Retry save"); persistDrafts(); return;
    }
    quick.setText ({}, false); quickDirty = ! store.clearDraft ("quick");
    quickSave.setButtonText ("Save note"); quick.setTooltip (quickDirty ? "Note saved, but old draft could not be removed." : "Quick journal note"); refresh();
}
void ComposerJournal::rebuildList()
{
    filtered.clear();
    const auto query = search.getText().trim();
    for (int i = 0; i < (int) saved.size(); ++i)
        if (query.isEmpty() || (saved[(std::size_t) i].title + " " + saved[(std::size_t) i].body).containsIgnoreCase (query))
            filtered.push_back (i);
    list.deselectAllRows(); list.updateContent(); list.repaint();
}
void ComposerJournal::selectedRowsChanged (int row)
{
    if (! isPositiveAndBelow (row, (int) filtered.size())) return;
    if (dirty) { status.setText ("Save the current entry before switching.", dontSendNotification); return; }
    loadEntry (saved[(std::size_t) filtered[(std::size_t) row]]);
    status.setText ("Last saved " + Time (current.updated).formatted ("%b %d, %Y %I:%M %p"), dontSendNotification);
}
void ComposerJournal::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (! isPositiveAndBelow (row, (int) filtered.size())) return;
    const auto& entry = saved[(std::size_t) filtered[(std::size_t) row]];
    g.fillAll (Colour (selected ? 0xff424044 : (row % 2 ? 0xff202329 : 0xff17191e)));
    auto area = Rectangle<int> (0, 0, w, h).reduced (6, 2);
    g.setColour (Colour (0xfff5eee0)); g.setFont (FontOptions (14.0f));
    g.drawFittedText (entry.title, area.removeFromTop (h / 2), Justification::centredLeft, 1);
    g.setColour (Colour (0xffcdbb9a)); g.setFont (FontOptions (11.0f));
    g.drawFittedText (Time (entry.updated).formatted ("%b %d, %Y"), area, Justification::centredLeft, 1);
}
bool ComposerJournal::keyPressed (const KeyPress& key)
{
    if (key == KeyPress::escapeKey && editor.isVisible()) return closeEditor();
    return false;
}
void ComposerJournal::paint (Graphics& g)
{
    const auto gold = Colour (0xffdfc28b), cream = Colour (0xfff5eee0);
    g.setColour (Colour (0xc2191719)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8);
    g.setColour (Colour (0x706e563c)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8, 1);
    g.setColour (gold); g.setFont (FontOptions ("Georgia", jmin (appearance.fontSize (16.0f), (float) heading.getHeight() * 0.86f), Font::plain));
    g.drawFittedText ("THE COMPOSER'S JOURNAL", heading, Justification::centred, 1, 0.8f);
    if (! recentArea.isEmpty())
    {
        g.setColour (cream); g.setFont (FontOptions (jmin (appearance.fontSize (12.0f), (float) recentArea.getHeight() / 2.2f)));
        const auto text = saved.empty() ? "A place for your musical ideas." : "Latest: " + saved.front().title + "\n" + saved.front().body.substring (0, 180);
        g.drawFittedText (text, recentArea, Justification::centredLeft, 2, 0.82f);
    }
}
void ComposerJournal::resized()
{
    auto area = getLocalBounds().reduced (8);
    const int row = jmax (19, jmin (29, area.getHeight() / 4));
    heading = area.removeFromTop (row);
    auto buttons = area.removeFromBottom (row);
    quickSave.setBounds (buttons.removeFromLeft (buttons.getWidth() / 3).reduced (1));
    newNote.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (1));
    browse.setBounds (buttons.reduced (1));
    recentArea = area.getHeight() >= 45 ? area.removeFromBottom (jmin (44, area.getHeight() / 3)) : Rectangle<int>();
    quick.setBounds (area.reduced (1));
}
void ComposerJournal::layoutEditor()
{
    auto area = editor.getLocalBounds().reduced (14);
    const int row = 34;
    auto head = area.removeFromTop (row);
    close.setBounds (head.removeFromRight (90)); editorHeading.setBounds (head);
    area.removeFromTop (6);
    auto bottom = area.removeFromBottom (row);
    save.setBounds (bottom.removeFromRight (120));
    folder.setBounds (bottom.removeFromLeft (145)); status.setBounds (bottom);
    area.removeFromBottom (6);
    auto left = area.removeFromLeft (jmin (245, area.getWidth() / 3));
    area.removeFromLeft (10);
    search.setBounds (left.removeFromTop (row));
    discard.setBounds (left.removeFromBottom (row)); add.setBounds (left.removeFromBottom (row));
    list.setBounds (left.reduced (0, 4));
    entryTitle.setBounds (area.removeFromTop (row)); area.removeFromTop (6); body.setBounds (area);
}
}
