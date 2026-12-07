// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioObsidian.h"
#include "InstrumentWorkspace.h"
namespace studio::obsidian {
using namespace juce;
class Editor final : public NativeInstrumentEditor, private Timer, private MidiKeyboardState::Listener {
    struct SourcePanel : Component {
        Label name, gainLabel, panLabel;
        ToggleButton enabled{"Enabled"};
        Slider gain, pan;
        SourcePanel() {
            for(Component* c:std::array<Component*,6>{&name,&gainLabel,&panLabel,&enabled,&gain,&pan})addAndMakeVisible(c);
            gainLabel.setText("Gain",dontSendNotification);panLabel.setText("Pan",dontSendNotification);
            gain.setRange(0,1,.01);pan.setRange(-1,1,.01);
            for(auto* s:{&gain,&pan}){s->setSliderStyle(Slider::LinearHorizontal);s->setTextBoxStyle(Slider::TextBoxRight,false,60,22);}
            gain.setTooltip("Source balance, smoothed without retriggering voices");pan.setTooltip("Stereo position of this source");
        }
        void paint(Graphics& g) override {g.setColour(colours::canvas);g.fillRoundedRectangle(getLocalBounds().toFloat(),5);g.setColour(colours::divider);g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),5,1);}
        void resized() override {
            auto a=getLocalBounds().reduced(8);const int row=appearance.control(24,12);
            auto top=a.removeFromTop(row);enabled.setBounds(top.removeFromRight(appearance.span(96)));name.setBounds(top);
            for(auto pair:{std::pair<Label*,Slider*>{&gainLabel,&gain},{&panLabel,&pan}}){auto r=a.removeFromTop(row);pair.first->setBounds(r.removeFromLeft(appearance.span(44)));pair.second->setBounds(r);}
        }
    };
    Plugin& plugin;
    StudioLookAndFeel style;
    ComponentBoundsConstrainer limits;
    Label title,status,factoryLabel;
    ComboBox factory;
    TextButton load{"Open User Preset..."},save{"Save User Preset..."},audition{"Audition C3"},panic{"Panic"};
    TextButton importRecording{"Import Recording..."},grainSettings{"Grain Settings..."};
    struct RecordingView:Component{
        var origin;
        void paint(Graphics& g) override{
            g.setColour(colours::canvas);g.fillRoundedRectangle(getLocalBounds().toFloat(),5);
            auto b=getLocalBounds().reduced(6);g.setColour(colours::divider);
            const auto peaks=origin["peaks"];if(!peaks.isArray()||peaks.size()!=96)return;
            const float dx=float(b.getWidth())/96.f,cy=float(b.getCentreY());
            for(int i=0;i<96;++i){const float v=jlimit(0.f,1.f,float(peaks[i]));g.drawVerticalLine(int(b.getX()+dx*i),cy-v*b.getHeight()*.48f,cy+v*b.getHeight()*.48f);}
        }
    } waveform;
    Label recordingInfo;
    Viewport viewport;Component body;
    std::array<SourcePanel,maxSources> panels;
    std::array<int,maxSources> nodeIndexes{};int sourceCount=0;
    std::array<Label,8> labels;
    std::array<Slider,8> controls;
    ToggleButton evolutionEnabled{"Evolution Engine"}, tempoSync{"Tempo Sync"};
    Label durationLabel;
    Slider duration;
    static const char* parameterID(int i){return i==1?"obsidianMacroOffset":i==2?"obsidianTrim":evolutionParameterIDs[i-3];}
    void editEvolution(const char* key,var value){
        if(updating||pending)return;
        auto patch=plugin.getPatch().clone();
        if(!patch.isObject())return;
        auto* obj=patch.getDynamicObject();
        if(int(patch["version"])==1){
            var settings(new DynamicObject());
            auto* e=settings.getDynamicObject();
            e->setProperty("enabled",false);e->setProperty("sync",false);e->setProperty("seconds",60.0);
            e->setProperty("beats",64.0);e->setProperty("depth",.75);e->setProperty("phase",0.0);
            obj->setProperty("version",2);obj->setProperty("evolution",settings);
        }
        if(auto* e=patch["evolution"].getDynamicObject()){e->setProperty(key,value);result(plugin.editPatch(patch,false));}
    }
    MidiKeyboardState keys;MidiKeyboardComponent keyboard{keys,MidiKeyboardComponent::horizontalKeyboard};
    std::unique_ptr<FileChooser> chooser;
    unsigned seen=0;bool updating=false,pending=false,held=false;String error;
    void handleNoteOn(MidiKeyboardState*,int,int n,float v) override {plugin.preview(n,roundToInt(v*127));}
    void handleNoteOff(MidiKeyboardState*,int,int n,float) override {plugin.preview(n,0);}
    void result(Result r) {error=r.failed()?r.getErrorMessage():String();refresh();}
    void refresh() {
        const ScopedValueSetter<bool> scope(updating,true);
        seen=plugin.changeCount();
        title.setText("OBSIDIAN Z2.2  /  "+plugin.presetName()+(plugin.dirty()?" *":""),dontSendNotification);
        if(!pending)factory.setSelectedId(plugin.isUserPreset()?0:factoryPresetIndex(plugin.factoryID())+1,dontSendNotification);
        status.setText(error.isNotEmpty()?error:plugin.warning().isNotEmpty()?plugin.warning():"Z2: Motion, Evolution, Tension, Texture, Space and Intensity. * unsaved sound edits.",dontSendNotification);
        sourceCount=0;const auto nodes=plugin.getPatch()["nodes"];
        bool filterFound=false;
        if(nodes.isArray())for(int i=0;i<nodes.size();++i){const auto& node=nodes[i];
            if(node["type"].toString()=="source"&&sourceCount<maxSources){
                const int index=sourceCount++;nodeIndexes[index]=i;auto& panel=panels[index];
                panel.name.setText(node["name"].toString().isNotEmpty()?node["name"].toString():"Source "+String(index+1),dontSendNotification);
                const auto shape=node["field"]["shape"].toString();
                panel.name.setTooltip(shape.isNotEmpty()?"Evolution: "+shape+" · speed "+node["field"]["speed"].toString()+"× · "+node["source"]["layers"][0]["engine"].toString():node["source"]["layers"][0]["engine"].toString());
                panel.enabled.setToggleState(bool(node["enabled"]),dontSendNotification);
                panel.gain.setValue(double(node["gain"]),dontSendNotification);panel.pan.setValue(double(node["pan"]),dontSendNotification);
            }
            if(node["type"].toString()=="filter"&&!filterFound){controls[0].setValue(double(node["cutoff"]),dontSendNotification);filterFound=true;}
        }
        for(int i=0;i<maxSources;++i)panels[i].setVisible(i<sourceCount);
        const auto origin=plugin.getPatch()["audioOrigin"];waveform.origin=origin;waveform.repaint();
        const bool derived=origin.isObject();
        waveform.setVisible(derived);recordingInfo.setVisible(derived);
        if(derived){recordingInfo.setText(origin["file"].toString()+" · "+origin["method"].toString()+" · "+String(double(origin["durationSeconds"]),2)+" s",dontSendNotification);
            recordingInfo.setTooltip(origin["credit"].toString()+" | Prepared audio waveform; use the keyboard or Audition C3 to hear the instrument.");}
        bool granular=false;for(int i=0;i<sourceCount;++i)if(nodes[nodeIndexes[i]]["source"]["layers"][0]["engine"].toString()=="granular")granular=true;
        grainSettings.setEnabled(granular&&!pending);importRecording.setEnabled(!pending);
        controls[0].setEnabled(filterFound&&!pending);
        labels[0].setText("First filter / Hz",dontSendNotification);
        controls[0].setTooltip("Adjust the first filter only; other branches retain their designed cutoff.");
        const auto evo=plugin.getPatch()["evolution"];const bool enabled=bool(evo["enabled"]),sync=bool(evo["sync"]);
        evolutionEnabled.setToggleState(enabled,dontSendNotification);evolutionEnabled.setEnabled(!pending);
        tempoSync.setToggleState(sync,dontSendNotification);tempoSync.setEnabled(enabled&&!pending);
        durationLabel.setText(sync?"Cycle / beats":"Cycle / seconds",dontSendNotification);
        duration.setRange(sync?4:8,sync?256:120,1);
        duration.setValue(evo.isObject()?double(evo[sync?"beats":"seconds"]):(sync?64:60),dontSendNotification);
        duration.setEnabled(enabled&&!pending);
        for(int i=3;i<8;++i)controls[i].setEnabled(enabled&&!pending);
        for(int i=1;i<8;++i)if(!controls[i].isMouseButtonDown())
            if(auto p=plugin.getAutomatableParameterByID(parameterID(i)))controls[i].setValue(p->getCurrentValue(),dontSendNotification);
        factory.setEnabled(!pending);load.setEnabled(!pending);save.setEnabled(!pending);
        status.setTooltip(status.getText());
        resized();
    }
    void editSource(int panel,const char* key,var value){
        if(updating||pending||panel>=sourceCount)return;
        auto patch=plugin.getPatch().clone();patch["nodes"][nodeIndexes[panel]].getDynamicObject()->setProperty(key,value);
        result(plugin.editPatch(patch,false));
    }
    // Capture the requested action and revision, never re-read a ComboBox after an async refresh.
    void replace(std::function<void(Editor&)> action) {
        if(pending)return;
        if(!plugin.dirty()){action(*this);return;}
        pending=true;refresh();
        auto* prompt=new AlertWindow("Keep Obsidian edits?","Discard the current sound edits and load another sound?",MessageBoxIconType::QuestionIcon,this);
        prompt->addButton("Keep Editing",0,KeyPress(KeyPress::escapeKey),KeyPress(KeyPress::returnKey));prompt->addButton("Load Sound",1);
        prompt->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),revision=plugin.changeCount(),action=std::move(action)](int answer){
            if(!safe)return;safe->pending=false;
            if(answer==1){if(safe->plugin.changeCount()==revision)action(*safe);else safe->result(Result::fail("The sound changed while confirmation was open. Choose the sound again."));}
            safe->refresh();
        }),true);prompt->setVisible(true);
    }
    void chooseFactory(int index) {replace([index](Editor& e){e.result(e.plugin.selectFactory(index));});}
    void chooseFile(bool writing){
        chooser=std::make_unique<FileChooser>(writing?"Save Obsidian user preset":"Open Obsidian user preset",File::getSpecialLocation(File::userDocumentsDirectory),"*.obsidian");
        chooser->launchAsync((writing?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode)|FileBrowserComponent::canSelectFiles,
            [safe=SafePointer<Editor>(this),writing](const FileChooser& c){if(!safe||c.getResult()==File())return;const auto file=c.getResult();
                if(writing)safe->result(safe->plugin.savePreset(file.withFileExtension("obsidian")));
                else safe->replace([file](Editor& e){e.result(e.plugin.loadPreset(file));});
            });
    }
    static bool readDecimal(const String& text,double& value){
        try{auto str=text.trim().toStdString();size_t used=0;value=std::stod(str,&used);return used==str.size()&&std::isfinite(value);}catch(...){return false;}
    }
    void prepareRecording(const File& file){
        AudioInfo info;if(auto r=inspectAudio(file,info);r.failed()){result(r);return;}
        if(pending)return;pending=true;refresh();
        auto* dialog=new AlertWindow("Audio-derived instrument",
            file.getFileName()+" · "+String(info.seconds,2)+" s · "+String(info.rate,0)+" Hz.\nSelect up to "+String(info.maximumSeconds,3)+" s. Longer recordings can be imported in regions.",MessageBoxIconType::NoIcon,this);
        dialog->addComboBox("method",StringArray{"Granular — original audio","Wavetable — reference cycle","Additive — harmonic spectrum","Hybrid — all three"},"Synthesis method");
        dialog->addTextEditor("start","0","Start / seconds");
        dialog->addTextEditor("length",String(info.maximumSeconds,6),"Length / seconds");
        dialog->addTextEditor("pitch","110","Reference frequency / Hz (spectral modes)");
        dialog->addComboBox("channel",StringArray{"Mix to mono","Left channel","Right channel"},"Source channel");
        dialog->addComboBox("normalise",StringArray{"Normalise to 85%","Preserve amplitude"},"Level");
        dialog->addComboBox("reverse",StringArray{"Forward","Reverse"},"Direction");
        dialog->addComboBox("seam",StringArray{"No crossfade","5 ms loop crossfade"},"Loop preparation");
        dialog->addTextEditor("credit","","Source credit / URL");
        for(const auto* name:{"method","channel","normalise","reverse","seam"})dialog->getComboBoxComponent(name)->setSelectedId(1,dontSendNotification);
        dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));dialog->addButton("Create Instrument",1);
        dialog->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),window=SafePointer<AlertWindow>(dialog),file,revision=plugin.changeCount()](int answer){
            if(!safe)return;safe->pending=false;
            if(answer!=1||!window){safe->refresh();return;}
            if(safe->plugin.changeCount()!=revision){safe->result(Result::fail("Instrument changed while preparing audio. Try again."));return;}
            AudioImportOptions options;
            if(!readDecimal(window->getTextEditorContents("start"),options.startSeconds)||
               !readDecimal(window->getTextEditorContents("length"),options.durationSeconds)||
               !readDecimal(window->getTextEditorContents("pitch"),options.referenceHz)){
                safe->result(Result::fail("Enter valid numeric preparation settings."));return;}
            options.method=AudioMethod(window->getComboBoxComponent("method")->getSelectedId()-1);
            options.channel=AudioChannel(window->getComboBoxComponent("channel")->getSelectedId()-1);
            options.normalise=window->getComboBoxComponent("normalise")->getSelectedId()==1;
            options.reverse=window->getComboBoxComponent("reverse")->getSelectedId()==2;
            options.seam=window->getComboBoxComponent("seam")->getSelectedId()==2;options.credit=window->getTextEditorContents("credit");
            safe->replace([file,options](Editor& e){e.result(e.plugin.importAudio(file,options));});safe->refresh();
        }),true);dialog->setVisible(true);
    }
    void chooseRecording(){
        if(pending)return;
        chooser=std::make_unique<FileChooser>("Import recording into Obsidian",File::getSpecialLocation(File::userDocumentsDirectory),"*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a");
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe=SafePointer<Editor>(this)](const FileChooser& c){
            if(safe&&c.getResult()!=File())safe->prepareRecording(c.getResult());
        });
    }
    void editGrains(){
        if(pending)return;const auto nodes=plugin.getPatch()["nodes"];int index=-1;
        for(int i=0;i<nodes.size();++i)if(nodes[i]["type"].toString()=="source"&&nodes[i]["source"]["layers"][0]["engine"].toString()=="granular"){index=i;break;}
        if(index<0)return;
        constexpr std::array<int,7> ids{0,1,2,3,4,5,11};
        const auto values=nodes[index]["source"]["layers"][0]["granularPatch"]["values"];
        auto* dialog=new AlertWindow("Granular source",nodes[index]["name"].toString()+" — Apply prepares a new source snapshot.",MessageBoxIconType::NoIcon,this);
        const auto& meta=synth::catalog().parameters[int(synth::Family::granular)];
        for(int id:ids){const auto key=String(id);const auto v=values[Identifier(key)];dialog->addTextEditor(key,String(v.isVoid()?meta[id].initial:double(v),4),meta[id].name+" ("+String(meta[id].minimum)+"–"+String(meta[id].maximum)+")");}
        pending=true;refresh();dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));dialog->addButton("Apply",1);
        dialog->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),window=SafePointer<AlertWindow>(dialog),index,ids,revision=plugin.changeCount()](int answer){
            if(!safe)return;safe->pending=false;if(answer!=1||!window){safe->refresh();return;}
            if(safe->plugin.changeCount()!=revision){safe->result(Result::fail("Instrument changed; reopen grain settings."));return;}
            auto patch=safe->plugin.getPatch().clone();auto values=patch["nodes"][index]["source"]["layers"][0]["granularPatch"]["values"];
            const auto& meta=synth::catalog().parameters[int(synth::Family::granular)];
            if(!values.isObject()){safe->result(Result::fail("Missing granular parameters."));return;}
            for(int id:ids){double v=0;if(!readDecimal(window->getTextEditorContents(String(id)),v)||v<meta[id].minimum-.000001||v>meta[id].maximum+.000001){
                safe->result(Result::fail("Invalid "+meta[id].name));return;}
                values.getDynamicObject()->setProperty(Identifier(String(id)),v);}
            safe->result(safe->plugin.editPatch(patch,true));
        }),true);dialog->setVisible(true);
    }
    void timerCallback() override {
        if(seen!=plugin.changeCount())refresh();
        for(int i=1;i<8;++i)if(!controls[i].isMouseButtonDown())
            if(auto p=plugin.getAutomatableParameterByID(parameterID(i)))controls[i].setValue(p->getCurrentValue(),dontSendNotification);
    }
