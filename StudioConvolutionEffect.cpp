// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioConvolutionEffect.h"
#include "StudioImpulseWorkshop.h"
#include "tools/convolution/FactorySpaces.h"
#include "StudioUI.h"

namespace studio::spatial
{
using namespace juce;
namespace te=tracktion;
namespace lib=acoustics::library;
namespace
{
const Identifier irKey{"studioInsertConvolutionSelection"},controlKey{"studioInsertConvolutionControls"};
acoustics::Controls initialControls(){return {.25f,1.f,1.f,false};}
}
ConvolutionPlugin::ConvolutionPlugin(te::PluginCreationInfo info):Plugin(info)
{
    hasSelection.store(selection().isNotEmpty());publish();
}
ConvolutionPlugin::~ConvolutionPlugin(){notifyListenersOfDeletion();}
String ConvolutionPlugin::selection() const{return state[irKey].toString();}
acoustics::Controls ConvolutionPlugin::controls() const
{
    const auto value=state[controlKey].toString();
    if(value.length()>512||value.containsIgnoreCase("<!DOCTYPE")||value.containsIgnoreCase("<!ENTITY"))return initialControls();
    if(auto xml=parseXML(value);xml&&xml->hasTagName("STUDIO_CONVOLUTION_CONTROLS")&&xml->getIntAttribute("version")==1)
        return acoustics::bounded({float(xml->getDoubleAttribute("mix",.25)),float(xml->getDoubleAttribute("gain",1)),
            float(xml->getDoubleAttribute("width",1)),xml->getBoolAttribute("bypass")});
    return initialControls();
}
void ConvolutionPlugin::setControls(acoustics::Controls c)
{
    c=acoustics::bounded(c);
    XmlElement xml("STUDIO_CONVOLUTION_CONTROLS");xml.setAttribute("version",1);
    xml.setAttribute("mix",double(c.mix));xml.setAttribute("gain",double(c.wetGain));
    xml.setAttribute("width",double(c.width));xml.setAttribute("bypass",c.bypass);
    state.setProperty(controlKey,xml.toString(XmlElement::TextFormat().singleLine()),getUndoManager());
}
void ConvolutionPlugin::publish(){publication.write(controls());}
void ConvolutionPlugin::valueTreePropertyChanged(ValueTree& node,const Identifier& key)
{
    if(node==state)
    {
        if(key==controlKey)publish();
        if(key==irKey)
        {
            hasSelection.store(selection().isNotEmpty());
            selectionRevision.fetch_add(1);loadState.store(3);
            // Undo/redo requests a normal Tracktion graph refresh. Until an
            // appropriate graph prepares, the mismatched insert passes dry.
            if(!explicitSelectionChange)edit.restartPlayback();
        }
    }
    Plugin::valueTreePropertyChanged(node,key);
}
Result ConvolutionPlugin::select(const String& encoded)
{
    auto& transport=edit.getTransport();
    if(transport.isPlaying()||transport.isRecording())return Result::fail("Stop transport to change room or pre-delay.");
    if(auto* owner=getOwnerTrack();owner!=nullptr&&owner->isFrozen(te::Track::anyFreeze))
        return Result::fail("Unfreeze track before changing convolution.");
    if(encoded.isNotEmpty())
    {
        convolution::Selection checked;acoustics::Impulse ir;
        if(!convolution::decode(encoded,checked)||checked.hybrid)return Result::fail("Select a valid impulse up to four seconds.");
        if(auto r=convolution::load(checked,ir);r.failed())return r;
    }
    // Keep the plugin alive through the stopped playback context rebuild.
    te::Plugin::Ptr keep(this);
    transport.freePlaybackContext();
    auto& undo=edit.getUndoManager();undo.beginNewTransaction("Change convolution acoustic space");
    explicitSelectionChange=true;
    state.setProperty(irKey,encoded,&undo);
    explicitSelectionChange=false;undo.beginNewTransaction();
    edit.dispatchPendingUpdatesSynchronously();transport.ensureContextAllocated();
    return Result::ok();
}
void ConvolutionPlugin::initialise(const te::PluginInitialisationInfo& info)
{
    dsp.reset();memory.store(0);input.store(0);output.store(0);
    maximum=std::clamp(int(info.blockSizeSamples),1,acoustics::maxBlockSize);
    meterTime=float(std::max(2400.,info.sampleRate*.3));accepted=0;
    const auto generation=selectionRevision.load();
    const auto raw=selection();hasSelection.store(raw.isNotEmpty());
    if(raw.isEmpty()){loadState.store(0);preparedRevision.store(generation);return;}
    loadState.store(2);
    try
    {
        convolution::Selection selected;acoustics::Impulse ir;
        if(!convolution::decode(raw,selected)||selected.hybrid||convolution::load(selected,ir).failed())return;
        auto next=std::make_unique<acoustics::Core>();
        auto current=initialControls();publication.read(current,accepted);
        if(!next->prepare(ir,info.sampleRate,maximum,selected.preset.room.layout,selected.preset.room.mapping,
                         selected.preset.room.preSeconds,current,acoustics::Output::insert))return;
        memory.store(next->wrapperSampleBytes());dsp=std::move(next);
        preparedRevision.store(generation);loadState.store(1);
    }
    catch(const std::exception&){dsp.reset();memory.store(0);}
}
void ConvolutionPlugin::deinitialise()
{
    dsp.reset();memory.store(0);loadState.store(0);input.store(0);output.store(0);
}
void ConvolutionPlugin::reset(){if(dsp)dsp->reset();input.store(0);output.store(0);}
String ConvolutionPlugin::status() const
{
    if(!hasSelection.load())return "No acoustic space — dry pass-through";
    if(loadState.load()==2)return "Impulse unavailable or invalid — dry pass-through";
    if(loadState.load()==3||preparedRevision.load()!=selectionRevision.load())return "Selection changed — stop and reapply if needed";
    if(loadState.load()==1)return "Ready";
    return "Selected — prepared at playback";
}
void ConvolutionPlugin::applyToBuffer(const te::PluginRenderContext& context)
{
    auto* b=context.destBuffer;
    if(b==nullptr||b->getNumChannels()==0||context.bufferNumSamples<=0)return;
    const int start=context.bufferStartSample,n=context.bufferNumSamples;
    float in=0,out=0;
    for(int ch=0;ch<std::min(2,b->getNumChannels());++ch)
        in=std::max(in,b->getMagnitude(ch,start,n));
    if(b->getNumChannels()>=2&&dsp&&preparedRevision.load()==selectionRevision.load()&&loadState.load()==1)
    {
        acoustics::Controls c;
        if(publication.read(c,accepted))dsp->setControls(c);
        for(int offset=0;offset<n;)
        {
            const int count=std::min(maximum,n-offset);
            dsp->process(b->getWritePointer(0,start+offset),b->getWritePointer(1,start+offset),count);
            offset+=count;
        }
    }
    // No selected/available room, mismatched revision or unsupported mono
    // buffer: leave dry untouched, unlike the managed Stage wet return.
    for(int ch=0;ch<std::min(2,b->getNumChannels());++ch)
        out=std::max(out,b->getMagnitude(ch,start,n));
    const auto fall=1.f/(1.f+float(n)/meterTime);
    input.store(std::max(in,input.load(std::memory_order_relaxed)*fall),std::memory_order_relaxed);
    output.store(std::max(out,output.load(std::memory_order_relaxed)*fall),std::memory_order_relaxed);
}
namespace
{
class Editor final : public Component,private Timer
{
public:
    explicit Editor(ConvolutionWindow::Resolve r):resolve(std::move(r))
    {
        for(Component* c:std::initializer_list<Component*>{&heading,&search,&rooms,&details,&predelay,&apply,&reload,&install,
            &clear,&workshop,&mixLabel,&gainLabel,&widthLabel,&delayLabel,&mix,&gain,&width,&bypass,&undo,&redo,&statusLabel,&meters})
            addAndMakeVisible(*c);
        heading.setText("STUDIO CONVOLUTION  |  Independent stereo insert",dontSendNotification);
        search.setTextToShowWhenEmpty("Search registered acoustic spaces",colours::secondary);
        rooms.setName("Acoustic space");rooms.setTextWhenNothingSelected("Choose acoustic space");
        init(mix,mixLabel,"Wet mix",0,100,1,"%");
        init(gain,gainLabel,"Wet gain",0,4,.01," x");
        init(width,widthLabel,"Stereo width",0,200,1,"%");
        init(predelay,delayLabel,"Pre-delay",0,250,1," ms");
        for(auto* s:{&mix,&gain,&width})s->onValueChange=[this]{changeControls();};
        search.onTextChange=[this]{populate();};
        rooms.onChange=[this]
        {
            const int i=rooms.getSelectedId()-1;
            if(!isPositiveAndBelow(i,int(entries.size())))return;
            const auto& p=entries[size_t(i)].preset;
            predelay.setValue(p.room.preSeconds*1000,dontSendNotification);
            details.setText(String(double(p.frames)/p.rate,2)+" s | "+lib::layoutName(p.room.layout)+" | "+lib::originName(p.origin),dontSendNotification);
            details.setTooltip(p.description+"\n"+p.source+"\n"+p.license);
        };
        apply.onClick=[this]
        {
            auto* p=resolve();if(!p)return;
            const int i=rooms.getSelectedId()-1;
            convolution::Selection s;
            if(isPositiveAndBelow(i,int(entries.size())))
            {
                const auto& item=entries[size_t(i)];s={item.ref,item.preset};
            }
            else if(!convolution::decode(p->selection(),s)){notice="Choose a room first.";return;}
            s.hybrid=false;s.preset.room.preSeconds=float(predelay.getValue()*.001);
            const auto result=p->select(convolution::encode(s));notice=result.failed()?result.getErrorMessage():String();
            update();
        };
        clear.onClick=[this]{if(auto* p=resolve()){const auto r=p->select({});notice=r.failed()?r.getErrorMessage():String();update();}};
        reload.onClick=[this]{populate();notice.clear();if(auto* p=resolve()){const auto r=p->select(p->selection());if(r.failed())notice=r.getErrorMessage();}update();};
        install.onClick=[this]
        {
            auto* p=resolve();if(!p||p->edit.getTransport().isPlaying()||p->edit.getTransport().isRecording())return;
            acoustics::factory::InstallReport report;
            auto r=acoustics::factory::install(acoustics::factory::root(),lib::defaultRegistry(),report);
            notice=r.failed()?r.getErrorMessage():String(report.added)+" added, "+String(report.retained)+" retained, "+String(report.repaired)+" repaired";
            populate();update();
        };
        workshop.onClick=[this]
        {
            if(!resolve())return;
            const SafePointer<Editor> safe(this);
            workshopWindow=std::make_unique<WorkshopWindow>([safe]() -> te::Edit*
            {if(safe!=nullptr)if(auto* p=safe->resolve())return &p->edit;return nullptr;});
        };
        bypass.onClick=[this]
        {
            if(auto* p=resolve()){auto c=p->controls();c.bypass=!c.bypass;transaction(*p,c,"Toggle convolution bypass");}
        };
        undo.onClick=[this]{if(auto* p=resolve()){p->edit.getUndoManager().undo();notice.clear();update();}};
        redo.onClick=[this]{if(auto* p=resolve()){p->edit.getUndoManager().redo();notice.clear();update();}};
        populate();update();startTimerHz(10);
    }
    void resized() override
    {
        auto b=getLocalBounds().reduced(appearance.px(12));const auto h=appearance.control(30);
        heading.setBounds(b.removeFromTop(h));
        auto row=b.removeFromTop(h);search.setBounds(row.removeFromLeft(row.getWidth()/2).withTrimmedRight(5));rooms.setBounds(row);
        details.setBounds(b.removeFromTop(appearance.control(27)));
        row=b.removeFromTop(h);delayLabel.setBounds(row.removeFromLeft(appearance.span(100)));predelay.setBounds(row.removeFromLeft(row.getWidth()/2));apply.setBounds(row.reduced(3,0));
        row=b.removeFromTop(h);reload.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2,0));install.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));clear.setBounds(row.reduced(2,0));
        workshop.setBounds(b.removeFromTop(h));
        b.removeFromTop(appearance.px(10));
        for(auto pair:{std::pair<Label*,Slider*>{&mixLabel,&mix},{&gainLabel,&gain},{&widthLabel,&width}})
        {row=b.removeFromTop(h);pair.first->setBounds(row.removeFromLeft(appearance.span(110)));pair.second->setBounds(row);}
        row=b.removeFromTop(h);bypass.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2,0));undo.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));redo.setBounds(row.reduced(2,0));
        statusLabel.setBounds(b.removeFromTop(appearance.control(34)));
        meters.setBounds(b.removeFromTop(h));
    }
