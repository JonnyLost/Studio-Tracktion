// SPDX-License-Identifier: GPL-3.0-or-later
#include "InstrumentImportWindow.h"
#include "StudioUI.h"
#include "GarritanRecovery.h"
#include "NativeLibraryAssembly.h"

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
         &batchConvert, &cancel, &reveal, &partial, &contentFolder, &libraryProfile, &definitionPath,&recordingPath,&destinationPath,
         &chooseDefinitions,&chooseRecordings,&sameFolder,&analyzeLibrary,&backToGeneral,&advancedRecovery,&nativeGpo,&nativeAssembly,&exsLibrary })
        content.addAndMakeVisible (*component);
    setResizable (true, false);
    setResizeLimits (650, 520, 1100, 850);
    content.setSize (790, 650);

    results.setMultiLine (true);
    results.setReadOnly (true);
    results.setScrollbarsShown (true);
    results.setText ("Choose an instrument, library folder, or a folder of recordings.");
    instruments.setTextWhenNothingSelected ("All discovered instruments");
    instruments.onChange = [this] { showSelection(); refreshButtons(); };
    choose.onClick = [this]
    { choosePath ("Import Library Folder", true, [this] (File file) { startScan (file); }); };
    recoverGarritan.onClick=[this]{setGarritanMode(true);};
    nativeGpo.onClick=[this]{chooseNativeGpo();};
    nativeAssembly.onClick=[this]{chooseNativeAssembly();};
    exsLibrary.setTooltip("Translate EXS instruments in a folder using the native sampler. Recordings stay in place.");
    exsLibrary.onClick=[this]{chooseExsLibrary();};
    for(int i=0;i<int(recovery::profiles.size());++i)libraryProfile.addItem(recovery::profiles[size_t(i)].name,i+1);
    libraryProfile.setSelectedId(1,dontSendNotification);
    libraryProfile.onChange=[this]{const auto n=libraryProfile.getSelectedId()-1;if(isPositiveAndBelow(n,int(recovery::profiles.size()))){
        selectedProfile=recovery::profiles[size_t(n)].id;restoreProfile();invalidateRecovery();}};
    chooseDefinitions.onClick=[this]{choosePath("Choose Instrument Definitions Folder",true,[this](File f){definitionFolder=f;invalidateRecovery();});};
    chooseRecordings.onClick=[this]{choosePath("Choose Sample Recordings Folder",true,[this](File f){recordingFolder=f;invalidateRecovery();});};
    sameFolder.onClick=[this]{recordingFolder=definitionFolder;invalidateRecovery();};
    analyzeLibrary.onClick=[this]{startScan(definitionFolder,false,recordingFolder,true);};
    backToGeneral.onClick=[this]{setGarritanMode(false);};
    advancedRecovery.onClick=[this]{chooseVerification();};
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
    resume.onClick = [this] { if(garritanMode)startScan(definitionFolder,false,recordingFolder,true);else startScan(lastSource,lastWasBuilder,lastSamples,lastWasRecovery); };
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
    centreWithSize (790, 650);
    setGarritanMode(false);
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
    if(garritanMode){
        row({&libraryProfile,&backToGeneral});
        auto pathRow=[&](TextButton& button,Label& label){auto b=area.removeFromTop(height);button.setBounds(b.removeFromLeft(jmin(metrics.px(260),b.getWidth()/2)).reduced(2));label.setBounds(b.reduced(4,0));};
        pathRow(chooseDefinitions,definitionPath);pathRow(chooseRecordings,recordingPath);pathRow(contentFolder,destinationPath);
        row({&sameFolder,&analyzeLibrary,&resume});row({&advancedRecovery,&reveal,&cancel});
    }else{
        row ({ &chooseInstrument, &choose, &builder, &resume });
        row ({ &recoverGarritan, &locate, &relink });
        row ({ &nativeGpo, &nativeAssembly });
        row ({ &exsLibrary, &contentFolder, &reveal, &cancel });
    }
    status.setBounds (area.removeFromTop (height).reduced (2));
    instruments.setBounds (area.removeFromTop (height).reduced (2));
    auto actions = area.removeFromBottom (height);
    batchConvert.setBounds (actions.removeFromRight (actions.getWidth() / 3).reduced (2));
    convertOne.setBounds (actions.removeFromRight (actions.getWidth() / 2).reduced (2));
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
    if(garritanMode)invalidateRecovery();
    else if (lastWasRecovery)
        startScan (lastSource, false, lastSamples, true);
    else
        status.setText ("Recovery destination: " + recoveryDirectory().getFullPathName(), dontSendNotification);
}

