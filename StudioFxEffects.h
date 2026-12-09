// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "StudioFxCore.h"
#include "StudioUI.h"
#include <atomic>
#include <memory>
#include <complex>
#include <cstdlib>

namespace studio::fx
{
namespace te=tracktion;
using namespace juce;
inline constexpr std::array kinds{Kind::equalizer,Kind::compressor,Kind::multiband,Kind::limiter,Kind::gate,Kind::deesser,Kind::delay,Kind::modulation,Kind::saturation,Kind::stereo};
inline bool isNative(const String& type) {for(auto k:kinds)if(type==id(k))return true;return false;}
inline const char* characterPreset(Kind k)
{
    switch(k){
        case Kind::equalizer:return "Gentle low cut";
        case Kind::compressor:return "Instrument leveling";
        case Kind::gate:return "Drum cleanup";
        case Kind::deesser:return "Gentle vocal control";
        case Kind::delay:return "Wide echoes";
        case Kind::modulation:return "Gentle chorus";
        case Kind::saturation:return "Warmth";
        case Kind::stereo:return "Mono compatibility";
        case Kind::limiter:return "Peak protection";
        case Kind::multiband:return "Gentle bus control";
    }return "Default";
}
inline Values characterValues(Kind k)
{
    auto v=defaults(k);
    switch(k){
        case Kind::equalizer:v[3]=80;v[6]=4;break;
        case Kind::compressor:v[3]=-22;v[4]=2;v[5]=25;v[6]=180;v[7]=9;v[8]=1;break;
        case Kind::gate:v[3]=-35;v[4]=10;v[6]=80;v[7]=100;break;
        case Kind::deesser:v[3]=7000;v[4]=-24;v[5]=5;break;
        case Kind::delay:v[0]=22;v[3]=240;v[4]=360;v[5]=38;v[6]=65;break;
        case Kind::modulation:v[0]=30;v[3]=2;v[4]=.4f;v[5]=35;break;
        case Kind::saturation:v[0]=35;v[3]=3;v[6]=-2;break;
        case Kind::stereo:v[9]=1;break;
        case Kind::limiter:v[3]=3;v[4]=-1;v[5]=100;break;
        case Kind::multiband:v[5]=-22;v[6]=1.5f;v[8]=-20;v[9]=1.5f;v[11]=-18;v[12]=1.5f;break;
    }return v;
}
template<Kind K> class Effect final: public te::Plugin
{
public:
    inline static const char* const xmlTypeName=id(K);
    explicit Effect(te::PluginCreationInfo info):Plugin(info),spec(parameters(K)),dsp(K)
    {
        for(std::size_t i=0;i<spec.size();++i){
            const auto& p=spec[i];
            params[i]=addParam(p.id,p.label,{p.low,p.high,p.step});
            base[i].referTo(state,Identifier("fx_"+String(p.id)),getUndoManager(),p.initial);
            params[i]->attachToCurrentValue(base[i]);
        }
    }
    ~Effect() override {
        windowState->hideWindowForShutdown();
        notifyListenersOfDeletion();
        for(std::size_t i=0;i<spec.size();++i)params[i]->detachFromCurrentValue();
    }
    String getName()const override{return name(K);}
    String getVendor()override{return "Studio";}
    String getPluginType()override{return xmlTypeName;}
    String getSelectableDescription()override{return getName();}
    bool canBeAddedToRack()override{return false;}
    bool canBeAddedToClip()override{return false;}
    bool noTail()override{return false;}
    bool producesAudioWhenNoAudioInput()override{return K==Kind::delay||K==Kind::modulation||K==Kind::equalizer||K==Kind::limiter||K==Kind::saturation;}
    double getTailLength()const override {
        if constexpr(K==Kind::delay){
            const double t=params[9]->getCurrentValue()>.5f?6.:std::max(params[3]->getCurrentValue(),params[4]->getCurrentValue())*.001;
            const double fb=std::clamp(double(params[5]->getCurrentValue())*.01,0.,.95);
            return t*(fb>.001?std::ceil(std::log(.001)/std::log(fb))+1:1);
        }
        return .3;
    }
    double getLatencySeconds()override{
        const auto rate=std::clamp(sampleRate,8000.,384000.);
        if constexpr(K==Kind::limiter)return double(limiterLatency(rate))/rate;
        if constexpr(K==Kind::saturation)return double(saturationLatency)/rate;
        return 0.;
    }
    int getNumOutputChannelsGivenInputs(int n)override{return std::clamp(n,1,2);}
    BusLayout getBusses()const override{return BusLayout::singleStereoInOut();}
    void initialise(const te::PluginInitialisationInfo& info)override{if constexpr(K==Kind::delay)tempo=std::make_unique<te::tempo::Sequence>(edit.tempoSequence.getInternalSequence());dsp.prepare(info.sampleRate,values());analysisRate.store(info.sampleRate);spectrumCursor.store(0);for(auto& v:spectrum)v.store(0);}
    void deinitialise()override{dsp.release();tempo.reset();}
    void reset()override{dsp.reset();}
    void applyToBuffer(const te::PluginRenderContext& c)override{
        auto* b=c.destBuffer;
        if(!b||b->getNumChannels()<1||c.bufferNumSamples<=0)return;
        ScopedNoDenormals noDenormals;
        auto m=dsp.process(b->getWritePointer(0,c.bufferStartSample),
            b->getNumChannels()>1?b->getWritePointer(1,c.bufferStartSample):nullptr,c.bufferNumSamples,values(),tempo?tempo->getBpmAt(c.editTime.getStart()):120.);
        meters[0].store(m.input,std::memory_order_relaxed);meters[1].store(m.output,std::memory_order_relaxed);
        meters[2].store(m.rms,std::memory_order_relaxed);meters[3].store(m.reduction,std::memory_order_relaxed);
        meters[4].store(m.correlation,std::memory_order_relaxed);meters[5].store(m.clipping?1.f:0.f,std::memory_order_relaxed);meters[6].store(m.truePeak,std::memory_order_relaxed);
        if constexpr(K==Kind::equalizer){
            auto p=spectrumCursor.load(std::memory_order_relaxed);
            const auto* l=b->getReadPointer(0,c.bufferStartSample);
            const auto* r=b->getNumChannels()>1?b->getReadPointer(1,c.bufferStartSample):l;
            for(int i=0;i<c.bufferNumSamples;++i)spectrum[(p++)%spectrum.size()].store(.5f*(l[i]+r[i]),std::memory_order_relaxed);
            spectrumCursor.store(p,std::memory_order_release);
        }
    }
    void restorePluginStateFromValueTree(const ValueTree& v)override{
        for(std::size_t i=0;i<spec.size();++i){
            const Identifier key("fx_"+String(spec[i].id));
            if(v.hasProperty(key))base[i]=float(v[key]);
            else base[i]=spec[i].initial;
            params[i]->updateFromAttachedValue();
        }
    }
    Values values()const noexcept {
        Values v{};for(std::size_t i=0;i<spec.size();++i)v[i]=params[i]->getCurrentValue();return v;
    }
    class EqGraph final:public Component
    {
    public:
        explicit EqGraph(Effect& e):plugin(e){setTitle("Equalizer response and mid spectrum");}
        void update(){
            if constexpr(K!=Kind::equalizer)return;
            const auto end=plugin.spectrumCursor.load(std::memory_order_acquire);
            if(end>=1024){
                data.fill(0);
                for(unsigned i=0;i<1024;++i)data[i]=plugin.spectrum[(end-1024+i)%plugin.spectrum.size()].load(std::memory_order_relaxed)*(.5f-.5f*std::cos(2.f*std::numbers::pi_v<float>*float(i)/1023));
                if(plugin.spectrumCursor.load(std::memory_order_acquire)-end<plugin.spectrum.size()-1024){
                    fft.performFrequencyOnlyForwardTransform(data.data());
                    for(unsigned i=0;i<512;++i)bins[i]=gainDb(data[i]/256.f);
                }
            }
            repaint();
        }
        void paint(Graphics& g)override{
            auto r=plot();if(r.isEmpty())return;
            g.setColour(studio::colours::well);g.fillRoundedRectangle(r,5);
            g.setColour(studio::colours::divider);
            for(float f:{20.f,50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f})g.drawVerticalLine(roundToInt(xFor(f)),r.getY(),r.getBottom());
            for(float db:{-18.f,-12.f,-6.f,0.f,6.f,12.f,18.f})g.drawHorizontalLine(roundToInt(yFor(db)),r.getX(),r.getRight());
            const auto rate=std::max(8000.,plugin.analysisRate.load());
            Path spectrumPath;bool started=false;
            for(unsigned i=1;i<512;++i){
                const float hz=float(rate*i/1024.);if(hz<20||hz>20000)continue;
                const float y=r.getBottom()-r.getHeight()*std::clamp((bins[i]+90.f)/90.f,0.f,1.f);
                if(!started){spectrumPath.startNewSubPath(xFor(hz),y);started=true;}else spectrumPath.lineTo(xFor(hz),y);
            }
            g.setColour(studio::colours::secondary.withAlpha(.55f));g.strokePath(spectrumPath,PathStrokeType(1.f));
            auto v=plugin.values();std::array<Biquad::Coefs,4> coefs;
            for(int i=0;i<4;++i){int t=3+i*4;coefs[i]=Biquad::make(int(v[t+3]),v[t],v[t+1],v[t+2],rate);}
            Path response;
            for(int i=0;i<=256;++i){
                const float hz=20.f*std::pow(1000.f,i/256.f);
                const auto z=std::polar(1.,-2*std::numbers::pi*hz/rate);double gain=1;
                for(const auto& c:coefs)gain*=std::abs((c.b0+c.b1*z+c.b2*z*z)/(1.+c.a1*z+c.a2*z*z));
                const float y=yFor(float(20*std::log10(std::max(gain,1e-9))));
                if(i==0)response.startNewSubPath(xFor(hz),y);else response.lineTo(xFor(hz),y);
            }
            g.setColour(studio::colours::action);g.strokePath(response,PathStrokeType(2));
            for(int i=0;i<4;++i){int t=3+i*4;auto p=point(v,t);g.setColour(studio::colours::action);g.fillEllipse(p.x-6,p.y-6,12,12);g.setColour(studio::colours::text);g.drawFittedText(String(i+1),Rectangle<int>(int(p.x)-8,int(p.y)-8,16,16),Justification::centred,1);}
            g.setColour(studio::colours::secondary);g.drawFittedText("20 Hz                       200 Hz                      2 kHz                    20 kHz",getLocalBounds().removeFromBottom(18),Justification::centred,1);
        }
        void mouseDown(const MouseEvent& e)override{
            auto v=plugin.values();float distance=22;selected=-1;
            for(int i=0;i<4;++i){float d=e.position.getDistanceFrom(point(v,3+i*4));if(d<distance){distance=d;selected=i;}}
            if(selected<0)return;
            const int t=3+selected*4;plugin.params[t]->parameterChangeGestureBegin();plugin.params[t+1]->parameterChangeGestureBegin();
        }
        void mouseDrag(const MouseEvent& e)override{
            if(selected<0)return;int t=3+selected*4;auto r=plot();
            const float f=20.f*std::pow(1000.f,std::clamp((e.position.x-r.getX())/r.getWidth(),0.f,1.f));
            plugin.params[t]->setParameter(f,sendNotification);
            const int type=int(plugin.params[t+3]->getCurrentValue());if(type>=1&&type<=3)
                plugin.params[t+1]->setParameter(std::clamp(18.f-36.f*(e.position.y-r.getY())/r.getHeight(),-18.f,18.f),sendNotification);
            repaint();
        }
        void mouseUp(const MouseEvent&)override{
            if(selected<0)return;int t=3+selected*4;plugin.params[t]->parameterChangeGestureEnd();plugin.params[t+1]->parameterChangeGestureEnd();selected=-1;
        }
    private:
        Rectangle<float> plot()const{return getLocalBounds().withTrimmedBottom(18).reduced(3).toFloat();}
        float xFor(float f)const{auto r=plot();return r.getX()+r.getWidth()*std::log10(std::clamp(f,20.f,20000.f)/20.f)/3.f;}
        float yFor(float db)const{auto r=plot();return r.getY()+r.getHeight()*(18.f-std::clamp(db,-18.f,18.f))/36.f;}
        Point<float> point(const Values& v,int t)const{return {xFor(v[t]),yFor(int(v[t+3])>=1&&int(v[t+3])<=3?v[t+1]:0.f)};}
        Effect& plugin;int selected=-1;juce::dsp::FFT fft{10};std::array<float,2048> data{};std::array<float,512> bins{};
    };
    class Editor final:public te::Plugin::EditorComponent,private Timer
    {
    public:
        explicit Editor(Effect& p):plugin(p)
        {
            title.setText(name(K),dontSendNotification);title.setColour(Label::textColourId,studio::colours::text);
            title.setFont(FontOptions(float(studio::appearance.px(20))));
            addAndMakeVisible(title);
            preset.addItem("Default",1);preset.addItem(characterPreset(K),2);
            preset.setTextWhenNothingSelected("Factory presets");
            preset.onChange=[this]{
                if(preset.getSelectedId()==0)return;
                apply(preset.getSelectedId()==1?defaults(K):characterValues(K));
                preset.setSelectedId(0,dontSendNotification);
            };
            addAndMakeVisible(preset);
            resetButton.onClick=[this]{apply(defaults(K));};addAndMakeVisible(resetButton);
            undoButton.onClick=[this]{plugin.edit.getUndoManager().undo();};addAndMakeVisible(undoButton);
            redoButton.onClick=[this]{plugin.edit.getUndoManager().redo();};addAndMakeVisible(redoButton);
            addAndMakeVisible(meterLabel);
            saveButton.onClick=[this]{presetFile(true);};loadButton.onClick=[this]{presetFile(false);};
            addAndMakeVisible(saveButton);addAndMakeVisible(loadButton);addAndMakeVisible(presetStatus);
            if constexpr(K==Kind::equalizer){graph=std::make_unique<EqGraph>(plugin);addAndMakeVisible(*graph);}
            String help;
            if constexpr(K==Kind::equalizer)help="Drag a band to adjust frequency and gain. Gray trace: mid spectrum. Dynamic attenuation is not shown in the static response.";
            if constexpr(K==Kind::limiter)help="Fixed 5 ms + detector lookahead. Four-phase estimated true peak with safety margin; not certified.";
            if constexpr(K==Kind::modulation)help="Choose a modulation character. Controls depend on the selected effect.";
            if constexpr(K==Kind::saturation)help="1x, 2x or 4x processing; wet and dry paths share fixed 16-sample latency.";
            if constexpr(K==Kind::multiband)help="Three complementary first-order bands; shared or individual timing.";
            if constexpr(K==Kind::delay)help="Milliseconds or project tempo; two-tap, ducking and feedback character options.";
            detail.setText(help,dontSendNotification);addAndMakeVisible(detail);
            for(std::size_t i=0;i<plugin.spec.size();++i){
                const auto& s=plugin.spec[i];
                auto caption=String(s.label);auto options=choices(i);
                if(!options.isEmpty()){
                    const int marker=caption.indexOf(" (");if(marker>=0)caption=caption.substring(0,marker);
                    labels[i].setText(caption,dontSendNotification);labels[i].setTooltip(caption);
                    for(int j=0;j<options.size();++j)menus[i].addItem(options[j],j+1);
                    menus[i].setSelectedId(int(plugin.params[i]->getCurrentValue())+1,dontSendNotification);
                    menus[i].setTitle(caption);menus[i].onChange=[this,i]{if(menus[i].getSelectedId()>0)plugin.params[i]->setParameter(float(menus[i].getSelectedId()-1),sendNotification);};
                    content.addAndMakeVisible(labels[i]);content.addAndMakeVisible(menus[i]);continue;
                }
                labels[i].setText(s.label,dontSendNotification);labels[i].setTooltip(s.label);
                sliders[i].setSliderStyle(Slider::LinearHorizontal);sliders[i].setTextBoxStyle(Slider::TextBoxRight,false,studio::appearance.px(76),studio::appearance.px(25));
                sliders[i].setRange(s.low,s.high,s.step);sliders[i].setValue(plugin.params[i]->getCurrentValue(),dontSendNotification);
                sliders[i].setTitle(s.label);sliders[i].setTooltip(s.label);
                sliders[i].onDragStart=[this,i]{plugin.params[i]->parameterChangeGestureBegin();};
                sliders[i].onDragEnd=[this,i]{plugin.params[i]->parameterChangeGestureEnd();};
                sliders[i].onValueChange=[this,i]{plugin.params[i]->setParameter(float(sliders[i].getValue()),sendNotification);};
                content.addAndMakeVisible(labels[i]);content.addAndMakeVisible(sliders[i]);
            }
            viewport.setViewedComponent(&content,false);viewport.setScrollBarsShown(true,false);addAndMakeVisible(viewport);
            setSize(studio::appearance.px(610),studio::appearance.px(560));startTimerHz(20);
        }
        ~Editor()override{stopTimer();viewport.setViewedComponent(nullptr,false);}
        bool allowWindowResizing()override{return false;}
        ComponentBoundsConstrainer* getBoundsConstrainer()override{return nullptr;}
        void paint(Graphics& g)override{g.fillAll(studio::colours::canvas);}
        void resized()override{
            const auto px=[](int n){return studio::appearance.px(n);};
            auto area=getLocalBounds().reduced(px(12));
            title.setBounds(area.removeFromTop(px(32)));
            auto bar=area.removeFromTop(px(30));preset.setBounds(bar.removeFromLeft(px(235)));
            resetButton.setBounds(bar.removeFromLeft(px(80)).reduced(px(2)));undoButton.setBounds(bar.removeFromLeft(px(65)).reduced(px(2)));redoButton.setBounds(bar.removeFromLeft(px(65)).reduced(px(2)));
            auto files=area.removeFromTop(px(30));saveButton.setBounds(files.removeFromLeft(px(112)).reduced(px(2)));loadButton.setBounds(files.removeFromLeft(px(112)).reduced(px(2)));presetStatus.setBounds(files);
            meterLabel.setBounds(area.removeFromTop(px(28)));
            if(detail.getText().isNotEmpty())detail.setBounds(area.removeFromTop(px(42)));
            if(graph)graph->setBounds(area.removeFromTop(std::min(px(172),area.getHeight()/2)));
            viewport.setBounds(area);
            const int row=px(34),width=std::max(px(200),area.getWidth()-px(20));
            content.setSize(width,row*int(plugin.spec.size()));
            auto c=content.getLocalBounds();
            for(std::size_t i=0;i<plugin.spec.size();++i){
                auto r=c.removeFromTop(row);labels[i].setBounds(r.removeFromLeft(width*46/100));sliders[i].setBounds(r.reduced(px(2)));menus[i].setBounds(r.reduced(px(2)));
            }
        }
    private:
        StringArray choices(std::size_t i)const{
            if(i==2)return {"Active","Bypassed"};
            if constexpr(K==Kind::equalizer){if(i==6||i==10||i==14||i==18)return {"Off","Bell","Low shelf","High shelf","High-pass","Low-pass","Notch","Band-pass"};if(i==19)return {"Stereo","Mid","Side","Left","Right"};}
            if constexpr(K==Kind::compressor){if(i==8)return {"Peak","RMS"};if(i==10)return {"Transparent","VCA-inspired","Optical-inspired","FET-inspired","Tube-inspired"};if(i==11||i==12)return {"Off","On"};}
            if constexpr(K==Kind::multiband){if(i==22)return {"Shared","Per band"};if(i==23)return {"All","Low","Mid","High"};if(i>=24&&i<=26)return {"Active","Bypassed"};}
            if constexpr(K==Kind::delay){if(i==9)return {"Milliseconds","Project tempo"};if(i==10||i==11)return {"1/16","Dotted 1/16","1/8 triplet","1/8","1/4","Dotted 1/4","1/2","1/4 triplet","1/2 triplet"};if(i==13)return {"Single","Two taps"};if(i==14)return {"Clean","Gentle saturation","Strong saturation"};}
            if constexpr(K==Kind::deesser){if(i==6)return {"Wideband","Split band"};if(i==7)return {"Off","Listen to detector"};}
            if constexpr(K==Kind::modulation){if(i==3)return {"Tremolo","Auto-pan","Chorus","Flanger","Vibrato","Phaser"};}
            if constexpr(K==Kind::saturation){if(i==4)return {"Soft saturation","Asymmetric saturation","Hard clipping"};if(i==7)return {"1x (Eco)","2x (Standard)","4x (High)"};}
            if constexpr(K==Kind::limiter){if(i==6)return {"Sample peak","4x true-peak estimate"};if(i==7)return {"Manual","Adaptive"};}
            if constexpr(K==Kind::stereo){if(i>=6&&i<=9)return {"Off","On"};}
            return {};
        }
        void presetFile(bool save){
            const auto initial=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(String(name(K))+".studiofxpreset");
            chooser=std::make_unique<FileChooser>(save?"Save Studio effect preset":"Load Studio effect preset",initial,"*.studiofxpreset");
            const auto flags=save?FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles;
            const Component::SafePointer<Editor> safe(this);
            chooser->launchAsync(flags,[safe,save](const FileChooser& fc){
                if(!safe)return;auto f=fc.getResult();if(f==File())return;
                if(save){
                    if(!f.hasFileExtension("studiofxpreset"))f=f.withFileExtension("studiofxpreset");
                    XmlElement xml("StudioFXPreset");xml.setAttribute("version",1);xml.setAttribute("processor",String(id(K)));
                    auto v=safe->plugin.values();for(std::size_t i=0;i<safe->plugin.spec.size();++i)xml.setAttribute(safe->plugin.spec[i].id,double(v[i]));
                    safe->presetStatus.setText(f.replaceWithText(xml.toString())?"Preset saved":"Could not save preset",dontSendNotification);
                }else{
                    if(f.getSize()>65536){safe->presetStatus.setText("Preset too large",dontSendNotification);return;}
                    auto xml=XmlDocument::parse(f);
                    if(!xml||!xml->hasTagName("StudioFXPreset")||xml->getIntAttribute("version")!=1||xml->getStringAttribute("processor")!=id(K)){
                        safe->presetStatus.setText("Wrong processor or preset format",dontSendNotification);return;
                    }
                    auto v=defaults(K);
                    for(std::size_t i=0;i<safe->plugin.spec.size();++i){
                        const auto& spec=safe->plugin.spec[i];if(!xml->hasAttribute(spec.id))continue;const auto value=xml->getStringAttribute(spec.id);const auto* str=value.toRawUTF8();char* end=nullptr;
                        const auto number=std::strtod(str,&end);
                        if(end==str||*end||!std::isfinite(number)||number<spec.low||number>spec.high){
                            safe->presetStatus.setText("Invalid parameter; preset unchanged",dontSendNotification);return;
                        }
                        v[i]=float(number);
                    }
                    safe->apply(v);safe->presetStatus.setText(f.getFileNameWithoutExtension(),dontSendNotification);
                }
            });
        }
        void apply(const Values& v){
            auto& undo=plugin.edit.getUndoManager();undo.beginNewTransaction("Effect preset");
            for(std::size_t i=0;i<plugin.spec.size();++i)plugin.params[i]->setParameter(v[i],sendNotification);
            undo.beginNewTransaction();
        }
        void timerCallback()override{
            for(std::size_t i=0;i<plugin.spec.size();++i){
                if(menus[i].getNumItems()>0){if(!menus[i].isPopupActive())menus[i].setSelectedId(int(plugin.params[i]->getCurrentValue())+1,dontSendNotification);}
                else if(!sliders[i].isMouseButtonDown()&&!sliders[i].isMouseOverOrDragging())sliders[i].setValue(plugin.params[i]->getCurrentValue(),dontSendNotification);
            }
            if(graph)graph->update();
            const auto db=[this](int i){return String(gainDb(plugin.meters[i].load(std::memory_order_relaxed)),1)+" dB";};
            const String peakText=K==Kind::limiter?" | TP est. "+db(6):String{};
            meterLabel.setText("In "+db(0)+"  |  Out "+db(1)+"  |  RMS "+db(2)+"  |  GR "+String(plugin.meters[3].load(std::memory_order_relaxed),1)+" dB | Corr "+String(plugin.meters[4].load(std::memory_order_relaxed),2)+(plugin.meters[5].load(std::memory_order_relaxed)>.5f?" | CLIP":"")+peakText,dontSendNotification);
        }
        Effect& plugin;Label title,meterLabel,detail,presetStatus;ComboBox preset;
        TextButton saveButton{"Save preset"},loadButton{"Load preset"};
        std::unique_ptr<FileChooser> chooser;std::unique_ptr<EqGraph> graph;
        TextButton resetButton{"Reset"},undoButton{"Undo"},redoButton{"Redo"};
        Component content;Viewport viewport;
        std::array<Label,maxParams> labels;std::array<Slider,maxParams> sliders;std::array<ComboBox,maxParams> menus;
    };
    std::unique_ptr<te::Plugin::EditorComponent> createEditor()override{return std::make_unique<Editor>(*this);}
private:
    std::vector<Parameter> spec;Core dsp;
    std::array<CachedValue<float>,maxParams> base;
    std::array<te::AutomatableParameter::Ptr,maxParams> params;
    std::array<std::atomic<float>,7> meters{};
    std::unique_ptr<te::tempo::Sequence> tempo;
    std::array<std::atomic<float>,K==Kind::equalizer?4096:1> spectrum{};
    std::atomic<unsigned> spectrumCursor{0};std::atomic<double> analysisRate{48000.};
};
inline void registerPlugins(te::Engine& engine){
    auto& pm=engine.getPluginManager();
    pm.createBuiltInType<Effect<Kind::equalizer>>();
    pm.createBuiltInType<Effect<Kind::compressor>>();
    pm.createBuiltInType<Effect<Kind::gate>>();
    pm.createBuiltInType<Effect<Kind::deesser>>();
    pm.createBuiltInType<Effect<Kind::delay>>();
    pm.createBuiltInType<Effect<Kind::modulation>>();
    pm.createBuiltInType<Effect<Kind::saturation>>();
    pm.createBuiltInType<Effect<Kind::stereo>>();
    pm.createBuiltInType<Effect<Kind::limiter>>();
    pm.createBuiltInType<Effect<Kind::multiband>>();
}
}
