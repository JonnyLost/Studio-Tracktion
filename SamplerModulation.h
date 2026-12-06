// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace studio::sampler {
constexpr int modLfos=4, modEnvelopes=2, modPoints=4, modRoutes=16;
enum ModParam { modAttack, modDecay, modSustain, modRelease, modPitch, modVolume,
    modLfoBase, modEgBase=modLfoBase+modLfos*3, modParamCount=modEgBase+modEnvelopes*10 };
constexpr int lfoParam(int i,int p){return modLfoBase+i*3+p;} // Hz, cents, dB
constexpr int egParam(int i,int p){return modEgBase+i*10+p;} // times 0..3, levels 4..7, cents, percent
struct ModRoute {
    int target=0, source=0, initial=0;
    float depth=0, smoothMs=0;
    // Signed normalized curve, compact and deterministic. CC140 is signed semitone delta, not a CC index.
    std::array<std::int16_t,128> curve{};
};
struct ModLfo { bool enabled=false; int wave=1; float phase=0, delay=0, fade=0; };
struct ModEg { int count=0,sustain=-1; std::array<float,modPoints> shape{}; };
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
    for(float v:p.base)if(!std::isfinite(v)||std::abs(v)>100000)return false;
    for(int i=0;i<p.count;++i){const auto& r=p.routes[i];
        if(r.target<0||r.target>=modParamCount||!modSourceValid(r.source)||r.initial<0||r.initial>127
            ||!std::isfinite(r.depth)||std::abs(r.depth)>100000||!std::isfinite(r.smoothMs)||r.smoothMs<0||r.smoothMs>10000
            ||(r.source==140&&!(r.target>=modEgBase&&(r.target-modEgBase)%10==8)))return false;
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
            const float x=shape==0?t:shape>0?std::pow(t,1+shape):1-std::pow(1-t,1-shape);
            value=std::lerp(start,dest,x);progress+=1;
            if(progress>seconds*rate){value=start=dest;point=next;progress=0;}
            return value;
        }
        return value;
    }
};
}