File ImportWindow::profileSettings()const{return catalog.getSiblingFile("Garritan Import Locations.xml");}
void ImportWindow::restoreProfile(){
    auto saved=recovery::readLocations(profileSettings(),selectedProfile);
    definitionFolder=saved.definitions;recordingFolder=saved.recordings;
    if(saved.destination!=File()&&saved.destination.isDirectory()){
        externalRecovery=saved.destination==catalog?File():saved.destination;
        if(onRecoveryDirectoryChanged)onRecoveryDirectoryChanged(externalRecovery);
    }
}
void ImportWindow::invalidateRecovery(){
    inventory={};report=File();instruments.clear(dontSendNotification);partial.setToggleState(false,dontSendNotification);
    definitionPath.setText(definitionFolder==File()?"Choose folder containing SFZs":definitionFolder.getFullPathName(),dontSendNotification);
    recordingPath.setText(recordingFolder==File()?"Choose folder containing recordings":recordingFolder.getFullPathName(),dontSendNotification);
    destinationPath.setText(recoveryDirectory().getFullPathName(),dontSendNotification);
    for(auto* l:{&definitionPath,&recordingPath,&destinationPath})l->setTooltip(l->getText());
    results.setText("Select the library, instrument definitions and recordings independently. Analyze before converting. Select an instrument and Review Audio Format to audition unresolved raw PCM without a reference WAV. Original files are read-only.",false);
    status.setText("Ready to analyze",dontSendNotification);refreshButtons();
}
void ImportWindow::setGarritanMode(bool enabled){
    if(task)return;garritanMode=enabled;
    for(Component* c:std::initializer_list<Component*>{&libraryProfile,&definitionPath,&recordingPath,&destinationPath,&chooseDefinitions,&chooseRecordings,
        &sameFolder,&analyzeLibrary,&backToGeneral,&advancedRecovery})c->setVisible(enabled);
    for(Component* c:std::initializer_list<Component*>{&chooseInstrument,&choose,&builder,&recoverGarritan,&locate,&relink,&nativeGpo,&nativeAssembly,&exsLibrary})c->setVisible(!enabled);
    convertOne.setButtonText(enabled?"Convert Selected Instruments":"Convert Selected");
    batchConvert.setButtonText(enabled?"Convert Entire Library":"Batch Convert");
    contentFolder.setButtonText(enabled?"Destination Library Folder":"Content Folder");
    resume.setButtonText(enabled?"Resume / Retry Import":"Rescan / Resume");
    setName(enabled?"Garritan Library Importer":"Import Instruments");
    if(enabled){restoreProfile();invalidateRecovery();}
    else {inventory={};instruments.clear(dontSendNotification);report=File();lastSource=File();lastWasRecovery=false;
        results.setText("Choose an instrument, library folder, or a folder of recordings.",false);}
    resized();refreshButtons();
}

void ImportWindow::chooseExsLibrary()
{
    choosePath ("Choose EXS Instrument Definitions Folder", true, [this](File definitions)
    {
        choosePath ("Choose Original EXS Sample Recordings Folder", true, [this,definitions](File recordings)
        {
            auto* dialog = new AlertWindow ("Import EXS Library",
                "Definitions: " + definitions.getFullPathName() + "\nRecordings: " + recordings.getFullPathName()
                + "\n\nStudio will translate complete mappings into native presets and leave the original recordings in place. "
                  "Missing or omitted zones block that instrument. Unchanged presets are reused; edited presets are never overwritten.",
                MessageBoxIconType::InfoIcon, this);
            dialog->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            dialog->addButton ("Import Library", 1);
            dialog->enterModalState (true, ModalCallbackFunction::create (
                [safe=Component::SafePointer<ImportWindow>(this),definitions,recordings](int answer)
                { if (safe && answer==1) safe->startExsLibrary (definitions,recordings); }), true);
            dialog->setVisible (true);
        });
    });
}

void ImportWindow::startExsLibrary (File definitions, File recordings)
{
    if (task) return;
    inventory = {}; instruments.clear (dontSendNotification); report = File();
    lastSource = File();
    results.setText ("Checking EXS definitions and source recordings. Complete presets will appear in the Instrument Library.", false);
    task = std::make_unique<Task>();
    auto* job = task.get(); job->kind = Task::Kind::exsBatch;
    job->worker = std::thread ([job,definitions,recordings,destination=catalog]
    {
        try { job->error = importExsLibrary (definitions, recordings, destination, job->progress, job->exs).getErrorMessage(); }
        catch (const std::exception& e) { job->error = String (e.what()); }
        job->done.store (true, std::memory_order_release);
    });
    refreshButtons(); startTimer (100);
}

