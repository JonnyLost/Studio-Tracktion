// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioObsidian.h"
#include "InstrumentWorkspace.h"
namespace studio::obsidian {
using namespace juce;
class Editor final: public NativeInstrumentEditor, private Timer, private MidiKeyboardState::Listener {
    Plugin& plugin;
    StudioLookAndFeel style;
    ComponentBoundsConstrainer limits;
    Slider motion; Label motionLabel;
    Label title, status;
    ComboBox presets, source;
    TextButton save{"Save Preset"}, load{"Load Preset"}, audition{"Audition C3"}, panic{"Panic"};
    ToggleButton enabled{"Source enabled"};
    std::array<Slider,3> sliders;
    std::array<Label,3> labels;
    MidiKeyboardState keys;
    MidiKeyboardComponent keyboard{keys,MidiKeyboardComponent::horizontalKeyboard};
    std::unique_ptr<FileChooser> chooser;
    bool refreshing=false, held=false;
    unsigned revision=0;
    void handleNoteOn(MidiKeyboardState*,int,int n,float v) override {plugin.preview(n,roundToInt(v*127));}
    void handleNoteOff(MidiKeyboardState*,int,int n,float) override {plugin.preview(n,0);}
    void update(){
        refreshing=true;title.setText("OBSIDIAN  /  "+plugin.presetName()+(plugin.dirty()?" *":""),dontSendNotification);
        presets.setSelectedId(plugin.isUserPreset()?0:plugin.factoryID().fromLastOccurrenceOf(":",false,false).getIntValue(),dontSendNotification);
        status.setText(plugin.warning().isNotEmpty()?plugin.warning():"Play a note. Balance the sources, soften the filter, and shape their motion.",dontSendNotification);
        int selected=jmax(1,source.getSelectedId());source.clear();
        const auto nodes=plugin.getPatch()["nodes"];
        if(!nodes.isArray()||nodes.size()==0){source.clear();for(auto& slider:sliders)slider.setEnabled(false);enabled.setEnabled(false);revision=plugin.changeCount();refreshing=false;return;}
        for(auto& slider:sliders)slider.setEnabled(true);enabled.setEnabled(true);
        for(int i=0;i<nodes.size();++i) if(nodes[i]["type"].toString()=="source") source.addItem(nodes[i]["name"].toString().isEmpty()?"Source "+String(i+1):nodes[i]["name"].toString(),i+1);
        if(source.indexOfItemId(selected)<0)selected=source.getItemId(0);
        source.setSelectedId(selected,dontSendNotification);
        const auto n=nodes[selected-1];enabled.setToggleState(bool(n["enabled"]),dontSendNotification);
        sliders[0].setValue(double(n["gain"]),dontSendNotification);sliders[1].setValue(double(n["pan"]),dontSendNotification);
        for(const auto& node:*nodes.getArray())if(node["type"].toString()=="filter") {sliders[2].setValue(double(node["cutoff"]),dontSendNotification);break;}
        revision=plugin.changeCount();refreshing=false;
    }
    void change(int which){
        if(refreshing)return;
        auto patch=plugin.getPatch().clone();auto nodes=patch["nodes"];
        if(which==3) {for(auto& n:*nodes.getArray())if(n["type"].toString()=="filter")n.getDynamicObject()->setProperty("cutoff",sliders[2].getValue());}
        else {auto n=nodes[source.getSelectedId()-1];n.getDynamicObject()->setProperty(which==0?"enabled":which==1?"gain":"pan",which==0?var(enabled.getToggleState()):var(sliders[which-1].getValue()));}
        auto r=plugin.editPatch(patch,false);if(r.failed())status.setText(r.getErrorMessage(),dontSendNotification);
    }
    void file(bool writing,bool confirmed=false){
        if(!writing&&!confirmed&&plugin.dirty()){
            AlertWindow::showAsync(MessageBoxOptions().withIconType(AlertWindow::QuestionIcon).withTitle("Load user preset?").withMessage("Replace the current edited sound?").withButton("Load",1).withButton("Cancel",0),
                [safe=Component::SafePointer<Editor>(this)](int result){if(safe&&result==1)safe->file(false,true);});return;
        }
        chooser=std::make_unique<FileChooser>(writing?"Save Obsidian preset":"Load Obsidian preset",File::getSpecialLocation(File::userDocumentsDirectory),"*.obsidian");
        chooser->launchAsync((writing?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode)|FileBrowserComponent::canSelectFiles,
            [safe=Component::SafePointer<Editor>(this),writing](const FileChooser& c){if(!safe)return;auto f=c.getResult();if(f==File())return;
                auto r=writing?safe->plugin.savePreset(f.withFileExtension("obsidian")):safe->plugin.loadPreset(f);safe->update();if(r.failed())safe->status.setText(r.getErrorMessage(),dontSendNotification);});
    }
    void timerCallback() override {if(revision!=plugin.changeCount())update();if(auto parameter=plugin.getAutomatableParameterByID("obsidianMacroOffset"))motion.setValue(parameter->getCurrentValue(),dontSendNotification);}
public:
    explicit Editor(Plugin& p):plugin(p){
        setLookAndFeel(&style);limits.setSizeLimits(620,400,1600,1000);
        addAndMakeVisible(motion);addAndMakeVisible(motionLabel);motionLabel.setText("Motion",dontSendNotification);
        motion.setRange(0,1,.01);motion.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);motion.setTextBoxStyle(Slider::TextBoxBelow,false,100,24);
        motion.setTooltip("Native timbral motion offset. MIDI CC1 and pressure also shape the native sources.");
        motion.onValueChange=[this]{if(auto parameter=plugin.getAutomatableParameterByID("obsidianMacroOffset"))parameter->setParameter(float(motion.getValue()),sendNotification);};
        for(Component* c:std::array<Component*,11>{&title,&status,&presets,&source,&save,&load,&audition,&panic,&enabled,&keyboard,&labels[0]})addAndMakeVisible(c);
        for(int i=0;i<3;++i){addAndMakeVisible(labels[i]);addAndMakeVisible(sliders[i]);labels[i].setText(i==0?"Source gain":i==1?"Source pan":"Low-pass / Hz",dontSendNotification);
            sliders[i].setSliderStyle(Slider::RotaryHorizontalVerticalDrag);sliders[i].setTextBoxStyle(Slider::TextBoxBelow,false,100,24);
            sliders[i].setRange(i==2?40:i==1?-1:0,i==2?18000:1,i==2?1:.01);sliders[i].setTooltip(labels[i].getText());
            if(i==2)sliders[i].setSkewFactorFromMidPoint(1800);
            sliders[i].onDragEnd=[this,i]{change(i+1);};
            sliders[i].onValueChange=[this,i]{if(!sliders[i].isMouseButtonDown())change(i+1);};}
        presets.setTextWhenNothingSelected("Choose a factory sound...");
        presets.addItem("Evolving Dialogue Bed",1);presets.addItem("Organic Resonance",2);
        presets.onChange=[this]{
            const int choice=presets.getSelectedId()-1;
            if(!plugin.dirty()){plugin.selectFactory(choice);return;}
            AlertWindow::showAsync(MessageBoxOptions().withIconType(AlertWindow::QuestionIcon).withTitle("Load factory preset?").withMessage("Replace the current edited sound?").withButton("Load",1).withButton("Cancel",0),
                [safe=Component::SafePointer<Editor>(this),choice](int result){if(safe){if(result==1)safe->plugin.selectFactory(choice);safe->update();}});
        };
        source.onChange=[this]{update();};enabled.onClick=[this]{change(0);};save.onClick=[this]{file(true);};load.onClick=[this]{file(false);};
        audition.onClick=[this]{held=!held;plugin.preview(48,held?85:0);audition.setButtonText(held?"Release C3":"Audition C3");};
        panic.onClick=[this]{plugin.reset();keys.reset();held=false;audition.setButtonText("Audition C3");};
        setName("Studio Obsidian Perform");source.setTitle("Synthesis source");presets.setTitle("Factory preset");
        keys.addListener(this);setSize(760,420);update();startTimerHz(15);
    }
    ~Editor()override{if(held)plugin.preview(48,0);keys.reset();keys.removeListener(this);setLookAndFeel(nullptr);}
    ComponentBoundsConstrainer* getBoundsConstrainer() override{return &limits;}
    bool allowWindowResizing() override{return true;}
    void appearanceChanged()override{style.refreshTheme();resized();repaint();}
    int minimumDockHeight()const override{return appearance.px(400);}
    String viewState()const override{return {};}
    void restoreView(const String&)override{}
    void paint(Graphics& g)override{g.fillAll(colours::panel);g.setColour(colours::action);g.fillRect(0,0,getWidth(),3);}
    void resized()override{
        auto a=getLocalBounds().reduced(14);const int row=appearance.line(14,12);
        title.setFont(uiFont(20));title.setBounds(a.removeFromTop(row+10));
        auto top=a.removeFromTop(row);presets.setBounds(top.removeFromLeft(top.getWidth()/2).reduced(2));load.setBounds(top.removeFromLeft(top.getWidth()/2).reduced(2));save.setBounds(top.reduced(2));
        auto sel=a.removeFromTop(row);source.setBounds(sel.removeFromLeft(sel.getWidth()/2).reduced(2));enabled.setBounds(sel);
        keyboard.setBounds(a.removeFromBottom(64));status.setBounds(a.removeFromBottom(row*2));
        auto buttons=a.removeFromBottom(row);audition.setBounds(buttons.removeFromLeft(buttons.getWidth()/2).reduced(2));panic.setBounds(buttons.reduced(2));
        int width=a.getWidth()/4;for(int i=0;i<3;++i){auto col=a.removeFromLeft(width).reduced(6);labels[i].setBounds(col.removeFromTop(row));sliders[i].setBounds(col);}
        a=a.reduced(6);motionLabel.setBounds(a.removeFromTop(row));motion.setBounds(a);
    }
};
std::unique_ptr<tracktion::Plugin::EditorComponent> Plugin::createEditor(){return std::make_unique<Editor>(*this);}
}
