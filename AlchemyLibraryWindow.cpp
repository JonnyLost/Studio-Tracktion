// SPDX-License-Identifier: GPL-3.0-or-later
#include <JuceHeader.h>
#include "AlchemyLibrary.h"
#include <thread>

namespace studio::alchemy
{
using namespace juce;
namespace
{
class ImportPanel final : public Component, private Timer
{
    FilenameComponent source{"Recordings", File(appleRoot), true,true,false,"","","Choose a source folder"};
    FilenameComponent destination{"Library", defaultDestination(), true,true,false,"","","Choose a destination folder"};
    TextButton scan{"Check storage"}, copy{"Import and register"}, cancel{"Cancel"};
    Label from, to, stage;
    TextEditor log;
    double fraction=0;
    ProgressBar bar{fraction};
    Progress progress;
    Import job;
    std::thread worker;
    std::atomic<bool> done{false};
    Result result=Result::ok();
    bool copying=false;
    File scannedFrom, scannedTo;

    void launch(bool importing)
    {
        if(worker.joinable())return;
        if(!File::isAbsolutePath(source.getCurrentFileText()) || !File::isAbsolutePath(destination.getCurrentFileText())){
            log.setText("Enter two absolute folder paths.");return;
        }
        if(importing && (scannedFrom!=source.getCurrentFile() || scannedTo!=destination.getCurrentFile())){
            log.setText("Folders changed. Check storage again.");copy.setEnabled(false);return;
        }
        scannedFrom=source.getCurrentFile();
        scannedTo=destination.getCurrentFile();
        copying=importing;
        scan.setEnabled(false);copy.setEnabled(false);cancel.setEnabled(true);
        source.setEnabled(false);destination.setEnabled(false);
        progress.processed=0;progress.scanned=0;progress.stop=false;done=false;
        fraction=-1;
        if(!copying)log.clear();
        worker=std::thread([this]{
            try { result=copying?job.run(progress):job.scan(scannedFrom,scannedTo,progress); }
            catch(const std::exception& e){result=Result::fail(String(e.what()));}
            done=true;
        });
        startTimerHz(10);
    }

    void timerCallback() override
    {
        if(!done){
            if(copying){
                fraction=double(progress.processed.load())/double(std::max<int64>(1,job.total));
                stage.setText("Copying and comparing recordings...",dontSendNotification);
            }else stage.setText("Scanning   /   "+String(progress.scanned.load())+" files examined",dontSendNotification);
            return;
        }
        stopTimer();worker.join();
        fraction=result.wasOk()?1:0;
        scan.setEnabled(true);copy.setEnabled(!copying && result.wasOk());cancel.setEnabled(false);
        source.setEnabled(true);destination.setEnabled(true);
        stage.setText(result.failed()?"Stopped":copying?"Registration complete":"Ready to import",dontSendNotification);
        log.setText((result.failed()?result.getErrorMessage()+"\n":String())+job.summary()
            + (copying?"":"\n\nImport only recordings you are authorized to use. Import replaces the active registration. Existing files stay in place. Conflicts are excluded."));
        log.setCaretPosition(0);
    }
public:
    ImportPanel()
    {
        for(auto* c:std::initializer_list<Component*>{&source,&destination,&scan,&copy,&cancel,&from,&to,&stage,&log,&bar})
            addAndMakeVisible(c);
        const auto current=Library::read().root;
        if(current!=File())destination.setCurrentFile(current,true,dontSendNotification);
        from.setText("Source   /   Original WAV and AIFF recordings",dontSendNotification);
        to.setText("Destination   /   Shared by Obsidian and Studio Sampler",dontSendNotification);
        stage.setText("Check storage before importing",dontSendNotification);
        log.setMultiLine(true);log.setReadOnly(true);
        log.setText("Choose the folder containing the original recording tree. Studio keeps the same subfolders and leaves the source untouched.\n\nActive library   /   "+(current==File()?String("None"):current.getFullPathName()));
        copy.setEnabled(false);cancel.setEnabled(false);
        scan.onClick=[this]{launch(false);};
        copy.onClick=[this]{launch(true);};
        cancel.onClick=[this]{progress.stop=true;};
        setSize(660,448);
    }
    ~ImportPanel() override { stopTimer();progress.stop=true;if(worker.joinable())worker.join(); }
    void resized() override
    {
        auto r=getLocalBounds().reduced(20);
        from.setBounds(r.removeFromTop(26));source.setBounds(r.removeFromTop(32));
        r.removeFromTop(10);to.setBounds(r.removeFromTop(26));destination.setBounds(r.removeFromTop(32));
        r.removeFromTop(12);stage.setBounds(r.removeFromTop(28));bar.setBounds(r.removeFromTop(16));
        r.removeFromTop(12);auto buttons=r.removeFromBottom(34);
        cancel.setBounds(buttons.removeFromLeft(94));copy.setBounds(buttons.removeFromRight(180));
        buttons.removeFromRight(10);scan.setBounds(buttons.removeFromRight(140));
        r.removeFromBottom(16);log.setBounds(r);
    }
};
}

void showImporter()
{
    DialogWindow::LaunchOptions options;
    options.dialogTitle="Import Alchemy Library";
    options.dialogBackgroundColour=Colour(0xff22252c);
    options.content.setOwned(new ImportPanel());
    options.useNativeTitleBar=true;
    options.resizable=false;
    options.launchAsync();
}
}