void ImportWindow::chooseVerification(){
    if(task||!recordingFolder.isDirectory()||!definitionFolder.isDirectory())return;
    PopupMenu options;const auto safe=Component::SafePointer<ImportWindow>(this);
    options.addItem("Audition selected instrument (no reference WAV)",[safe]{if(safe)safe->startAuditionReview();});
    options.addItem("Advanced: compare with identical reference WAV",[safe]{if(safe)safe->chooseReferenceVerification();});
    options.showMenuAsync(PopupMenu::Options().withTargetComponent(&advancedRecovery));
}
void ImportWindow::startAuditionReview(){
    if(task)return;
    const auto* item=selected();
    if(!inventory.complete||!inventory.recoverySources||!item||!item->managedRecovery){
        status.setText("Analyze Library, then select the instrument to review.",dontSendNotification);return;
    }
    if(item->pendingRaw.empty()){
        status.setText(canConvert(item->compatibility,true)
            ?"No additional raw approval required. Review the compatibility report and approve any partial mappings."
            :"No matched unresolved raw recordings to review. Check missing samples and definition issues.",dontSendNotification);
        return;
    }
    auto review=std::make_shared<recovery::AuditionReview>();
    review->roots=inventory.recoverySources;review->definition=item->source;
    review->destination=recoveryDirectory();review->recordings=item->pendingRaw;
    task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::auditionProbe;job->audition=review;
    job->worker=std::thread([job,review]{
        job->error=recovery::prepareAudition(*review,job->progress.cancelled).getErrorMessage();
        job->done.store(true,std::memory_order_release);
    });refreshButtons();startTimer(100);
}
void ImportWindow::showAuditionChoices(std::shared_ptr<recovery::AuditionReview> review){
    if(task||!review||review->choices.empty())return;
    StringArray layouts;
    for(const auto& choice:review->choices){
        const auto& f=choice.format;
        layouts.add(String(int(f.bits))+"-bit "+(f.channels==2?"stereo":"mono")+
            (f.bigEndian?" big-endian":" little-endian")+" | signal score "+String(choice.score,3));
    }
    StringArray rateNames{"44100 Hz","48000 Hz","32000 Hz","22050 Hz","88200 Hz","96000 Hz"};
    auto* dialog=new AlertWindow("Review original recordings",
        "Studio screened all "+String(int(review->recordings.size()))+" matched raw recordings. Choices are ranked by signal continuity, not proven formats. Sample rate cannot be established from headerless PCM alone. Choose a candidate and listen for correct pitch, speed, tone and channels. No reference WAV is required.",
        MessageBoxIconType::InfoIcon,this);
    dialog->addComboBox("layout",layouts,"Candidate layout");
    dialog->getComboBoxComponent("layout")->setSelectedId(1,dontSendNotification);
    dialog->addComboBox("rate",rateNames,"Playback sample rate (unverified)");
    dialog->getComboBoxComponent("rate")->setSelectedId(1,dontSendNotification);
    dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));dialog->addButton("Audition candidate",1);
    dialog->enterModalState(true,ModalCallbackFunction::create(
        [safe=Component::SafePointer<ImportWindow>(this),window=Component::SafePointer<AlertWindow>(dialog),review](int answer){
            if(!safe||!window||answer!=1)return;
            constexpr std::array<unsigned,6> rates{{44100,48000,32000,22050,88200,96000}};
            const auto choice=window->getComboBoxComponent("layout")->getSelectedId()-1;
            const auto rate=window->getComboBoxComponent("rate")->getSelectedId()-1;
            if(isPositiveAndBelow(rate,int(rates.size())))safe->startAuditionPreview(review,choice,rates[std::size_t(rate)]);
        }),true);dialog->setVisible(true);
}
void ImportWindow::startAuditionPreview(std::shared_ptr<recovery::AuditionReview> review,int choice,unsigned rate){
    if(task||!review)return;
    task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::auditionPreview;job->audition=review;
    job->worker=std::thread([job,review,choice,rate]{
        job->error=recovery::previewAudition(*review,choice,rate,job->progress.cancelled).getErrorMessage();
        job->done.store(true,std::memory_order_release);
    });refreshButtons();startTimer(100);
}
void ImportWindow::showAuditionApproval(std::shared_ptr<recovery::AuditionReview> review){
    if(task||!review)return;
    if(!review->preview.startAsProcess()){
        status.setText("Could not open the temporary audition in the system audio player. No approval saved.",dontSendNotification);
        return;
    }
    auto* dialog=new AlertWindow("Confirm audition",
        "Listen to the temporary, reduced-level WAV in your system audio player. Excerpts:\n"+review->previewNames+
        "\nOnly approve if the audio, pitch, speed and channels sound correct. The layout will be recorded for the "+
        String(int(review->recordings.size()))+" exact matched recordings that passed screening. This is representative audition evidence, NOT independent verification. Original files remain unchanged.",
        MessageBoxIconType::WarningIcon,this);
    dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));dialog->addButton("Try another format",2);
    dialog->addButton("Approve audition",1);
    dialog->enterModalState(true,ModalCallbackFunction::create(
        [safe=Component::SafePointer<ImportWindow>(this),review](int answer){
            if(!safe)return;
            if(answer==1)safe->startAuditionSave(review);
            else if(answer==2)safe->showAuditionChoices(review);
        }),true);dialog->setVisible(true);
}
void ImportWindow::startAuditionSave(std::shared_ptr<recovery::AuditionReview> review){
    if(task||!review)return;
    task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::auditionSave;job->audition=review;
    job->worker=std::thread([job,review]{
        job->error=recovery::saveAudition(*review,job->progress.cancelled).getErrorMessage();
        job->done.store(true,std::memory_order_release);
    });refreshButtons();startTimer(100);
}