public:
    explicit Editor(Plugin& p):plugin(p){
        setName("Studio Obsidian Perform");setLookAndFeel(&style);limits.setSizeLimits(440,220,1600,1000);
        for(Component* c:std::array<Component*,10>{&title,&factoryLabel,&factory,&load,&save,&audition,&panic,&viewport,&keyboard,&status})addAndMakeVisible(c);
        viewport.setViewedComponent(&body,false);viewport.setScrollBarsShown(true,false);
        for(Component* c:std::array<Component*,4>{&importRecording,&grainSettings,&waveform,&recordingInfo})body.addAndMakeVisible(c);
        importRecording.onClick=[this]{chooseRecording();};grainSettings.onClick=[this]{editGrains();};
        importRecording.setTooltip("Prepare a new portable instrument from a selected recording region.");
        grainSettings.setTooltip("Edit the first granular source; changes apply together, not during typing.");
        factoryLabel.setText("Factory",dontSendNotification);factory.setTitle("Factory sound");factory.setTextWhenNothingSelected("Choose factory sound...");
        for(int i=0;i<factoryPresetCount();++i)factory.addItem(factoryPreset(i)["preset"]["name"].toString(),i+1);
        for(Component* c:std::array<Component*,4>{&evolutionEnabled,&tempoSync,&durationLabel,&duration})body.addAndMakeVisible(c);
        evolutionEnabled.onClick=[this]{editEvolution("enabled",evolutionEnabled.getToggleState());};
        tempoSync.onClick=[this]{editEvolution("sync",tempoSync.getToggleState());};
        duration.setSliderStyle(Slider::LinearHorizontal);duration.setTextBoxStyle(Slider::TextBoxRight,false,60,22);
        duration.onValueChange=[this]{editEvolution(tempoSync.getToggleState()?"beats":"seconds",duration.getValue());};
        factory.onChange=[this]{if(!updating&&!pending&&factory.getSelectedId()>0)chooseFactory(factory.getSelectedId()-1);};
        for(int i=0;i<maxSources;++i){body.addAndMakeVisible(panels[i]);
            panels[i].enabled.onClick=[this,i]{editSource(i,"enabled",panels[i].enabled.getToggleState());};
            panels[i].gain.onValueChange=[this,i]{editSource(i,"gain",panels[i].gain.getValue());};
            panels[i].pan.onValueChange=[this,i]{editSource(i,"pan",panels[i].pan.getValue());};
        }
        for(int i=0;i<8;++i){body.addAndMakeVisible(labels[i]);body.addAndMakeVisible(controls[i]);labels[i].setText(i==0?"Low-pass / Hz":i==1?"Motion":i==2?"Trim / dB":evolutionParameterNames[i-3],dontSendNotification);
            controls[i].setSliderStyle(Slider::RotaryHorizontalVerticalDrag);controls[i].setTextBoxStyle(Slider::TextBoxBelow,false,80,22);
            controls[i].setRange(i==0?40:i==2?-24:i==1?-1:0,i==0?18000:i==2?12:1,i==0?1:.01);controls[i].setTooltip(labels[i].getText());
            if(i==0)controls[i].setSkewFactorFromMidPoint(1800);
            controls[i].onValueChange=[this,i]{if(updating)return;
                if(i>0){if(auto p=plugin.getAutomatableParameterByID(parameterID(i)))p->setParameter(float(controls[i].getValue()),sendNotification);}
                else{auto patch=plugin.getPatch().clone();if(auto* nodes=patch["nodes"].getArray()){for(auto& node:*nodes)if(node["type"].toString()=="filter"){node.getDynamicObject()->setProperty("cutoff",controls[0].getValue());break;}result(plugin.editPatch(patch,false));}}
            };
        }
        load.onClick=[this]{chooseFile(false);};save.onClick=[this]{chooseFile(true);};
        audition.onClick=[this]{held=!held;plugin.preview(48,held?90:0);audition.setButtonText(held?"Release C3":"Audition C3");};
        panic.onClick=[this]{plugin.reset();keys.reset();held=false;audition.setButtonText("Audition C3");};
        keys.addListener(this);keyboard.setAvailableRange(24,108);keyboard.setLowestVisibleKey(36);
        setSize(820,420);refresh();startTimerHz(12);
    }
    ~Editor() override {if(held)plugin.preview(48,0);keys.reset();keys.removeListener(this);viewport.setViewedComponent(nullptr,false);setLookAndFeel(nullptr);}
    ComponentBoundsConstrainer* getBoundsConstrainer() override{return &limits;}
    bool allowWindowResizing() override{return true;}
    void appearanceChanged() override{style.refreshTheme();resized();repaint();}
    int minimumDockHeight() const override{return appearance.px(220);}
    String viewState() const override{return {};}
    void restoreView(const String&) override{}
    void paint(Graphics& g) override{g.fillAll(colours::panel);g.setColour(colours::action);g.fillRect(0,0,getWidth(),2);}
    void resized() override {
        auto a=getLocalBounds().reduced(8);const int row=appearance.control(26,12),gap=appearance.px(6);
        title.setFont(FontOptions(18));title.setBounds(a.removeFromTop(row));
        auto selector=a.removeFromTop(row);factoryLabel.setBounds(selector.removeFromLeft(appearance.span(55)));
        const int button= jmin(appearance.span(158),selector.getWidth()/3);save.setBounds(selector.removeFromRight(button).reduced(2,0));load.setBounds(selector.removeFromRight(button).reduced(2,0));factory.setBounds(selector.reduced(0,1));
        a.removeFromTop(gap);keyboard.setBounds(a.removeFromBottom(appearance.px(48)));a.removeFromBottom(gap);
        auto footer=a.removeFromBottom(row);panic.setBounds(footer.removeFromRight(appearance.span(65)));audition.setBounds(footer.removeFromRight(appearance.span(120)));status.setBounds(footer.reduced(0,1));
        viewport.setBounds(a);const int width=jmax(200,viewport.getWidth()-appearance.scrollbar());
        const bool columns=width>=appearance.px(620);const int panelHeight=3*appearance.control(24,12)+16;
        const int rows=columns?(sourceCount+1)/2:sourceCount;
        // Performance first: do not hide the Z2 macros behind the source mixer.
        int y=0;const int controlHeight=appearance.px(105)+row;
        auto toggles=Rectangle<int>(0,y,width,row);evolutionEnabled.setBounds(toggles.removeFromLeft(width/2));tempoSync.setBounds(toggles);
        y+=row;auto cycle=Rectangle<int>(0,y,width,row);durationLabel.setBounds(cycle.removeFromLeft(jmin(width/2,appearance.span(150))));duration.setBounds(cycle);
        y+=row+gap;
        auto audioRow=Rectangle<int>(0,y,width,row);
        importRecording.setBounds(audioRow.removeFromLeft(width/2).reduced(2,0));grainSettings.setBounds(audioRow.reduced(2,0));y+=row+gap;
        if(waveform.isVisible()){recordingInfo.setBounds(0,y,width,row);y+=row;waveform.setBounds(0,y,width,appearance.px(54));y+=appearance.px(54)+gap;}
        const int cols=width>=appearance.px(620)?4:2;
        constexpr std::array<int,8> order{1,3,4,5,6,7,0,2};
        for(int slot=0;slot<8;++slot){const int i=order[slot];auto cell=Rectangle<int>((slot%cols)*width/cols,y+(slot/cols)*controlHeight,width/cols,controlHeight);
            labels[i].setBounds(cell.removeFromTop(row));const int diameter=jmin(appearance.px(84),cell.getWidth()-8);
            controls[i].setBounds(cell.withSizeKeepingCentre(diameter,appearance.px(100)));}
        y+=((8+cols-1)/cols)*controlHeight+gap;
        for(int i=0;i<sourceCount;++i){int w=columns?(width-gap)/2:width;panels[i].setBounds(columns?(i%2)*(w+gap):0,y+(columns?i/2:i)*(panelHeight+gap),w,panelHeight);}
        const int h=y+rows*(panelHeight+gap)+gap;if(body.getWidth()!=width||body.getHeight()!=h)body.setSize(width,h);
    }
