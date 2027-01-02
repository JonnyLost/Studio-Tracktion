// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioObsidian.h"
#include "AlchemyA1.h"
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
    // Original Obsidian surface: a live stereo signal display and a source field.
    struct SignalView final : Component {
        std::array<float,Plugin::scopeSize> left{},right{};
        void paint(Graphics& g) override {
            auto b=getLocalBounds().toFloat();g.setColour(Colour(0xff101821));g.fillRoundedRectangle(b,9);
            g.setColour(Colour(0xff324554));g.drawRoundedRectangle(b.reduced(.5f),9,1);
            g.setFont(FontOptions(13.f,Font::bold));g.setColour(Colour(0xffc4d9e9));
            g.drawText("LIVE SIGNAL",getLocalBounds().removeFromTop(24).reduced(12,0),Justification::centredLeft);
            auto trace=b.reduced(12);trace.removeFromTop(17);trace.removeFromBottom(12);
            if(trace.getHeight()<4)return;
            g.setColour(Colour(0xff243545));
            for(int i=0;i<=8;++i){float x=trace.getX()+trace.getWidth()*i/8;g.drawVerticalLine(int(x),trace.getY(),trace.getBottom());}
            for(int i=0;i<=4;++i){float y=trace.getY()+trace.getHeight()*i/4;g.drawHorizontalLine(int(y),trace.getX(),trace.getRight());}
            float peak=0;for(int i=0;i<Plugin::scopeSize;++i)peak=jmax(peak,std::abs(left[i]),std::abs(right[i]));
            // Fixed full-scale plus a modest display-only magnification for quiet instruments.
            const float scale=trace.getHeight()*.45f/jmax(.12f,peak);
            // Paint a restrained signal envelope under the actual output traces.
            Path envelope;envelope.startNewSubPath(trace.getX(),trace.getCentreY());
            for(int i=0;i<Plugin::scopeSize;++i){
                const float v=jmax(std::abs(left[i]),std::abs(right[i]));
                envelope.lineTo(trace.getX()+trace.getWidth()*i/(Plugin::scopeSize-1),trace.getCentreY()-v*scale);
            }
            for(int i=Plugin::scopeSize-1;i>=0;--i){
                const float v=jmax(std::abs(left[i]),std::abs(right[i]));
                envelope.lineTo(trace.getX()+trace.getWidth()*i/(Plugin::scopeSize-1),trace.getCentreY()+v*scale);
            }
            envelope.closeSubPath();g.setGradientFill(ColourGradient(Colour(0xff56d9cc).withAlpha(.22f),trace.getTopLeft(),Colour(0xff7967ce).withAlpha(.08f),trace.getBottomRight(),false));g.fillPath(envelope);
            for(int c=1;c>=0;--c){const auto& v=c==0?left:right;Path path;
                for(int i=0;i<Plugin::scopeSize;++i){const float x=trace.getX()+trace.getWidth()*i/(Plugin::scopeSize-1);
                    const float y=trace.getCentreY()-jlimit(-trace.getHeight()*.48f,trace.getHeight()*.48f,v[i]*scale);
                    if(i==0)path.startNewSubPath(x,y);else path.lineTo(x,y);}
                const auto ink=c==0?Colour(0xff91e3ff):Colour(0xffb2a2ff);
                g.setColour(ink.withAlpha(.14f));g.strokePath(path,PathStrokeType(5.f));
                g.setColour(ink.withAlpha(.9f));g.strokePath(path,PathStrokeType(1.5f));
            }
            g.setFont(FontOptions(11.f));g.setColour(Colour(0xff8faabf));
            g.drawText("L / R  |  "+String(Decibels::gainToDecibels(peak,-90.f),1)+" dBFS",getLocalBounds().removeFromBottom(20).reduced(12,0),Justification::centredRight);
        }
    } signal;
    struct BlendField final : Component, SettableTooltipClient {
        StringArray names;float x=.5f,y=.5f,amount=0;std::function<void(float,float)> moved;
        Rectangle<float> field() const {auto b=getLocalBounds().toFloat().reduced(14);b.removeFromTop(20);b.removeFromBottom(8);return b;}
        void paint(Graphics& g) override {
            auto b=getLocalBounds().toFloat();g.setColour(Colour(0xff141d29));g.fillRoundedRectangle(b,9);
            g.setColour(Colour(0xff35495c));g.drawRoundedRectangle(b.reduced(.5f),9,1);
            g.setFont(FontOptions(13.f,Font::bold));g.setColour(Colour(0xffc4d9e9));
            g.drawText("SOURCE BLEND",getLocalBounds().removeFromTop(24).reduced(12,0),Justification::centredLeft);
            auto a=field();if(a.getWidth()<10||a.getHeight()<10)return;
            g.setColour(Colour(0xff22384b));
            for(int i=0;i<=4;++i){float xx=a.getX()+a.getWidth()*i/4,yy=a.getY()+a.getHeight()*i/4;g.drawVerticalLine(int(xx),a.getY(),a.getBottom());g.drawHorizontalLine(int(yy),a.getX(),a.getRight());}
            const std::array<Colour,4> colours{Colour(0xff91e3ff),Colour(0xffc2a4ff),Colour(0xff77e0b5),Colour(0xffffbd83)};
            for(int i=0;i<names.size()&&i<4;++i){
                auto corner=Rectangle<int>(int(a.getX()),int(a.getY()),int(a.getWidth()/2),19);
                if(i%2)corner.translate(int(a.getWidth()/2),0);
                if(i>=2)corner.setY(int(a.getBottom())-19);
                if(names.size()==3&&i==2)corner.setCentre(int(a.getCentreX()),corner.getCentreY());
                g.setColour(colours[i]);g.setFont(FontOptions(12));g.drawFittedText(String("ABCD").substring(i,i+1)+"  "+names[i],corner,i%2?Justification::centredRight:Justification::centredLeft,1);
            }
            const Point<float> point(a.getX()+x*a.getWidth(),a.getY()+(names.size()==2?.5f:y)*a.getHeight());
            g.setColour(Colour(0xff82d8ff).withAlpha(amount>0?.18f:.06f));g.fillEllipse(point.x-18,point.y-18,36,36);
            g.setColour(Colour(0xff82d8ff).withAlpha(amount>0?1.f:.4f));g.drawEllipse(point.x-10,point.y-10,20,20,1.5f);g.fillEllipse(point.x-3,point.y-3,6,6);
        }
        void mouseDown(const MouseEvent& e) override{mouseDrag(e);}
        void mouseDrag(const MouseEvent& e) override {
            auto a=field();if(a.getWidth()<=0||a.getHeight()<=0||!moved)return;
            moved(jlimit(0.f,1.f,(e.position.x-a.getX())/a.getWidth()),names.size()==2?.5f:jlimit(0.f,1.f,(e.position.y-a.getY())/a.getHeight()));
        }
    } blendField;
    struct SceneField final : Component, SettableTooltipClient {
        std::array<bool,Plugin::sceneCount> occupied{};
        float x=.5f,y=.5f;bool active=false;
        std::function<void(float,float)> moved;
        Rectangle<float> field() const {auto a=getLocalBounds().toFloat().reduced(24);a.removeFromTop(18);a.removeFromBottom(3);return a;}
        void paint(Graphics& g) override {
            auto b=getLocalBounds().toFloat();g.setColour(Colour(0xff151c28));g.fillRoundedRectangle(b,9);
            g.setColour(Colour(0xff35495c));g.drawRoundedRectangle(b.reduced(.5f),9,1);
            g.setFont(FontOptions(13.f,Font::bold));g.setColour(Colour(0xffc4d9e9));
            g.drawText("SCENE MORPH",getLocalBounds().removeFromTop(24).reduced(12,0),Justification::centredLeft);
            auto a=field();if(a.getWidth()<20||a.getHeight()<20)return;
            g.setColour(Colour(0xff43536a));g.drawRoundedRectangle(a,6.f,1.f);
            for(int i=1;i<3;++i){const float xx=a.getX()+a.getWidth()*i/3;g.drawVerticalLine(int(xx),a.getY(),a.getBottom());}
            for(int i=0;i<Plugin::sceneCount;++i){
                Point<float> point(a.getX()+a.getWidth()*(i%4)/3.f,a.getY()+a.getHeight()*(i/4));
                auto ink=occupied[i]?Colour(0xff92e3d0):Colour(0xff687888);
                g.setColour(Colour(0xff182632));g.fillEllipse(point.x-13,point.y-13,26,26);
                g.setColour(ink);g.drawEllipse(point.x-13,point.y-13,26,26,1.5f);
                g.setFont(FontOptions(12.f,Font::bold));g.drawText(String(i+1),Rectangle<int>(int(point.x)-13,int(point.y)-13,26,26),Justification::centred);
            }
            if(active){const Point<float> point(a.getX()+x*a.getWidth(),a.getY()+y*a.getHeight());
                g.setColour(Colour(0xffbca2ff).withAlpha(.25f));g.fillEllipse(point.x-16,point.y-16,32,32);
                g.setColour(Colour(0xffd5baff));g.drawEllipse(point.x-9,point.y-9,18,18,2);g.fillEllipse(point.x-3,point.y-3,6,6);}
        }
        void mouseDown(const MouseEvent& e) override {mouseDrag(e);}
        void mouseDrag(const MouseEvent& e) override {
            auto a=field();if(a.getWidth()<=0||a.getHeight()<=0||!moved)return;
            moved(jlimit(0.f,1.f,(e.position.x-a.getX())/a.getWidth()),jlimit(0.f,1.f,(e.position.y-a.getY())/a.getHeight()));
        }
    } sceneField;
    TextButton simpleTab{"Perform"}, advancedTab{"Sources"}, modulationTab{"Modulation"};
    ComboBox sceneSlot, sourceSelect, parameterSelect;
    TextButton capture{"Capture"}, recall{"Recall"}, clearSceneButton{"Clear"}, applySource{"Apply"};
    Label sceneHelp, sourceHelp;
    Slider sourceValue;
    int page=0;String sceneIdentity;
    std::array<Label,3> blendLabels;
    std::array<Slider,3> blendSliders;
    unsigned scopeSeen=0;int scopeIdle=0;
    Plugin& plugin;
    StudioLookAndFeel style;
    ComponentBoundsConstrainer limits;
    Label title,status,factoryLabel;
    ComboBox factory;
    TextButton auditACP{"Alchemy Library..."},load{"Open Preset / ACP..."},save{"Save User Preset..."},audition{"Audition C3"},panic{"Panic"};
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
    void setPage(int p){
        page=jlimit(0,2,p);viewport.setViewPosition(0,0);refresh();
    }
    void refreshScene(){
        for(int i=0;i<Plugin::sceneCount;++i)sceneField.occupied[i]=plugin.hasScene(i);
        const int old=jlimit(1,Plugin::sceneCount,sceneSlot.getSelectedId());sceneSlot.clear(dontSendNotification);
        for(int i=0;i<Plugin::sceneCount;++i)sceneSlot.addItem("Scene "+String(i+1)+(plugin.hasScene(i)?" - saved":" - empty"),i+1);
        sceneSlot.setSelectedId(old,dontSendNotification);
        const bool valid=plugin.hasScene(old-1);recall.setEnabled(valid&&!pending);clearSceneButton.setEnabled(valid&&!pending);capture.setEnabled(!pending);
        sceneField.repaint();
    }
    void moveScene(float x,float y){
        if(pending||!plugin.morphScenes(x,y))return;
        sceneField.x=x;sceneField.y=y;sceneField.active=true;sceneField.repaint();
        timerCallback();
    }
    static constexpr std::array<const char*,8> fieldKeys{"speed","phase","gain","pan","tone","texture","tension","intensity"};
    static constexpr std::array<const char*,8> fieldNames{"Rate multiplier","Phase","Gain depth","Pan depth","Tone octaves","Texture depth","Tension depth","Intensity depth"};
    // Keep the original catalog IDs. The optional controls follow analog's 25 parameters.
    struct Extra {const char* name;const char* key;double low,high;};
    static constexpr Extra extras[]{
        {"Source tuning / st","tune",-98,98},{"Hard sync","sync",0,1},{"Initial phase","phase",0,1},
        {"Hold / seconds at 120 BPM","hold",0,10},{"Additive gain","additiveGain",0,1},{"Additive spread","spread",0,1},
        {"LFO 1 / Hz","lfo1Rate",.03,15},{"LFO 2 / Hz","lfo2Rate",.03,15},
        {"LFO 1 to pulse width","depth",-1,1},{"LFO 2 to cutoff","depth",-1,1},
        {"Mod wheel to pulse width","depth",-1,1},{"Envelope to cutoff","depth",-1,1}
    };
    static bool extended(const var& source){
        return bool(source["editableRoutes"])&&source["modulation"]["routes"].size()==4
            &&source["layers"][0]["analogPatch"]["sourceConfig"].isObject();
    }
    static var extraTarget(const var& source,int j){
        if(j<6)return source["layers"][0]["analogPatch"]["sourceConfig"];
        if(j<8)return source["modulation"];
        return source["modulation"]["routes"][j-8];
    }
    void configureSourceValue(){
        const ScopedValueSetter<bool> guard(updating,true);
        const int i=sourceSelect.getSelectedId()-1, id=parameterSelect.getSelectedId()-1;
        bool valid=i>=0&&i<sourceCount&&id>=0;
        if(valid){
            const auto node=plugin.getPatch()["nodes"][nodeIndexes[i]];
            if(page==2){
                valid=node["field"].isObject()&&id<int(fieldKeys.size());
                if(valid){const double lo=id==0?.125:id==4?-4:-1,hi=id==0?16:id==4?4:1;
                    sourceValue.setRange(lo,hi,.001);sourceValue.setValue(double(node["field"][fieldKeys[id]]),dontSendNotification);}
            }else if(id>=25&&extended(node["source"])){
                const int j=id-25;
                valid=j<int(std::size(extras));
                if(valid){
                    const auto& m=extras[j];
                    sourceValue.setRange(m.low,m.high,.001);
                    sourceValue.setValue(double(extraTarget(node["source"],j)[m.key]),dontSendNotification);
                }
            }else{
                const auto layer=node["source"]["layers"][0];const auto family=synth::parseFamily(layer["engine"].toString());
                const int f=int(family);valid=f>=0&&f<6;
                if(valid){const auto& meta=synth::catalog().parameters[f];valid=id<int(meta.size());
                    if(valid){const auto& m=meta[id];const auto stored=layer[synth::patchKey(family)]["values"][Identifier(String(id))];
                        const bool discrete=(f==0&&(id==0||id==1||id==23))||(f==1&&(id==0||id==29))||(f==5&&id==0)||(f==3&&id==28);
                        sourceValue.setRange(m.minimum,m.maximum,discrete?1:.001);sourceValue.setValue(stored.isVoid()?m.initial:double(stored),dontSendNotification);}
                }
            }
        }
        sourceValue.setEnabled(valid&&!pending);applySource.setEnabled(valid&&!pending);
    }
    void configureSourceParameters(){
        const ScopedValueSetter<bool> guard(updating,true);
        const int i=sourceSelect.getSelectedId()-1;const int previous=parameterSelect.getSelectedId();parameterSelect.clear(dontSendNotification);
        if(i>=0&&i<sourceCount){
            const auto node=plugin.getPatch()["nodes"][nodeIndexes[i]];
            if(page==2){
                if(node["field"].isObject())for(int j=0;j<int(fieldNames.size());++j)parameterSelect.addItem(fieldNames[j],j+1);
                sourceHelp.setText(node["field"].isObject()?"Evolution field: "+node["field"]["shape"].toString():"This source has no programmed Evolution field.",dontSendNotification);
            }else{
                const auto family=synth::parseFamily(node["source"]["layers"][0]["engine"].toString());const int f=int(family);
                if(f>=0&&f<6){const auto& meta=synth::catalog().parameters[f];for(int j=0;j<int(meta.size());++j)parameterSelect.addItem(meta[j].name,j+1);}
                if(extended(node["source"]))for(int j=0;j<int(std::size(extras));++j)
                    parameterSelect.addItem(extras[j].name,26+j);
                sourceHelp.setText("Native "+node["source"]["layers"][0]["engine"].toString()+" parameters - Apply commits the selected edit.",dontSendNotification);
            }
        }
        parameterSelect.setSelectedId(parameterSelect.getNumItems()>0?jlimit(1,parameterSelect.getNumItems(),previous):0,dontSendNotification);configureSourceValue();
    }
    void applySourceValue(){
        const int i=sourceSelect.getSelectedId()-1,id=parameterSelect.getSelectedId()-1;
        if(pending||!applySource.isEnabled()||i<0||i>=sourceCount||id<0)return;
        auto patch=plugin.getPatch().clone();auto node=patch["nodes"][nodeIndexes[i]];
        if(page==2){if(id>=int(fieldKeys.size())||!node["field"].isObject())return;
            node["field"].getDynamicObject()->setProperty(fieldKeys[id],sourceValue.getValue());
        }else if(id>=25&&extended(node["source"])){
            const int j=id-25;
            if(j>=int(std::size(extras)))return;
            auto target=extraTarget(node["source"],j);
            if(auto* o=target.getDynamicObject())o->setProperty(extras[j].key,sourceValue.getValue());
        }else{
            auto layer=node["source"]["layers"][0];const auto family=synth::parseFamily(layer["engine"].toString());
            auto* native=layer[synth::patchKey(family)].getDynamicObject();if(!native)return;
            if(!native->getProperty("values").isObject())native->setProperty("values",var(new DynamicObject()));
            native->getProperty("values").getDynamicObject()->setProperty(Identifier(String(id)),sourceValue.getValue());
        }
        result(plugin.editPatch(patch,page!=2));
    }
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
        title.setText("OBSIDIAN  /  "+plugin.presetName()+(plugin.dirty()?" *":""),dontSendNotification);
        if(!pending)factory.setSelectedId(plugin.isUserPreset()?0:factoryPresetIndex(plugin.factoryID())+1,dontSendNotification);
        status.setText(error.isNotEmpty()?error:plugin.warning().isNotEmpty()?plugin.warning():"Capture up to eight scenes; drag between them to morph.",dontSendNotification);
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
        blendField.names.clear();for(int i=0;i<sourceCount;++i)blendField.names.add(panels[i].name.getText());blendField.setEnabled(sourceCount>1&&!pending);blendField.repaint();
        for(auto& s:blendSliders)s.setEnabled(sourceCount>1&&!pending);blendSliders[1].setEnabled(sourceCount>2&&!pending);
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
        factory.setEnabled(!pending);load.setEnabled(!pending);save.setEnabled(!pending);auditACP.setEnabled(!pending);
        status.setTooltip(status.getText());
        const auto identity=plugin.factoryID()+"/"+plugin.presetName();if(identity!=sceneIdentity){sceneField.active=false;sceneIdentity=identity;}
        refreshScene();
        const int selected=sourceSelect.getSelectedId();sourceSelect.clear(dontSendNotification);
        for(int i=0;i<sourceCount;++i)sourceSelect.addItem(panels[i].name.getText(),i+1);
        sourceSelect.setSelectedId(sourceCount?jlimit(1,sourceCount,selected):0,dontSendNotification);
        configureSourceParameters();
        simpleTab.setToggleState(page==0,dontSendNotification);advancedTab.setToggleState(page==1,dontSendNotification);modulationTab.setToggleState(page==2,dontSendNotification);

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
        chooser=std::make_unique<FileChooser>(writing?"Save Obsidian user preset":"Open Obsidian user preset",File::getSpecialLocation(File::userDocumentsDirectory),writing?"*.obsidian":"*.obsidian;*.acp");
        chooser->launchAsync((writing?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode)|FileBrowserComponent::canSelectFiles,
            [safe=SafePointer<Editor>(this),writing](const FileChooser& c){if(!safe||c.getResult()==File())return;const auto file=c.getResult();
                if(writing)safe->result(safe->plugin.savePreset(file.withFileExtension("obsidian")));
                else if(file.hasFileExtension("acp"))safe->reviewAlchemy(file);
                else safe->replace([file](Editor& e){e.result(e.plugin.loadPreset(file));});
            });
    }
    void reviewAlchemy(const File& file,alchemyA1::Playback playback=alchemyA1::Playback::inventory){
        if(pending)return;var prepared;String report;
        if(!file.existsAsFile()||file.getSize()>2*1024*1024){result(Result::fail("Cannot read ACP"));return;}
        auto r=alchemyA1::translate(file.loadFileAsString(),file.getFileNameWithoutExtension(),prepared,report,playback,localSampleRoot());
        if(r.failed()){
            if(playback!=alchemyA1::Playback::inventory||!r.getErrorMessage().endsWith("external recording required")){
                result(r);return;
            }
            if(alchemy::registrationFile().existsAsFile()){
                auto* choice=new AlertWindow("Registered Alchemy recordings",
                    "Choose native playback. Estimate uses direct samples for mode 0 and grains for mode 1. You can override this for all recorded sources.",
                    MessageBoxIconType::InfoIcon,this);
                choice->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
                choice->addButton("Estimate",1); choice->addButton("Samples",2); choice->addButton("Grains",3);
                pending=true;refresh();
                choice->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),file](int answer){
                    if(!safe)return;
                    safe->pending=false;safe->refresh();
                    using Mode=alchemyA1::Playback;
                    if(answer)safe->reviewAlchemy(file,answer==1?Mode::library:answer==2?Mode::directLibrary:Mode::grainLibrary);
                }),true);choice->setVisible(true);return;
            }
            auto* prompt=new AlertWindow("Choose local playback",
                "Use Alchemy Library to register a folder tree. Legacy playback matches WAV or AIFF filenames in "+
                localSampleRoot().getFullPathName()+". The native preset stores references only. Choose an approximation for all sample zones.",
                MessageBoxIconType::InfoIcon,this);
            prompt->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
            prompt->addButton("Samples",1);prompt->addButton("Grains",2);
            pending=true;refresh();
            prompt->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),file](int answer){
                if(!safe)return;
                safe->pending=false;safe->refresh();
                if(answer)safe->reviewAlchemy(file,answer==1?alchemyA1::Playback::sample:alchemyA1::Playback::grains);
            }),true);prompt->setVisible(true);return;
        }
        pending=true;refresh();
        auto* prompt=new AlertWindow("Review Alchemy A8 import",report,MessageBoxIconType::InfoIcon,this);
        prompt->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));prompt->addButton("Import Native Sound",1);
        prompt->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),prepared,revision=plugin.changeCount()](int answer){
            if(!safe)return;safe->pending=false;
            if(answer==1){if(safe->plugin.changeCount()==revision)safe->replace([prepared](Editor& e){e.result(e.plugin.importAlchemy(prepared));});
                else safe->result(Result::fail("Sound changed during review. Open the ACP again."));}
            safe->refresh();
        }),true);prompt->setVisible(true);
    }
    void chooseAudit(){
        if(pending)return;
        chooser=std::make_unique<FileChooser>("Choose Alchemy preset folder",File::getSpecialLocation(File::userDocumentsDirectory));
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
            [safe=SafePointer<Editor>(this)](const FileChooser& c){
                if(!safe||!c.getResult().isDirectory())return;
                const auto folder=c.getResult();safe->pending=true;safe->error="Scanning ACP presets (read-only)…";safe->refresh();
                Thread::launch([safe,folder]{
                    auto audit=alchemyA1::auditFolder(folder,2048,false,alchemy::registrationFile().existsAsFile()
                        ? alchemyA1::Playback::library : alchemyA1::Playback::inventory);
                    MessageManager::callAsync([safe,audit=std::move(audit)]{
                        if(!safe)return;safe->pending=false;
                        safe->error="ACP audit: "+String(audit.inspected)+" examined, "+String(audit.candidates)+" reviewable, "+String(audit.blocked)+" blocked.";
                        safe->refresh();
                        safe->auditReport(audit);
                    });
                });
            });
    }
    void auditReport(const alchemyA1::AuditResult& audit){
        auto* prompt=new AlertWindow("Alchemy A8 compatibility audit",
            String(audit.inspected)+" examined · "+String(audit.candidates)+" reviewable · "+String(audit.blocked)+" blocked.\nNo changes made to the current instrument. Reviewable presets are approximations."+(audit.limited?"\nSafety limit reached.":""),
            MessageBoxIconType::InfoIcon,this);
        prompt->addButton("Close",0,KeyPress(KeyPress::escapeKey));prompt->addButton("Save Report…",1);
        prompt->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Editor>(this),report=audit.report](int answer){
            if(!safe||answer!=1)return;
            safe->chooser=std::make_unique<FileChooser>("Save Alchemy compatibility report",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Studio-Alchemy-A8-Audit.txt"),"*.txt");
            safe->chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
                [safe,report](const FileChooser& c){if(!safe||c.getResult()==File())return;
                    const auto f=c.getResult().withFileExtension("txt");
                    safe->error=f.replaceWithText(report)?"Saved ACP audit: "+f.getFullPathName():"Could not save ACP audit.";safe->refresh();});
        }),true);prompt->setVisible(true);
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
        if(signal.isShowing()){
            if(plugin.readScope(signal.left,signal.right,scopeSeen)){scopeIdle=0;signal.repaint();}
            else if(scopeIdle<8&&++scopeIdle==8){signal.left.fill(0);signal.right.fill(0);signal.repaint();}
        }
        for(int i=0;i<3;++i)if(auto p=plugin.getAutomatableParameterByID(blendParameterIDs[i]))blendSliders[i].setValue(p->getCurrentValue(),dontSendNotification);
        const float x=float(blendSliders[0].getValue()),y=float(blendSliders[1].getValue()),m=float(blendSliders[2].getValue());
        if(x!=blendField.x||y!=blendField.y||m!=blendField.amount){blendField.x=x;blendField.y=y;blendField.amount=m;blendField.repaint();}
        for(int i=1;i<8;++i)if(!controls[i].isMouseButtonDown())
            if(auto p=plugin.getAutomatableParameterByID(parameterID(i)))controls[i].setValue(p->getCurrentValue(),dontSendNotification);
    }