void ImportWindow::chooseReferenceVerification(){
    if(task||!recordingFolder.isDirectory()||!definitionFolder.isDirectory())return;
    choosePath("Select representative original .audio recording",false,[this](File raw){
        if(!recovery::inside(recordingFolder,raw)||!raw.hasFileExtension("audio")){
            status.setText("Select an .audio recording within the selected sample folder.",dontSendNotification);return;}
        choosePath("Select independently known identical reference WAV",false,[this,raw](File wav){
            auto* dialog=new AlertWindow("Verify a recording family",
                "Only use an independently confirmed identical reference WAV. Studio compares every PCM byte. One sample cannot prove a family; enter independent evidence establishing the exact suffix and layout for this release.",MessageBoxIconType::WarningIcon,this);
            dialog->addTextEditor("suffix","","Exact verified filename suffix (before .audio)");
            dialog->addTextEditor("evidence","","Independent family/scope evidence");
            dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));dialog->addButton("Verify and save rule",1);
            dialog->enterModalState(true,ModalCallbackFunction::create([safe=Component::SafePointer<ImportWindow>(this),window=Component::SafePointer<AlertWindow>(dialog),raw,wav](int answer){
                if(safe&&window&&answer==1)safe->startVerification(raw,wav,window->getTextEditorContents("suffix"),window->getTextEditorContents("evidence"));
            }),true);dialog->setVisible(true);
        });
    });
}
void ImportWindow::startVerification(const File& raw,const File& wav,String suffix,String evidence){
    if(task)return;task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::verify;
    recovery::Sources roots;roots.definitions=definitionFolder;roots.samples=recordingFolder;roots.profileID=selectedProfile;
    try{roots.definitions=recovery::localFile(std::filesystem::canonical(recovery::localPath(roots.definitions)));
        roots.samples=recovery::localFile(std::filesystem::canonical(recovery::localPath(roots.samples)));}
    catch(const std::exception& e){task.reset();status.setText(String(e.what()),dontSendNotification);return;}
    job->worker=std::thread([job,roots,raw,wav,suffix,evidence,destination=recoveryDirectory()]{
        auto r=recovery::verifyFamily(destination,roots,raw,wav,suffix,evidence,job->progress.cancelled);
        job->error=r.getErrorMessage();job->done.store(true,std::memory_order_release);
    });refreshButtons();startTimer(100);
}
void ImportWindow::chooseNativeGpo()
{
    if(task||chooser)return;
    const auto safe=Component::SafePointer<ImportWindow>(this);
    auto* dialog=new AlertWindow("Choose native Garritan library",
        "Standalone GOS reads original WAVs directly and does not need a conversion JSON. GPO4, GPO5, Instant Orchestra, JABB, COMB, World and Harps use the existing verified conversion receipt workflow.",
        MessageBoxIconType::NoIcon,this);
    dialog->addButton("GOS — seven-program pilot",1);
    dialog->addButton("GPO4 / GPO5 / IO / JABB / COMB / World / Harps",2);
    dialog->addButton("GOS — full Standard bank",3);
    dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
    dialog->enterModalState(true,ModalCallbackFunction::create([safe](int answer){
        if(safe!=nullptr&&answer>0)safe->chooseNativeGpoSource(answer!=2,answer==1);
    }),true);
    dialog->setVisible(true);
}

