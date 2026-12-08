// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioConvolutionEffect.h"
#include "StudioImpulseWorkshop.h"
#include "tools/convolution/FactorySpaces.h"
#include "StudioUI.h"
#include "AcousticSpaceBrowser.h"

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
    if(!hasSelection.load())return "No acoustic space - dry pass-through";
    if(loadState.load()==2)return "Impulse unavailable or invalid - dry pass-through";
    if(loadState.load()==3||preparedRevision.load()!=selectionRevision.load())return "Preparing the selected space. Stop transport if loading stalls.";
    if(loadState.load()==1)return "Ready";
    return "Space selected. Playback prepares the response.";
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
class InsertMeters final : public Component
{
public:
    InsertMeters() { setTitle("Convolution input and output peak levels"); }

    void update(std::array<float,2> peaks)
    {
        for (size_t i=0; i<db.size(); ++i) db[i]=Decibels::gainToDecibels(peaks[i],-90.f);
        setDescription("Input " + String(db[0],1) + " dBFS, output " + String(db[1],1) + " dBFS");
        repaint();
    }

    void paint(Graphics& g) override
    {
        auto area=getLocalBounds();
        g.setFont(uiFont(11.f));
        for (size_t i=0; i<db.size(); ++i)
        {
            auto row=area.removeFromLeft(area.getWidth()/int(db.size()-i)).reduced(appearance.px(4),0);
            g.setColour(colours::text);
            g.drawText(i==0?"Input":"Output",row.removeFromLeft(appearance.span(45)),Justification::centredLeft);
            g.drawText(String(db[i],1)+" dBFS",row.removeFromRight(appearance.span(76)),Justification::centredRight);
            auto bar=row.withSizeKeepingCentre(row.getWidth(),appearance.px(6)).toFloat();
            g.setColour(colours::well);
            g.fillRoundedRectangle(bar,3);
            g.setColour(db[i]>=0?colours::warning:colours::signal);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth()*jlimit(0.f,1.f,(db[i]+60.f)/60.f)),3);
        }
    }
private:
    std::array<float,2> db {-90.f,-90.f};
};

class Editor final : public Component,private Timer
{
public:
    explicit Editor(ConvolutionWindow::Resolve r):resolve(std::move(r))
    {
        for (Component* c : std::initializer_list<Component*>{ &heading, &scope, &browser,
             &predelay, &apply, &maintenance, &workshop, &mixLabel, &gainLabel, &widthLabel, &delayLabel,
             &mix, &gain, &width, &bypass, &undo, &redo, &statusLabel, &meters })
            addAndMakeVisible(*c);
        heading.setFont(uiFont(20.f));
        heading.setText("Studio Convolution", dontSendNotification);
        scope.setText("Mixer insert / affects this channel only", dontSendNotification);
        scope.setColour(Label::textColourId, colours::secondary);
        init(mix,mixLabel,"Wet mix",0,100,1,"%");
        init(gain,gainLabel,"Wet gain",0,4,.01," x");
        init(width,widthLabel,"Stereo width",0,200,1,"%");
        init(predelay,delayLabel,"Pre-delay",0,250,1," ms");
        for(auto* slider : {&mix, &gain, &width}) slider->onValueChange = [this]{changeControls();};
        browser.onChoose = [this](const lib::LocatedPreset& item)
        {
            convolution::Selection selection {item.ref, item.preset};
            select(convolution::encode(selection));
        };
        apply.onClick = [this]
        {
            auto* plugin = resolve();
            convolution::Selection selection;
            if (plugin == nullptr || !convolution::decode(plugin->selection(), selection)) return;
            selection.preset.room.preSeconds = float(predelay.getValue() * .001);
            select(convolution::encode(selection));
        };
        maintenance.onClick = [this]
        {
            PopupMenu menu;
            const auto* plugin = resolve();
            const bool ready = plugin && !plugin->edit.getTransport().isPlaying() && !plugin->edit.getTransport().isRecording();
            menu.addItem(1, "Refresh and reload space", ready);
            menu.addItem(2, "Install or repair Original Spaces", ready);
            menu.addItem(3, "Clear space", ready && plugin->selection().isNotEmpty());
            if (plugin)
                menu.addItem(4, "Convolution memory: " + String(double(plugin->wrapperBytes()) / 1024., 1) + " KiB", false);
            const SafePointer<Editor> safe(this);
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&maintenance), [safe](int choice)
            {
                if (!safe) return;
                if (choice == 1)
                {
                    safe->browser.refresh();
                    if (auto* plugin = safe->resolve()) safe->select(plugin->selection());
                }
                if (choice == 2) safe->installOriginals();
                if (choice == 3) safe->select({});
            });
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
        browser.refresh();update();startTimerHz(10);
    }
    Point<int> minimumSize() const
    {
        return { appearance.span(480), appearance.px(51) + AcousticSpaceBrowser::height()
            + 6*appearance.control(29) + appearance.control(34) + appearance.control(31) + appearance.line(12,4) };
    }

    void resized() override
    {
        heading.setFont(uiFont(20.f));
        auto b = getLocalBounds().reduced(appearance.px(14));
        const auto h = appearance.control(29);
        auto row = b.removeFromTop(appearance.control(34));
        maintenance.setBounds(row.removeFromRight(appearance.span(130)));
        heading.setBounds(row);
        scope.setBounds(b.removeFromTop(appearance.line(12, 4)));
        b.removeFromTop(appearance.px(7));
        browser.setBounds(b.removeFromTop(AcousticSpaceBrowser::height()));
        b.removeFromTop(appearance.px(9));
        for (auto [label, slider] : {std::pair{&mixLabel,&mix}, {&gainLabel,&gain}, {&widthLabel,&width}, {&delayLabel,&predelay}})
        {
            row = b.removeFromTop(h);
            label->setBounds(row.removeFromLeft(appearance.span(110)));
            if (slider == &predelay) apply.setBounds(row.removeFromRight(appearance.span(116)).reduced(2, 0));
            slider->setBounds(row);
        }
        b.removeFromTop(appearance.px(7));
        row = b.removeFromTop(h);
        bypass.setBounds(row.removeFromLeft(appearance.span(90)).reduced(2,0));
        undo.setBounds(row.removeFromLeft(appearance.span(65)).reduced(2,0));
        redo.setBounds(row.removeFromLeft(appearance.span(65)).reduced(2,0));
        workshop.setBounds(row.reduced(2,0));
        statusLabel.setBounds(b.removeFromTop(appearance.control(31)));
        meters.setBounds(b.removeFromTop(h));
    }
