// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>
#include "StudioFxAdvanced.h"
#include "StudioFxLoudness.h"
#include <memory>

namespace studio::fx
{
enum class Kind { equalizer, compressor, gate, deesser, delay, modulation, saturation, stereo, limiter, multiband, analysis };
struct Parameter { const char* id; const char* label; float low, high, initial, step; };
inline constexpr std::size_t maxParams=40;
inline constexpr bool supportsSidechain(Kind k){return k==Kind::compressor||k==Kind::gate||k==Kind::deesser||k==Kind::equalizer;}
using Values=std::array<float,maxParams>;
inline const char* name(Kind k)
{
    switch(k){
        case Kind::equalizer:return "Studio Equalizer";
        case Kind::compressor:return "Studio Compressor";
        case Kind::gate:return "Studio Gate";
        case Kind::deesser:return "Studio De-Esser";
        case Kind::delay:return "Studio Delay";
        case Kind::modulation:return "Studio Modulation";
        case Kind::saturation:return "Studio Saturation";
        case Kind::stereo:return "Studio Stereo";
        case Kind::limiter:return "Studio Limiter";
        case Kind::multiband:return "Studio Multiband Dynamics";
        case Kind::analysis:return "Studio Audio Analysis";
    } return "";
}
inline const char* id(Kind k)
{
    switch(k){
        case Kind::equalizer:return "studioFxEqualizerV1";
        case Kind::compressor:return "studioFxCompressorV1";
        case Kind::gate:return "studioFxGateV1";
        case Kind::deesser:return "studioFxDeesserV1";
        case Kind::delay:return "studioFxDelayV1";
        case Kind::modulation:return "studioFxModulationV1";
        case Kind::saturation:return "studioFxSaturationV1";
        case Kind::stereo:return "studioFxStereoV1";
        case Kind::limiter:return "studioFxLimiterV1";
        case Kind::multiband:return "studioFxMultibandV1";
        case Kind::analysis:return "studioFxAnalysisV1";
    } return "";
}
inline std::vector<Parameter> parameters(Kind k)
{
    if(k==Kind::analysis)return {};
    std::vector<Parameter> p{{"mix","Wet mix (%)",0,100,100,.1f},{"output","Output (dB)",-24,12,0,.1f},{"bypass","Bypass (0/1)",0,1,0,1}};
    auto add=[&](std::initializer_list<Parameter> a){p.insert(p.end(),a);};
    switch(k){
        case Kind::equalizer:
            add({{"f1","Band 1 frequency (Hz)",20,20000,100,1},{"g1","Band 1 gain (dB)",-18,18,0,.1f},{"q1","Band 1 Q",.2f,10,.707f,.01f},{"t1","Band 1 type",0,7,1,1},
                 {"f2","Band 2 frequency (Hz)",20,20000,400,1},{"g2","Band 2 gain (dB)",-18,18,0,.1f},{"q2","Band 2 Q",.2f,10,1,.01f},{"t2","Band 2 type",0,7,1,1},
                 {"f3","Band 3 frequency (Hz)",20,20000,2500,1},{"g3","Band 3 gain (dB)",-18,18,0,.1f},{"q3","Band 3 Q",.2f,10,1,.01f},{"t3","Band 3 type",0,7,1,1},
                 {"f4","Band 4 frequency (Hz)",20,20000,8000,1},{"g4","Band 4 gain (dB)",-18,18,0,.1f},{"q4","Band 4 Q",.2f,10,.707f,.01f},{"t4","Band 4 type",0,7,1,1},
                 {"channel","Channel (0 stereo / 1 mid / 2 side / 3 L / 4 R)",0,4,0,1},
                 {"dyn1","Band 1 dynamic range (dB)",0,18,0,.1f},{"th1","Band 1 dynamic threshold (dB)",-60,0,-24,.1f},
                 {"dyn2","Band 2 dynamic range (dB)",0,18,0,.1f},{"th2","Band 2 dynamic threshold (dB)",-60,0,-24,.1f},
                 {"dyn3","Band 3 dynamic range (dB)",0,18,0,.1f},{"th3","Band 3 dynamic threshold (dB)",-60,0,-24,.1f},
                 {"dyn4","Band 4 dynamic range (dB)",0,18,0,.1f},{"th4","Band 4 dynamic threshold (dB)",-60,0,-24,.1f},
                 {"dynAttack","Dynamic attack (ms)",1,200,12,1},{"dynRelease","Dynamic release (ms)",10,1000,120,1}});break;
        case Kind::compressor:
            add({{"threshold","Threshold (dB)",-60,0,-18,.1f},{"ratio","Ratio",1,20,3,.1f},{"attack","Attack (ms)",.1f,200,15,.1f},{"release","Release (ms)",10,1500,120,1},{"knee","Knee (dB)",0,24,6,.1f},{"detector","Detector (0 peak / 1 RMS)",0,1,0,1},{"makeup","Makeup (dB)",-12,24,0,.1f},
                 {"character","Response character",0,4,0,1},{"autoMakeup","Automatic makeup",0,1,0,1},{"autoRelease","Adaptive release",0,1,0,1},
                 {"detHP","Detector high-pass (Hz)",0,500,0,1}});break;
        case Kind::gate:
            add({{"threshold","Threshold (dB)",-90,0,-48,.1f},{"ratio","Expansion ratio",1,20,8,.1f},{"attack","Attack (ms)",.1f,100,2,.1f},{"hold","Hold (ms)",0,500,40,1},{"release","Release (ms)",5,1500,150,1},{"range","Range (dB)",0,90,60,.1f},{"hysteresis","Hysteresis (dB)",0,12,3,.1f}});break;
        case Kind::deesser:
            add({{"frequency","Detection frequency (Hz)",2000,12000,6500,1},{"threshold","Threshold (dB)",-60,0,-28,.1f},{"range","Maximum reduction (dB)",0,24,8,.1f},{"split","Mode (0 wide / 1 split)",0,1,1,1},{"audition","Detection audition (0/1)",0,1,0,1}});break;
        case Kind::delay:
            p[0].initial=25;
            add({{"left","Left time (ms)",1,2000,250,1},{"right","Right time (ms)",1,2000,375,1},{"feedback","Feedback (%)",0,95,30,.1f},{"cross","Cross-feedback (%)",0,100,0,.1f},{"lowpass","Feedback low-pass (Hz)",200,20000,8000,1},{"highpass","Feedback high-pass (Hz)",20,2000,80,1},
                 {"sync","Timing",0,1,0,1},{"leftDivision","Left note division",0,9,4,1},{"rightDivision","Right note division",0,9,5,1},
                 {"duck","Ducking (dB)",0,24,0,.1f},{"taps","Tap pattern",0,1,0,1},{"character","Feedback character",0,2,0,1}});break;
        case Kind::modulation:
            p[0].initial=35;
            add({{"mode","Mode",0,6,2,1},{"rate","Rate (Hz)",.05f,15,.6f,.01f},{"depth","Depth (%)",0,100,45,.1f},{"phase","Stereo phase (degrees)",0,180,90,1},{"feedback","Feedback (%)",-85,85,15,.1f},
                 {"wave","Waveform",0,2,0,1},{"sync","Timing",0,1,0,1},{"division","Cycle note division",0,9,4,1},{"rotorBalance","Horn balance (%)",0,100,50,1}});break;
        case Kind::saturation:
            p[0].initial=20;
            add({{"drive","Drive (dB)",0,30,6,.1f},{"character","Character (0 soft / 1 asymmetric / 2 hard)",0,2,0,1},{"tone","Tone low-pass (Hz)",500,20000,16000,1},{"compensation","Compensation (dB)",-30,0,-3,.1f},{"quality","Oversampling",0,2,1,1}});break;
        case Kind::stereo:
            add({{"mid","Mid gain (dB)",-24,12,0,.1f},{"side","Side gain (dB)",-60,12,0,.1f},{"balance","Balance (%)",-100,100,0,.1f},{"swap","Swap channels (0/1)",0,1,0,1},{"invertL","Invert left (0/1)",0,1,0,1},{"invertR","Invert right (0/1)",0,1,0,1},{"mono","Mono (0/1)",0,1,0,1}});break;
        case Kind::limiter:
            p[1].high=0;
            add({{"input","Input (dB)",-12,24,0,.1f},{"ceiling","Ceiling (dB)",-12,0,-1,.1f},{"release","Release (ms)",5,1500,80,1},{"peakMode","Peak detection",0,1,1,1},{"autoRelease","Adaptive release",0,1,0,1}});break;
        case Kind::multiband:
            add({{"lowCross","Low crossover (Hz)",60,1500,180,1},{"highCross","High crossover (Hz)",1600,12000,3000,1},
                {"lowThreshold","Low threshold (dB)",-60,0,-18,.1f},{"lowRatio","Low ratio",1,20,2,.1f},{"lowGain","Low gain (dB)",-18,18,0,.1f},
                {"midThreshold","Mid threshold (dB)",-60,0,-18,.1f},{"midRatio","Mid ratio",1,20,2,.1f},{"midGain","Mid gain (dB)",-18,18,0,.1f},
                {"highThreshold","High threshold (dB)",-60,0,-18,.1f},{"highRatio","High ratio",1,20,2,.1f},{"highGain","High gain (dB)",-18,18,0,.1f},
                {"attack","Attack (ms)",.1f,200,15,.1f},{"release","Release (ms)",10,1500,120,1},
                {"lowAttack","Low attack (ms)",.1f,200,15,.1f},{"lowRelease","Low release (ms)",10,1500,120,1},
                {"midAttack","Mid attack (ms)",.1f,200,15,.1f},{"midRelease","Mid release (ms)",10,1500,120,1},
                {"highAttack","High attack (ms)",.1f,200,15,.1f},{"highRelease","High release (ms)",10,1500,120,1},
                {"individualTimes","Timing mode",0,1,0,1},{"solo","Band solo",0,3,0,1},
                {"lowBypass","Low bypass",0,1,0,1},{"midBypass","Mid bypass",0,1,0,1},{"highBypass","High bypass",0,1,0,1}});break;
        case Kind::analysis:break;
    }
    if(supportsSidechain(k))p.push_back({"sideGain","Sidechain gain (dB)",-24,24,0,.1f});
    if(k==Kind::equalizer)add({{"slope1","Band 1 cut slope",0,2,0,1},{"slope2","Band 2 cut slope",0,2,0,1},{"slope3","Band 3 cut slope",0,2,0,1},{"slope4","Band 4 cut slope",0,2,0,1}});
    if(k==Kind::compressor)add({{"link","Stereo link (%)",0,100,100,1}});
    if(k==Kind::gate)add({{"detHP","Detector high-pass (Hz)",0,2000,0,1}});
    if(k==Kind::delay)add({{"freeze","Freeze echoes",0,1,0,1},{"modDepth","Feedback modulation (ms)",0,8,0,.1f},{"modRate","Feedback modulation (Hz)",.05f,5,.4f,.01f}});
    if(k==Kind::multiband)add({{"lowMode","Low dynamics mode",0,1,0,1},{"midMode","Mid dynamics mode",0,1,0,1},{"highMode","High dynamics mode",0,1,0,1}});
    if(k==Kind::stereo)add({{"listen","Monitoring",0,4,0,1}});
    return p;
}
inline constexpr int sideGainIndex(Kind k){return k==Kind::equalizer?30:k==Kind::compressor?14:k==Kind::gate?10:8;}
inline float dbGain(float db) noexcept {return std::pow(10.f,db*.05f);}
inline float gainDb(float x) noexcept {return 20.f*std::log10(std::max(1e-12f,x));}
inline float coeff(float ms,double sr) noexcept {return std::exp(-1.f/(std::max(.01f,ms)*.001f*float(sr)));}
inline float lpCoeff(float hz,double sr) noexcept {return 1.f-std::exp(-2.f*std::numbers::pi_v<float>*std::clamp(hz,10.f,float(sr*.45))/float(sr));}
inline float clean(float x) noexcept {return std::isfinite(x)&&std::abs(x)>1e-20f?x:0.f;}
inline float compressionDb(float level,float threshold,float ratio,float knee) noexcept
{
    const float x=level-threshold, slope=1.f/std::max(1.f,ratio)-1.f;
    if(knee<=0) return slope*std::max(0.f,x);
    if(x<=-knee*.5f)return 0;
    if(x>=knee*.5f)return slope*x;
    const float t=x+knee*.5f;return slope*t*t/(2*knee);
}
inline float noteBeats(int division) noexcept {
    constexpr std::array<float,10> beats{.25f,.375f,1.f/3,.5f,1.f,1.5f,2.f,2.f/3,4.f/3,.75f};
    return beats[std::size_t(std::clamp(division,0,9))];
}
inline float noteMs(int division,double bpm) noexcept {return noteBeats(division)*60000.f/float(std::clamp(std::isfinite(bpm)?bpm:120.,20.,400.));}
struct Meter {float input=0,output=0,rms=0,reduction=0,correlation=0,truePeak=0;bool clipping=false;Loudness::Reading loudness{};};
struct Biquad
{
    struct Coefs {double b0=1,b1=0,b2=0,a1=0,a2=0;};
    Coefs c; double z1=0,z2=0;
    float tick(float x) noexcept {
        const double y=c.b0*x+z1;
        z1=c.b1*x-c.a1*y+z2;z2=c.b2*x-c.a2*y;
        if(!std::isfinite(y)||!std::isfinite(z1)||!std::isfinite(z2)){z1=z2=0;return 0;}
        if(std::abs(z1)<1e-24)z1=0;if(std::abs(z2)<1e-24)z2=0;
        return float(y);
    }
    static Coefs make(int type,float f,float g,float q,double sr) noexcept
    {
        if(type==0)return {};
        const double w=2*std::numbers::pi*std::clamp(double(f),10.,sr*.45)/sr, cs=std::cos(w),sn=std::sin(w);
        const double a=sn/(2*std::max(.2f,q)), A=std::pow(10.,g/40.), s=2*std::sqrt(A)*sn/std::sqrt(2.);
        double b0=1,b1=0,b2=0,a0=1,a1=0,a2=0;
        switch(type){
            case 1:b0=1+a*A;b1=-2*cs;b2=1-a*A;a0=1+a/A;a1=-2*cs;a2=1-a/A;break;
            case 2:b0=A*((A+1)-(A-1)*cs+s);b1=2*A*((A-1)-(A+1)*cs);b2=A*((A+1)-(A-1)*cs-s);a0=(A+1)+(A-1)*cs+s;a1=-2*((A-1)+(A+1)*cs);a2=(A+1)+(A-1)*cs-s;break;
            case 3:b0=A*((A+1)+(A-1)*cs+s);b1=-2*A*((A-1)+(A+1)*cs);b2=A*((A+1)+(A-1)*cs-s);a0=(A+1)-(A-1)*cs+s;a1=2*((A-1)-(A+1)*cs);a2=(A+1)-(A-1)*cs-s;break;
            case 4:b0=(1+cs)*.5;b1=-(1+cs);b2=b0;a0=1+a;a1=-2*cs;a2=1-a;break;
            case 5:b0=(1-cs)*.5;b1=1-cs;b2=b0;a0=1+a;a1=-2*cs;a2=1-a;break;
            case 6:b0=1;b1=-2*cs;b2=1;a0=1+a;a1=-2*cs;a2=1-a;break;
            case 7:b0=a;b1=0;b2=-a;a0=1+a;a1=-2*cs;a2=1-a;break;
            default:return {};
        }
        return {b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
    }
};
class Core
{
public:
    explicit Core(Kind kind): k(kind),spec(parameters(kind)) {}
    void prepare(double rate,const Values& v) {
        sr=std::isfinite(rate)?std::clamp(rate,8000.,384000.):48000.;
        if(k==Kind::delay||k==Kind::modulation)for(auto& b:line)b.assign(std::size_t(std::ceil(sr*(k==Kind::delay?6.01:.06)))+8,0);
        if(k==Kind::limiter)limiter.prepare(sr);
        if(k==Kind::limiter||k==Kind::analysis)for(auto& p:outputPeak)p.prepare();
        if(k==Kind::analysis){loudness=std::make_unique<Loudness>();loudness->prepare(sr);}
        if(k==Kind::saturation)resampler.prepare();
        reset();smooth=bounded(v);ready=true;
    }
    void release(){for(auto& b:line){std::vector<float> empty;b.swap(empty);}loudness.reset();ready=false;}
    void reset() noexcept {
        for(auto& b:line)std::fill(b.begin(),b.end(),0.f);
        if(k==Kind::limiter)limiter.reset();
        if(k==Kind::limiter||k==Kind::analysis)for(auto& p:outputPeak)p.reset();
        if(loudness)loudness->reset();
        rotorPhase=0;rotorRate=0;
        if(k==Kind::saturation)resampler.reset();
        pos=0;eqTick=0;phase=0;env=0;gain=1;gateOpen=true;hold=0;low={};high={};last={};dc={};ap={};bands={};extraBands={};bandGain={1,1,1};independentGain={1,1};independentEnv={};detectors={};dynamicGain={};dynamicPeak={};delayMs={};meter={};
    }
    Values bounded(Values v)const noexcept {
        for(std::size_t i=0;i<spec.size();++i)v[i]=std::isfinite(v[i])?std::clamp(v[i],spec[i].low,spec[i].high):spec[i].initial;
        return v;
    }
    Meter process(float* l,float* r,int n,Values values,double bpm=120.,const float* sideL=nullptr,const float* sideR=nullptr) noexcept
    {
        if(!ready||!l||n<=0)return {};
        values=bounded(values);
        const float smoothRate=1.f-coeff(12,sr);
        const float attack=coeff(k==Kind::gate?values[5]:k==Kind::compressor?values[5]:k==Kind::multiband?values[14]:2,sr);
        const float releaseTime=coeff(k==Kind::gate?values[7]:k==Kind::compressor?values[6]:k==Kind::limiter?values[5]:k==Kind::multiband?values[15]:75,sr);
        const float detCoeff=1.f-coeff(10,sr);
        Meter m; double squares=0,crossEnergy=0,leftEnergy=0,rightEnergy=0;
        const float dynAttack=coeff(values[28],sr),dynRelease=coeff(values[29],sr);
        std::array<float,3> mbAttack{},mbRelease{};
        if(k==Kind::multiband)for(int j=0;j<3;++j){mbAttack[j]=coeff(values[22]>.5f?values[16+2*j]:values[14],sr);mbRelease[j]=coeff(values[22]>.5f?values[17+2*j]:values[15],sr);}
        const float detectorHp=lpCoeff(std::max(10.f,values[13]),sr),duckAttack=coeff(8,sr),duckRelease=coeff(180,sr);
        for(int i=0;i<n;++i){
            for(std::size_t j=0;j<spec.size();++j) smooth[j]=clean(smooth[j]+smoothRate*(values[j]-smooth[j]));
            const float a=clean(l[i]),b=r?clean(r[i]):a;
            const float p=std::max(std::abs(a),std::abs(b));m.input=std::max(m.input,p);
            float x=a,y=b,red=0,dryL=a,dryR=b;
            const auto& s=smooth;
            const float sc=sideL&&supportsSidechain(k)?dbGain(s[sideGainIndex(k)]):1.f;
            const float keyL=sideL?clean(sideL[i])*sc:a,keyR=sideL?(sideR?clean(sideR[i])*sc:keyL):b;
            switch(k){
                case Kind::equalizer:{
                    // Coefficients are refreshed every 16 samples from smoothed controls.
                    if((eqTick++&15)==0)for(int j=0;j<4;++j){
                        const int t=3+j*4;const int type=int(values[t+3]);
                        if(type>=1&&type<=3&&s[20+j*2]>.001f){
                            const auto detector=Biquad::make(7,s[t],0,s[t+2],sr);
                            detectors[0][j].c=detector;detectors[1][j].c=detector;
                        }
                        const float reduction=(type>=1&&type<=3)?dynamicGain[j]:0.f;
                        auto c=Biquad::make(type,s[t],s[t+1]-reduction,s[t+2],sr);
                        bands[0][j].c=c;bands[1][j].c=c;
                        for(int ch=0;ch<2;++ch)for(auto& stage:extraBands[ch][j])stage.c=c;
                    }
                    const int channel=int(values[19]);
                    const float detectL=sideL?keyL:channel==1?(a+b)*.5f:channel==2?(a-b)*.5f:channel==4?b:a;
                    const float detectR=sideL?keyR:channel==0?b:detectL;
                    for(int j=0;j<4;++j){
                        const int t=3+j*4,type=int(values[t+3]);float target=0;
                        if(type>=1&&type<=3&&s[20+2*j]>.001f){
                            const float dl=detectors[0][j].tick(detectL),dr=detectors[1][j].tick(detectR);
                            const float peak=std::max(std::abs(dl),std::abs(dr));
                            dynamicPeak[j]=follow(dynamicPeak[j],peak,dynRelease,dynAttack);
                            target=std::clamp(.5f*(gainDb(dynamicPeak[j])-s[21+2*j]),0.f,s[20+2*j]);
                        }else dynamicPeak[j]=0;
                        dynamicGain[j]=follow(dynamicGain[j],target,dynRelease,dynAttack);red=std::max(red,dynamicGain[j]);
                    }
                    auto filter=[&](int ch,float v){for(int j=0;j<4;++j){v=bands[ch][j].tick(v);const int type=int(values[6+4*j]);if(type==4||type==5)for(int stage=0;stage<int(values[31+j]);++stage)v=extraBands[ch][j][stage].tick(v);}return v;};
                    if(r&&(channel==1||channel==2)){
                        float mid=(a+b)*.5f,side=(a-b)*.5f;
                        if(channel==1)mid=filter(0,mid);else side=filter(1,side);x=mid+side;y=mid-side;
                    }else {if(channel!=4||!r)x=filter(0,a);if(channel!=3)y=filter(1,b);}
                    break;}
                case Kind::compressor:{
                    float da=keyL,db=keyR;
                    if(s[13]>.5f){low[0]+=detectorHp*(da-low[0]);low[1]+=detectorHp*(db-low[1]);da-=low[0];db-=low[1];}
                    env+=detCoeff*(.5f*(da*da+db*db)-env);env=std::max(0.f,env);
                    const int character=int(values[10]);
                    const float level=(values[8]>=.5f||character==2)?std::sqrt(env):std::max(std::abs(da),std::abs(db));
                    constexpr std::array<float,5> attackScale{1,.65f,2.4f,.2f,1.7f},releaseScale{1,.7f,2.8f,.45f,1.5f},kneeAdd{0,0,6,0,4};
                    const float target=dbGain(compressionDb(gainDb(level),s[3],s[4],s[7]+kneeAdd[character]));
                    const float aCoeff=character==0?attack:std::pow(attack,1.f/attackScale[character]);
                    const float program=values[12]>=.5f?1.f+std::clamp(-gainDb(gain)/18.f,0.f,2.f):1.f;
                    const float rCoeff=std::pow(releaseTime,1.f/(releaseScale[character]*program));
                    gain=follow(gain,target,aCoeff,rCoeff);red=-gainDb(gain);
                    const float makeup=values[11]>=.5f?std::min(12.f,-.5f*s[3]*(1.f-1.f/s[4])):0.f;
                    const float link=s[15]*.01f,trim=dbGain(s[9]+makeup);
                    if(link>.9999f){independentGain={gain,gain};x=a*gain*trim;y=b*gain*trim;}
                    else{
                        const float key[2]{da,db},main[2]{a,b};float wet[2]{};
                        for(int ch=0;ch<2;++ch){
                            independentEnv[ch]+=detCoeff*(key[ch]*key[ch]-independentEnv[ch]);
                            const float lv=(values[8]>=.5f||character==2)?std::sqrt(std::max(0.f,independentEnv[ch])):std::abs(key[ch]);
                            const float tg=dbGain(compressionDb(gainDb(lv),s[3],s[4],s[7]+kneeAdd[character]));
                            independentGain[ch]=follow(independentGain[ch],tg,aCoeff,rCoeff);
                            const float g=link*gain+(1-link)*independentGain[ch];wet[ch]=main[ch]*g*trim;red=std::max(red,-gainDb(g));
                        }x=wet[0];y=wet[1];
                    }break;}
                case Kind::gate:{
                    float da=keyL,db=keyR;if(s[11]>.5f){const auto hp=lpCoeff(s[11],sr);low[0]+=hp*(da-low[0]);low[1]+=hp*(db-low[1]);da-=low[0];db-=low[1];}
                    const float level=gainDb(std::max(std::abs(da),std::abs(db)));
                    if(level>=s[3]){gateOpen=true;hold=int(s[6]*sr*.001);}
                    else if(level<s[3]-s[9]){if(hold>0)--hold;else gateOpen=false;}
                    const float target=gateOpen?1.f:dbGain(std::clamp((level-s[3])*(s[4]-1),-s[8],0.f));
                    gain=follow(gain,target,releaseTime,attack);red=-gainDb(gain);x=a*gain;y=b*gain;break;}
                case Kind::deesser:{
                    const float c=lpCoeff(s[3],sr);
                    low[0]+=c*(a-low[0]);low[1]+=c*(b-low[1]);
                    const float h0=a-low[0],h1=b-low[1];
                    float detect0=h0,detect1=h1;
                    if(sideL){high[0]+=c*(keyL-high[0]);high[1]+=c*(keyR-high[1]);detect0=keyL-high[0];detect1=keyR-high[1];}
                    const float target=dbGain(-std::clamp(gainDb(std::max(std::abs(detect0),std::abs(detect1)))-s[4],0.f,s[5]));
                    gain=follow(gain,target,attack,releaseTime);red=-gainDb(gain);
                    if(values[7]>=.5f){x=detect0;y=detect1;}else if(values[6]>=.5f){x=low[0]+gain*h0;y=low[1]+gain*h1;}else{x=a*gain;y=b*gain;}break;}
                case Kind::delay:{
                    const float target0=values[9]>.5f?noteMs(int(values[10]),bpm):s[3],target1=values[9]>.5f?noteMs(int(values[11]),bpm):s[4];
                    if(delayMs[0]<=0){delayMs={target0,target1};}
                    else{delayMs[0]+=smoothRate*(target0-delayMs[0]);delayMs[1]+=smoothRate*(target1-delayMs[1]);}
                    phase+=2*std::numbers::pi*s[17]/sr;if(phase>=2*std::numbers::pi)phase-=2*std::numbers::pi;
                    const float modulation=values[15]>.5f?0.f:s[16]*std::sin(float(phase));
                    const float samples0=std::max(1.f,(delayMs[0]+modulation)*float(sr*.001)),samples1=std::max(1.f,(delayMs[1]-modulation)*float(sr*.001));
                    const float d0=read(0,samples0),d1=read(1,samples1);
                    const float cross=s[6]*.01f,fb=s[5]*.01f;
                    const float in0=(1-cross)*d0+cross*d1,in1=(1-cross)*d1+cross*d0;
                    const float lp=lpCoeff(s[7],sr),hp=lpCoeff(s[8],sr);
                    const float inputs[2]{in0,in1};
                    for(int c=0;c<2;++c){
                        low[c]+=lp*(inputs[c]-low[c]);high[c]+=hp*(low[c]-high[c]);float feedback=low[c]-high[c];
                        if(values[14]>=1.5f)feedback=std::tanh(feedback*1.5f)/1.5f;
                        else if(values[14]>=.5f)feedback=std::tanh(feedback*.9f)/.9f;
                        const float freeze=s[15];
                        line[c][pos]=clean((1-freeze)*((c?b:a)+fb*feedback)+freeze*std::clamp(c?d1:d0,-4.f,4.f));
                    }
                    env=follow(env,p,duckRelease,duckAttack);
                    const float duck=dbGain(-s[12]*std::clamp(env/.35f,0.f,1.f));
                    x=(values[13]>.5f?.65f*d0+.35f*read(0,samples0*.5f):d0)*duck;
                    y=(values[13]>.5f?.65f*d1+.35f*read(1,samples1*.5f):d1)*duck;advance();break;}
                case Kind::modulation:{
                    const int mode=int(values[3]);const float dep=s[5]*.01f;
                    const auto wave=[&](double p){const float a=std::sin(float(p));return values[8]<.5f?a:values[8]<1.5f?2.f/std::numbers::pi_v<float>*std::asin(a):std::tanh(5*a);};
                    const float lfo0=wave(phase),lfo1=wave(phase+s[6]*std::numbers::pi_v<float>/180);
                    const float rate=values[9]>.5f?1000.f/noteMs(int(values[10]),bpm):s[4];
                    if(mode==6){rotorRate+=float(1-std::exp(-1./(sr*.35)))*(rate-rotorRate);}
                    phase+=2*std::numbers::pi*(mode==6?rotorRate:rate)/sr;if(phase>=2*std::numbers::pi)phase-=2*std::numbers::pi;
                    if(mode==0){x=a*(1-dep*.5f*(1+lfo0));y=b*(1-dep*.5f*(1+lfo1));}
                    else if(mode==1){x=a*(1-dep*std::max(0.f,lfo0));y=b*(1-dep*std::max(0.f,-lfo0));}
                    else if(mode==6){
                        const float split=lpCoeff(800,sr),horn=s[11]*.02f,drum=2-horn;
                        rotorPhase+=2*std::numbers::pi*rotorRate*.63/sr;if(rotorPhase>=2*std::numbers::pi)rotorPhase-=2*std::numbers::pi;
                        for(int ch=0;ch<2;++ch){const float v=ch?b:a;low[ch]+=split*(v-low[ch]);
                            const float offset=ch?std::numbers::pi_v<float>:0.f;
                            const float top=std::sin(float(phase)+offset),bottom=std::sin(float(rotorPhase)+offset);
                            const float hi=read(ch,(2.5f+1.6f*dep*top)*float(sr*.001));line[ch][pos]=clean(v-low[ch]);
                            const float value=drum*low[ch]*(1+.22f*dep*bottom)+horn*hi*(1+.35f*dep*top);
                            if(ch)y=value;else x=value;
                        }advance();
                    }else if(mode==5){
                        for(int c=0;c<2;++c){const float wave=c?lfo1:lfo0;
                            const float hz=200+dep*1800*(wave+1)*.5f;
                            const float t=std::tan(std::numbers::pi_v<float>*std::min(hz,float(sr*.4))/float(sr)),co=(1-t)/(1+t);
                            float v=(c?b:a)+s[7]*.01f*last[c];
                            for(auto& z:ap[c]){const float out=-co*v+z;z=clean(v+co*out);v=out;}
                            last[c]=clean(v);if(c)y=v;else x=v;}
                    }else{
                        const float center=mode==3?2.5f:mode==4?8.f:16.f,span=mode==3?2.f:mode==4?6.f:8.f;
                        const float d0=read(0,(center+span*dep*lfo0)*float(sr*.001)),d1=read(1,(center+span*dep*lfo1)*float(sr*.001));
                        line[0][pos]=clean(a+(mode==3?s[7]*.01f*d0:0.f));line[1][pos]=clean(b+(mode==3?s[7]*.01f*d1:0.f));advance();x=d0;y=d1;
                    }break;}
                case Kind::saturation:{
                    const float drive=dbGain(s[3]),comp=dbGain(s[6]),c=lpCoeff(s[5],sr);
                    auto shape=[&](float v){
                        v*=drive;
                        if(values[4]<.5f)return std::tanh(v);
                        if(values[4]<1.5f)return std::tanh(v+.25f)-std::tanh(.25f);
                        return std::clamp(v,-1.f,1.f);
                    };
                    const auto processed=resampler.process(a,b,1<<int(values[7]),shape);
                    dryL=processed.dryL;dryR=processed.dryR;
                    auto tone=[&](int ch,float w){
                        dc[ch]+=(1.f-coeff(30,sr))*(w-dc[ch]);w-=dc[ch];
                        low[ch]+=c*(w-low[ch]);return low[ch]*comp;
                    };
                    x=tone(0,processed.wetL);y=tone(1,processed.wetR);break;}
                case Kind::stereo:{
                    if(!r){x=a*dbGain(s[3]);y=x;break;}
                    float mid=(a+b)*.5f*dbGain(s[3]),side=(a-b)*.5f*dbGain(s[4]);
                    if(values[9]>=.5f)side=0;
                    x=(mid+side)*(1-std::max(0.f,s[5]*.01f));y=(mid-side)*(1+std::min(0.f,s[5]*.01f));
                    if(values[6]>=.5f)std::swap(x,y);if(values[7]>=.5f)x=-x;if(values[8]>=.5f)y=-y;
                    switch(int(values[10])){case 1:y=x;break;case 2:x=y;break;case 3:x=y=(x+y)*.5f;break;case 4:x=y=(x-y)*.5f;break;default:break;}break;}
                case Kind::limiter:{
                    const auto limited=limiter.process(a,b,dbGain(s[3]),dbGain(s[4]),releaseTime,s[7],values[6]>=.5f);
                    dryL=limited.dryL;dryR=limited.dryR;x=limited.wetL;y=limited.wetR;red=limited.reduction;break;}
                case Kind::multiband:{
                    // Complementary first-order split: low + mid + high equals the input.
                    const float c0=lpCoeff(s[3],sr),c1=lpCoeff(s[4],sr);
                    low[0]+=c0*(a-low[0]);low[1]+=c0*(b-low[1]);high[0]+=c1*(a-high[0]);high[1]+=c1*(b-high[1]);
                    const float al[3]{low[0],high[0]-low[0],a-high[0]},bl[3]{low[1],high[1]-low[1],b-high[1]};
                    x=y=0;
                    for(int j=0;j<3;++j){const int t=5+j*3;const float level=gainDb(std::max(std::abs(al[j]),std::abs(bl[j])));
                        const float reduction=values[27+j]<.5f?compressionDb(level,s[t],s[t+1],0):std::clamp((level-s[t])*(s[t+1]-1),-60.f,0.f);
                        const float target=dbGain(reduction);
                        bandGain[j]=follow(bandGain[j],target,mbAttack[j],mbRelease[j]);
                        if(values[24+j]<.5f)red=std::max(red,-gainDb(bandGain[j]));
                        const float g=values[24+j]>.5f?1.f:bandGain[j]*dbGain(s[t+2]);
                        if(int(values[23])==0||int(values[23])==j+1){x+=al[j]*g;y+=bl[j]*g;}}break;}
                case Kind::analysis:break;
            }
            const float wet=s[0]*.01f*(1-s[2]),out=dbGain(s[1]*(1-s[2]));
            float o0=clean((dryL+(x-dryL)*wet)*out),o1=clean((dryR+(y-dryR)*wet)*out);
            // Guarantee the stated sample ceiling only for fully engaged limiting.
            if(k==Kind::limiter && values[0]>=100 && values[2]<.5f && s[0]>99.99f && s[2]<.0001f){
                const float ceiling=dbGain(s[4]);o0=std::clamp(o0,-ceiling,ceiling);o1=std::clamp(o1,-ceiling,ceiling);
            }
            if(k==Kind::limiter||k==Kind::analysis){outputPeak[0].push(o0);outputPeak[1].push(o1);m.truePeak=std::max({m.truePeak,outputPeak[0].peak(),outputPeak[1].peak(),std::abs(o0),std::abs(o1)});}
            if(loudness)loudness->push(o0,o1,r!=nullptr);
            l[i]=o0;if(r)r[i]=o1;
            m.output=std::max(m.output,r?std::max(std::abs(o0),std::abs(o1)):std::abs(o0));
            squares+=r?.5*(double(o0)*o0+double(o1)*o1):double(o0)*o0;m.reduction=std::max(m.reduction,red);
            crossEnergy+=double(o0)*o1;leftEnergy+=double(o0)*o0;rightEnergy+=double(o1)*o1;m.clipping=m.clipping||std::abs(o0)>=1.f||(r&&std::abs(o1)>=1.f);
        }
        m.rms=float(std::sqrt(squares/n));const double denom=std::sqrt(leftEnergy*rightEnergy);m.correlation=denom>1e-20?float(std::clamp(crossEnergy/denom,-1.,1.)):0.f;if(loudness)m.loudness=loudness->reading();return m;
    }
private:
    static float follow(float current,float target,float down,float up) noexcept {const float c=target<current?down:up;return clean(target+c*(current-target));}
    float read(int c,float delay)const noexcept {
        const auto len=line[c].size();if(len<4)return 0;
        const float d=std::clamp(delay,1.f,float(len-2));const auto whole=std::size_t(d);const float f=d-float(whole);
        const auto i=(pos+len-whole)%len,j=(i+len-1)%len;return line[c][i]+f*(line[c][j]-line[c][i]);
    }
    void advance() noexcept {if(++pos==line[0].size())pos=0;}
    Kind k;std::vector<Parameter> spec;Values smooth{};double sr=48000,phase=0;
    std::array<std::vector<float>,2> line;std::size_t pos=0;unsigned eqTick=0;
    bool ready=false,gateOpen=true;int hold=0;float env=0,gain=1;Meter meter{};
    std::unique_ptr<Loudness> loudness;double rotorPhase=0;float rotorRate=0;
    LookaheadLimiter limiter;SaturationResampler resampler;std::array<Fractional4,2> outputPeak;
    std::array<float,2> low{},high{},last{},dc{},delayMs{};std::array<std::array<float,4>,2> ap{};
    std::array<std::array<Biquad,4>,2> bands{},detectors{};std::array<std::array<std::array<Biquad,2>,4>,2> extraBands{};
    std::array<float,2> independentGain{1,1},independentEnv{};std::array<float,4> dynamicGain{},dynamicPeak{};std::array<float,3> bandGain{1,1,1};
};
inline Values defaults(Kind k){Values v{};const auto p=parameters(k);for(std::size_t i=0;i<p.size();++i)v[i]=p[i].initial;return v;}
}
