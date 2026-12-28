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
// WORLD2.4: the authored bend uses cents as point levels as well as a
// 200-cent pitch depth. Interpret the exact three-point cents template
// as normalized points [-1,-.5,0] (or positive), preserving time/shape.
inline bool worldNormalizePitchBend(Opcodes& o)
{
    const auto eq=[&](const char* k,double n){const auto v=number(get(o,k));return v&&std::abs(*v-n)<1e-9;};
    const auto a=number(get(o,"eg15_level0"));
    if(!a||std::abs(*a)!=200||!eq("eg15_level1",*a/2)||!eq("eg15_level2",0)
        ||!eq("eg15_pitch",200)||!eq("eg15_sustain",2)||!eq("eg15_time0",0)
        ||!eq("eg15_curve0",4)||!eq("eg15_curve1",4))return false;
    const bool shortBend=eq("eg15_time1",.0325)&&eq("eg15_time2",.0659375)&&!o.count("eg15_time2_oncc13");
    const bool longBend=eq("eg15_time1",.0625)&&eq("eg15_time2",.0859375)&&eq("eg15_time2_oncc13",1.3);
    if(!shortBend&&!longBend)return false;
    const std::set<std::string> allowed={"eg15_level0","eg15_level1","eg15_level2","eg15_pitch","eg15_sustain",
        "eg15_curve0","eg15_curve1","eg15_time0","eg15_time1","eg15_time2","eg15_time2_oncc13"};
    for(const auto& [k,v]:o)if(k.starts_with("eg15_")&&!allowed.count(k))return false;
    o["eg15_level0"]=*a<0?"-1":"1";
    o["eg15_level1"]=*a<0?"-0.5":"0.5";
    return true;
}
// Match the exact noise recordings, loop boundaries and modulation
// template; separate synthetic curve IDs avoid assigning incompatible
// bellows and airflow meanings to the same missing source index.
inline void worldRepairNoiseCurves(Document& doc)
{
    if((doc.curves.count(10)||doc.ambiguousCurves.count(10))&&(doc.curves.count(11)||doc.ambiguousCurves.count(11)))return;
    if(std::none_of(doc.regions.begin(),doc.regions.end(),[](const auto& r){
        const auto s=lower(get(r.ops,"sample"));
        return s=="accwind_noise_0001102c.audio"||s=="airflow01_0001102c.audio";
    }))return;
    std::set<int> reserved;
    for(const auto& [i,c]:doc.curves)reserved.insert(i);
    reserved.insert(doc.ambiguousCurves.begin(),doc.ambiguousCurves.end());
    for(const auto& r:doc.regions)for(const auto& [k,v]:r.ops)
        if(k.find("curve")!=std::string::npos)if(const auto i=integer(v))reserved.insert(*i);
    std::map<int,int> generated;
    auto create=[&](int kind)->int{
        if(generated.count(kind))return generated.at(kind);
        int id=254;while(id>=7&&reserved.count(id))--id;
        if(id<7)throw std::runtime_error("No free reviewed World curve index.");
        reserved.insert(id);generated[kind]=id;
        auto& c=doc.curves[id];c["curve_index"]=std::to_string(id);
        for(int n=0;n<128;++n){
            const double t=double(n)/127;
            double v=0;
            switch(kind){
            case 0:v=std::pow(1-t,3);break; // bellows velocity attack
            case 1:v=.05+.95*t;break; // bellows CC1
            case 2:v=std::pow(std::sqrt(.19)+(1-std::sqrt(.19))*t,2);break; // airflow EG
            case 3:v=std::pow(1-(1-std::cbrt(.028))*t,3);break; // airflow velocity attack
            }
            c["v"+std::to_string(n)]=std::to_string(v);
        }
        return id;
    };
    int bellows=0,airflow=0;
    for(auto& r:doc.regions){
        auto& o=r.ops;
        const auto eq=[&](const char* k,double n){const auto v=number(get(o,k));return v&&std::abs(*v-n)<1e-9;};
        const auto missing=[&](int id){return !doc.curves.count(id)&&!doc.ambiguousCurves.count(id);};
        auto bind=[&](const char* key,int original,int kind){
            if(eq(key,original)&&missing(original)){o[key]=std::to_string(create(kind));return true;}
            return false;
        };
        const auto sample=lower(get(o,"sample"));
        if(sample=="accwind_noise_0001102c.audio"&&eq("loop_start",4748)&&eq("loop_end",42594)
            &&eq("ampeg_attack_oncc131",.12239)&&eq("ampeg_release",.0799222)
            &&eq("amplitude_oncc1",100)&&eq("amplitude_smoothcc1",50)
            &&eq("ampeg_attack_curvecc131",10)&&eq("amplitude_curvecc1",11)){
            const bool a=bind("ampeg_attack_curvecc131",10,0),b=bind("amplitude_curvecc1",11,1);
            if(a||b)++bellows;
        }
        if(sample=="airflow01_0001102c.audio"&&eq("loop_start",13824)&&eq("loop_end",47692)
            &&eq("ampeg_attack_oncc131",.0929452)&&eq("eg06_amplitude",100)
            &&eq("eg06_sustain",2)&&eq("eg06_level1_oncc131",.606742)
            &&eq("eg06_time1",.001)&&eq("eg06_time2",.210867)&&eq("eg06_time3",.944813)
            &&eq("eg06_curve1",10)&&eq("eg06_curve2",10)&&eq("eg06_curve3",10)
            &&eq("eg06_level1_curvecc131",10)&&eq("ampeg_attack_curvecc131",11)){
            bool changed=false;
            for(auto key:{"eg06_curve1","eg06_curve2","eg06_curve3","eg06_level1_curvecc131"})changed|=bind(key,10,2);
            changed|=bind("ampeg_attack_curvecc131",11,3);
            if(changed)++airflow;
        }
    }
    if(bellows)doc.warnings.insert("WORLD2.4 review: missing bellows curves approximated only for matching noise sample/loop and routes using cubic velocity attack and linear CC1 with 5% floor; compared against local JABB accordion template. A/B required.");
    if(airflow)doc.warnings.insert("WORLD2.4 review: missing airflow curves approximated only for matching sample/loop/EG template with bounded quadratic and cubic curves based on local World airflow template. A/B required.");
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
        if(!get(o,"sample").empty()||get(o,"lokey")!="128"||o.count("key"))continue;
        if(get(o,"hikey")!="128"&&!(get(o,"hikey")=="127"&&get(o,"sw_label")=="Single Hits"))continue;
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
    // These two authored groove templates contain empty timing-only regions,
    // not sample references. No audio can be generated from them; exclude
    // only group-zero no-choke entries with valid beat times, retaining
    // other recorded regions in the same switch selection.
    int emptyBeats=0;
    for(std::size_t i=0;i<doc.regions.size();++i){
        const auto& o=doc.regions[i].ops;const auto label=get(o,"sw_label");
        if(label!="Hemiola Roll"&&label!="Triplet 1/8")continue;
        if(!get(o,"sample").empty()||get(o,"group","0")!="0"||o.count("off_by")||o.count("count")
           ||get(o,"trigger","attack")!="attack"||get(o,"lokey")!="0"||get(o,"hikey")!="127")continue;
        const auto start=number(get(o,"delay_beats")),end=number(get(o,"stop_beats"));
        if(!start||!end||*start<0||*end<=*start)continue;
        const bool companion=std::any_of(doc.regions.begin(),doc.regions.end(),[&](const auto& r){
            const auto& a=r.ops;return !get(a,"sample").empty()&&get(a,"sw_label")==label
                &&get(a,"sw_lolast")==get(o,"sw_lolast")&&get(a,"sw_hilast")==get(o,"sw_hilast");
        });
        if(companion&&placeholders.insert(i).second)++emptyBeats;
    }
    if(emptyBeats)doc.warnings.insert("WORLD2.5 review: "+std::to_string(emptyBeats)+" sampleless timing-only groove placeholders excluded; recorded companion regions retained. Original automatic beat-pattern timing is not emulated.");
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
    int deferred=0, rounded=0, airflowVelocity=0, pitchBends=0;
    for(auto& region:doc.regions){
        auto& o=region.ops;
        if(worldNormalizePitchBend(o))++pitchBends;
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
    worldRepairNoiseCurves(doc);
    if(pitchBends)doc.warnings.insert("WORLD2.4 review: "+std::to_string(pitchBends)+" exact EG15 cents-valued bend templates normalized to +/-200 cents at onset and +/-100 cents at midpoint; timings, CC13 and recorded sample retained. Interpretive repair; audition bends.");
    if(deferred)doc.warnings.insert("WORLD2.2 review: "+std::to_string(deferred)+" ARIA-only auto-bend/eventual-pitch envelope instances (EG08/EG09; virtual sources 202/211 and 167/168) deferred. Supported amplitude and CC140 portamento envelopes are retained; expressive drift/auto-bend is not reproduced.");
    if(airflowVelocity)doc.warnings.insert("WORLD2.2 review: airway EG06 strike-velocity depth 100 interpreted as normalized 1.0 at both initial points; authored segment timing and shapes retained. Compare airflow attack loudness to ARIA.");
    if(rounded)doc.warnings.insert("WORLD2.2 review: fractional pan CC10 default 63.5 rounded to native MIDI 64.");
}
}