void ImportWindow::chooseNativeGpoSource(bool gos,bool pilot)
{
    if(task||chooser)return;
    choosePath(gos?"Choose GOS installation root containing Banks and Instruments":"Choose GPO4, GPO5, IO, JABB, COMB, World or Harps installation root containing Banks and Instruments",true,[this,gos,pilot](File installation){
        const auto gosBank=installation.getChildFile("Banks/Standard/GOS.bank.xml");
        if(gos){
            if(!gosBank.existsAsFile()||!installation.getChildFile("Instruments").isDirectory()){
                status.setText("GOS source folder not recognized — no conversion started.",dontSendNotification);
                results.setText("Selected: "+installation.getFullPathName()
                    +"\nExpected bank: "+gosBank.getFullPathName()
                    +"\nBanks/Standard/GOS.bank.xml and Instruments must be present under the selected folder."
                    +"\nChoose the parent installation folder, not GOS_Samples, Banks, or Instruments. GOS does not need a JSON receipt.",false);
                return;
            }
            choosePath("Choose original GOS_Samples folder (WAV hierarchy)",true,[this,installation,pilot](File wavs){
                choosePath("Choose separate GOS native review output parent",true,[this,installation,wavs,pilot](File output){
                    const auto safe=Component::SafePointer<ImportWindow>(this);
                    auto* dialog=new AlertWindow(pilot?"GOS4.5 — representative instrument pilot":"GOS4.6 — full Standard bank review",
                        String(pilot?"Convert seven registered test programs (both violin trills included). ":"Convert every distinct registered Standard bank program. This may take considerable time. ")+"Original recordings will be verified directly. This creates review presets only, not a registered library. "
                        "Unsupported mappings may be blocked; review candidates can have documented approximations. Original files remain unchanged.",
                        MessageBoxIconType::NoIcon);
                    dialog->addButton(pilot?"Generate pilot review presets":"Generate full review presets",1);
                    dialog->addButton("Strict mappings only",2);
                    dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
                    dialog->enterModalState(true,ModalCallbackFunction::create([safe,installation,wavs,output,pilot](int result){
                        if(safe!=nullptr&&result>0)safe->startNativeGpo(installation,wavs,File(),output,result==1,true,pilot);
                    }),true);
                    dialog->setVisible(true);
                });
            });
            return;
        }
        if(gosBank.existsAsFile()){
            status.setText("Standalone GOS detected — select the GOS pilot instead.",dontSendNotification);
            results.setText("This installation contains GOS.bank.xml. Use the GOS pilot choice; no GPO conversion JSON is required.",false);
            return;
        }
        choosePath("Choose converted WAV folder (full original hierarchy)",true,[this,installation](File wavs){
            choosePath("Choose full JABB/IO/COMB/WORLD/HARPS conversion JSON (other receipts alongside), GPO4 JSON or GPO5 aggregate",false,[this,installation,wavs](File conversionReport){
                choosePath("Choose separate native translation review output parent",true,[this,installation,wavs,conversionReport](File output){
                    const auto safe=Component::SafePointer<ImportWindow>(this);
                    auto* dialog=new AlertWindow("Garritan Standard native translation",
                        "Original definitions and WAV files are read-only. All candidates remain outside the registered library. "
                        "The strict mode blocks unsupported programming; review mode permits documented approximations, never omitted regions or missing recordings. "
                        "Neither mode certifies ARIA fidelity.",MessageBoxIconType::NoIcon);
                    dialog->addButton("Generate review candidates",1);
                    dialog->addButton("Strict mappings only",2);
                    dialog->addButton("Concert piano envelope review",3);
                    dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
                    dialog->enterModalState(true,ModalCallbackFunction::create([safe,installation,wavs,conversionReport,output](int result){
                        if(safe!=nullptr&&result>0)safe->startNativeGpo(installation,wavs,conversionReport,output,result!=2,false,false,result==3);
                    }),true);
                });
            });
        });
    });
}

