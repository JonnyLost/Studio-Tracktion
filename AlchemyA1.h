// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioObsidian.h"
#include <map>
#include <cmath>
#include <stdexcept>
namespace studio::obsidian::alchemyA1 {
using namespace juce;
using Section=std::map<String,String>;
inline var object(){return var(new DynamicObject());}
inline void put(const var& o,const String& k,var v){o.getDynamicObject()->setProperty(Identifier(k),std::move(v));}
inline String field(const Section& s,const String& k){auto i=s.find(k);return i==s.end()?String():i->second;}
inline double num(const Section& s,const String& k,double lo,double hi,double fallback=-1){
    auto str=field(s,k);
    if(str.isEmpty()&&fallback>=lo&&fallback<=hi)return fallback;
    auto token=str.upToFirstOccurrenceOf(" ",false,false).toStdString();
    try{size_t n=0;double v=std::stod(token,&n);if(n==token.size()&&std::isfinite(v)&&v>=lo&&v<=hi)return v;}catch(...){}
    throw std::runtime_error(("Invalid or missing "+k).toStdString());
}
inline bool flag(const Section& s,const String& k){auto n=num(s,k,0,1);if(n!=0&&n!=1)throw std::runtime_error(("Invalid flag "+k).toStdString());return n==1;}
inline var node(int id,String type,double gain,double pan,Array<var> inputs,double cutoff=20000){
    auto v=object();put(v,"id",id);put(v,"type",type);put(v,"enabled",true);put(v,"gain",gain);put(v,"pan",pan);put(v,"cutoff",cutoff);put(v,"inputs",var(inputs));return v;
}
// Text-only, intentionally limited compatibility reader: no file references are opened.
inline Result translate(const String& text,String name,var& prepared,String& report){
    prepared=var();report.clear();
    if(text.getNumBytesAsUTF8()>2*1024*1024)return Result::fail("Alchemy document exceeds A1 size limit.");
    struct Source{Section values;std::vector<Section> zones;};
    Section header,master,filters;std::vector<Source> sources;std::vector<Section> envelopes;
    Section* current=nullptr;Source* source=nullptr;
    try{
        for(auto line:StringArray::fromLines(text)){
            if(line.length()>16384)throw std::runtime_error("Alchemy line too long");
            const auto t=line.trim();if(t.isEmpty())continue;
            if(t.startsWithChar('<')){
                current=nullptr;
                if(t=="<alchemypreset>")current=&header;
                else if(t=="<master>")current=&master;
                else if(t=="<filters>")current=&filters;
                else if(t=="<source>"){if(sources.size()>=4)throw std::runtime_error("Too many sources");sources.emplace_back();source=&sources.back();current=&source->values;}
                else if(t=="<zone>"&&source){if(source->zones.size()>=256)throw std::runtime_error("Too many zones");source->zones.emplace_back();current=&source->zones.back();}
                else if(t=="<ahdsr>"){if(envelopes.size()>=32)throw std::runtime_error("Too many envelopes");envelopes.emplace_back();current=&envelopes.back();}
                continue;
            }
            if(!current||line[0]==' '||line[0]=='\t'||!t.containsChar('='))continue;
            const auto key=t.upToFirstOccurrenceOf("=",false,false).trim();
            // Other repeated keys (group metadata, effect blocks) are not consumed.
            if(current->count(key)){
                if(key=="Version"||key=="SOn"||key=="SVAOn"||key=="SVAShpe"||key=="AhdAttck"||key=="F1Cut"||key=="Amp"||key=="ZnFile")throw std::runtime_error("Duplicate translated field");
                continue;
            }
            current->emplace(key,t.fromFirstOccurrenceOf("=",false,false).trim());
        }
        if(num(header,"Version",166,166)!=166||sources.size()!=4||envelopes.empty())throw std::runtime_error("A1 requires a version 166 preset with four source records and an amplitude envelope");
        const auto& env=envelopes.front();
        if(flag(env,"AhdSync"))throw std::runtime_error("Synced envelope is not supported");
        auto time=[&](const String& k){return jlimit(.001,10.,.001*std::pow(100000.,num(env,k,0,1)));};
        const double attack=time("AhdAttck"),decay=time("AhdDecay"),release=time("AhdRelse"),sustain=num(env,"AhdSustn",0,1);
        int active=0;for(const auto& s:sources)if(flag(s.values,"SOn"))++active;
        if(!active)throw std::runtime_error("No active sources");
        const int requested=int(num(master,"NmVoices",1,128));
        const int voices=jmin(requested,8,16/active);
        Array<var> nodes,inputs;
        report="A1 native analog translation (approximation)\n";
        for(int i=0;i<int(sources.size());++i){
            const auto& s=sources[size_t(i)].values;if(!flag(s,"SOn"))continue;
            const String label="Source "+String::charToString(juce_wchar('A'+i));
            if(!flag(s,"SVAOn"))throw std::runtime_error((label+": not virtual analog").toStdString());
            for(auto k:{"SAdOn","SNsOn","SSpOn","SGrOn","SF1On","SF2On","SF3On","SFmtAOn","SFmtSOn"})
                if(flag(s,k))throw std::runtime_error((label+": unsupported active "+k).toStdString());
            if(field(s,"SFile").isNotEmpty())throw std::runtime_error((label+": sample reference").toStdString());
            for(const auto& zone:sources[size_t(i)].zones)if(field(zone,"ZnFile").isNotEmpty())throw std::runtime_error((label+": zone sample reference").toStdString());
            if(!flag(s,"SKeyTrk")||num(s,"SMorph",0,1)!=0||num(s,"SVASync",0,1)!=0||
                num(s,"SVANOsc",0,1)!=0||num(s,"STunCrs",0,1)!=.5||num(s,"STunFin",0,1)!=.5)
                throw std::runtime_error((label+": unsupported tuning, tracking, morph, sync or unison").toStdString());
            const auto wave=field(s,"SVAShpe");
            const StringArray names{"Sine","Triangle","Saw","Square"};
            int shape=-1;for(int j=0;j<names.size();++j)if(wave=="Alchemy/Libraries/WaveOsc/Basic/"+names[j]+".raw")shape=j;
            if(shape<0)throw std::runtime_error((label+": unsupported oscillator shape").toStdString());
            auto values=object();
            for(auto pair:std::initializer_list<std::pair<int,double>>{{0,double(shape)},{1,0},{2,1},{3,0},{4,0},{6,20000},{7,0},{8,0},{13,attack},{14,decay},{15,sustain},{16,release},{18,0},{19,.65},{20,jlimit(.05,.95,num(s,"SVASym",0,1))},{22,0},{24,0}})
                put(values,String(pair.first),pair.second);
            auto analog=object();put(analog,"version",2);put(analog,"values",values);
            auto layer=object();put(layer,"id",Uuid().toDashedString());put(layer,"name",label+" "+names[shape]);put(layer,"engine","analog");put(layer,"enabled",true);put(layer,"voices",voices);put(layer,"gain",1.0);put(layer,"pan",0.0);put(layer,"analogPatch",analog);
            auto patch=object();put(patch,"version",1);put(patch,"layers",var(Array<var>{layer}));
            auto n=node(i+1,"source",num(s,"SAmp",0,1)*num(s,"SVAVol",0,1),2*num(s,"SPan",0,1)-1,{});
            put(n,"name",label+" "+names[shape]);put(n,"source",patch);nodes.add(n);inputs.add(i+1);
            report<<label<<": "<<names[shape]<<" · "<<String(voices)<<" voices\n";
        }
        if(num(master,"TuneCrs",0,1)!=.5||num(master,"TuneFine",0,1)!=.5)throw std::runtime_error("Master tuning is not supported");
        nodes.add(node(5,"mixer",1.0/active,0,inputs));int previous=5;
        if(flag(filters,"F2On"))throw std::runtime_error("Second master filter not supported");
        if(flag(filters,"F1On")){
            if(num(filters,"F1Type",0,999)!=0||num(filters,"F1Res",0,1)!=0||num(filters,"F1Drive",0,1)!=0)throw std::runtime_error("Unsupported master filter type, resonance or drive");
            double cutoff=20*std::pow(1000.,num(filters,"F1Cut",0,1));nodes.add(node(6,"filter",1,0,Array<var>{var(5)},cutoff));previous=6;
            report<<"Approximate low-pass cutoff: "<<String(cutoff,0)<<" Hz\n";
        }
        nodes.add(node(7,"output",num(master,"Volume",0,1)*num(master,"Amp",0,1),2*num(master,"Pan",0,1)-1,Array<var>{var(previous)}));
        auto graph=object();put(graph,"version",1);put(graph,"nodes",var(nodes));
        auto preset=object();put(preset,"id",Uuid().toDashedString());put(preset,"name",name.substring(0,80));put(preset,"patch",graph);
        auto root=object();put(root,"format","studio.obsidian.preset");put(root,"version",1);put(root,"preset",preset);put(root,"factoryID","");put(root,"dirty",true);put(root,"userPreset",true);
        report<<"ADSR (estimated seconds): "<<String(attack,3)<<" / "<<String(decay,3)<<" / "<<String(sustain,2)<<" / "<<String(release,3)<<"\n";
        report<<"Not transferred: modulation routes, performance pads, effects, arpeggiator, envelope hold/curves, phase/unison detail and source routing. Gain, velocity response, filter and envelope scaling are approximate. No Apple samples are read or copied. This is not an exact sound match.";
        put(root,"alchemyReport",report);
        Plan plan;String warning;if(auto r=parsePatch(graph,plan,warning);r.failed())return r;
        prepared=root;return Result::ok();
    }catch(const std::exception& e){return Result::fail("Alchemy A1: "+String(e.what()));}
}
}