private:
    ConvolutionWindow::Resolve resolve;
    AcousticSpaceBrowser browser;
    Label heading, scope, mixLabel, gainLabel, widthLabel, delayLabel, statusLabel;
    InsertMeters meters;
    Slider mix,gain,width,predelay;
    TextButton apply{"Set pre-delay"}, maintenance{"Library options"}, workshop{"IR Workshop"},
               bypass{"Bypass"},undo{"Undo"},redo{"Redo"};
    std::unique_ptr<WorkshopWindow> workshopWindow;
    String notice,lastSelection;
    bool first=true;

    void select(const String& encoded)
    {
        if (auto* plugin = resolve())
        {
            const auto result = plugin->select(encoded);
            notice = result.getErrorMessage();
            if (result.failed()) first = true;
            update();
        }
    }
    void installOriginals()
    {
        auto* plugin = resolve();
        if (!plugin || plugin->edit.getTransport().isPlaying() || plugin->edit.getTransport().isRecording()) return;
        acoustics::factory::InstallReport report;
        const auto result = acoustics::factory::install(acoustics::factory::root(), lib::defaultRegistry(), report);
        notice = result.failed() ? result.getErrorMessage() : String(report.added) + " added, "
            + String(report.retained) + " retained, " + String(report.repaired) + " repaired";
        browser.refresh();
        update();
    }
    void init(Slider& s,Label& label,const char* name,double lo,double hi,double step,const char* suffix)
    {
        s.setName(name);label.setText(name,dontSendNotification);s.setRange(lo,hi,step);
        s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxRight,false,appearance.span(75),appearance.control(21));s.setTextValueSuffix(suffix);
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
        apply.setEnabled(stopped && p->selection().isNotEmpty());
        for(Component* c:std::initializer_list<Component*>{&mix,&gain,&width,&bypass})c->setEnabled(available);
        predelay.setEnabled(stopped && p->selection().isNotEmpty());browser.setEnabled(stopped);workshop.setEnabled(stopped);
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
                browser.setActive(s.ref);
            }
            else
            {
                predelay.setValue(0, dontSendNotification);
                browser.setActive({});
            }
        }
        const auto c=p->controls();
        if(!mix.isMouseButtonDown()&&!mix.hasKeyboardFocus(true))mix.setValue(c.mix*100,dontSendNotification);
        if(!gain.isMouseButtonDown()&&!gain.hasKeyboardFocus(true))gain.setValue(c.wetGain,dontSendNotification);
        if(!width.isMouseButtonDown()&&!width.hasKeyboardFocus(true))width.setValue(c.width*100,dontSendNotification);
        bypass.setButtonText(c.bypass?"Enable":"Bypass");bypass.setToggleState(c.bypass,dontSendNotification);
        statusLabel.setText(notice.isNotEmpty() ? notice
            : stopped ? p->status() : p->status() + " / Stop transport to change space or pre-delay.",dontSendNotification);
        meters.update(p->levels());
    }
};
}
ConvolutionWindow::ConvolutionWindow(Resolve resolve):DocumentWindow("Studio Convolution",colours::canvas,DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);setContentOwned(new AcousticEditorViewport<Editor>(std::move(resolve)),true);
    setResizable(true,false);setResizeLimits(560,510,1100,800);centreWithSize(760,560);setVisible(true);
}
void ConvolutionWindow::appearanceChanged()
{
    setBackgroundColour(colours::canvas);
    if(auto* c=getContentComponent()){c->resized();c->repaint();}
}
}
