// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSfz.h"
#include "SamplerModulation.h"
#include "SamplerTimbre.h"

namespace studio::sfz {
struct SourceEffects {
    bool userEq=false,saturation=false;
    std::optional<std::array<float,2>> stageHint; // native x[-1,1], depth[0,1], not metres
};
inline SourceEffects sourceEffects(const Document& d){
    SourceEffects out;int stageCount=0;
    for(const auto& e:d.effects){
        const auto type=get(e,"type");
        if(type=="com.Garritan.ARIA.EQ"&&get(e,"param_offset")=="1200")out.userEq=true;
        if(type=="com.Plogue.Saturation.Basic"&&get(e,"param_offset")=="16")out.saturation=true;
        if(type!="com.Garritan.Stage.Effect.First")continue;
        ++stageCount;
        // Original definitions label the last two of twelve pipe-delimited
        // fields as pan and depth. Do not interpret mic or room values.
        std::vector<double> fields;const auto raw=get(e,"vendor_specific");
        std::size_t start=0;bool invalid=false;
        while(start<raw.size()){
            const auto end=raw.find('|',start);const auto part=trim(std::string_view(raw).substr(start,end==std::string::npos?end:end-start));
            if(!part.empty()){const auto v=number(part);if(!v){invalid=true;break;}fields.push_back(*v);}
            if(end==std::string::npos)break;start=end+1;
        }
        if(!invalid&&fields.size()==12&&fields[10]>=0&&fields[10]<=1&&fields[11]>=0&&fields[11]<=1)
            out.stageHint=std::array<float,2>{float(2*fields[10]-1),float(fields[11])};
    }
    if(stageCount!=1)out.stageHint.reset(); // ambiguous stage declarations are never guessed
    return out;
}
struct ModTranslation {
    sampler::ModProgram program;
    sampler::TimbreSpec timbre;
    float legacyLowpassHz=0; // Static legacy one-pole filter remains in original preset field.
    std::set<std::string> consumed, warnings;
};
// IO's legacy cutoff_cc25 is an additive Hz route, unlike SFZ cutoff_oncc
// cents. Translate to the existing native cents target with a bounded lookup
// table; no new DSP or preset schema is needed. Source curve 1 uses Studio's
// established bipolar approximation. The exact authored open default is retained.
inline bool appendIoCutoff(sampler::ModProgram& p,sampler::TimbreSpec& t,float base,bool* live=nullptr)
{
    using namespace sampler;
    if(live)*live=false;
    if((base!=77.f&&base!=150.f&&base!=400.f)||t.lowpass!=0||p.count>modRoutes
        ||p.count<0||std::any_of(p.routes.begin(),p.routes.begin()+p.count,[](const auto& r){return r.target==modCutoff||r.target==modCutoffCents;}))
        return false;
    // Never displace another authored route or expand native preset capacity.
    // A fully occupied program retains the original open filter default.
    if(p.count==modRoutes){
        p.base[modCutoff]=base+22000.f;p.base[modCutoffCents]=0;
        p.active=true;t.lowpass=1;return true;
    }
    std::array<double,128> cents{};
    double peak=0;
    for(int i=0;i<128;++i){
        const auto hz=std::max(10.,double(base)+22000.*(2.*i/127.-1.));
        cents[i]=1200.*std::log2(hz/base);
        peak=std::max(peak,std::abs(cents[i]));
    }
    if(peak<=0||peak>14400)return false;
    auto& route=p.routes[p.count++];
    route={};
    route.source=25;route.target=modCutoffCents;route.initial=127;route.depth=float(peak);
    for(int i=0;i<128;++i)route.curve[i]=static_cast<std::int16_t>(std::lround(cents[i]/peak*32767.));
    p.base[modCutoff]=base;p.base[modCutoffCents]=0;
    p.active=true;t.lowpass=1;
    if(live)*live=true;
    return true;
}
inline ModTranslation translateModulation(const Document& d,const Opcodes& o,bool gos=false,bool ioReviewed=false,bool jabbReviewed=false,bool combReviewed=false,bool worldReviewed=false){
    using namespace sampler;
    ModTranslation out;
    auto& p=out.program;
    auto& t=out.timbre;
    std::optional<float> ioCutoffBase;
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
            if(*source==140&&!(target>=modEgBase&&target<modTimbreBase&&(target-modEgBase)%10==8))continue;
            const auto suffix=std::to_string(*source);
            // Stepped routes and non-linear keydelta are deliberately not translated.
            if(has(name+"_stepcc"+suffix)||(*source==140&&has(name+"_curvecc"+suffix)))continue;
            const auto depth=number(v);
            if(!depth||std::abs(*depth)>maxDepth)throw std::runtime_error("Invalid modulation depth "+k);
            if(p.count>=modRoutes)throw std::runtime_error("Too many modulation routes; no truncated instrument.");
            auto& r=p.routes[p.count++];r.target=target;r.source=*source;r.depth=float(*depth);
            r.smoothMs=float(value(name+"_smoothcc"+suffix,0,0,10000));
            if(!continuousMod(target)&&r.smoothMs>0)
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
    routes("amplitude",modAmplitude,jabbReviewed?500:400,1);
    if(jabbReviewed&&has("amplitude_oncc129")&&number(get(o,"amplitude_oncc129")).value_or(0)>400)out.warnings.insert("JABB source amplitude depth retained; native gain ceiling remains 4x for headroom.");
    if(std::any_of(p.routes.begin(),p.routes.begin()+p.count,[](const auto& r){return r.target==modAmplitude;}))out.warnings.insert("Additional CC amplitude routes use a native relative linear gain approximation.");
    // Source EQ frequency modulation defaults to Hertz; cutoff modulation is cents.
    const auto present=[&](const std::string& name){
        return std::any_of(o.begin(),o.end(),[&](const auto& kv){return kv.first==name||kv.first.starts_with(name+"_oncc");});
    };
    for(int i=0;i<3;++i){
        const auto pre="eq"+std::to_string(i+1)+"_";
        if(!present(pre+"freq")&&!present(pre+"bw")&&!present(pre+"gain"))continue;
        t.eqEnabled[i]=true;
        if(has(pre+"mode")){
            const auto mode=lower(get(o,pre+"mode"));
            if(mode!="hz"&&mode!="cents")throw std::runtime_error("Unknown EQ frequency unit.");
            t.eqCents[i]=mode=="cents";out.consumed.insert(pre+"mode");
        }
        p.base[eqParam(i,0)]=float(value(pre+"freq",i==0?50:i==1?500:5000,0,30000));
        p.base[eqParam(i,1)]=float(value(pre+"bw",1,.001,6));
        p.base[eqParam(i,2)]=float(value(pre+"gain",0,-96,(jabbReviewed||(combReviewed&&i==1))?27:24));
        if(combReviewed&&i==1&&p.base[eqParam(i,2)]>24)out.warnings.insert("COMB authored EQ2 boost retained in preset; native EQ playback bounded to 24 dB. Compare with ARIA.");
        if(jabbReviewed&&p.base[eqParam(i,2)]>24)out.warnings.insert("JABB EQ boost above 24 dB retained in preset; native EQ playback bounded to 24 dB.");
        routes(pre+"freq",eqOffsetParam(i),jabbReviewed?53000:30000);routes(pre+"bw",eqParam(i,1),6);routes(pre+"gain",eqParam(i,2),96);
        p.active=true;
    }
    if(present("cutoff")){
        const auto mode=lower(get(o,"fil_type","lpf_2p"));
        // Only the two filter families observed in the supplied library.
        const auto hz=number(get(o,"cutoff","20000"));
        const auto resonance=number(get(o,"resonance","0"));
        const bool dynamic=std::any_of(o.begin(),o.end(),[](const auto& kv){
            return kv.first.starts_with("cutoff_oncc")||kv.first.starts_with("resonance_oncc");
        });
        const bool ioRoute=ioReviewed&&mode=="lpf_1p"&&!dynamic&&hz&&resonance&&*resonance==0
            &&(*hz==77||*hz==150||*hz==400)
            &&get(o,"cutoff_cc25")=="22000"&&get(o,"cutoff_curvecc25")=="1"&&get(o,"set_cc25")=="127"
            &&!has("cutoff_stepcc25")&&!has("cutoff_smoothcc25")
            &&std::none_of(o.begin(),o.end(),[](const auto& kv){return kv.first.starts_with("cutoff_cc")&&kv.first!="cutoff_cc25";});
        if(ioRoute){
            ioCutoffBase=float(*hz);
            for(const auto* key:{"cutoff","fil_type","cutoff_cc25","cutoff_curvecc25","set_cc25","resonance"})
                if(has(key))out.consumed.insert(key);
        }else if(mode=="lpf_1p"&&!dynamic&&hz&&*hz>=20&&*hz<=20000&&resonance&&*resonance==0){
            out.legacyLowpassHz=float(value("cutoff",20000,20,20000));
            if(has("fil_type"))out.consumed.insert("fil_type");
            if(has("resonance"))out.consumed.insert("resonance");
        }else if(mode=="lpf_1p"||mode=="lpf_4p"){
            t.lowpass=mode=="lpf_1p"?1:4;
            p.base[modCutoff]=float(value("cutoff",20000,0,30000));
            routes("cutoff",modCutoffCents,14400);
            if(has("fil_type"))out.consumed.insert("fil_type");
            if(t.lowpass==4){p.base[modFilterResonance]=float(value("resonance",0,0,12));routes("resonance",modFilterResonance,12);}
            else if(has("resonance")&&get(o,"resonance")=="0")out.consumed.insert("resonance");
            p.active=true;
            if(t.lowpass==4)out.warnings.insert("Native four-pole low-pass and resonance are an approximation.");
        }
    }
    if(has("pan_law")&&lower(get(o,"pan_law"))=="no_law")out.consumed.insert("pan_law");
    if(gos&&has("pan_law")&&lower(get(o,"pan_law"))=="balance"){
        out.consumed.insert("pan_law");
        out.warnings.insert("GOS authored balance law uses native linear stereo balance; compare original player panning.");
    }
    if(present("width")||std::any_of(o.begin(),o.end(),[](const auto& kv){return kv.first.starts_with("pan_oncc");})){
        t.panWidth=true;p.base[modPan]=float(value("pan",0,-100,100));p.base[modWidth]=float(value("width",100,0,200));
        const bool reviewedPan=worldReviewed&&number(get(o,"pan_oncc10"))==std::optional<double>(150)&&get(o,"pan_curvecc10")=="1"
            &&std::count_if(o.begin(),o.end(),[](const auto& a){return a.first.starts_with("pan_oncc");})==1;
        routes("pan",modPan,reviewedPan?150:100);
        if(reviewedPan)out.warnings.insert("WORLD2.5: authored bipolar pan depth 150 retained; native stereo balance saturates at +/-100.");routes("width",modWidth,200);p.active=true;
        out.warnings.insert("Native stereo width and balance use linear mid/side and balance, not proprietary panning.");
    }
    const auto effects=sourceEffects(d);
    if(effects.saturation){
        if(p.count>=modRoutes)throw std::runtime_error("Too many modulation routes for native saturation.");
        t.saturation=true;p.active=true;
        auto& r=p.routes[p.count++];r.target=modDrive;r.source=16;r.depth=1;r.smoothMs=15;
        r.initial=whole("set_cc16",0,0,127);r.curve=curve(0);
        out.warnings.insert("Aggression CC16 maps to opt-in native per-voice soft saturation; vendor effect transfer curve and summed-bus topology are not reproduced.");
    }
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
        for(int band=0;band<3;++band)if(present(pre+"eq"+std::to_string(band+1)+"freq"))relevant=true;
        if(!relevant)continue;
        if(li>=modLfos)throw std::runtime_error("Too many programmable LFOs.");
        auto& l=p.lfos[li];l.enabled=true;
        l.wave=whole(pre+"wave",1,-1,7);
        l.phase=float(value(pre+"phase",0,0,1));l.delay=float(value(pre+"delay",0,0,100));l.fade=float(value(pre+"fade",0,0,100));
        p.base[lfoParam(li,0)]=float(value(pre+"freq",1,0,200));
        p.base[lfoParam(li,1)]=float(value(pre+"pitch",0,-9600,9600));
        p.base[lfoParam(li,2)]=float(value(pre+"volume",0,-60,60));
        routes(pre+"freq",lfoParam(li,0),200);routes(pre+"pitch",lfoParam(li,1),9600);routes(pre+"volume",lfoParam(li,2),60);
        for(int band=0;band<3;++band){
            const auto name=pre+"eq"+std::to_string(band+1)+"freq";
            if(!present(name))continue;
            if(!t.eqEnabled[band]){
                t.eqEnabled[band]=true;
                p.base[eqParam(band,0)]=band==0?50:band==1?500:5000;
                p.base[eqParam(band,1)]=1;
            }
            p.base[eqLfoParam(li,band)]=float(value(name,0,-200000,200000));
            routes(name,eqLfoParam(li,band),200000);
            out.warnings.insert("EQ LFO frequency modulation is bounded to audible filter range; native random sweep and extreme depths require A/B.");
        }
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
    if(ioCutoffBase){
        bool live=false;
        if(!appendIoCutoff(p,t,*ioCutoffBase,&live))throw std::runtime_error("IO4.1 native cutoff mapping conflict.");
        out.warnings.insert(live?"IO4.1: restored CC25 low-pass modulation with authored open default; native cents-table approximation of additive Hz, cutoff limited by sample rate. CC26 high-pass remains unsupported."
            :"IO4.1: native modulation capacity full; low-pass fixed at authored open default, other routes retained. CC25 sweep and CC26 high-pass remain unsupported.");
    }
    if(p.active&&!validMod(p))throw std::runtime_error("Invalid native modulation program.");
    return out;
}
}
