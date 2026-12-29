// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "InstrumentLibrary.h"
#include "GarritanProfiles.h"
#include <thread>

namespace studio::recovery { struct AuditionReview; }

namespace studio::instrumentimport
{
class ImportWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    explicit ImportWindow (juce::File catalogDirectory, juce::File externalRecoveryDirectory = {});
    ~ImportWindow() override;
    std::function<void()> onCatalogChanged;
    std::function<void(const juce::File&)> onRecoveryDirectoryChanged;
    void closeButtonPressed() override;
    void resized() override;
    void appearanceChanged();

private:
    struct Task
    {
        enum class Kind { scan, convert, relink, verify, auditionProbe, auditionPreview, auditionSave, nativeGpo, nativeAssembly, exsBatch };
        Progress progress;
        std::thread worker;
        std::atomic<bool> done { false };
        Inventory inventory;
        ExsBatchResult exs;
        std::shared_ptr<recovery::AuditionReview> audition;
        juce::File report;
        juce::String error;
        juce::StringArray failures, installed;
        int imported = 0, total = 0;
        Kind kind = Kind::scan;
        ~Task();
    };

    void choosePath (const juce::String& title, bool folder, std::function<void (juce::File)>);
    void startScan (const juce::File& source, bool build = false, const juce::File& sampleRoot = {}, bool recover = false);
    void startConversion (bool batch);
    void chooseExsLibrary();
    void startExsLibrary (juce::File definitions, juce::File recordings);
    void chooseNativeGpo();
    void chooseNativeGpoSource(bool gos,bool pilot);
    void chooseNativeAssembly();
    void startNativeGpo (juce::File installation, juce::File wavs, juce::File conversionReport, juce::File output, bool candidates, bool gos=false, bool pilot=false, bool pianoEnvelopesOnly=false);
    void startRelink (const juce::File& preset, const juce::File& newRoot);
    void timerCallback() override;
    void refreshButtons();
    void showInventory();
    void showSelection();
    const Definition* selected() const;
    juce::File recoveryDirectory() const;
    void setRecoveryDirectory (const juce::File&);
    void setGarritanMode(bool);
    void restoreProfile();
    void invalidateRecovery();
    void chooseVerification();
    void chooseReferenceVerification();
    void startAuditionReview();
    void showAuditionChoices(std::shared_ptr<recovery::AuditionReview>);
    void startAuditionPreview(std::shared_ptr<recovery::AuditionReview>,int,unsigned);
    void showAuditionApproval(std::shared_ptr<recovery::AuditionReview>);
    void startAuditionSave(std::shared_ptr<recovery::AuditionReview>);
    void startVerification(const juce::File&,const juce::File&,juce::String,juce::String);
    juce::File profileSettings() const;

    juce::File catalog, externalRecovery, report, lastSource, lastSamples;
    bool lastWasBuilder = false, lastWasRecovery = false, garritanMode=false;
    juce::File definitionFolder,recordingFolder,auditionReselect;
    juce::String selectedProfile{"GPO4"};
    Inventory inventory;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<Task> task;
    juce::Component content;
    juce::Label status;
    juce::TextEditor results;
    juce::ComboBox instruments;
    juce::TextButton choose { "Import Library Folder" }, recoverGarritan { "Import Garritan Library" }, chooseInstrument { "Import Instrument" },
        builder { "Build from Samples" }, resume { "Rescan / Resume" }, locate { "Locate Missing Samples" },
        relink { "Relink Studio Preset" }, convertOne { "Convert Selected" }, batchConvert { "Batch Convert" },
        nativeGpo { "GPO / GOS / IO / JABB Native Translator" }, nativeAssembly { "Assemble Native Garritan Library" }, exsLibrary { "Import EXS Library" }, cancel { "Cancel" }, reveal { "View Compatibility Report" }, contentFolder { "Content Folder" };
    juce::ToggleButton partial { "Approve partial mappings" };
    juce::ComboBox libraryProfile;
    juce::Label definitionPath,recordingPath,destinationPath;
    juce::TextButton chooseDefinitions{"Instrument Definitions..."},chooseRecordings{"Sample Recordings..."},
        sameFolder{"Use Same Folder"},analyzeLibrary{"Analyze Library"},backToGeneral{"Other Importers"},advancedRecovery{"Review Audio Format..."};
};
}
