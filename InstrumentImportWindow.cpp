// SPDX-License-Identifier: GPL-3.0-or-later
#include "InstrumentImportWindow.h"
#include "StudioUI.h"

namespace studio::instrumentimport
{
using namespace juce;

namespace
{
const char* reviewStatus (const Definition& item)
{
    if (! item.managedRecovery) return statusName (item.compatibility);
    switch (item.compatibility)
    {
        case Compatibility::supported: return "Ready for conversion";
        case Compatibility::partial: return "Programming limitations";
        default: return "Missing or unsupported dependencies";
    }
}
}

ImportWindow::Task::~Task()
{
    progress.cancelled.store (true);
    if (worker.joinable()) worker.join();
}

ImportWindow::ImportWindow (File catalogDirectory, File externalRecoveryDirectory)
    : DocumentWindow ("Import Instruments", colours::canvas, closeButton), catalog (std::move (catalogDirectory)),
      externalRecovery (std::move (externalRecoveryDirectory))
{
    setUsingNativeTitleBar (true);
    for (Component* component : std::initializer_list<Component*> { &status, &results, &instruments,
         &choose, &recoverGarritan, &chooseInstrument, &builder, &resume, &locate, &relink, &convertOne,
         &batchConvert, &cancel, &reveal, &partial, &contentFolder })
        content.addAndMakeVisible (*component);
    setResizable (true, false);
    setResizeLimits (600, 460, 1040, 760);
    content.setSize (690, 503);

    results.setMultiLine (true);
    results.setReadOnly (true);
    results.setScrollbarsShown (true);
    results.setText ("Choose an instrument, library folder, or a folder of recordings.");
    instruments.setTextWhenNothingSelected ("All discovered instruments");
    instruments.onChange = [this] { showSelection(); refreshButtons(); };
    choose.onClick = [this]
    { choosePath ("Import Library Folder", true, [this] (File file) { startScan (file); }); };
    recoverGarritan.onClick = [this]
    {
        choosePath ("Choose Original Garritan Library", true,
            [this] (File file) { startScan (file, false, {}, true); });
    };
    contentFolder.setTooltip ("Choose where Studio installs recovered Garritan instruments and recordings.");
    contentFolder.onClick = [this]
    {
        PopupMenu options;
        const auto safe = Component::SafePointer<ImportWindow> (this);
        options.addItem ("Choose content folder…", [safe]
        {
            if (safe != nullptr)
                safe->choosePath ("Choose a Studio Recovery Content Folder", true,
                    [safe] (File file) { if (safe != nullptr) safe->setRecoveryDirectory (file); });
        });
        options.addItem ("Use default location", true, externalRecovery == File(),
            [safe] { if (safe != nullptr) safe->setRecoveryDirectory ({}); });
        options.showMenuAsync (PopupMenu::Options().withTargetComponent (&contentFolder));
    };
    chooseInstrument.onClick = [this]
    { choosePath ("Import Instrument", false, [this] (File file) { startScan (file); }); };
    builder.onClick = [this]
    { choosePath ("Choose Sample Folder", true, [this] (File file) { startScan (file, true); }); };
    resume.onClick = [this] { startScan (lastSource, lastWasBuilder, lastSamples, lastWasRecovery); };
    locate.onClick = [this]
    {
        const auto source = selected() != nullptr ? selected()->source : lastSource;
        const auto recover = lastWasRecovery;
        if (source.existsAsFile())
            choosePath ("Locate Missing Samples", true, [this, source, recover] (File folder) { startScan (source, false, folder, recover); });
    };
    relink.onClick = [this]
    {
        choosePath ("Choose Studio Sampler Preset", false, [this] (File preset)
        {
            choosePath ("Choose Relocated Sample Folder", true, [this, preset] (File root) { startRelink (preset, root); });
        });
    };
    reveal.onClick = [this] { report.revealToUser(); };
    cancel.onClick = [this] { if (task) task->progress.cancelled.store (true); };
    convertOne.onClick = [this] { startConversion (false); };
    batchConvert.onClick = [this] { startConversion (true); };
    partial.onClick = [this] { refreshButtons(); };
    setContentNonOwned (&content, true);
    centreWithSize (690, 503);
    appearanceChanged();
    refreshButtons();
}

void ImportWindow::appearanceChanged()
{
    results.setFont (uiFont (13));
    results.applyFontToAllText (uiFont (13));
    status.setFont (uiFont (13));
    resized();
    repaint();
}

void ImportWindow::resized()
{
    DocumentWindow::resized();
    const auto& metrics = appearance;
    auto area = content.getLocalBounds().reduced (metrics.px (12));
    const int height = metrics.control (32);
    const auto row = [&] (std::initializer_list<Component*> controls)
    {
        auto bounds = area.removeFromTop (height);
        auto remaining = static_cast<int> (controls.size());
        for (auto* control : controls)
            control->setBounds (bounds.removeFromLeft (bounds.getWidth() / remaining--).reduced (2));
    };
    row ({ &chooseInstrument, &choose, &builder, &resume });
    row ({ &recoverGarritan, &locate, &relink });
    row ({ &contentFolder, &reveal, &cancel });
    status.setBounds (area.removeFromTop (height).reduced (2));
    instruments.setBounds (area.removeFromTop (height).reduced (2));
    auto actions = area.removeFromBottom (height);
    batchConvert.setBounds (actions.removeFromRight (actions.getWidth() / 4).reduced (2));
    convertOne.setBounds (actions.removeFromRight (actions.getWidth() / 3).reduced (2));
    partial.setBounds (actions.reduced (2));
    results.setBounds (area.reduced (2));
}

ImportWindow::~ImportWindow()
{
    stopTimer();
    task.reset();
    clearContentComponent();
}

void ImportWindow::closeButtonPressed()
{
    if (task) task->progress.cancelled.store (true);
    setVisible (false);
}

void ImportWindow::choosePath (const String& title, bool folder, std::function<void (File)> onChosen)
{
    if (task || chooser) return;
    chooser = std::make_unique<FileChooser> (title, inventory.root);
    chooser->launchAsync (FileBrowserComponent::openMode
        | (folder ? FileBrowserComponent::canSelectDirectories : FileBrowserComponent::canSelectFiles),
        [safe = Component::SafePointer<ImportWindow> (this), onChosen] (const FileChooser& dialog)
        {
            if (safe == nullptr) return;
            const auto file = dialog.getResult();
            MessageManager::callAsync ([safe, file, onChosen]
            {
                if (safe == nullptr) return;
                safe->chooser.reset();
                if (file != File() && safe->isVisible()) onChosen (file);
            });
        });
}

File ImportWindow::recoveryDirectory() const
{
    return externalRecovery == File() ? catalog : externalRecovery;
}

void ImportWindow::setRecoveryDirectory (const File& folder)
{
    if (task || (folder != File() && (! folder.isDirectory() || folder.getParentDirectory() == folder))) return;
    externalRecovery = folder == catalog ? File() : folder;
    if (onRecoveryDirectoryChanged) onRecoveryDirectoryChanged (externalRecovery);
    if (lastWasRecovery)
        startScan (lastSource, false, lastSamples, true);
    else
        status.setText ("Recovery destination: " + recoveryDirectory().getFullPathName(), dontSendNotification);
}

void ImportWindow::startScan (const File& source, bool build, const File& sampleRoot, bool recover)
{
    if (task || source == File()) return;
    lastSource = source;
    lastSamples = sampleRoot;
    lastWasBuilder = build;
    lastWasRecovery = recover;
    inventory = {};
    report = File();
    instruments.clear (dontSendNotification);
    results.clear();
    partial.setToggleState (false, dontSendNotification);
    task = std::make_unique<Task>();
    auto* job = task.get();
    const auto reports = catalog.getSiblingFile ("Instrument Inventories");
    const auto cache = catalog.getSiblingFile ("Instrument Index");
    job->worker = std::thread ([job, source, sampleRoot, build, recover, reports, cache, destination = recoveryDirectory()]
    {
        try
        {
            job->inventory = build ? proposeSampleFolder (source, job->progress)
                                   : scan (source, job->progress, cache, sampleRoot, recover ? destination : File());
            if (! build && ! recover) writeIndex (job->inventory, cache);
            if (job->inventory.root != File())
                job->error = saveInventory (job->inventory, reports, job->report).getErrorMessage();
        }
        catch (const std::exception& e) { job->error = String::fromUTF8 (e.what()); }
        job->done.store (true, std::memory_order_release);
    });
    status.setText (build ? "Analyzing sample folder..." : "Scanning library...", dontSendNotification);
    refreshButtons();
    startTimer (100);
}

const Definition* ImportWindow::selected() const
{
    const auto index = instruments.getSelectedId() - 1;
    return isPositiveAndBelow (index, static_cast<int> (inventory.definitions.size()))
        ? &inventory.definitions[static_cast<std::size_t> (index)] : nullptr;
}

void ImportWindow::startConversion (bool batch)
{
    if (task || ! inventory.complete || (! batch && selected() == nullptr)) return;
    const auto selectedRow = instruments.getSelectedId() - 1;
    task = std::make_unique<Task>();
    auto* job = task.get();
    job->inventory = std::move (inventory);
    job->kind = Task::Kind::convert;
    const auto allowPartial = partial.getToggleState();
    const auto eligible = [allowPartial] (const Definition& item) { return canConvert (item.compatibility, allowPartial); };
    job->total = batch ? static_cast<int> (std::count_if (job->inventory.definitions.begin(), job->inventory.definitions.end(), eligible)) : 1;
    job->worker = std::thread ([job, destination = catalog, recoveryDestination = recoveryDirectory(), allowPartial, eligible, batch, selectedRow]
    {
        try
        {
            for (int i = 0; i < static_cast<int> (job->inventory.definitions.size()); ++i)
            {
                if (job->progress.cancelled.load()) break;
                const auto& item = job->inventory.definitions[static_cast<std::size_t> (i)];
                if ((! batch && selectedRow != i) || ! eligible (item)) continue;
                job->progress.instrumentPercent.store (0);
                File output;
                const auto target = item.managedRecovery ? recoveryDestination : destination;
                if (item.managedRecovery && target != destination && ! target.isDirectory())
                {
                    job->failures.add (item.instrument.name + ": Content drive unavailable.");
                    ++job->progress.completed;
                    continue;
                }
                auto result = convert (job->inventory, item, target, allowPartial, job->progress, output);
                if (result.wasOk())
                {
                    ++job->imported;
                    if (item.managedRecovery)
                    {
                        const auto details = output.getSiblingFile ("Compatibility.txt");
                        job->report = details;
                        job->installed.add (item.instrument.name + "\n" + details.loadFileAsString().substring (0, 2500));
                    }
                }
                else if (! job->progress.cancelled.load())
                    job->failures.add (item.instrument.name + ": " + result.getErrorMessage());
                ++job->progress.completed;
            }
        }
        catch (const std::exception& e) { job->error = String::fromUTF8 (e.what()); }
        job->done.store (true, std::memory_order_release);
    });
    refreshButtons();
    startTimer (100);
}

void ImportWindow::startRelink (const File& preset, const File& newRoot)
{
    if (task) return;
    task = std::make_unique<Task>();
    auto* job = task.get();
    job->kind = Task::Kind::relink;
    job->total = 1;
    job->worker = std::thread ([job, preset, newRoot, destination = catalog]
    {
        try
        {
            File output;
            const auto result = relinkPreset (preset, {}, newRoot, destination, job->progress, output);
            if (result.wasOk()) job->imported = 1;
            else job->error = result.getErrorMessage();
        }
        catch (const std::exception& e) { job->error = String::fromUTF8 (e.what()); }
        job->done.store (true, std::memory_order_release);
    });
    refreshButtons();
    startTimer (100);
}

void ImportWindow::showInventory()
{
    const auto previous = instruments.getSelectedId();
    instruments.clear (dontSendNotification);
    int id = 1;
    for (const auto& item : inventory.definitions)
        instruments.addItem (item.instrument.name + " | " + reviewStatus (item), id++);
    instruments.setSelectedId (previous == 0 && id > 1 ? 1 : previous, dontSendNotification);
    showSelection();
}

void ImportWindow::showSelection()
{
    String text;
    if (lastWasRecovery)
        text = "Library: " + inventory.root.getFileName() + "\nInstall destination: "
            + recoveryDirectory().getChildFile ("Recovered").getFullPathName() + "\n";
    text += inventory.issues.joinIntoString ("\n");
    if (const auto* item = selected())
    {
        text << "\n" << item->instrument.name << " | " << reviewStatus (*item) << "\n"
             << item->source.getRelativePathFrom (inventory.root) << "\n";
        if (item->managedRecovery)
            text << item->recoveryRegions << " regions | " << item->supportedRecordings << " supported recordings | "
                 << item->unsupportedRecordings << " unavailable recordings\n"
                 << "Estimated storage: " << File::descriptionOfSizeInBytes (item->recoveryBytes)
                 << " before duplicate removal\n";
        for (const auto& issue : item->issues) text << "\n" << issue;
        text << "\n";
        for (const auto& entry : item->instrument.zones)
        {
            const auto& z = entry.mapping;
            text << "\n" << entry.file.getFileName() << " | root " << z.root << ", keys " << z.low << "-" << z.high
                 << ", velocity " << z.soft << "-" << z.hard;
        }
    }
    if (text.trim().isEmpty()) text = "No recognized instrument definitions found.";
    results.setText (text.trimStart(), false);
    results.setCaretPosition (0);
}

void ImportWindow::timerCallback()
{
    if (! task) return;
    if (! task->done.load (std::memory_order_acquire))
    {
        const auto completed = String (task->progress.completed.load());
        status.setText (task->progress.cancelled.load() ? "Cancelling..."
            : task->kind == Task::Kind::scan ? "Scanned " + completed + " entries"
            : task->kind == Task::Kind::relink ? "Checking relocated samples..."
            : "Processed " + completed + " of " + String (task->total) + " instruments"
                + (task->progress.instrumentPercent.load() > 0
                    ? " | current " + String (task->progress.instrumentPercent.load()) + "%" : String()), dontSendNotification);
        return;
    }
    stopTimer();
    auto finished = std::move (task);
    const auto cancelled = finished->progress.cancelled.load();
    if (finished->kind != Task::Kind::relink) inventory = std::move (finished->inventory);
    if (finished->kind == Task::Kind::scan)
    {
        report = finished->report;
        showInventory();
        status.setText (cancelled ? "Scan cancelled. Rescan / Resume to continue."
            : String (inventory.definitions.size()) + " instruments, " + String (inventory.samples.size())
                + " sample files, " + String (inventory.reused) + " reused from index", dontSendNotification);
    }
    else
    {
        showInventory();
        const auto summary = String (finished->imported)
            + (lastWasRecovery && finished->kind == Task::Kind::convert ? " installed, awaiting playback validation, "
                                                                       : " ready in Imported Libraries, ")
            + String (finished->failures.size()) + " failed.";
        status.setText (cancelled ? "Cancelled. " + summary : summary, dontSendNotification);
        if (finished->report.existsAsFile()) report = finished->report;
        if (! finished->installed.isEmpty())
            results.setText (finished->installed.joinIntoString ("\n\n") + "\n\n" + results.getText(), false);
        if (! finished->failures.isEmpty())
            results.setText (finished->failures.joinIntoString ("\n") + "\n\n" + results.getText(), false);
        if (finished->imported && onCatalogChanged) onCatalogChanged();
    }
    if (finished->error.isNotEmpty()) results.setText (finished->error + "\n\n" + results.getText(), false);
    refreshButtons();
}

void ImportWindow::refreshButtons()
{
    for (auto* button : { &choose, &recoverGarritan, &chooseInstrument, &builder, &relink, &contentFolder }) button->setEnabled (! task);
    resume.setEnabled (! task && lastSource != File());
    instruments.setEnabled (! task);
    const auto* item = selected();
    locate.setEnabled (! task && item != nullptr && item->source.existsAsFile());
    cancel.setEnabled (task != nullptr);
    reveal.setEnabled (! task && report != File() && report.existsAsFile());
    partial.setEnabled (! task && inventory.complete && std::any_of (inventory.definitions.begin(), inventory.definitions.end(),
        [] (const auto& definition) { return definition.compatibility == Compatibility::partial; }));
    const auto allowPartial = partial.getToggleState();
    convertOne.setEnabled (! task && inventory.complete && item != nullptr && canConvert (item->compatibility, allowPartial));
    batchConvert.setEnabled (! task && inventory.complete && std::any_of (inventory.definitions.begin(), inventory.definitions.end(),
        [allowPartial] (const auto& definition) { return canConvert (definition.compatibility, allowPartial); }));
}
}
