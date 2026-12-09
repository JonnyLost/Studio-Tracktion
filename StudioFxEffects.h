// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "StudioFxCore.h"
#include "StudioUI.h"
#include <atomic>
#include <memory>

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
    bool producesAudioWhenNoAudioInput()override{return K==Kind::delay||K==Kind::modulation||K==Kind::equalizer;}
    double getTailLength()const override {
        if constexpr(K==Kind::delay){
            const double t=std::max(params[3]->getCurrentValue(),params[4]->getCurrentValue())*.001;
            const double fb=std::clamp(double(params[5]->getCurrentValue())*.01,0.,.95);
            return t*(fb>.001?std::ceil(std::log(.001)/std::log(fb))+1:1);
        }
        return .3;
    }
    int getNumOutputChannelsGivenInputs(int n)override{return std::clamp(n,1,2);}
    BusLayout getBusses()const override{return BusLayout::singleStereoInOut();}
    void initialise(const te::PluginInitialisationInfo& info)override{dsp.prepare(info.sampleRate,values());}
    void deinitialise()override{dsp.release();}
    void reset()override{dsp.reset();}
    void applyToBuffer(const te::PluginRenderContext& c)override{
        auto* b=c.destBuffer;
        if(!b||b->getNumChannels()<1||c.bufferNumSamples<=0)return;
        ScopedNoDenormals noDenormals;
        auto m=dsp.process(b->getWritePointer(0,c.bufferStartSample),
            b->getNumChannels()>1?b->getWritePointer(1,c.bufferStartSample):nullptr,c.bufferNumSamples,values());
        meters[0].store(m.input,std::memory_order_relaxed);meters[1].store(m.output,std::memory_order_relaxed);
        meters[2].store(m.rms,std::memory_order_relaxed);meters[3].store(m.reduction,std::memory_order_relaxed);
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
            String help;
            if constexpr(K==Kind::equalizer)help="Band type: 0 off, 1 bell, 2 low shelf, 3 high shelf, 4 high-pass, 5 low-pass, 6 notch.";
            if constexpr(K==Kind::limiter)help="Sample-peak limiter. True-peak and lookahead are not yet implemented.";
            if constexpr(K==Kind::modulation)help="0 tremolo, 1 auto-pan, 2 chorus, 3 flanger, 4 vibrato, 5 phaser.";
            if constexpr(K==Kind::saturation)help="0 soft, 1 asymmetric, 2 hard clip. Oversampling not yet implemented.";
            if constexpr(K==Kind::multiband)help="Three complementary first-order bands; shared attack and release.";
            if constexpr(K==Kind::delay)help="Independent millisecond times; tempo sync is not yet implemented.";
            detail.setText(help,dontSendNotification);addAndMakeVisible(detail);
            for(std::size_t i=0;i<plugin.spec.size();++i){
                const auto& s=plugin.spec[i];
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
            setSize(studio::appearance.px(610),studio::appearance.px(510));startTimerHz(20);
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
            meterLabel.setBounds(area.removeFromTop(px(28)));
            if(detail.getText().isNotEmpty())detail.setBounds(area.removeFromTop(px(42)));
            viewport.setBounds(area);
            const int row=px(34),width=std::max(px(200),area.getWidth()-px(20));
            content.setSize(width,row*int(plugin.spec.size()));
            auto c=content.getLocalBounds();
            for(std::size_t i=0;i<plugin.spec.size();++i){
                auto r=c.removeFromTop(row);labels[i].setBounds(r.removeFromLeft(width*46/100));sliders[i].setBounds(r.reduced(px(2)));
            }
        }
    private:
        void apply(const Values& v){
            auto& undo=plugin.edit.getUndoManager();undo.beginNewTransaction("Effect preset");
            for(std::size_t i=0;i<plugin.spec.size();++i)plugin.params[i]->setParameter(v[i],sendNotification);
            undo.beginNewTransaction();
        }
        void timerCallback()override{
            for(std::size_t i=0;i<plugin.spec.size();++i)if(!sliders[i].isMouseButtonDown())
                sliders[i].setValue(plugin.params[i]->getCurrentValue(),dontSendNotification);
            const auto db=[this](int i){return String(gainDb(plugin.meters[i].load(std::memory_order_relaxed)),1)+" dB";};
            meterLabel.setText("In "+db(0)+"  |  Out "+db(1)+"  |  RMS "+db(2)+"  |  GR "+String(plugin.meters[3].load(std::memory_order_relaxed),1)+" dB",dontSendNotification);
        }
        Effect& plugin;Label title,meterLabel,detail;ComboBox preset;
        TextButton resetButton{"Reset"},undoButton{"Undo"},redoButton{"Redo"};
        Component content;Viewport viewport;
        std::array<Label,maxParams> labels;std::array<Slider,maxParams> sliders;
    };
    std::unique_ptr<te::Plugin::EditorComponent> createEditor()override{return std::make_unique<Editor>(*this);}
private:
    std::vector<Parameter> spec;Core dsp;
    std::array<CachedValue<float>,maxParams> base;
    std::array<te::AutomatableParameter::Ptr,maxParams> params;
    std::array<std::atomic<float>,4> meters{};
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