void ImportWindow::chooseNativeAssembly()
{
    if(task||chooser)return;
    choosePath("Choose the successful review's Translation Report.xml",false,[this](File selectedReport){
        String description;
        bool isGos=false;
        const auto preflight=nativeLibrary::preflightReport(selectedReport,description,&isGos);
        if(preflight.failed()){
            status.setText("Review report rejected before assembly.",dontSendNotification);
            results.setText(preflight.getErrorMessage(),false);refreshButtons();return;
        }
        const auto review=selectedReport.getParentDirectory();
        status.setText("Review accepted. Choose the verified sample folder.",dontSendNotification);
        results.setText(description,false);
        choosePath(isGos?"Choose original GOS_Samples folder":"Choose recovered or converted WAV folder",true,[this,review,selectedReport,isGos](File wavs){
            const auto chooseDestination=[this,review,selectedReport,wavs](File conversion){
                choosePath("Choose a separate parent folder for the native library",true,[this,review,selectedReport,wavs,conversion](File destination){
                    if(task)return;
                    inventory={};instruments.clear(dontSendNotification);report=File();results.clear();
                    task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::nativeAssembly;
                    job->worker=std::thread([job,review,selectedReport,wavs,conversion,destination]{
                        const auto start=Time::getMillisecondCounterHiRes();
                        nativeLibrary::AssemblyResult summary;
                        const auto result=nativeLibrary::assembleSelected({review,selectedReport,wavs,conversion,destination},
                            job->progress.cancelled,job->progress.completed,summary);
                        job->error=result.getErrorMessage();
                        if(result.wasOk())
                        {
                            job->report=summary.root.getChildFile("Library.xml");
                            job->installed.add(summary.root.getFullPathName()
                                +"\n"+String(summary.programs)+" instruments | "+String(summary.regions)+" regions | "+String(summary.sourceRecordings)+" recording paths | "+String(summary.recordings)+" stored WAV files"
                                +"\nRecording pool: "+String(summary.after)+" bytes | Savings: "+String(summary.before-summary.after)+" bytes"
                                +"\nTotal library: "+String(summary.packageBytes)+" bytes"
                                +"\nElapsed: "+String((Time::getMillisecondCounterHiRes()-start)*.001,1)+" seconds"
                                +"\nRegister this folder using Add folder in Sample Library Manager.");
                        }
                        job->done.store(true,std::memory_order_release);
                    });
                    status.setText("Validating Standard review and recording inventory…",dontSendNotification);
                    refreshButtons();startTimer(100);
                });
            };
            if(isGos)chooseDestination(File());
            else choosePath("Choose the reviewed Sample Conversion JSON (IO / JABB / COMB / World / Harps: matching receipts alongside)",false,chooseDestination);
        });
    });
}

void ImportWindow::startNativeGpo(File installation,File wavs,File conversionReport,File output,bool candidates,bool gos,bool pilot,bool pianoEnvelopesOnly)
{
    if(task)return;
    // NL5 owns library registration; do not write into active catalog/content roots.
    if(!recovery::separateDestination(catalog,output)||!recovery::separateDestination(recoveryDirectory(),output)){
        status.setText("Choose an output folder outside Studio's registered content folders.",dontSendNotification);return;
    }
    inventory={};instruments.clear(dontSendNotification);report=File();results.clear();
    task=std::make_unique<Task>();auto* job=task.get();job->kind=Task::Kind::nativeGpo;
    job->worker=std::thread([job,installation,wavs,conversionReport,output,candidates,gos,pilot,pianoEnvelopesOnly]{
        nativegpo::Summary summary;
        const auto result=nativegpo::run({installation,wavs,conversionReport,output,gos,gos&&pilot,pianoEnvelopesOnly},candidates,
            job->progress.cancelled,job->progress.completed,job->progress.instrumentPercent,summary);
        job->report=summary.report;job->imported=summary.candidates;job->total=summary.programs;
        job->error=result.getErrorMessage();
        job->installed.add("Standard banks: "+String(summary.banks)+" | Programs: "+String(summary.programs)
            +"\nReview candidates: "+String(summary.candidates)+" | Blocked: "+String(summary.blocked)
            +" | Verified distinct WAVs: "+String(summary.verified)
            +"\nUnprocessed: "+String(summary.programs-summary.candidates-summary.blocked)
            +"\nOutput: "+summary.directory.getFullPathName()
            +(pianoEnvelopesOnly ? "\nOpen a reviewed preset separately to audition, or use the piano preset repair tool.": "\nReview the compatibility report before library assembly. No factory registration performed."));
        if(gos&&pilot&&summary.report.existsAsFile()){
            if(const auto report=XmlDocument::parse(summary.report)){
                if(const auto* rows=report->getChildByName("PROGRAMS")){
                    for(const auto* row:rows->getChildIterator()){
                        const auto name=row->getStringAttribute("name");
                        if(row->getStringAttribute("status")=="review-candidate")
                            job->installed.add(name+"\n"+summary.directory.getChildFile(row->getStringAttribute("preset")).getFullPathName());
                        else if(const auto* error=row->getChildByName("ERROR"))
                            job->installed.add(name+" — BLOCKED\n"+error->getAllSubText());
                    }
                }
            }
        }
        job->done.store(true,std::memory_order_release);
    });
    status.setText(pianoEnvelopesOnly?"Reviewing three GPO5 concert piano envelopes...":gos?(pilot?"Translating seven GOS4.5 pilot programs...":"Translating full GOS4.6 Standard bank..."):"Translating Garritan Standard bank programs...",dontSendNotification);
    refreshButtons();startTimer(100);
}

