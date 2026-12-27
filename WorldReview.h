// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSfz.h"

namespace studio::sfz {
// Exact binary gates from the audited World solo-control note-overlap source.
inline std::optional<int> worldOverlapGate(const Opcodes& o)
{
    if(!o.count("locc264")&&!o.count("hicc264"))return -1;
    const auto lo=integer(get(o,"locc264")),hi=integer(get(o,"hicc264"));
    if(!lo||!hi)return {};
    if(*lo==0&&*hi==63)return 0;
    if(*lo==64&&*hi==127)return 1;
    return {};
}
// Review-only preprocessing of the audited World Standard source.
// It changes neither source files nor the native voice engine.
inline void prepareWorldReview(Document& doc,int maxVoices)
{
    // Dummy "off"/single-hit keyswitch entries have no recording and
    // explicitly map to MIDI 128 (outside the playable MIDI range). Exclude
    // only if another recorded region already carries the identical switch
    // domain and defaults, so the native engine still consumes the switch.
    // Never discard a real sample or an in-range sampleless region.
    std::set<std::size_t> placeholders;
    for(std::size_t i=0;i<doc.regions.size();++i){
        const auto& o=doc.regions[i].ops;
        if(!get(o,"sample").empty()||get(o,"lokey")!="128"||get(o,"hikey")!="128"||o.count("key"))continue;
        const auto key=note(get(o,"sw_lolast")),high=note(get(o,"sw_hilast"));
        const auto lowDomain=note(get(o,"sw_lokey")),highDomain=note(get(o,"sw_hikey"));
        if(!key||!high||*key!=*high||!lowDomain||!highDomain||*key<*lowDomain||*key>*highDomain)continue;
        for(const auto& r:doc.regions){
            const auto& a=r.ops;const auto sample=get(a,"sample");
            if(sample.empty()||sample.front()=='*'||(!a.count("sw_last")&&(!a.count("sw_lolast")||!a.count("sw_hilast"))))continue;
            if(get(a,"sw_lokey")==get(o,"sw_lokey")&&get(a,"sw_hikey")==get(o,"sw_hikey")
                &&get(a,"sw_default")==get(o,"sw_default")
                &&get(a,"lochan","1")==get(o,"lochan","1")&&get(a,"hichan","16")==get(o,"hichan","16")){
                placeholders.insert(i);
                doc.warnings.insert("WORLD2.2 review: unreachable sampleless MIDI-128 switch placeholder excluded; recorded regions retain switch domain. Switch "+std::to_string(*key)+" ("+get(o,"sw_label","unnamed")+") remains a MIDI selection, but may not have a separate UI label.");
                break;
            }
        }
    }
    for(auto i=placeholders.rbegin();i!=placeholders.rend();++i)
        doc.regions.erase(doc.regions.begin()+static_cast<std::ptrdiff_t>(*i));
    std::optional<int> global;
    bool uniform=true;
    for(const auto& region:doc.regions){
        const auto& o=region.ops;
        const auto group=integer(get(o,"group","0"));
        if(!group||*group<0){uniform=false;break;}
        if(!o.count("polyphony"))continue;
        const auto n=integer(get(o,"polyphony"));
        if(!n||*n<1||*n>maxVoices){uniform=false;break;}
        if(*group!=0)continue;
        if(global&&*global!=*n){uniform=false;break;}
        global=*n;
    }
    if(uniform&&global){
        int inherited=0,clamped=0;
        std::map<int,int> originalCeilings;
        // A conflicting positive-group quota must remain a hard error.
        for(const auto& region:doc.regions){
            const auto& o=region.ops;
            const int group=*integer(get(o,"group","0"));
            if(group==0||!o.count("polyphony"))continue;
            const int count=*integer(get(o,"polyphony"));
            const auto [it,inserted]=originalCeilings.emplace(group,count);
            if(!inserted&&it->second!=count){uniform=false;break;}
        }
        if(uniform){
            for(auto& region:doc.regions){
                auto& o=region.ops;
                const int group=*integer(get(o,"group","0"));
                if(group==0&&!o.count("polyphony")){o["polyphony"]=std::to_string(*global);++inherited;}
                if(group>0&&o.count("polyphony")&&*integer(get(o,"polyphony"))>*global){
                    o["polyphony"]=std::to_string(*global);++clamped;
                }
            }
            if(inherited)doc.warnings.insert("WORLD2.2 review: uniform authored group-0 voice cap "+std::to_string(*global)+" inherited by "+std::to_string(inherited)+" ungrouped regions with no explicit quota. Native global pool applies across groups; audition overlapping voices.");
            if(clamped)for(const auto& [group,limit]:originalCeilings)if(limit>*global)
                doc.warnings.insert("WORLD2.2 review: group "+std::to_string(group)+" authored quota "+std::to_string(limit)+" exceeds global cap "+std::to_string(*global)+"; mapped to effective cap (no extra native voices).");
        }
    }
    int deferred=0, rounded=0, airflowVelocity=0;
    for(auto& region:doc.regions){
        auto& o=region.ops;
        // These two World wind pitch-envelope templates are driven only by
        // ARIA virtual sources 202/211 and 167/168. Do not remove any envelope
        // carrying an authored static target or another modulation source.
        for(const auto& [prefix,pitch,time]:std::array<std::array<const char*,3>,2>{{
            {{"eg08_","202","211"}},{{"eg09_","167","168"}}}}){
            const std::string pre=prefix;
            const auto route=pre+"pitch_oncc"+pitch;
            if(!o.count(route)||!number(get(o,route)))continue;
            const std::set<std::string> allowed={pre+"sustain",pre+"level0",pre+"time0",pre+"level1",pre+"time1",
                route,pre+"pitch_curvecc"+pitch,pre+"time1_oncc"+time};
            bool exact=true;
            for(const auto& [k,v]:o)if(k.starts_with(pre)&&(!allowed.count(k)||!number(v))){exact=false;break;}
            if(!exact)continue;
            for(auto it=o.begin();it!=o.end();)if(it->first.starts_with(pre))it=o.erase(it);else ++it;
            ++deferred;
        }
        // The inspected airflow amplitude template mixes normalized EG
        // levels with two percentage-valued velocity depths. Map 100 percent
        // to 1.0 only for this explicit 100-percent amplitude envelope.
        if(number(get(o,"eg06_amplitude"))==std::optional<double>(100)
            &&number(get(o,"eg06_level0_oncc131"))==std::optional<double>(100)
            &&number(get(o,"eg06_level1_oncc131"))==std::optional<double>(100)){
            o["eg06_level0_oncc131"]="1";o["eg06_level1_oncc131"]="1";++airflowVelocity;
        }
        // Authored midpoint pan default is fractional. MIDI is integral;
        // 64 is the nearest representable native value.
        if(o.count("set_cc10")&&number(get(o,"set_cc10"))==std::optional<double>(63.5)){
            o["set_cc10"]="64";++rounded;
        }
    }
    if(deferred)doc.warnings.insert("WORLD2.2 review: "+std::to_string(deferred)+" ARIA-only auto-bend/eventual-pitch envelope instances (EG08/EG09; virtual sources 202/211 and 167/168) deferred. Supported amplitude and CC140 portamento envelopes are retained; expressive drift/auto-bend is not reproduced.");
    if(airflowVelocity)doc.warnings.insert("WORLD2.2 review: airway EG06 strike-velocity depth 100 interpreted as normalized 1.0 at both initial points; authored segment timing and shapes retained. Compare airflow attack loudness to ARIA.");
    if(rounded)doc.warnings.insert("WORLD2.2 review: fractional pan CC10 default 63.5 rounded to native MIDI 64.");
}
}
