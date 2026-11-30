// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioSoundFont.h"
#include "SoundFontMemory.h"
#include "InstrumentWorkspace.h"
#include "StudioAuditionKeyboard.h"
namespace studio::soundfont
{
using namespace juce;
class Editor final : public NativeInstrumentEditor, private ListBoxModel, private Timer, private MidiKeyboardStateListener
{
public:
    explicit Editor(Plugin& p):plugin(p),list("SoundFont presets",this),keyboard(keys)
    {
        for(auto* c:std::initializer_list<Component*>{&open,&previous,&next,&load,&advanced,&panic,&search,&list,&heading,&status,&keyboard,&reverb,&chorus,&quality,&polyphony,&gain,&bend,&attack,&release,&filter,&relink,&outputMeter,&mappingPage,&mappingHint,&memory,&details,&retry})addAndMakeVisible(c);
        open.onClick=[this]
        {
            chooser=std::make_unique<FileChooser>("Open or relink SoundFont",File(),"*.sf2;*.sf3");
            chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe=SafePointer<Editor>(this)](const FileChooser& c)
            {if(safe && c.getResult()!=File())safe->plugin.open(c.getResult());});
        };
        relink.onClick=[this]
        {
            chooser=std::make_unique<FileChooser>("Relink the same SoundFont",File(),"*.sf2;*.sf3");
            chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe=SafePointer<Editor>(this)](const FileChooser& c)
            {if(safe && c.getResult()!=File()){auto d=safe->plugin.settings();safe->plugin.openPreset(c.getResult(),int(d.getProperty("bank")),int(d.getProperty("program")),d.getProperty("fingerprint").toString());}});
        };
        load.onClick=[this]{loadRow(list.getSelectedRow());};
        memory.setTooltip("Per-bank sample ceiling; capped by installed RAM, not a free-memory measurement. Enter a custom MiB value (128–4096) or choose Automatic.");
        memory.addItem("Automatic",1);memory.addItem("512 MiB",512);memory.addItem("1 GiB",1024);memory.addItem("2 GiB",2048);memory.addItem("4 GiB",4096);
        memory.setEditableText(true);
        memory.onChange=[this]
        {
            auto value=memory.getText().trim();int n=memory.getSelectedId();
            if(n==1)n=0;
            else if(n==0)
            {
                if(value.equalsIgnoreCase("Automatic"))n=0;
                else {if(value.endsWithIgnoreCase(" MiB"))value=value.dropLastCharacters(4).trim();if(value.isEmpty() || !value.containsOnly("0123456789")){syncMemory();return;}n=value.getIntValue();if(n<128 || n>4096){syncMemory();return;}}
            }
            plugin.setMemoryPreference(n);syncMemory();
        };
        syncMemory();
        retry.onClick=[this]{plugin.retryFailedLoad();};
        details.onClick=[this]
        {
            const auto message=plugin.status();
            AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"SoundFont details",
                message+"\n\nEffective per-bank limit: "+String(int(effectiveBudgetMiB(plugin.memoryPreference(),physicalMemoryMiB())))+
                " MiB. For a memory rejection, select a larger Memory budget (if RAM permits), then Retry. Other errors may require choosing a valid bank. A failed replacement retains the working sound. This limit is not measured free RAM.");
        };
        previous.onClick=[this]{step(-1);};next.onClick=[this]{step(1);};
        panic.onClick=[this]{plugin.reset();keys.allNotesOff(1);};
        search.setTextToShowWhenEmpty("Search name, bank or program",colours::secondary);search.onTextChange=[this]{refresh();};
        advanced.setClickingTogglesState(true);advanced.onClick=[this]{resized();};
        reverb.setButtonText("Internal reverb");chorus.setButtonText("Internal chorus");
        reverb.onClick=[this]{plugin.configure("reverb",reverb.getToggleState());};chorus.onClick=[this]{plugin.configure("chorus",chorus.getToggleState());};
        mappingPage.onClick=[this]{showMappings=!showMappings;resized();};
        mappingHint.setText("Additional source CCs (0 = off); original bank controller programming is retained.",dontSendNotification);
        quality.addItem("No interpolation",1);quality.addItem("Linear",2);quality.addItem("4th order",5);quality.addItem("7th order",8);
        quality.onChange=[this]{plugin.configure("interpolation",quality.getSelectedId()-1);};
        setup(attack,"Attack offset",-12000,12000,0,"attackOffset");setup(release,"Release offset",-12000,12000,0,"releaseOffset");setup(filter,"Filter offset",-12000,12000,0,"filterOffset");
        attack.setTooltip("SoundFont attack timecent offset. +1200 doubles time; 0 preserves the bank.");
        release.setTooltip("SoundFont release timecent offset. +1200 doubles time; 0 preserves the bank.");
        filter.setTooltip("SoundFont cutoff offset in cents. +1200 raises one octave; 0 preserves the bank.");
        setup(polyphony,"Polyphony",1,1024,128,"polyphony");setup(gain,"Engine gain",0,2,.2,"gain");setup(bend,"Bend semitones",0,96,2,"bendRange");
        constexpr const char* names[]{"Volume","Pan","Expression","Modulation","Reverb send","Chorus send"};
        for(size_t i=0;i<sliders.size();++i)
        {
            addAndMakeVisible(sliders[i]);sliders[i].setRange(0,127,1);sliders[i].setSliderStyle(Slider::LinearHorizontal);sliders[i].setTextBoxStyle(Slider::TextBoxRight,false,48,24);
            sliders[i].setName(names[i]);sliders[i].setTooltip(names[i]);
            labels[i].setText(names[i],dontSendNotification);addAndMakeVisible(labels[i]);
            sliders[i].onDragStart=[this,i]{plugin.controls[i]->parameterChangeGestureBegin();};
            sliders[i].onDragEnd=[this,i]{plugin.controls[i]->parameterChangeGestureEnd();};
            sliders[i].onValueChange=[this,i]{plugin.controls[i]->setParameter(float(sliders[i].getValue()),juce::sendNotification);};
        }
        constexpr const char* mappingKeys[]{"ccVolume","ccPan","ccExpression","ccModulation","ccReverb","ccChorus"};
        constexpr int mappingDefaults[]{7,10,11,1,91,93};
        for(size_t i=0;i<assignments.size();++i){addAndMakeVisible(assignments[i]);setup(assignments[i],names[i],0,119,mappingDefaults[i],mappingKeys[i]);}
        outputMeter.setTextToDisplay("Output");keys.addListener(this);keyboard.setAvailableRange(36,96);keyboard.setKeyWidth(18);setSize(800,460);appearanceChanged();startTimerHz(20);refresh();timerCallback();
    }
    ~Editor() override { keys.removeListener(this);plugin.reset(); }
    void setup(Slider& s,const char* name,double lo,double hi,double initial,const char* key)
    {
        s.setName(name);s.setTooltip(name);s.setRange(lo,hi,String(key)=="gain"?.01:1);s.setValue(initial);s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxRight,false,65,24);
        auto label=std::make_unique<Label>();label->setText(name,dontSendNotification);addAndMakeVisible(*label);advancedLabels.emplace_back(&s,std::move(label));
        s.onValueChange=[this,&s,key]{plugin.configure(key,s.getValue());};
    }
    void appearanceChanged() override
    {
        mappingHint.setFont(uiFont(13));for(auto& l:labels)l.setFont(uiFont(12));for(auto& l:advancedLabels)l.second->setFont(uiFont(12));heading.setFont(uiFont(15,Font::bold));status.setFont(uiFont(13));
        keyboard.refreshTheme();list.setRowHeight(appearance.control(28,14));resized();repaint();
    }
    bool allowWindowResizing() override { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }
    int minimumDockHeight() const override { return appearance.px(advanced.getToggleState()?360:310); }
    String viewState() const override { return advanced.getToggleState()?(showMappings?"midi":"advanced"):"perform"; }
    void restoreView(const String& s) override {showMappings=s=="midi";advanced.setToggleState(s=="advanced" || showMappings,dontSendNotification);resized();}
    void paint(Graphics& g) override {g.fillAll(colours::panel);}
    void resized() override
    {
        auto a=getLocalBounds().reduced(appearance.px(10));int h=appearance.control(28,12),gap=appearance.px(5);
        auto row=a.removeFromTop(h);open.setBounds(row.removeFromLeft(appearance.span(150)));relink.setBounds(row.removeFromLeft(appearance.span(65)));previous.setBounds(row.removeFromLeft(42));next.setBounds(row.removeFromLeft(42));advanced.setBounds(row.removeFromRight(appearance.span(100)));panic.setBounds(row.removeFromRight(appearance.span(65)));heading.setBounds(row);
        a.removeFromTop(gap);auto footer=a.removeFromTop(h);memory.setBounds(footer.removeFromLeft(appearance.span(140)));retry.setBounds(footer.removeFromRight(appearance.span(55)));details.setBounds(footer.removeFromRight(appearance.span(65)));outputMeter.setBounds(footer.removeFromRight(appearance.span(80)));status.setBounds(footer);a.removeFromTop(gap);keyboard.setBounds(a.removeFromBottom(appearance.px(48)));keyboard.setKeyWidth(jmax(10.0f,float(keyboard.getWidth())/36.0f));keyboard.setLowestVisibleKey(36);a.removeFromBottom(gap);
        bool adv=advanced.getToggleState();for(auto* c:std::initializer_list<Component*>{&reverb,&chorus,&quality,&polyphony,&gain,&bend,&attack,&release,&filter})c->setVisible(adv && !showMappings);
        for(auto& l:advancedLabels){const bool mapping=std::any_of(assignments.begin(),assignments.end(),[&](const auto& s){return &s==l.first;});l.second->setVisible(adv && mapping==showMappings);}
        for(auto& s:assignments)s.setVisible(adv && showMappings);mappingPage.setVisible(adv);mappingPage.setButtonText(showMappings?"Sound controls":"MIDI routes");mappingHint.setVisible(adv && showMappings);
        for(size_t i=0;i<sliders.size();++i){sliders[i].setVisible(!adv);labels[i].setVisible(!adv); }
        if(adv)
        {
            const auto place=[&](Slider& s,Rectangle<int> r){for(auto& l:advancedLabels)if(l.first==&s)l.second->setBounds(r.removeFromLeft(jmin(appearance.span(100),r.getWidth()/2)));s.setBounds(r);};
            if(showMappings)
            {
                auto group=a.removeFromBottom(3*h);mappingHint.setBounds(group.removeFromTop(h));
                for(size_t i=0;i<assignments.size();++i){auto cell=group.withTrimmedTop(int(i/3)*h).withHeight(h);cell.setX(group.getX()+int(i%3)*group.getWidth()/3);cell.setWidth(group.getWidth()/3);place(assignments[i],cell);}
            }
            else {
            auto all=a.removeFromBottom(3*h);auto env=all.removeFromRight(all.getWidth()/3);place(attack,env.removeFromTop(h));place(release,env.removeFromTop(h));place(filter,env.removeFromTop(h));auto r=all;auto l=r.removeFromLeft(r.getWidth()/2);reverb.setBounds(l.removeFromTop(h));chorus.setBounds(l.removeFromTop(h));quality.setBounds(l.removeFromTop(h));place(polyphony,r.removeFromTop(h));place(gain,r.removeFromTop(h));place(bend,r.removeFromTop(h));
            }
        }
        else
        {
            auto r=a.removeFromBottom(2*h);for(size_t i=0;i<6;++i){auto cell=r.withTrimmedTop(int(i/3)*h).withHeight(h);cell.setX(r.getX()+int(i%3)*r.getWidth()/3);cell.setWidth(r.getWidth()/3);labels[i].setBounds(cell.removeFromLeft(jmin(appearance.span(85),cell.getWidth()/2)));sliders[i].setBounds(cell);}
        }
        row=a.removeFromTop(h);load.setBounds(row.removeFromRight(appearance.span(75)));if(adv)mappingPage.setBounds(row.removeFromRight(appearance.span(105)));search.setBounds(row);a.removeFromTop(gap);list.setBounds(a);
    }
