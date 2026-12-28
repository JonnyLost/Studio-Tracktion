// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSfz.h"

namespace studio::sfz
{
// Only the exact reviewed entry definitions are eligible; other libraries
// retain their previous parsing, mappings, and streaming behaviour.
inline void prepareHarpsReview(Document& d,bool gliss,bool lyons)
{
    if(gliss&&!d.curves.count(7)&&!d.ambiguousCurves.count(7)){
        bool change=false;
        for(const auto& r:d.regions){
            for(const auto& [key,value]:r.ops){
                if(key.find("curve")!=std::string::npos&&value=="7"&&key!="amplitude_curvecc7")
                    throw std::runtime_error("Unexpected HARPS curve 7 route.");
            }
            if(get(r.ops,"amplitude_curvecc7")=="7"){
                if(get(r.ops,"amplitude_oncc7")!="100"||get(r.ops,"amplitude_smoothcc7")!="50")
                    throw std::runtime_error("Unexpected HARPS CC7 template.");
                change=true;
            }
        }
        if(change){
            d.curves[7]={{"curve_index","7"},{"v000","0"},{"v127","1"}};
            d.warnings.insert("HARPS2.1 review: undefined CC7 amplitude curve 7 approximated with a linear response; 100% depth and 50 ms smoothing retained. Compare gliss volume with ARIA.");
        }
    }
    if(lyons){
        int gates=0;
        for(const auto& r:d.regions){
            const auto& o=r.ops;
            if(!o.count("locc126")&&!o.count("hicc126"))continue;
            if(get(o,"locc126")!="0"||get(o,"hicc126")!="0"||get(o,"set_cc126","0")!="0"
                ||get(o,"locc29")!="0"||get(o,"hicc29")!="0"
                ||get(o,"locc99")!="1"||get(o,"hicc99")!="127"
                ||get(o,"sw_lolast")!="12"||get(o,"sw_hilast")!="12"
                ||get(o,"sw_label")!="Sustain Plucks"||get(o,"polyphony")!="128")
                throw std::runtime_error("Unexpected HARPS CC126 gate template.");
            ++gates;
        }
        if(gates!=185)throw std::runtime_error("HARPS CC126 gate inventory differs.");
        for(auto& r:d.regions)if(r.ops.count("locc126")){
            r.ops.erase("locc126");r.ops.erase("hicc126");
        }
        d.warnings.insert("HARPS2.1 review: 185 sustain-pluck regions retain the default CC126=0 mode; unsupported MIDI channel-mode CC126 switching is not emulated. All samples, CC29/99 and keyswitch gates and 128-voice limit retained.");
    }
}
}