#if STUDIO_SPATIAL_TESTS
    bool verifyWorkflow(const File& userFile);
#endif
};
std::unique_ptr<tracktion::Plugin::EditorComponent> Plugin::createEditor(){return std::make_unique<Editor>(*this);}
#if STUDIO_SPATIAL_TESTS
bool Editor::verifyWorkflow(const File& userFile){
    auto pump=[&]{MessageManager::getInstance()->runDispatchLoopUntil(40);};
    const auto select=[&](int id){factory.setSelectedId(id,sendNotificationSync);};
    // Exercise the real UI while the plugin's audio consumer continues a held note.
    const auto audio=[&](int blocks){
        std::vector<float> samples; samples.reserve(blocks*256);
        AudioBuffer<float> buffer(2,256);
        tracktion::PluginRenderContext context(&buffer,0,256,nullptr,0,{},false,false,false,false);
        for(int i=0;i<blocks;++i){buffer.clear();plugin.applyToBuffer(context);
            for(int j=0;j<256;++j)samples.push_back(buffer.getSample(0,j));}
        return samples;
    };
    const auto audible=[](const auto& samples){float peak=0;for(float x:samples){if(!std::isfinite(x)||std::abs(x)>=1)return false;peak=jmax(peak,std::abs(x));}return peak>1e-5f;};
    auto r=plugin.selectFactory(0);if(r.failed())return false;refresh();plugin.reset();audio(1);
    plugin.preview(48,96);const auto bed=audio(96);if(!audible(bed))return false;
    select(2);const auto organic=audio(96);if(!audible(organic)||bed==organic||plugin.resourceSnapshot().activeVoices.value_or(0)==0)return false;
    if(plugin.factoryID()!="obsidian:z1:2"||plugin.isUserPreset()||plugin.dirty())return false;
    if(sourceCount!=2||panels[0].name.getText()!="Physical"||std::abs(panels[0].gain.getValue()-double(plugin.getPatch()["nodes"][0]["gain"]))>1e-6)return false;
    panels[0].gain.setValue(.31,sendNotificationSync);if(!plugin.dirty()||!title.getText().endsWith(" *"))return false;
    const auto before=JSON::toString(plugin.getPatch());select(1);pump();
    auto* prompt=dynamic_cast<AlertWindow*>(Component::getCurrentlyModalComponent());if(!pending||!prompt)return false;
    prompt->triggerButtonClick("Keep Editing");for(int i=0;i<8&&pending;++i)pump();
    if(pending||JSON::toString(plugin.getPatch())!=before||factory.getSelectedId()!=2)return false;
    select(1);pump();prompt=dynamic_cast<AlertWindow*>(Component::getCurrentlyModalComponent());if(!prompt)return false;
    prompt->triggerButtonClick("Load Sound");for(int i=0;i<8&&pending;++i)pump();
    if(pending||plugin.factoryID()!="obsidian:z1:1"||plugin.dirty())return false;
    for(int i=0;i<12;++i){select(i%2+1);if(plugin.factoryID()!=String("obsidian:z1:")+String(i%2+1)||!audible(audio(8)))return false;}
    if(plugin.savePreset(userFile).failed())return false;refresh();if(!plugin.isUserPreset()||factory.getSelectedId()!=0)return false;
    select(1);if(plugin.isUserPreset()||plugin.factoryID()!="obsidian:z1:1")return false;
    if(plugin.loadPreset(userFile).failed())return false;refresh();if(!plugin.isUserPreset())return false;
    controls[1].setValue(.5,sendNotificationSync);if(std::abs(plugin.getAutomatableParameterByID("obsidianMacroOffset")->getCurrentValue()-.5f)>.001f)return false;
    const auto halfMotion=audio(96);if(!audible(halfMotion))return false;
    controls[1].setValue(1,sendNotificationSync);if(std::abs(plugin.getAutomatableParameterByID("obsidianMacroOffset")->getCurrentValue()-1)>.001f)return false;
    const auto fullMotion=audio(96);if(!audible(fullMotion)||halfMotion==fullMotion)return false;
    controls[1].setValue(0,sendNotificationSync);
    plugin.preview(48,0);audio(1);
    const auto identity=plugin.factoryID();result(plugin.loadPreset(userFile.getSiblingFile("Unavailable.obsidian")));pump();
    if(error.isEmpty()||plugin.factoryID()!=identity)return false;
    select(3);if(plugin.factoryID()!="obsidian:z2:3"||!evolutionEnabled.getToggleState())return false;
    plugin.preview(48,96);if(!audible(audio(96)))return false;
    for(int i=3;i<8;++i){
        controls[i].setValue(.81,sendNotificationSync);
        if(std::abs(plugin.getAutomatableParameterByID(parameterID(i))->getCurrentValue()-.81f)>.001f)return false;
    }
    editEvolution("sync",true);
    duration.setValue(32,sendNotificationSync);
    if(!tempoSync.getToggleState()||int(plugin.getPatch()["evolution"]["beats"])!=32)return false;
    if(!audible(audio(96))||plugin.resourceSnapshot().activeVoices.value_or(0)==0)return false;
    editEvolution("enabled",false);if(evolutionEnabled.getToggleState()||controls[3].isEnabled())return false;
    plugin.preview(48,0);audio(1);
    return true;
}
bool verifyObsidianEditor(tracktion::Plugin::EditorComponent& c,const File& f){auto* e=dynamic_cast<Editor*>(&c);return e&&e->verifyWorkflow(f);}
#endif
}