public:
    explicit Editor(Plugin& p):plugin(p){
        setName("Studio Obsidian Perform");setLookAndFeel(&style);limits.setSizeLimits(440,220,1600,1000);
        for(Component* c:std::array<Component*,11>{&title,&factoryLabel,&factory,&load,&save,&audition,&panic,&viewport,&keyboard,&status,&auditACP})addAndMakeVisible(c);
        viewport.setViewedComponent(&body,false);viewport.setScrollBarsShown(true,false);
        body.addAndMakeVisible(signal);body.addAndMakeVisible(blendField);
        for(Component* c:std::array<Component*,3>{&simpleTab,&advancedTab,&modulationTab})addAndMakeVisible(c);
        simpleTab.onClick=[this]{setPage(0);};advancedTab.onClick=[this]{setPage(1);};modulationTab.onClick=[this]{setPage(2);};
        for(Component* c:std::array<Component*,11>{&sceneField,&sceneSlot,&capture,&recall,&clearSceneButton,&sceneHelp,&sourceSelect,&parameterSelect,&sourceValue,&sourceHelp,&applySource})body.addAndMakeVisible(c);
        sceneHelp.setText("Capture current macros and source blend into the selected scene.",dontSendNotification);
        sceneField.setTooltip("Drag between captured scenes. Empty positions are ignored; no graph or audio is reloaded.");
        sceneField.moved=[this](float x,float y){moveScene(x,y);};
        sceneSlot.onChange=[this]{if(!updating)refreshScene();};
        capture.onClick=[this]{if(!pending)result(plugin.captureScene(sceneSlot.getSelectedId()-1));};
        recall.onClick=[this]{const int i=sceneSlot.getSelectedId()-1;if(plugin.hasScene(i))moveScene(float(i%4)/3.f,float(i/4));};
        clearSceneButton.onClick=[this]{if(!pending){sceneField.active=false;result(plugin.clearScene(sceneSlot.getSelectedId()-1));}};
        sourceSelect.onChange=[this]{if(!updating)configureSourceParameters();};
        parameterSelect.onChange=[this]{if(!updating)configureSourceValue();};
        sourceValue.setSliderStyle(Slider::LinearHorizontal);sourceValue.setTextBoxStyle(Slider::TextBoxRight,false,80,24);
        applySource.onClick=[this]{applySourceValue();};

        blendField.setTooltip("Drag to blend sources. Amount 0 bypasses the field; X and Y can also be automated.");
        for(int i=0;i<3;++i){body.addAndMakeVisible(blendLabels[i]);body.addAndMakeVisible(blendSliders[i]);
            blendLabels[i].setText(StringArray{"X","Y","Blend amount"}[i],dontSendNotification);
            auto& s=blendSliders[i];s.setRange(0,1,.001);s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxRight,false,52,20);
            s.setValue(blendDefaults[i],dontSendNotification);s.setTitle(blendLabels[i].getText());
            s.onValueChange=[this,i]{if(updating||pending)return;sceneField.active=false;sceneField.repaint();if(auto p=plugin.getAutomatableParameterByID(blendParameterIDs[i]))p->setParameter(float(blendSliders[i].getValue()),sendNotification);};
        }
        blendField.moved=[this](float x,float y){if(pending||sourceCount<2)return;
            blendSliders[0].setValue(x,sendNotificationSync);blendSliders[1].setValue(y,sendNotificationSync);
            if(blendSliders[2].getValue()==0)blendSliders[2].setValue(1,sendNotificationSync);
            blendField.x=x;blendField.y=y;blendField.amount=float(blendSliders[2].getValue());blendField.repaint();
        };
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
            controls[i].onValueChange=[this,i]{if(updating||pending)return;
                sceneField.active=false;sceneField.repaint();
                if(i>0){if(auto p=plugin.getAutomatableParameterByID(parameterID(i)))p->setParameter(float(controls[i].getValue()),sendNotification);}
                else{auto patch=plugin.getPatch().clone();if(auto* nodes=patch["nodes"].getArray()){for(auto& node:*nodes)if(node["type"].toString()=="filter"){node.getDynamicObject()->setProperty("cutoff",controls[0].getValue());break;}result(plugin.editPatch(patch,false));}}
            };
        }
        auditACP.onClick=[this]{
            PopupMenu menu;
            menu.addItem(1,"Import Alchemy Library...");
            menu.addItem(2,"Audit ACP Folder...");
            menu.addItem(3,"Convert / Resume ACP Folder...");
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&auditACP),[safe=SafePointer<Editor>(this)](int id){
                if(!safe)return;
                if(id==1)alchemy::showImporter();
                if(id==2)safe->chooseAudit();
                if(id==3)alchemy::showBatchImporter();
            });
        };load.onClick=[this]{chooseFile(false);};save.onClick=[this]{chooseFile(true);};
        audition.onClick=[this]{held=!held;plugin.preview(48,held?90:0);audition.setButtonText(held?"Release C3":"Audition C3");};
        panic.onClick=[this]{plugin.reset();keys.reset();held=false;audition.setButtonText("Audition C3");};
        keys.addListener(this);keyboard.setAvailableRange(24,108);keyboard.setLowestVisibleKey(36);
        setSize(1120,760);refresh();timerCallback();startTimerHz(20);
    }
    ~Editor() override {if(held)plugin.preview(48,0);keys.reset();keys.removeListener(this);viewport.setViewedComponent(nullptr,false);setLookAndFeel(nullptr);}
    ComponentBoundsConstrainer* getBoundsConstrainer() override{return &limits;}
    bool allowWindowResizing() override{return true;}
    void appearanceChanged() override{style.refreshTheme();resized();repaint();}
    int minimumDockHeight() const override{return appearance.px(220);}
    String viewState() const override{return String(page);}
    void restoreView(const String& stored) override{setPage(stored.getIntValue());}
    void paint(Graphics& g) override{g.fillAll(colours::panel);g.setColour(colours::action);g.fillRect(0,0,getWidth(),2);}
    void resized() override {
        auto a=getLocalBounds().reduced(8);const int row=appearance.control(26,12),gap=appearance.px(6);
        keyboard.setKeyWidth(jmax(12.f,float(a.getWidth())/50.f));
        title.setFont(FontOptions(18));title.setBounds(a.removeFromTop(row));
        auto selector=a.removeFromTop(row);factoryLabel.setBounds(selector.removeFromLeft(appearance.span(55)));
        const int button= jmin(appearance.span(158),selector.getWidth()/3);save.setBounds(selector.removeFromRight(button).reduced(2,0));load.setBounds(selector.removeFromRight(button).reduced(2,0));factory.setBounds(selector.reduced(0,1));
        a.removeFromTop(gap);
        auto tabs=a.removeFromTop(row+4);
        auditACP.setBounds(tabs.removeFromRight(jmin(appearance.span(150),tabs.getWidth()/3)).reduced(2,1));
        const int tabWidth=jmin(appearance.span(130),tabs.getWidth()/3);
        for(auto* tab:{&simpleTab,&advancedTab,&modulationTab})tab->setBounds(tabs.removeFromLeft(tabWidth).reduced(2,1));
        a.removeFromTop(gap);keyboard.setBounds(a.removeFromBottom(appearance.px(48)));a.removeFromBottom(gap);
        auto footer=a.removeFromBottom(row);panic.setBounds(footer.removeFromRight(appearance.span(65)));audition.setBounds(footer.removeFromRight(appearance.span(120)));status.setBounds(footer.reduced(0,1));
        viewport.setBounds(a);const int width=jmax(200,viewport.getWidth()-appearance.scrollbar());
        const bool columns=width>=appearance.px(620);int y=0;
        const bool perform=page==0,sources=page==1,mod=page==2;
        signal.setVisible(perform);sceneField.setVisible(perform);blendField.setVisible(perform||sources);
        for(Component* c:std::array<Component*,5>{&sceneSlot,&capture,&recall,&clearSceneButton,&sceneHelp})c->setVisible(perform);
        for(Component* c:std::array<Component*,5>{&sourceSelect,&parameterSelect,&sourceValue,&sourceHelp,&applySource})c->setVisible(!perform);
        for(Component* c:std::array<Component*,4>{&evolutionEnabled,&tempoSync,&durationLabel,&duration})c->setVisible(perform||mod);
        for(Component* c:std::array<Component*,2>{&importRecording,&grainSettings})c->setVisible(sources);
        const bool derived=plugin.getPatch()["audioOrigin"].isObject();
        waveform.setVisible(sources&&derived);recordingInfo.setVisible(sources&&derived);
        const int visualHeight=appearance.px(182);
        if(perform){
            if(width>=appearance.px(900)){const int third=(width-2*gap)/3;
                signal.setBounds(0,y,third,visualHeight);sceneField.setBounds(third+gap,y,third,visualHeight);blendField.setBounds(2*(third+gap),y,width-2*(third+gap),visualHeight);y+=visualHeight+gap;
            }else if(columns){const int half=(width-gap)/2;signal.setBounds(0,y,half,visualHeight);sceneField.setBounds(half+gap,y,width-half-gap,visualHeight);y+=visualHeight+gap;
                blendField.setBounds(0,y,width,appearance.px(126));y+=appearance.px(126)+gap;
            }else{signal.setBounds(0,y,width,appearance.px(120));y+=appearance.px(120)+gap;sceneField.setBounds(0,y,width,visualHeight);y+=visualHeight+gap;blendField.setBounds(0,y,width,appearance.px(126));y+=appearance.px(126)+gap;}
            auto sr=Rectangle<int>(0,y,width,row+4);const int w=jmin(appearance.span(96),width/5);clearSceneButton.setBounds(sr.removeFromRight(w).reduced(2));recall.setBounds(sr.removeFromRight(w).reduced(2));capture.setBounds(sr.removeFromRight(w).reduced(2));sceneSlot.setBounds(sr.reduced(2));y+=row+4;
            sceneHelp.setBounds(0,y,width,row);y+=row+gap;
        }else if(sources){blendField.setBounds(0,y,width,visualHeight);y+=visualHeight+gap;}
        for(int i=0;i<3;++i){blendLabels[i].setVisible(perform||sources);blendSliders[i].setVisible(perform||sources);
            if(perform||sources){auto cell=Rectangle<int>(columns?i*width/3:0,y+(columns?0:i*row),columns?width/3:width,row).reduced(3,0);
                blendLabels[i].setBounds(cell.removeFromLeft(jmin(cell.getWidth()/2,appearance.span(i==2?100:24))));blendSliders[i].setBounds(cell);}}
        if(perform||sources)y+=(columns?row:3*row)+gap;
        if(perform||mod){
            auto toggles=Rectangle<int>(0,y,width,row);evolutionEnabled.setBounds(toggles.removeFromLeft(width/2));tempoSync.setBounds(toggles);
            y+=row;auto cycle=Rectangle<int>(0,y,width,row);durationLabel.setBounds(cycle.removeFromLeft(jmin(width/2,appearance.span(150))));duration.setBounds(cycle);y+=row+gap;}
        if(sources){auto audioRow=Rectangle<int>(0,y,width,row);importRecording.setBounds(audioRow.removeFromLeft(width/2).reduced(2,0));grainSettings.setBounds(audioRow.reduced(2,0));y+=row+gap;
            if(derived){recordingInfo.setBounds(0,y,width,row);y+=row;waveform.setBounds(0,y,width,appearance.px(54));y+=appearance.px(54)+gap;}}
        if(!perform){
            sourceHelp.setBounds(0,y,width,row);y+=row;
            auto selectRow=Rectangle<int>(0,y,width,row+4);sourceSelect.setBounds(selectRow.removeFromLeft(width/2).reduced(2,1));parameterSelect.setBounds(selectRow.reduced(2,1));y+=row+4;
            auto valueRow=Rectangle<int>(0,y,width,row+4);applySource.setBounds(valueRow.removeFromRight(appearance.span(90)).reduced(2));sourceValue.setBounds(valueRow.reduced(2));y+=row+4+gap;}
        const int cols=width>=appearance.px(900)?8:columns?4:2;
        const int controlHeight=appearance.px(104)+row;constexpr std::array<int,8> order{1,3,4,5,6,7,0,2};
        int slot=0;
        for(int i:order){const bool visible=perform||(sources&&(i==0||i==2))||(mod&&i!=0&&i!=2);labels[i].setVisible(visible);controls[i].setVisible(visible);if(!visible)continue;
            auto cell=Rectangle<int>((slot%cols)*width/cols,y+(slot/cols)*controlHeight,width/cols,controlHeight);++slot;
            labels[i].setJustificationType(Justification::centred);labels[i].setBounds(cell.removeFromTop(row));const int diameter=jmax(8,jmin(appearance.px(112),cell.getWidth()-8));
            controls[i].setBounds(cell.withSizeKeepingCentre(diameter,appearance.px(104)));}
        y+=((slot+cols-1)/cols)*controlHeight+gap;
        const int panelHeight=3*appearance.control(24,12)+16;
        for(int i=0;i<maxSources;++i){panels[i].setVisible(sources&&i<sourceCount);if(sources&&i<sourceCount){const int w=columns?(width-gap)/2:width;panels[i].setBounds(columns?(i%2)*(w+gap):0,y+(columns?i/2:i)*(panelHeight+gap),w,panelHeight);}}
        if(sources)y+=(columns?(sourceCount+1)/2:sourceCount)*(panelHeight+gap);
        const int h=y+gap;if(body.getWidth()!=width||body.getHeight()!=h)body.setSize(width,h);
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
    setPage(1);if(!sourceSelect.isVisible()||!applySource.isEnabled()||!panels[0].isVisible()||sceneField.isVisible())return false;
    // Apply a valid native parameter, then inspect modulation and return to Perform.
    applySourceValue();if(error.isNotEmpty())return false;
    setPage(2);if(!sourceSelect.isVisible()||panels[0].isVisible()||!evolutionEnabled.isVisible())return false;
    setPage(0);if(!sceneField.isVisible()||sourceSelect.isVisible()||!signal.isVisible())return false;
    return true;
}
bool verifyObsidianEditor(tracktion::Plugin::EditorComponent& c,const File& f){auto* e=dynamic_cast<Editor*>(&c);return e&&e->verifyWorkflow(f);}
#endif
}


