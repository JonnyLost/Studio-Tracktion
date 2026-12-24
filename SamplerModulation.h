// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <sstream>
#include <locale>
#include <limits>
#include <iomanip>

namespace studio::sampler {
constexpr int modLfos=5, modEnvelopes=3, modPoints=4, modRoutes=16;
enum ModParam { modAttack, modDecay, modSustain, modRelease, modPitch, modVolume, modAmplitude,
    modLfoBase, modEgBase=modLfoBase+modLfos*3, modTimbreBase=modEgBase+modEnvelopes*10, modCutoff=modTimbreBase+9, modCutoffCents, modPan, modWidth, modDrive, modFilterResonance, modTimbreLfoBase, modEqOffsetBase=modTimbreLfoBase+modLfos*3, modParamCount=modEqOffsetBase+3 };
constexpr int lfoParam(int i,int p){return modLfoBase+i*3+p;} // Hz, cents, dB
constexpr int egParam(int i,int p){return modEgBase+i*10+p;} // times 0..3, levels 4..7, cents, percent
constexpr int eqParam(int band,int p){return modTimbreBase+band*3+p;} // Hz or cents offset, bandwidth octaves, dB
constexpr int eqOffsetParam(int band){return modEqOffsetBase+band;}
constexpr int eqLfoParam(int lfo,int band){return modTimbreLfoBase+lfo*3+band;}
constexpr bool continuousMod(int target){return (target>=modPitch&&target<modEgBase)||target>=modTimbreBase;}
struct ModRoute {
    int target=0, source=0, initial=0;
    float depth=0, smoothMs=0;
    // Signed normalized curve, compact and deterministic. CC140 is signed semitone delta, not a CC index.
    std::array<std::int16_t,128> curve{};
};
struct ModLfo { bool enabled=false; int wave=1; float phase=0, delay=0, fade=0; };
struct ModEg { int count=0,sustain=-1; std::array<float,modPoints> shape{}; std::array<bool,modPoints> hasCurve{}; std::array<std::array<std::int16_t,128>,modPoints> curves{}; };
struct ModProgram {
    bool active=false;
    std::array<float,modParamCount> base{};
    std::array<ModRoute,modRoutes> routes{};
    int count=0;
    std::array<ModLfo,modLfos> lfos{};
    std::array<ModEg,modEnvelopes> egs{};
};
inline bool modSourceValid(int n){return (n>=0&&n<120)||n==129||n==130||n==131||n==140;}
inline bool validMod(const ModProgram& p){
    if(!p.active)return true;
    if(p.count<0||p.count>modRoutes)return false;
    for(float v:p.base)if(!std::isfinite(v)||std::abs(v)>200000)return false;
    for(int i=0;i<p.count;++i){const auto& r=p.routes[i];
        if(r.target<0||r.target>=modParamCount||!modSourceValid(r.source)||r.initial<0||r.initial>127
            ||!std::isfinite(r.depth)||std::abs(r.depth)>200000||!std::isfinite(r.smoothMs)||r.smoothMs<0||r.smoothMs>10000
            ||(r.source==140&&!(r.target>=modEgBase&&r.target<modTimbreBase&&(r.target-modEgBase)%10==8)))return false;
    }
    for(const auto& l:p.lfos)if(l.enabled&&(l.wave< -1||l.wave>7||!std::isfinite(l.phase)||l.phase<0||l.phase>1||
        !std::isfinite(l.delay)||l.delay<0||l.delay>100||!std::isfinite(l.fade)||l.fade<0||l.fade>100))return false;
    for(const auto& e:p.egs){if(e.count<0||e.count>modPoints||e.sustain< -1||e.sustain>=e.count)return false;
        for(float s:e.shape)if(!std::isfinite(s)||std::abs(s)>20)return false;}
    return true;
}
inline float modCurve(const ModRoute& r,int value){return r.depth*float(r.curve[std::clamp(value,0,127)])/32767.f;}
inline float modRandom(std::uint32_t& seed){
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    return float(seed>>8)/8388607.5f-1.f;
}
struct ModLfoState {
    double phase=0;
    float elapsed=0, random=0, nextRandom=0;
    std::uint32_t seed=1;
    void reset(const ModLfo& l,std::uint32_t id){
        phase=l.phase>=1?0:l.phase;elapsed=0;seed=id?id:1;
        random=modRandom(seed);nextRandom=modRandom(seed);
    }
    float tick(const ModLfo& l,float hz,double rate){
        if(!l.enabled)return 0;
        const float dt=float(1/rate);
        elapsed+=dt;
        if(elapsed<l.delay)return 0;
        float x=0;const auto t=float(phase);
        switch(l.wave){
            case -1:x=std::lerp(random,nextRandom,t);break; // Native smooth random approximation.
            case 0:x=1-4*std::abs(t-.5f);break;
            case 1:x=std::sin(2*std::numbers::pi_v<float>*t);break;
            case 2:x=t<.75f?1:-1;break;
            case 3:x=t<.5f?1:-1;break;
            case 4:x=t<.25f?1:-1;break;
            case 5:x=t<.125f?1:-1;break;
            case 6:x=2*t-1;break;
            case 7:x=1-2*t;break;
        }
        phase+=std::clamp(hz,0.f,200.f)/rate;
        if(phase>=1){phase-=std::floor(phase);random=nextRandom;nextRandom=modRandom(seed);}
        return x*(l.fade>0?std::clamp((elapsed-l.delay)/l.fade,0.f,1.f):1.f);
    }
};
struct ModEgState {
    int point=0;float value=0,start=0;double progress=0;bool released=false;
    void reset(float initial){point=0;value=start=initial;progress=0;released=false;}
    void keyOff(const ModEg& e){
        if(released)return;
        released=true;
        if(e.sustain>=0&&point<=e.sustain){point=e.sustain;start=value;progress=0;}
    }
    float tick(const ModEg& e,const std::array<float,modParamCount>& p,int slot,double rate){
        if(e.count==0)return 0;
        for(int guard=0;guard<modPoints;++guard){
            if(point>=e.count-1||(!released&&point==e.sustain))return value;
            const int next=point+1;
            const float dest=std::clamp(p[egParam(slot,4+next)],-1.f,1.f);
            const float seconds=std::clamp(p[egParam(slot,next)],0.f,100.f);
            if(seconds==0){value=start=dest;point=next;progress=0;continue;}
            const float t=float(std::min(1.,progress/(seconds*rate)));
            const float shape=e.shape[next];
            float x=shape==0?t:shape>0?std::pow(t,1+shape):1-std::pow(1-t,1-shape);
            if(e.hasCurve[next]){const float at=std::clamp(x,0.f,1.f)*127;const int k=int(at);x=std::clamp(std::lerp(float(e.curves[next][k]),float(e.curves[next][std::min(127,k+1)]),at-k)/32767.f,0.f,1.f);}
            value=std::lerp(start,dest,x);progress+=1;
            if(progress>seconds*rate){value=start=dest;point=next;progress=0;}
            return value;
        }
        return value;
    }
};
// Writer-thread portable codec. Compact signed curve samples use fixed-size hex,
// avoiding large decimal tables and locale-dependent conversions.
inline std::string modEncodeCurve(const std::array<std::int16_t,128>& curve){
    constexpr char digits[]="0123456789abcdef";std::string s; s.reserve(512);
    for(auto v:curve){const auto u=static_cast<std::uint16_t>(int(v)+32768);for(int shift=12;shift>=0;shift-=4)s+=digits[(u>>shift)&15];}
    return s;
}
inline bool modDecodeCurve(const std::string& s,std::array<std::int16_t,128>& curve){
    if(s.size()!=512)return false;
    for(int i=0;i<128;++i){unsigned v=0;for(int j=0;j<4;++j){char ch=s[i*4+j];int n=ch>='0'&&ch<='9'?ch-'0':ch>='a'&&ch<='f'?ch-'a'+10:-1;if(n<0)return false;v=v*16+unsigned(n);}if(v==0)return false;curve[i]=static_cast<std::int16_t>(int(v)-32768);}
    return true;
}
inline bool hasTimbreMod(const ModProgram& p){
    for(int i=modTimbreBase;i<modParamCount;++i)if(p.base[i]!=0)return true;
    for(int i=0;i<p.count;++i)if(p.routes[i].target>=modTimbreBase)return true;
    return false;
}
// Format 1/2 used 4 LFOs and 2 envelopes. Map the old parameter
// addresses explicitly rather than interpreting them with expanded offsets.
constexpr int legacyLfos=4,legacyEnvelopes=2,legacyRoutes=16;
constexpr int legacyEgBase=7+legacyLfos*3,legacyTimbreBase=legacyEgBase+legacyEnvelopes*10;
constexpr int legacyTimbreLfoBase=legacyTimbreBase+15,legacyEqOffsetBase=legacyTimbreLfoBase+legacyLfos*3;
constexpr int legacyParamCount=legacyEqOffsetBase+3;
constexpr int legacyToCurrent(int target){
    if(target<0||target>=legacyParamCount)return -1;
    if(target<legacyEgBase)return target;
    if(target<legacyTimbreBase)return modEgBase+target-legacyEgBase;
    if(target<legacyTimbreLfoBase)return modTimbreBase+target-legacyTimbreBase;
    if(target<legacyEqOffsetBase)return modTimbreLfoBase+target-legacyTimbreLfoBase;
    return modEqOffsetBase+target-legacyEqOffsetBase;
}
constexpr int currentToLegacy(int target){
    for(int i=0;i<legacyParamCount;++i)if(legacyToCurrent(i)==target)return i;
    return -1;
}
inline bool expandedMod(const ModProgram& p){
    if(p.count>legacyRoutes)return true;
    for(int i=legacyLfos;i<modLfos;++i)if(p.lfos[i].enabled)return true;
    for(int i=legacyEnvelopes;i<modEnvelopes;++i)if(p.egs[i].count)return true;
    for(int i=0;i<modParamCount;++i)if(p.base[i]!=0&&currentToLegacy(i)<0)return true;
    for(int i=0;i<p.count;++i)if(currentToLegacy(p.routes[i].target)<0)return true;
    return false;
}
inline std::string encodeMod(const ModProgram& p){
    if(!p.active||!validMod(p))return {};
    const int version=expandedMod(p)?3:hasTimbreMod(p)?2:1;
    std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(std::numeric_limits<float>::max_digits10)<<version<<' '<<p.count;
    const int baseCount=version==3?modParamCount:version==2?legacyParamCount:legacyTimbreBase;
    for(int i=0;i<baseCount;++i)s<<' '<<p.base[version==3?i:legacyToCurrent(i)];
    for(int i=0;i<(version==3?modLfos:legacyLfos);++i){const auto& l=p.lfos[i];s<<' '<<int(l.enabled)<<' '<<l.wave<<' '<<l.phase<<' '<<l.delay<<' '<<l.fade;}
    for(int i=0;i<(version==3?modEnvelopes:legacyEnvelopes);++i){const auto& e=p.egs[i];s<<' '<<e.count<<' '<<e.sustain;for(int j=0;j<modPoints;++j)s<<' '<<e.shape[j]<<' '<<(e.hasCurve[j]?modEncodeCurve(e.curves[j]):"-");}
    for(int i=0;i<p.count;++i){const auto& r=p.routes[i];s<<' '<<(version==3?r.target:currentToLegacy(r.target))<<' '<<r.source<<' '<<r.initial<<' '<<r.depth<<' '<<r.smoothMs<<' '<<modEncodeCurve(r.curve);}
    return s.str();
}
inline bool decodeMod(const std::string& str,ModProgram& out){
    if(str.empty()||str.size()>32768)return false;
    std::istringstream s(str);s.imbue(std::locale::classic());ModProgram p;int version=0;
    if(!(s>>version>>p.count)||version<1||version>3||p.count<0||p.count>(version==3?modRoutes:legacyRoutes))return false;
    p.active=true;
    const int baseCount=version==3?modParamCount:version==2?legacyParamCount:legacyTimbreBase;
    for(int i=0;i<baseCount;++i)if(!(s>>p.base[version==3?i:legacyToCurrent(i)]))return false;
    for(int i=0;i<(version==3?modLfos:legacyLfos);++i){auto& l=p.lfos[i];int enabled=0;if(!(s>>enabled>>l.wave>>l.phase>>l.delay>>l.fade)||(enabled!=0&&enabled!=1))return false;l.enabled=enabled!=0;}
    for(int i=0;i<(version==3?modEnvelopes:legacyEnvelopes);++i){auto& e=p.egs[i];if(!(s>>e.count>>e.sustain))return false;for(int j=0;j<modPoints;++j){std::string token;if(!(s>>e.shape[j]>>token))return false;if(token!="-"){if(!modDecodeCurve(token,e.curves[j]))return false;e.hasCurve[j]=true;}}}
    for(int i=0;i<p.count;++i){auto& r=p.routes[i];std::string curve;if(!(s>>r.target>>r.source>>r.initial>>r.depth>>r.smoothMs>>curve)||!modDecodeCurve(curve,r.curve))return false;
        if(version!=3){if(r.target<0||r.target>=baseCount)return false;r.target=legacyToCurrent(r.target);}}
    std::string trailing;if(s>>trailing)return false;
    if(!validMod(p)||(version==1&&hasTimbreMod(p)))return false;out=p;return true;
}


}
