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
inline constexpr std::array kinds{Kind::equalizer,Kind::compressor,Kind::multiband,Kind::limiter,Kind::gate,Kind::deesser,Kind::delay,Kind::modulation,Kind::saturation,Kind::stereo,Kind::analysis};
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
        case Kind::analysis:break;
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
        case Kind::analysis:break;
    }return v;
}
struct FactoryPreset {const char* title;Values values;};
inline std::vector<FactoryPreset> factoryPresets(Kind k){
    if(k==Kind::analysis)return {};
    std::vector<FactoryPreset> out{{"Default",defaults(k)},{characterPreset(k),characterValues(k)}};
    const auto add=[&](const char* title,std::initializer_list<std::pair<int,float>> changes){auto v=defaults(k);for(auto [i,x]:changes)v[std::size_t(i)]=x;out.push_back({title,v});};
    switch(k){
        case Kind::equalizer:
            add("Orchestral warmth",{{3,120},{4,1.5f},{6,2},{15,9000},{16,-1.5f},{18,3}});
            add("Vocal presence",{{3,85},{6,4},{7,280},{8,-2.5f},{11,3200},{12,2.5f},{15,11000},{16,1.5f},{18,3}});
            add("Bass definition",{{3,40},{6,4},{7,220},{8,-3},{11,900},{12,2}});
            add("Tame string harshness",{{11,3300},{13,2.2f},{24,6},{25,-28}});break;
        case Kind::compressor:
            add("Vocal optical",{{3,-23},{4,3},{5,18},{6,160},{10,2},{12,1},{13,90}});
            add("Drum punch",{{3,-18},{4,4},{5,25},{6,90},{10,1},{13,65}});
            add("Parallel rock drums",{{0,40},{3,-30},{4,8},{5,3},{6,75},{10,3},{9,5}});
            add("Orchestral bus",{{3,-12},{4,1.5f},{5,45},{6,250},{7,9},{13,100}});break;
        case Kind::gate:
            add("Gentle room expansion",{{3,-48},{4,2},{5,8},{6,50},{7,220},{8,14}});
            add("Tight electric guitar",{{3,-45},{4,15},{5,.5f},{6,15},{7,60},{8,65}});
            add("Snare isolation",{{3,-25},{4,12},{5,.5f},{6,40},{7,90},{8,50}});break;
        case Kind::deesser:
            add("Bright lead vocal",{{3,7800},{4,-25},{5,7}});
            add("Lower vocal sibilance",{{3,4800},{4,-28},{5,7}});
            add("Soft acoustic guitar",{{3,5000},{4,-26},{5,3}});break;
        case Kind::delay:
            add("Rock slapback",{{0,18},{3,95},{4,110},{5,10},{7,5200}});
            add("Dotted eighth",{{0,24},{5,34},{6,100},{9,1},{10,9},{11,3},{12,5}});
            add("Cinematic two-tap",{{0,32},{5,48},{6,65},{9,1},{10,5},{11,6},{13,1},{14,1}});
            add("Vocal ducked echo",{{0,22},{5,30},{9,1},{10,4},{11,4},{12,16}});break;
        case Kind::modulation:
            add("Vintage electric piano tremolo",{{0,80},{3,0},{4,4.3f},{5,55},{6,90}});
            add("Wide ensemble",{{0,35},{3,2},{4,.35f},{5,62},{6,135}});
            add("Slow rotary organ",{{0,100},{3,6},{4,.8f},{5,75}});
            add("Fast rotary organ",{{0,100},{3,6},{4,6.5f},{5,80}});
            add("Rhythmic autopan",{{0,100},{3,1},{5,80},{9,1},{10,6}});break;
        case Kind::saturation:
            add("Orchestral subtle harmonics",{{0,18},{3,2},{5,14000},{6,-1}});
            add("Tube-inspired vocal",{{0,35},{3,5},{4,1},{5,12000},{6,-4}});
            add("Rock bass edge",{{0,45},{3,12},{4,0},{5,6500},{6,-8},{7,2}});
            add("Hard synth distortion",{{0,70},{3,18},{4,2},{5,9000},{6,-10},{7,2}});break;
        case Kind::stereo:
            add("Narrow centered bass",{{4,-18}});
            add("Gentle wide keys",{{4,2}});
            add("Left-right swap",{{6,1}});break;
        case Kind::limiter:
            add("Transparent bus protection",{{3,0},{4,-1},{5,150},{6,1}});
            add("Orchestral delivery",{{3,0},{4,-2},{5,250},{6,1}});
            add("Rhythmic peak control",{{3,2},{4,-1},{5,55},{7,1}});break;
        case Kind::multiband:
            add("Bass control",{{5,-18},{6,3},{9,1},{12,1}});
            add("Bright mix control",{{6,1},{9,1.3f},{11,-20},{12,2.5f}});
            add("Orchestral balance",{{5,-15},{6,1.4f},{8,-14},{9,1.3f},{11,-16},{12,1.4f},{14,45},{15,250}});break;
        case Kind::analysis:break;
    }
    return out;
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
    bool isSynth() override {return false;}
    bool takesMidiInput() override {return false;}
    bool canBeAddedToRack()override{return false;}
    bool canBeAddedToClip()override{return false;}
    bool noTail()override{return false;}
    bool producesAudioWhenNoAudioInput()override{return K==Kind::delay||K==Kind::modulation||K==Kind::equalizer||K==Kind::limiter||K==Kind::saturation;}
    double getTailLength()const override {
        if constexpr(K==Kind::delay){
            if(params[15]->getCurrentValue()>.5f)return 120.;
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
    bool canBeAddedToFolderTrack()override{return true;}
    bool canSidechain()override{return supportsSidechain(K)&&!isInRack();}
    BusLayout getBusses()const override{
        auto b=BusLayout::singleStereoInOut();
        if constexpr(supportsSidechain(K))b.inputs.push_back(te::ChannelConfiguration::stereo());
        return b;
    }
    void getChannelNames(StringArray* ins,StringArray* outs)override{
        te::Plugin::getChannelNames(ins,outs);
        if constexpr(supportsSidechain(K))if(ins){ins->add("Sidechain L");ins->add("Sidechain R");}
    }
    // Restrict to regular audio tracks; reject obvious dependency cycles.
    bool eligibleSource(te::AudioTrack& source){
        if constexpr(!supportsSidechain(K))return false;
        auto* owner=dynamic_cast<te::AudioTrack*>(getOwnerTrack());
        if(!owner||owner==&source||source.getOutput().getDestinationTrack()!=nullptr||owner->getOutput().getDestinationTrack()!=nullptr)return false;
        // A track already consuming a sidechain is excluded as a source; this
        // conservative policy avoids nested/cyclic sidechain graphs.
        for(auto* p:source.pluginList.getPlugins())if(p->getSidechainSourceID().isValid())return false;
        // Neither track may be the source of a dependency back into itself.
        for(auto* p:owner->pluginList.getPlugins())if(p!=this&&p->getSidechainSourceID().isValid())return false;
        for(auto* t:te::getAudioTracks(edit))if(t==&source)for(auto* p:t->pluginList.getPlugins())if(p->getSidechainSourceID()==owner->itemID)return false;
        // If this owner feeds another sidechain, adding a new incoming edge
        // would form an unsupported nested topology.
        for(auto* t:te::getAudioTracks(edit))for(auto* p:t->pluginList.getPlugins())if(p!=this&&p->getSidechainSourceID()==owner->itemID)return false;
        return true;
    }
    bool selectSidechain(te::EditItemID source){
        if constexpr(!supportsSidechain(K))return false;
        if(edit.getTransport().isPlaying()||edit.getTransport().isRecording())return false;
        auto* owner=dynamic_cast<te::AudioTrack*>(getOwnerTrack());
        if(!owner||owner->isFrozen(te::Track::anyFreeze))return false;
        if(source.isValid()){
            auto* t=te::findAudioTrackForID(edit,source);
            if(!t||!eligibleSource(*t))return false;
        }
        auto& undo=edit.getUndoManager();undo.beginNewTransaction("Change sidechain source");
        externalKeyActive.store(source.isValid(),std::memory_order_release);
        setSidechainSourceID(source);
        if(source.isValid()&&getNumWires()==0)guessSidechainRouting();
        undo.beginNewTransaction();return true;
    }
    void initialise(const te::PluginInitialisationInfo& info)override{if constexpr(supportsSidechain(K))externalKeyActive.store(getSidechainSourceID().isValid(),std::memory_order_release);if constexpr(K==Kind::delay||K==Kind::modulation)tempo=std::make_unique<te::tempo::Sequence>(edit.tempoSequence.getInternalSequence());dsp.prepare(info.sampleRate,values());analysisRate.store(info.sampleRate);spectrumCursor.store(0);for(auto& v:spectrum)v.store(0);phaseCursor.store(0);for(auto& v:phaseL)v.store(0);for(auto& v:phaseR)v.store(0);peakHold.store(0);clipHold.store(false);}
    void deinitialise()override{dsp.release();tempo.reset();}
    void reset()override{dsp.reset();}
    void applyToBuffer(const te::PluginRenderContext& c)override{
        auto* b=c.destBuffer;
        if(!b||b->getNumChannels()<1||c.bufferNumSamples<=0)return;
        ScopedNoDenormals noDenormals;
        if constexpr(K==Kind::analysis||K==Kind::stereo)if(resetAnalysis.exchange(false)){dsp.reset();peakHold.store(0);clipHold.store(false);phaseCursor.store(0);spectrumCursor.store(0);}
        const bool useExternalKey=supportsSidechain(K)&&externalKeyActive.load(std::memory_order_acquire);
        auto m=dsp.process(b->getWritePointer(0,c.bufferStartSample),
            b->getNumChannels()>1?b->getWritePointer(1,c.bufferStartSample):nullptr,c.bufferNumSamples,values(),tempo?tempo->getBpmAt(c.editTime.getStart()):120.,
            useExternalKey&&b->getNumChannels()>2?b->getReadPointer(2,c.bufferStartSample):nullptr,
            useExternalKey&&b->getNumChannels()>3?b->getReadPointer(3,c.bufferStartSample):nullptr);
        meters[0].store(m.input,std::memory_order_relaxed);meters[1].store(m.output,std::memory_order_relaxed);
        meters[2].store(m.rms,std::memory_order_relaxed);meters[3].store(m.reduction,std::memory_order_relaxed);
        meters[4].store(m.correlation,std::memory_order_relaxed);meters[5].store(m.clipping?1.f:0.f,std::memory_order_relaxed);meters[6].store(m.truePeak,std::memory_order_relaxed);
        if constexpr(K==Kind::analysis){meters[7].store(m.loudness.momentary);meters[8].store(m.loudness.shortTerm);meters[9].store(m.loudness.integrated);meters[10].store(m.loudness.range);}
        if constexpr(K==Kind::analysis||K==Kind::stereo){
            peakHold.store(std::max(peakHold.load(),K==Kind::analysis?m.truePeak:m.output));if(m.clipping)clipHold.store(true);
            auto p=phaseCursor.load(std::memory_order_relaxed);const auto* l=b->getReadPointer(0,c.bufferStartSample);const auto* r=b->getNumChannels()>1?b->getReadPointer(1,c.bufferStartSample):l;
            for(int i=0;i<c.bufferNumSamples;++i){const auto j=(p++)%phaseL.size();phaseL[j].store(l[i],std::memory_order_relaxed);phaseR[j].store(r[i],std::memory_order_relaxed);}phaseCursor.store(p,std::memory_order_release);
        }
        if constexpr(K==Kind::equalizer||K==Kind::analysis){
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
    float gainReductionDb() const noexcept {return meters[3].load(std::memory_order_relaxed);}
    Values values()const noexcept {
        Values v{};for(std::size_t i=0;i<spec.size();++i)v[i]=params[i]->getCurrentValue();return v;
    }
    class EqGraph final:public Component
    {
    public:
        explicit EqGraph(Effect& e):plugin(e){setTitle(K==Kind::analysis?"Mid-channel spectrum":"Equalizer response and mid spectrum");bins.fill(-120);}
        void update(){
            if constexpr(K!=Kind::equalizer&&K!=Kind::analysis)return;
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
            if constexpr(K==Kind::equalizer){
            auto v=plugin.values();std::array<Biquad::Coefs,4> coefs;
            for(int i=0;i<4;++i){int t=3+i*4;coefs[i]=Biquad::make(int(v[t+3]),v[t],v[t+1],v[t+2],rate);}
            Path response;
            for(int i=0;i<=256;++i){
                const float hz=20.f*std::pow(1000.f,i/256.f);
                const auto z=std::polar(1.,-2*std::numbers::pi*hz/rate);double gain=1;
                for(int j=0;j<4;++j){const auto& c=coefs[j];const auto magnitude=std::abs((c.b0+c.b1*z+c.b2*z*z)/(1.+c.a1*z+c.a2*z*z));const int type=int(v[6+j*4]);gain*=std::pow(magnitude,(type==4||type==5)?1+int(v[31+j]):1);}
                const float y=yFor(float(20*std::log10(std::max(gain,1e-9))));
                if(i==0)response.startNewSubPath(xFor(hz),y);else response.lineTo(xFor(hz),y);
            }
            g.setColour(studio::colours::action);g.strokePath(response,PathStrokeType(2));
            for(int i=0;i<4;++i){int t=3+i*4;auto p=point(v,t);g.setColour(studio::colours::action);g.fillEllipse(p.x-6,p.y-6,12,12);g.setColour(studio::colours::text);g.drawFittedText(String(i+1),Rectangle<int>(int(p.x)-8,int(p.y)-8,16,16),Justification::centred,1);}
            }
            g.setColour(studio::colours::secondary);g.drawFittedText("20 Hz                       200 Hz                      2 kHz                    20 kHz",getLocalBounds().removeFromBottom(18),Justification::centred,1);
        }
        void mouseDown(const MouseEvent& e)override{
            if constexpr(K!=Kind::equalizer)return;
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
    class StereoScope final:public Component
    {
    public:
        explicit StereoScope(Effect& e):plugin(e){setTitle("Stereo mid-side phase scope");}
        void paint(Graphics& g)override{
            auto area=getLocalBounds().reduced(5).toFloat();
            g.setColour(studio::colours::well);g.fillRoundedRectangle(area,5);
            auto plot=area.withTrimmedBottom(18);const auto center=plot.getCentre();
            const float radius=.46f*std::min(plot.getWidth(),plot.getHeight());
            g.setColour(studio::colours::divider);g.drawEllipse(center.x-radius,center.y-radius,2*radius,2*radius,1);
            g.drawHorizontalLine(roundToInt(center.y),center.x-radius,center.x+radius);g.drawVerticalLine(roundToInt(center.x),center.y-radius,center.y+radius);
            const auto end=plugin.phaseCursor.load(std::memory_order_acquire);
            const unsigned count=std::min(end,512u);
            g.setColour(studio::colours::action.withAlpha(.5f));
            for(unsigned i=0;i<count;++i){
                const auto j=(end-count+i)%plugin.phaseL.size();
                const float l=plugin.phaseL[j].load(std::memory_order_relaxed),r=plugin.phaseR[j].load(std::memory_order_relaxed);
                const float mid=std::clamp((l+r)*.5f,-1.f,1.f),side=std::clamp((l-r)*.5f,-1.f,1.f);
                g.fillEllipse(center.x+side*radius-1,center.y-mid*radius-1,2,2);
            }
            g.setColour(studio::colours::secondary);g.drawFittedText("Side horizontal / Mid vertical",getLocalBounds().removeFromBottom(18),Justification::centred,1);
        }
    private:Effect& plugin;
    };
    class Editor final:public te::Plugin::EditorComponent,private Timer
    {
    public:
        explicit Editor(Effect& p):plugin(p)
        {
            title.setText(name(K),dontSendNotification);title.setColour(Label::textColourId,studio::colours::text);
            title.setFont(FontOptions(float(studio::appearance.px(20))));
            addAndMakeVisible(title);
            for(std::size_t i=0;i<factory.size();++i)preset.addItem(factory[i].title,int(i+1));
            preset.setTextWhenNothingSelected("Factory presets");
            preset.onChange=[this]{
                if(preset.getSelectedId()==0)return;
                const auto index=std::size_t(preset.getSelectedId()-1);if(index<factory.size())apply(factory[index].values);
                preset.setSelectedId(0,dontSendNotification);
            };
            addAndMakeVisible(preset);
            if constexpr(K!=Kind::analysis){compare.setTooltip("Store current A and B settings in this editor; click to compare");compare.onClick=[this]{auto now=plugin.values();if(!hasCompare){snapshot=now;hasCompare=true;compare.setButtonText("A stored");return;}auto next=snapshot;snapshot=now;apply(next);compare.setButtonText(compare.getButtonText()=="Recall B"?"Recall A":"Recall B");};addAndMakeVisible(compare);}
            resetButton.onClick=[this]{if constexpr(K==Kind::analysis)plugin.resetAnalysis.store(true);else apply(defaults(K));};addAndMakeVisible(resetButton);
            undoButton.onClick=[this]{plugin.edit.getUndoManager().undo();};addAndMakeVisible(undoButton);
            redoButton.onClick=[this]{plugin.edit.getUndoManager().redo();};addAndMakeVisible(redoButton);
            addAndMakeVisible(meterLabel);
            saveButton.onClick=[this]{presetFile(true);};loadButton.onClick=[this]{presetFile(false);};
            addAndMakeVisible(saveButton);addAndMakeVisible(loadButton);addAndMakeVisible(presetStatus);
            if constexpr(K==Kind::equalizer||K==Kind::analysis){graph=std::make_unique<EqGraph>(plugin);addAndMakeVisible(*graph);}
            if constexpr(K==Kind::analysis||K==Kind::stereo){scope=std::make_unique<StereoScope>(plugin);addAndMakeVisible(*scope);clearPeak.onClick=[this]{plugin.resetAnalysis.store(true);};clearPeak.setTooltip("Reset peak hold, clip latch and analysis history");addAndMakeVisible(clearPeak);}
            if constexpr(K==Kind::analysis){preset.setVisible(false);saveButton.setVisible(false);loadButton.setVisible(false);undoButton.setVisible(false);redoButton.setVisible(false);resetButton.setVisible(false);analysisText.setFont(uiFont(14));analysisText.setJustificationType(Justification::topLeft);addAndMakeVisible(analysisText);}
            if constexpr(supportsSidechain(K)){sidechain.setButtonText("Sidechain: Internal");sidechain.onClick=[this]{showSidechains();};sidechain.setTooltip("Choose an external detector track while stopped");addAndMakeVisible(sidechain);}
            String help;
            if constexpr(K==Kind::equalizer)help="Drag a band to adjust frequency and gain. Gray trace: mid spectrum. Dynamic attenuation is not shown in the static response.";
            if constexpr(K==Kind::limiter)help="Fixed 5 ms + detector lookahead. Four-phase estimated true peak with safety margin; not certified.";
            if constexpr(K==Kind::modulation)help="Modulation character, free or tempo-based rate, waveform and rotary horn balance.";
            if constexpr(K==Kind::saturation)help="1x, 2x or 4x processing; wet and dry paths share fixed 16-sample latency.";
            if constexpr(K==Kind::multiband)help="Three complementary first-order bands; shared or individual timing.";
            if constexpr(K==Kind::delay)help="Milliseconds or project tempo; two-tap, ducking and feedback character options.";
            if constexpr(K==Kind::analysis)help="K-weighted loudness estimates. 400 ms momentary, 3 s short-term and gated integrated. Formal conformance tests pending.";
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
            auto bar=area.removeFromTop(px(30));preset.setBounds(bar.removeFromLeft(px(190)));
            resetButton.setBounds(bar.removeFromLeft(px(80)).reduced(px(2)));undoButton.setBounds(bar.removeFromLeft(px(65)).reduced(px(2)));redoButton.setBounds(bar.removeFromLeft(px(65)).reduced(px(2)));compare.setBounds(bar.removeFromLeft(px(90)).reduced(px(2)));
            auto files=area.removeFromTop(px(30));saveButton.setBounds(files.removeFromLeft(px(112)).reduced(px(2)));loadButton.setBounds(files.removeFromLeft(px(112)).reduced(px(2)));presetStatus.setBounds(files);
            meterLabel.setBounds(area.removeFromTop(px(28)));
            if constexpr(supportsSidechain(K))sidechain.setBounds(area.removeFromTop(px(30)).reduced(px(2)));
            if(detail.getText().isNotEmpty())detail.setBounds(area.removeFromTop(px(42)));
            if constexpr(K==Kind::analysis){resetButton.setBounds({});clearPeak.setBounds(area.removeFromTop(px(28)).removeFromRight(px(130)));auto plots=area.removeFromTop(std::min(px(180),area.getHeight()/2));graph->setBounds(plots.removeFromLeft(plots.getWidth()*2/3).reduced(px(2)));scope->setBounds(plots.reduced(px(2)));analysisText.setBounds(area.reduced(px(4)));return;}
            if constexpr(K==Kind::stereo){clearPeak.setBounds(area.removeFromTop(px(28)).removeFromRight(px(130)));scope->setBounds(area.removeFromTop(std::min(px(150),area.getHeight()/2)));}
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
        void showSidechains(){
            if constexpr(!supportsSidechain(K))return;
            PopupMenu menu;const auto current=plugin.getSidechainSourceID();
            const auto safe=Component::SafePointer<Editor>(this);
            menu.addItem("Internal detector",true,!current.isValid(),[safe]{if(safe)safe->plugin.selectSidechain({});});
            for(auto* t:te::getAudioTracks(plugin.edit)){
                const auto id=t->itemID;
                if(!plugin.eligibleSource(*t))continue;
                menu.addItem(t->getName(),true,id==current,[safe,id]{if(safe)safe->plugin.selectSidechain(id);});
            }
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&sidechain));
        }
        StringArray choices(std::size_t i)const{
            if(i==2)return {"Active","Bypassed"};
            if constexpr(K==Kind::equalizer){if(i>=31&&i<=34)return {"12 dB/oct","24 dB/oct","36 dB/oct"};if(i==6||i==10||i==14||i==18)return {"Off","Bell","Low shelf","High shelf","High-pass","Low-pass","Notch","Band-pass"};if(i==19)return {"Stereo","Mid","Side","Left","Right"};}
            if constexpr(K==Kind::compressor){if(i==8)return {"Peak","RMS"};if(i==10)return {"Transparent","VCA-inspired","Optical-inspired","FET-inspired","Tube-inspired"};if(i==11||i==12)return {"Off","On"};}
            if constexpr(K==Kind::multiband){if(i==22)return {"Shared","Per band"};if(i==23)return {"All","Low","Mid","High"};if(i>=24&&i<=26)return {"Active","Bypassed"};if(i>=27&&i<=29)return {"Compression","Expansion"};}
            if constexpr(K==Kind::delay){if(i==9)return {"Milliseconds","Project tempo"};if(i==10||i==11)return {"1/16","Dotted 1/16","1/8 triplet","1/8","1/4","Dotted 1/4","1/2","1/4 triplet","1/2 triplet","Dotted 1/8"};if(i==13)return {"Single","Two taps"};if(i==14)return {"Clean","Gentle saturation","Strong saturation"};if(i==15)return {"Off","Freeze"};}
            if constexpr(K==Kind::deesser){if(i==6)return {"Wideband","Split band"};if(i==7)return {"Off","Listen to detector"};}
            if constexpr(K==Kind::modulation){if(i==3)return {"Tremolo","Auto-pan","Chorus","Flanger","Vibrato","Phaser","Rotary speaker"};if(i==8)return {"Sine","Triangle","Rounded square"};if(i==9)return {"Hertz","Project tempo"};if(i==10)return {"1/16","Dotted 1/16","1/8 triplet","1/8","1/4","Dotted 1/4","1/2","1/4 triplet","1/2 triplet","Dotted 1/8"};}
            if constexpr(K==Kind::saturation){if(i==4)return {"Soft saturation","Asymmetric saturation","Hard clipping"};if(i==7)return {"1x (Eco)","2x (Standard)","4x (High)"};}
            if constexpr(K==Kind::limiter){if(i==6)return {"Sample peak","4x true-peak estimate"};if(i==7)return {"Manual","Adaptive"};}
            if constexpr(K==Kind::stereo){if(i>=6&&i<=9)return {"Off","On"};if(i==10)return {"Stereo","Left to both","Right to both","Mid","Side"};}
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
            if constexpr(supportsSidechain(K)){
                const auto source=plugin.getSidechainSourceName();
                sidechain.setButtonText("Sidechain: "+(source.isEmpty()?String("Internal"):source));
                sidechain.setEnabled(dynamic_cast<te::AudioTrack*>(plugin.getOwnerTrack())!=nullptr&&!plugin.edit.getTransport().isPlaying()&&!plugin.edit.getTransport().isRecording());
            }
            for(std::size_t i=0;i<plugin.spec.size();++i){
                if(menus[i].getNumItems()>0){if(!menus[i].isPopupActive())menus[i].setSelectedId(int(plugin.params[i]->getCurrentValue())+1,dontSendNotification);}
                else if(!sliders[i].isMouseButtonDown()&&!sliders[i].isMouseOverOrDragging())sliders[i].setValue(plugin.params[i]->getCurrentValue(),dontSendNotification);
            }
            if(graph)graph->update();if(scope)scope->repaint();
            const auto db=[this](int i){return String(gainDb(plugin.meters[i].load(std::memory_order_relaxed)),1)+" dB";};
            const String peakText=(K==Kind::limiter||K==Kind::analysis)?" | TP est. "+db(6):K==Kind::stereo?" | Hold "+String(gainDb(plugin.peakHold.load()),1)+" dB"+(plugin.clipHold.load()?" CLIP":""):String{};
            if constexpr(K==Kind::analysis){auto lu=[this](int i){const auto v=plugin.meters[i].load();return v<=-119.f?String("--"):String(v,1);};analysisText.setText("Momentary  "+lu(7)+" LUFS   |   Short-term  "+lu(8)+" LUFS\nIntegrated  "+lu(9)+" LUFS   |   Range  "+lu(10)+" LU\nTrue peak hold (est.)  "+String(gainDb(plugin.peakHold.load()),1)+" dBTP"+(plugin.clipHold.load()?"   |   CLIP":""),dontSendNotification);}
            meterLabel.setText("In "+db(0)+"  |  Out "+db(1)+"  |  RMS "+db(2)+"  |  GR "+String(plugin.meters[3].load(std::memory_order_relaxed),1)+" dB | Corr "+String(plugin.meters[4].load(std::memory_order_relaxed),2)+(plugin.meters[5].load(std::memory_order_relaxed)>.5f?" | CLIP":"")+peakText,dontSendNotification);
        }
        Effect& plugin;Label title,meterLabel,detail,presetStatus,analysisText;ComboBox preset;
        const std::vector<FactoryPreset> factory=factoryPresets(K);
        TextButton saveButton{"Save preset"},loadButton{"Load preset"},sidechain{"Sidechain: Internal"};
        std::unique_ptr<FileChooser> chooser;std::unique_ptr<EqGraph> graph;std::unique_ptr<StereoScope> scope;TextButton clearPeak{"Reset meters"};
        TextButton resetButton{"Reset"},undoButton{"Undo"},redoButton{"Redo"},compare{"Store A"};
        Values snapshot{};bool hasCompare=false;
        Component content;Viewport viewport;
        std::array<Label,maxParams> labels;std::array<Slider,maxParams> sliders;std::array<ComboBox,maxParams> menus;
    };
    std::unique_ptr<te::Plugin::EditorComponent> createEditor()override{return std::make_unique<Editor>(*this);}
private:
    std::vector<Parameter> spec;Core dsp;
    std::array<CachedValue<float>,maxParams> base;
    std::array<te::AutomatableParameter::Ptr,maxParams> params;
    std::atomic<bool> externalKeyActive{false};
    std::array<std::atomic<float>,11> meters{};std::atomic<bool> resetAnalysis{false};
    std::unique_ptr<te::tempo::Sequence> tempo;
    std::array<std::atomic<float>,(K==Kind::equalizer||K==Kind::analysis)?4096:1> spectrum{};
    std::array<std::atomic<float>,(K==Kind::stereo||K==Kind::analysis)?4096:1> phaseL{},phaseR{};
    std::atomic<unsigned> phaseCursor{0};std::atomic<float> peakHold{0};std::atomic<bool> clipHold{false};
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
    pm.createBuiltInType<Effect<Kind::analysis>>();
}
}