private:
    Plugin& plugin;TextButton open{"Open SoundFont"},previous{"<"},next{">"},load{"Load"},advanced{"Advanced"},panic{"Panic"};
    TextButton mappingPage{"MIDI routes"};Label mappingHint;bool showMappings=false;std::array<Slider,6> assignments;
    double meterLevel=0;ProgressBar outputMeter{meterLevel};
    TextButton relink{"Relink"},details{"Details"},retry{"Retry"};ComboBox memory;Slider attack,release,filter;
    TextEditor search;ListBox list;Label heading,status;MidiKeyboardState keys;ActivityMidiKeyboard keyboard;
    ToggleButton reverb,chorus;ComboBox quality;Slider polyphony,gain,bend;std::array<Slider,6> sliders;std::array<Label,6> labels;
    std::vector<std::pair<Slider*,std::unique_ptr<Label>>> advancedLabels;
    std::unique_ptr<FileChooser> chooser;std::vector<int> rows;unsigned revision=~0u;
    void syncMemory()
    {
        const int n=plugin.memoryPreference();
        if(n==0 || n==512 || n==1024 || n==2048 || n==4096)memory.setSelectedId(n?n:1,dontSendNotification);
        else memory.setText(String(n)+" MiB",dontSendNotification);
    }
    void refresh()
    {
        rows.clear();const auto query=search.getText();int i=0;
        for(const auto& p:plugin.presets()){if((String(p.name)+" "+String(p.bank)+" "+String(p.program)+(p.bank==128?" percussion":"")).containsIgnoreCase(query))rows.push_back(i);++i;}
        list.updateContent();list.repaint();
    }
    int getNumRows() override{return int(rows.size());}
    void paintListBoxItem(int row,Graphics& g,int w,int h,bool selected) override
    {
        if(!isPositiveAndBelow(row,int(rows.size())) || !isPositiveAndBelow(rows[size_t(row)],int(plugin.presets().size())))return;const auto& p=plugin.presets()[size_t(rows[size_t(row)])];
        if(selected)g.fillAll(colours::selected);g.setColour(colours::text);g.setFont(uiFont(15));
        const auto d=plugin.settings();bool active=plugin.soundingBank()==p.bank && plugin.soundingProgram()==p.program;
        g.drawFittedText((active?"* ":"  ")+String(p.name)+"   |   "+String(p.bank)+":"+String(p.program)+(p.bank==128?"   Percussion":""),4,0,w-8,h,Justification::centredLeft,1);
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent&) override{loadRow(row);}
    void returnKeyPressed(int row) override{loadRow(row);}
    void loadRow(int row)
    {
        // A publication can change the catalog before this editor's next tick.
        // Reject stale rows until the timer refreshes them. Do not rebuild the
        // ListBox from inside one of its row component's mouse callbacks.
        if(revision!=plugin.revision())return;
        if(isPositiveAndBelow(row,int(rows.size())) && isPositiveAndBelow(rows[size_t(row)],int(plugin.presets().size())))
        {const auto p=plugin.presets()[size_t(rows[size_t(row)])];plugin.select(p.bank,p.program);}
    }
    void step(int delta)
    {
        auto d=plugin.settings();const auto& p=plugin.presets();for(size_t i=0;i<p.size();++i)if(p[i].bank==plugin.soundingBank() && p[i].program==plugin.soundingProgram()){int n=jlimit(0,int(p.size())-1,int(i)+delta);plugin.select(p[size_t(n)].bank,p[size_t(n)].program);break;}
    }
    void handleNoteOn(MidiKeyboardState*,int,int n,float v) override{plugin.preview(n,jlimit(1,127,roundToInt(v*127)));}
    void handleNoteOff(MidiKeyboardState*,int,int n,float) override{plugin.preview(n,0);}
    void timerCallback() override
    {
        if(revision!=plugin.revision())
        {
            revision=plugin.revision();refresh();auto d=plugin.settings();String name;
            for(const auto& p:plugin.presets())if(p.bank==plugin.soundingBank() && p.program==plugin.soundingProgram())name=p.name;
            const auto bankFile=File(d.getProperty("path").toString());
            const auto shortBank=bankFile.getFileNameWithoutExtension().replaceCharacter('_',' ');
            heading.setText(name.isNotEmpty()?name+" | "+shortBank.substring(0,40):"Choose a SoundFont",dontSendNotification);heading.setTooltip(name+" | "+bankFile.getFullPathName());
            if(plugin.status()!="Loading SoundFont...")
            {
            reverb.setToggleState(bool(d.getProperty("reverb",false)),dontSendNotification);chorus.setToggleState(bool(d.getProperty("chorus",false)),dontSendNotification);
            quality.setSelectedId(int(d.getProperty("interpolation",4))+1,dontSendNotification);
            constexpr const char* mappingKeys[]{"ccVolume","ccPan","ccExpression","ccModulation","ccReverb","ccChorus"};constexpr int defaults[]{7,10,11,1,91,93};
            for(size_t i=0;i<assignments.size();++i)assignments[i].setValue(d.getProperty(mappingKeys[i],defaults[i]),dontSendNotification);
            polyphony.setValue(d.getProperty("polyphony",128),dontSendNotification);gain.setValue(d.getProperty("gain",.2),dontSendNotification);bend.setValue(d.getProperty("bendRange",2),dontSendNotification);
            attack.setValue(d.getProperty("attackOffset",0),dontSendNotification);release.setValue(d.getProperty("releaseOffset",0),dontSendNotification);filter.setValue(d.getProperty("filterOffset",0),dontSendNotification);
            }
            sliders[4].setEnabled(bool(d.getProperty("reverb",false)));sliders[5].setEnabled(bool(d.getProperty("chorus",false)));
        }
        for(size_t i=0;i<6;++i)if(!sliders[i].isMouseButtonDown())sliders[i].setValue(plugin.controls[i]->getCurrentValue(),dontSendNotification);
        meterLevel=jlimit(0.0,1.0,double(plugin.peak()));
        auto detail=plugin.status();const bool failed=plugin.canRetry();retry.setEnabled(failed);details.setEnabled(failed);
        if(detail.isEmpty())detail=String(plugin.voiceCount())+" voices | "+String(Decibels::gainToDecibels(plugin.peak(),-100.0f),1)+" dBFS | Est. "+String(double(plugin.resourceSnapshot().memoryBytes.value_or(0))/double(MiB),1)+" MiB";
        status.setText(detail,dontSendNotification);status.setTooltip(detail);
    }
};
std::unique_ptr<tracktion::Plugin::EditorComponent> Plugin::createEditor(){return std::make_unique<Editor>(*this);}
}