private:
    ConvolutionWindow::Resolve resolve;
    TextEditor search;
    ComboBox rooms;
    Label heading,details,mixLabel,gainLabel,widthLabel,delayLabel,statusLabel,meters;
    Slider mix,gain,width,predelay;
    TextButton apply{"Apply room / delay"},reload{"Refresh / reload"},install{"Install originals"},clear{"Clear room"},workshop{"Impulse Response Workshop"},bypass{"Bypass"},undo{"Undo"},redo{"Redo"};
    std::unique_ptr<WorkshopWindow> workshopWindow;
    std::vector<lib::LocatedPreset> entries;
    String notice,lastSelection;
    bool first=true;
    void init(Slider& s,Label& label,const char* name,double lo,double hi,double step,const char* suffix)
    {
        s.setName(name);label.setText(name,dontSendNotification);s.setRange(lo,hi,step);
        s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxRight,false,75,22);s.setTextValueSuffix(suffix);
    }
    void populate()
    {
        lib::Registry registry;entries.clear();
        const auto r=lib::readRegistry(convolution::registryLocation(),registry);
        if(r.wasOk())entries=lib::browse(registry,search.getText());
        else notice=r.getErrorMessage();
        rooms.clear(dontSendNotification);
        for(size_t i=0;i<entries.size();++i)
        {
            const auto& item=entries[i].preset;
            if(double(item.frames)/item.rate<=4.)rooms.addItem(convolution::displayName(item),int(i+1));
        }
        if(rooms.getNumItems()==0)rooms.setTextWhenNothingSelected("No preview-length rooms");
        else rooms.setTextWhenNothingSelected("Choose acoustic space");
    }
    void transaction(ConvolutionPlugin& p,acoustics::Controls c,const char* action)
    {
        auto& u=p.edit.getUndoManager();u.beginNewTransaction(action);p.setControls(c);u.beginNewTransaction();update();
    }
    void changeControls()
    {
        if(auto* p=resolve())
        {
            auto c=p->controls();c.mix=float(mix.getValue()*.01);c.wetGain=float(gain.getValue());c.width=float(width.getValue()*.01);
            transaction(*p,c,"Edit convolution controls");
        }
    }
    void timerCallback() override{update();}
    void update()
    {
        auto* p=resolve();const bool available=p!=nullptr;
        const bool stopped=available&&!p->edit.getTransport().isPlaying()&&!p->edit.getTransport().isRecording();
        for(auto* c:{&apply,&clear,&reload,&install,&undo,&redo})c->setEnabled(stopped);
        for(Component* c:std::initializer_list<Component*>{&mix,&gain,&width,&bypass})c->setEnabled(available);
        predelay.setEnabled(stopped);rooms.setEnabled(stopped);workshop.setEnabled(stopped);
        if(!available){statusLabel.setText("Effect unavailable while project is busy.",dontSendNotification);return;}
        undo.setEnabled(stopped&&p->edit.getUndoManager().canUndo());redo.setEnabled(stopped&&p->edit.getUndoManager().canRedo());
        const auto raw=p->selection();
        if(first||raw!=lastSelection)
        {
            first=false;lastSelection=raw;
            convolution::Selection s;
            if(convolution::decode(raw,s))
            {
                predelay.setValue(s.preset.room.preSeconds*1000,dontSendNotification);
                rooms.setSelectedId(0,dontSendNotification);
                for(size_t i=0;i<entries.size();++i)
                    if(entries[i].ref.libraryId==s.ref.libraryId&&entries[i].ref.presetId==s.ref.presetId)
                    {rooms.setSelectedId(int(i+1),dontSendNotification);break;}
                details.setText(convolution::displayName(s.preset)+" | "+lib::layoutName(s.preset.room.layout),dontSendNotification);
                details.setTooltip(s.preset.description+"\n"+s.preset.source+"\n"+s.preset.license);
            }
            else {rooms.setSelectedId(0,dontSendNotification);details.setText("No room selected",dontSendNotification);}
        }
        const auto c=p->controls();
        if(!mix.isMouseButtonDown()&&!mix.hasKeyboardFocus(true))mix.setValue(c.mix*100,dontSendNotification);
        if(!gain.isMouseButtonDown()&&!gain.hasKeyboardFocus(true))gain.setValue(c.wetGain,dontSendNotification);
        if(!width.isMouseButtonDown()&&!width.hasKeyboardFocus(true))width.setValue(c.width*100,dontSendNotification);
        bypass.setButtonText(c.bypass?"Enable":"Bypass");bypass.setToggleState(c.bypass,dontSendNotification);
        statusLabel.setText(notice.isEmpty()?p->status():notice,dontSendNotification);
        const auto v=p->levels();
        meters.setText("Input "+String(Decibels::gainToDecibels(v[0],-90.f),1)+" dBFS  |  Output "+
            String(Decibels::gainToDecibels(v[1],-90.f),1)+" dBFS  |  Wrapper "+String(double(p->wrapperBytes())/1024.,1)+" KiB",dontSendNotification);
    }
};
}
ConvolutionWindow::ConvolutionWindow(Resolve resolve):DocumentWindow("Studio Convolution",colours::canvas,DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);setContentOwned(new Editor(std::move(resolve)),true);
    setResizable(true,false);setResizeLimits(560,510,1100,800);centreWithSize(760,560);setVisible(true);
}
void ConvolutionWindow::appearanceChanged()
{
    setBackgroundColour(colours::canvas);
    if(auto* c=getContentComponent()){c->resized();c->repaint();}
}
}
