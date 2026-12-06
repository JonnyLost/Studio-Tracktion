// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSfz.h"
#include "SamplerModulation.h"

namespace studio::sfz {
struct ModTranslation {
    sampler::ModProgram program;
    std::set<std::string> consumed, warnings;
};
inline ModTranslation translateModulation(const Document& d,const Opcodes& o){
    using namespace sampler;
    ModTranslation out;
    auto& p=out.program;
    const auto has=[&](const std::string& k){return o.count(k)!=0;};
    const auto value=[&](const std::string& k,double fallback,double lo,double hi){
        if(!has(k))return fallback;
        const auto v=number(get(o,k));
        if(!v||*v<lo||*v>hi)throw std::runtime_error("Invalid modulation opcode "+k);
        out.consumed.insert(k);return *v;
    };
    const auto whole=[&](const std::string& k,int fallback,int lo,int hi){
        if(!has(k))return fallback;
        const auto v=integer(get(o,k));
        if(!v||*v<lo||*v>hi)throw std::runtime_error("Invalid modulation opcode "+k);
        out.consumed.insert(k);return *v;
    };
    const auto curve=[&](int id){
        bool approx=false;auto values=cc1Curve(d,id,approx);
        if(approx)out.warnings.insert("Built-in modulation curve approximated.");
        std::array<std::int16_t,128> table{};
        for(int j=0;j<128;++j)table[j]=static_cast<std::int16_t>(std::lround(std::clamp(values[j],-1.,1.)*32767));
        return table;
    };
    const auto routes=[&](const std::string& name,int target,double maxDepth,int skipSource=-1){
        const auto prefix=name+"_oncc";
        for(const auto& [k,v]:o){
            if(!k.starts_with(prefix))continue;
            const auto source=integer(std::string_view(k).substr(prefix.size()));
            if(!source||!modSourceValid(*source)||*source==skipSource)continue;
            if(*source==140&&!(target>=modEgBase&&(target-modEgBase)%10==8))continue;
            const auto suffix=std::to_string(*source);
            // Stepped routes and non-linear keydelta are deliberately not translated.
            if(has(name+"_stepcc"+suffix)||(*source==140&&has(name+"_curvecc"+suffix)))continue;
            const auto depth=number(v);
            if(!depth||std::abs(*depth)>maxDepth)throw std::runtime_error("Invalid modulation depth "+k);
            if(p.count>=modRoutes)throw std::runtime_error("Too many modulation routes; no truncated instrument.");
            auto& r=p.routes[p.count++];r.target=target;r.source=*source;r.depth=float(*depth);
            r.smoothMs=float(value(name+"_smoothcc"+suffix,0,0,10000));
            if((target<modPitch||target>=modEgBase)&&r.smoothMs>0)
                out.warnings.insert("Event-latched envelope routes do not continuously recalculate their duration or level.");
            r.curve=curve(whole(name+"_curvecc"+suffix,0,0,254));
            if(*source<120)r.initial=whole("set_cc"+suffix,0,0,127);
            out.consumed.insert(k);
            p.active=true;
        }
    };
    // Legacy CC1 and CC21 release remain separate for compatible presets.
    routes("ampeg_attack",modAttack,100);
    routes("ampeg_decay",modDecay,100);
    routes("ampeg_sustain",modSustain,100);
    routes("ampeg_release",modRelease,100,21);
    routes("pitch",modPitch,9600);
    // Existing source CC1 volume routes are handled separately; do not double count.
    routes("volume",modVolume,60,1);
    routes("amplitude",modAmplitude,400,1);
    if(std::any_of(p.routes.begin(),p.routes.begin()+p.count,[](const auto& r){return r.target==modAmplitude;}))out.warnings.insert("Additional CC amplitude routes use a native relative linear gain approximation.");
    std::set<std::string> lfos,egs;
    for(const auto& [k,v]:o){
        for(auto prefix:{std::string("lfo"),std::string("eg")}){
            if(!k.starts_with(prefix))continue;
            auto pos=k.find('_',prefix.size());
            if(pos==std::string::npos)continue;
            const auto n=integer(std::string_view(k).substr(prefix.size(),pos-prefix.size()));
            if(!n||*n<1||*n>99)continue;
            (prefix=="lfo"?lfos:egs).insert(k.substr(0,pos+1));
        }
    }
    int li=0;
    for(const auto& pre:lfos){
        bool relevant=false;
        for(const auto& [k,v]:o)if(k==pre+"pitch"||k==pre+"volume"||k.starts_with(pre+"pitch_oncc")||k.starts_with(pre+"volume_oncc"))relevant=true;
        if(!relevant)continue; // EQ-only LFOs belong to NL3.3.
        if(li>=modLfos)throw std::runtime_error("Too many programmable LFOs.");
        auto& l=p.lfos[li];l.enabled=true;
        l.wave=whole(pre+"wave",1,-1,7);
        l.phase=float(value(pre+"phase",0,0,1));l.delay=float(value(pre+"delay",0,0,100));l.fade=float(value(pre+"fade",0,0,100));
        p.base[lfoParam(li,0)]=float(value(pre+"freq",1,0,200));
        p.base[lfoParam(li,1)]=float(value(pre+"pitch",0,-9600,9600));
        p.base[lfoParam(li,2)]=float(value(pre+"volume",0,-60,60));
        routes(pre+"freq",lfoParam(li,0),200);routes(pre+"pitch",lfoParam(li,1),9600);routes(pre+"volume",lfoParam(li,2),60);
        if(l.wave==-1)out.warnings.insert("Deprecated ARIA random LFO mapped to deterministic smooth random modulation; distribution and timing approximate.");
        p.active=true;++li;
    }
    int ei=0;
    for(const auto& pre:egs){
        bool relevant=false;
        for(const auto& [k,v]:o)if(k==pre+"pitch"||k==pre+"amplitude"||k.starts_with(pre+"pitch_oncc")||k.starts_with(pre+"amplitude_oncc"))relevant=true;
        if(!relevant)continue;
        if(ei>=modEnvelopes)throw std::runtime_error("Too many flexible envelopes.");
        auto& e=p.egs[ei];
        int points=0;
        for(int j=0;j<modPoints;++j){
            const auto suffix=std::to_string(j);
            if(has(pre+"level"+suffix)||has(pre+"time"+suffix))points=j+1;
        }
        if(points<2)throw std::runtime_error("Flexible envelope has fewer than two points.");
        e.count=points;e.sustain=whole(pre+"sustain",-1,-1,points-1);
        for(int j=0;j<points;++j){
            const auto suffix=std::to_string(j);
            p.base[egParam(ei,j)]=float(value(pre+"time"+suffix,0,0,100));
            p.base[egParam(ei,4+j)]=float(value(pre+"level"+suffix,0,-1,1));
            e.shape[j]=float(value(pre+"shape"+suffix,0,-20,20));
            if(j==0&&p.base[egParam(ei,j)]!=0)throw std::runtime_error("Nonzero envelope time0 unsupported.");
            if(j>0&&has(pre+"curve"+suffix)){e.curves[j]=curve(whole(pre+"curve"+suffix,0,0,254));e.hasCurve[j]=true;}
            if(j>0)routes(pre+"time"+suffix,egParam(ei,j),100);
            routes(pre+"level"+suffix,egParam(ei,4+j),2);
        }
        p.base[egParam(ei,8)]=float(value(pre+"pitch",0,-9600,9600));
        p.base[egParam(ei,9)]=float(value(pre+"amplitude",0,-400,400));
        routes(pre+"pitch",egParam(ei,8),9600);routes(pre+"amplitude",egParam(ei,9),400);
        out.warnings.insert("Flexible envelopes use native event-latched segment durations, shaped interpolation and additive amplitude depth; compare ARIA response.");
        p.active=true;++ei;
    }
    if(p.active&&!validMod(p))throw std::runtime_error("Invalid native modulation program.");
    return out;
}
}