void ImportWindow::startScan (const File& source, bool build, const File& sampleRoot, bool recover)
{
    if (task || source == File()) return;
    if(garritanMode&&recover){
        if(!source.isDirectory()||!sampleRoot.isDirectory()||!recovery::separateDestination(source,recoveryDirectory())||
           !recovery::separateDestination(sampleRoot,recoveryDirectory())){
            status.setText("Select both source folders and a separate destination.",dontSendNotification);return;}
        if(recovery::separateDestination(source,profileSettings())&&recovery::separateDestination(sampleRoot,profileSettings()))
            recovery::saveLocations(profileSettings(),selectedProfile,{source,sampleRoot,recoveryDirectory()});
    }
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
    job->worker = std::thread ([job, source, sampleRoot, build, recover, reports, cache, destination = recoveryDirectory(), profileID=garritanMode?selectedProfile:String()]
    {
        try
        {
            job->inventory = build ? proposeSampleFolder (source, job->progress)
                                   : scan (source, job->progress, cache, sampleRoot, recover ? destination : File(),profileID);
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
                if (!batch&&selectedRow!=i)continue;
                if(!eligible(item)){if(batch)job->failures.add(item.instrument.name+": skipped — "+String(reviewStatus(item)));continue;}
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
                        job->installed.add (item.instrument.name + "\n" + details.loadFileAsString());
                    }
                }
                else if (! job->progress.cancelled.load())
                    job->failures.add (item.instrument.name + ": " + result.getErrorMessage());
                ++job->progress.completed;
            }
            if(job->inventory.recoverySources){
                const auto& roots=*job->inventory.recoverySources;
                const auto folder=recoveryDestination.getChildFile("Recovery Reports").getChildFile(roots.profileID);
                if(recovery::separateDestination(roots.definitions,recoveryDestination)&&recovery::separateDestination(roots.samples,recoveryDestination)
                   &&recovery::inside(recoveryDestination,folder)&&folder.createDirectory().wasOk()){
                    const auto path=folder.getNonexistentChildFile("Conversion report",".txt");
                    const auto summary=String("Library: ")+recovery::profile(roots.profileID).name+"\n"+String(job->imported)
                        +" installed, awaiting playback validation | "+String(job->failures.size())+" failed/skipped\n"
                        +(job->progress.cancelled.load()?String("Cancelled; published instruments retained.\n"):String())
                        +"\nInstalled\n"+job->installed.joinIntoString("\n\n")+"\nFailed or skipped\n"+job->failures.joinIntoString("\n");
                    if(path.replaceWithText(summary))job->report=path;
                }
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
        text = "Library: " + (inventory.recoverySources?String(recovery::profile(inventory.recoverySources->profileID).name):inventory.root.getFileName()) + "\nInstall destination: "
            + recoveryDirectory().getChildFile ("Recovered").getFullPathName() + "\n";
    if(inventory.recoverySources){
        const auto playable=std::count_if(inventory.definitions.begin(),inventory.definitions.end(),[](const auto& d){return canConvert(d.compatibility,true);});
        text<<String(inventory.discoveredDefinitions)<<" definitions | "<<String(int(playable))<<" conversion candidates | "
            <<String(inventory.sharedFragments)<<" shared include fragments\n"<<String(inventory.uniqueVerified)<<" verified | "<<String(inventory.auditionSupported)<<" audition-supported candidates | "
            <<String(inventory.unresolvedRecordings)<<" unresolved references | "<<String(inventory.missingDependencyPatches)<<" patches with missing includes | "
            <<String(inventory.unsupportedOpcodes)<<" distinct unsupported opcodes\n"
            <<"Estimated unique media: "<<File::descriptionOfSizeInBytes(inventory.uniqueRecordingBytes)
            <<" | repeated reference savings: "<<File::descriptionOfSizeInBytes(inventory.estimatedSharedSavings)<<"\n";
    }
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
        if(!item->pendingRaw.empty())text<<"\n"<<String(int(item->pendingRaw.size()))<<" matched raw recordings awaiting format review. Use Review Audio Format (no reference WAV required).\n";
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
            : task->kind == Task::Kind::nativeAssembly ? "Native library assembly checks and copies: "+completed
            : task->kind == Task::Kind::nativeGpo ? "Native translation: processed "+completed+" Standard programs"
             : task->kind == Task::Kind::exsBatch ? (task->progress.total.load() == 0 ? String ("Discovering EXS instruments...")
                : "EXS import: " + completed + " of " + String (task->progress.total.load())
                    + " | current " + String (task->progress.instrumentPercent.load()) + "%")
            : task->kind == Task::Kind::scan ? "Scanned " + completed + " entries"
            : task->kind == Task::Kind::relink ? "Checking relocated samples..."
            : task->kind == Task::Kind::verify ? "Comparing representative recordings..."
            : task->kind == Task::Kind::auditionProbe ? "Screening candidate PCM layouts..."
            : task->kind == Task::Kind::auditionPreview ? "Preparing representative audio audition..."
            : task->kind == Task::Kind::auditionSave ? "Checking source hashes and saving local approval..."
            : "Processed " + completed + " of " + String (task->total) + " instruments"
                + (task->progress.instrumentPercent.load() > 0
                    ? " | current " + String (task->progress.instrumentPercent.load()) + "%" : String()), dontSendNotification);
        return;
    }
    stopTimer();
    auto finished = std::move (task);
    const auto cancelled = finished->progress.cancelled.load();
    if(finished->kind==Task::Kind::auditionProbe||finished->kind==Task::Kind::auditionPreview||finished->kind==Task::Kind::auditionSave){
        refreshButtons();
        if(cancelled||finished->error.isNotEmpty()){
            status.setText(cancelled?"Audition cancelled; no new approval saved.":finished->error,dontSendNotification);
            return;
        }
        if(finished->kind==Task::Kind::auditionProbe){status.setText("Candidate layouts available.",dontSendNotification);showAuditionChoices(finished->audition);}
        else if(finished->kind==Task::Kind::auditionPreview){status.setText("Listen to the candidate before approval.",dontSendNotification);showAuditionApproval(finished->audition);}
        else{
            auditionReselect=finished->audition->definition;
            startScan(definitionFolder,false,recordingFolder,true);
        }
        return;
    }
    if (finished->kind == Task::Kind::exsBatch)
    {
        const auto& exs = finished->exs;
        report = exs.report;
        status.setText ((cancelled ? String ("Cancelled. ") : finished->error.isNotEmpty() ? String ("Stopped. ") : String ("EXS import finished. "))
            + String (exs.installed) + " installed, " + String (exs.reused) + " reused, "
            + String (exs.blocked) + " blocked.", dontSendNotification);
        results.setText (finished->error + "\n" + status.getText() + "\n"
            + "Unprocessed: " + String (finished->progress.total.load() - finished->progress.completed.load())
            + "\nPresets: " + exs.directory.getFullPathName() + "\nReport: " + report.getFullPathName()
            + "\nUse View Compatibility Report for per-instrument details. Browse Native Studio or All Instruments and select the EXS source.", false);
        if ((exs.installed || exs.reused) && onCatalogChanged) onCatalogChanged();
        refreshButtons(); return;
    }
    if(finished->kind==Task::Kind::nativeAssembly)
    {
        report=finished->report;
        status.setText(finished->error.isNotEmpty()?"Library assembly stopped.":"Portable library assembled.",dontSendNotification);
        results.setText(finished->error.isNotEmpty()?finished->error:finished->installed.joinIntoString("\n"),false);
        refreshButtons();return;
    }
    if(finished->kind==Task::Kind::nativeGpo){
        report=finished->report;
        status.setText(cancelled?"Translation cancelled; completed review results retained.":finished->error.isNotEmpty()?"Translation incomplete; review error.":"Native translation review finished.",dontSendNotification);
        results.setText(finished->error+"\n"+finished->installed.joinIntoString("\n"),false);refreshButtons();return;
    }
    if(finished->kind==Task::Kind::verify){
        const auto message=finished->error;invalidateRecovery();
        results.setText(message.isEmpty()?"Reference matched. Local format rule saved. Analyze the library again.":message,false);
        refreshButtons();return;
    }
    if (finished->kind != Task::Kind::relink) inventory = std::move (finished->inventory);
    if (finished->kind == Task::Kind::scan)
    {
        report = finished->report;
        showInventory();
        if(auditionReselect!=File()){
            for(std::size_t i=0;i<inventory.definitions.size();++i)if(inventory.definitions[i].source==auditionReselect){
                instruments.setSelectedId(int(i)+1,dontSendNotification);showSelection();break;
            }
            auditionReselect=File();
        }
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
    for (auto* button : { &choose, &recoverGarritan, &chooseInstrument, &builder, &relink, &contentFolder, &nativeGpo, &nativeAssembly, &exsLibrary }) button->setEnabled (! task);
    const bool ready=definitionFolder.isDirectory()&&recordingFolder.isDirectory();
    for(auto* b:{&chooseDefinitions,&chooseRecordings,&backToGeneral})b->setEnabled(!task);
    libraryProfile.setEnabled(!task);sameFolder.setEnabled(!task&&definitionFolder.isDirectory());
    analyzeLibrary.setEnabled(!task&&ready);advancedRecovery.setEnabled(!task&&ready);
    resume.setEnabled (!task&&(garritanMode?ready:lastSource!=File()));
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
