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
    if(text.getNumBytesAsUTF8()>2*1024*1024)return Result::fail("Alchemy document exceeds A5 size limit.");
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
        if(num(header,"Version",166,166)!=166||sources.size()!=4||envelopes.empty())throw std::runtime_error("A5 requires a version 166 preset with four source records and an amplitude envelope");
        const auto& env=envelopes.front();
        if(flag(env,"AhdSync"))throw std::runtime_error("Synced envelope is not supported");
        auto time=[&](const String& k){return jlimit(.001,10.,.001*std::pow(100000.,jlimit(0.,1.,num(env,k,-.0001,1.0001))));};
        const double attack=time("AhdAttck"),decay=time("AhdDecay"),release=time("AhdRelse"),sustain=num(env,"AhdSustn",0,1);
        int active=0;for(const auto& s:sources)if(flag(s.values,"SOn"))++active;
        if(!active)throw std::runtime_error("No active sources");
        const int requested=int(num(master,"NmVoices",1,128));
        // Observed coarse increments are consistent with a 96-semitone span;
        // the fine span is an estimate until calibrated with controlled presets.
        const double masterTune=(num(master,"TuneCrs",0,1)-.5)*96+(num(master,"TuneFine",0,1)-.5)*2;
        const bool masterFilter=flag(filters,"F1On"), masterSecond=flag(filters,"F2On");
        auto stage=[&](const Section& section,const String& prefix,bool sourceStage=false){
            const double type=num(section,prefix+"Type",0,999);
            struct Mapping { int id,model,stages,character;bool onePole;const char* name; };
            // IDs verified by controlled user exports. DSP voicings are original approximations.
            constexpr Mapping maps[]{
                {0,1,1,0,false,"LP 12 dB Smooth"},{1,1,1,1,false,"LP 12 dB Edgy"},
                {2,1,1,2,false,"LP 12 dB Rich"},{3,1,1,3,false,"LP 12 dB Sharp"},
                {4,1,1,4,false,"LP 12 dB Clean"},{5,1,1,5,false,"LP 12 dB Gritty"},
                {6,1,2,1,false,"LP 24 dB Edgy"},{7,1,2,2,false,"LP 24 dB Rich"},
                {8,1,5,0,false,"LP 60 dB Smooth"},{12,3,1,3,false,"BP 6 dB Sharp"},
                {20,2,1,3,true,"HP 6 dB Sharp"},{34,4,1,0,false,"Notch"}
            };
            const Mapping* m=nullptr;for(const auto& candidate:maps)if(type==candidate.id){m=&candidate;break;}
            if(!m)throw std::runtime_error((String(sourceStage?"Unknown source filter model ":"Unknown master filter model ")+prefix+" ID "+String(type)).toStdString());
            auto f=object();put(f,"model",m->model);put(f,"stages",m->stages);put(f,"character",m->character);put(f,"onePole",m->onePole);put(f,"label",m->name);
            put(f,"cutoff",20*std::pow(1000.,num(section,prefix+"Cut",0,1)));
            put(f,"resonance",num(section,prefix+"Res",0,1));
            put(f,"drive",num(section,prefix+(sourceStage?"Drv":"Drive"),0,1));
            put(f,"wet",sourceStage?1.:num(section,prefix+"FxMix",0,1,1));
            return f;
        };
        const var first=masterFilter?stage(filters,"F1"):var();
        const var second=masterSecond?stage(filters,"F2"):var();
        const double routing=masterFilter&&masterSecond?num(filters,"FSerMix",0,1):1.;
        const int voices=jmin(requested,8,16/active);
        Array<var> nodes,inputs;
        report="A5 native analog translation (approximation)\n";
        for(int i=0;i<int(sources.size());++i){
            const auto& s=sources[size_t(i)].values;if(!flag(s,"SOn"))continue;
            const String label="Source "+String::charToString(juce_wchar('A'+i));
            const bool va=flag(s,"SVAOn"),noise=flag(s,"SNsOn");
            if(!va&&!noise)throw std::runtime_error((label+": no supported analog/noise generator").toStdString());
            for(auto k:{"SAdOn","SSpOn","SGrOn","SF3On","SFmtAOn","SFmtSOn"})
                if(flag(s,k))throw std::runtime_error((label+": unsupported active "+k).toStdString());
            if(field(s,"SFile").isNotEmpty())throw std::runtime_error((label+": sample reference").toStdString());
            for(const auto& zone:sources[size_t(i)].zones)if(field(zone,"ZnFile").isNotEmpty())throw std::runtime_error((label+": zone sample reference").toStdString());
            if(!flag(s,"SKeyTrk")||num(s,"SMorph",0,1)!=0)
                throw std::runtime_error((label+": unsupported tracking or morph").toStdString());
            const double tune=masterTune+(num(s,"STunCrs",0,1)-.5)*96+(num(s,"STunFin",0,1)-.5)*2;
            if(std::abs(tune)>98.00001)throw std::runtime_error((label+": tuning exceeds native +/-98 semitones").toStdString());
            const double oscillatorCount=va?num(s,"SVANOsc",0,1):0;
            const bool unison=oscillatorCount>0;
            if(va&&num(s,"SVASync",0,1)!=0)throw std::runtime_error((label+": oscillator sync not supported").toStdString());
            const bool useSourceTune=unison||std::abs(tune)>24;
            const double sourceTune=useSourceTune?jlimit(-98.,98.,tune):0;
            const auto wave=field(s,"SVAShpe");
            const StringArray names{"Sine","Triangle","Saw","Square"};
            int shape=0;if(va){shape=-1;for(int j=0;j<names.size();++j)if(wave=="Alchemy/Libraries/WaveOsc/Basic/"+names[j]+".raw")shape=j;
            if(shape<0)throw std::runtime_error((label+": unsupported oscillator shape").toStdString());}
            if(noise&&field(s,"SNsShpe")!="Alchemy/Libraries/WaveNoise/White.wav")
                throw std::runtime_error((label+": unsupported noise waveform").toStdString());
            const double noiseHP=noise?num(s,"SNsHp",0,1):0;
            const double noiseLP=noise?num(s,"SNsLp",0,1):1;
            const bool sourceF1=flag(s,"SF1On"),sourceF2=flag(s,"SF2On");
            if(sourceF1&&sourceF2)throw std::runtime_error((label+": dual source filter routing not calibrated").toStdString());
            const var sourceStage=sourceF1?stage(s,"SF1",true):sourceF2?stage(s,"SF2",true):var();
            // The mapped stage runs after the native source voices, before the common mixer.
            const double cut=20000,res=0,drive=0;
            const double detune=unison?.03+.47*num(s,"SVAUnis",0,1,.5):0;
            const double vaLevel=va?num(s,"SVAVol",0,1):0;
            const double noiseLevel=noise?num(s,"SNsVol",0,1):0;
            const double maxLevel=jmax(vaLevel,noiseLevel);
            const double level=maxLevel>0?vaLevel/maxLevel:0;
            const bool tuneSecond=!useSourceTune&&std::abs(tune)>.001;
            auto values=object();
            for(auto pair:std::initializer_list<std::pair<int,double>>{{0,double(shape)},{1,double(shape)},{2,unison?level*.5:tuneSecond?0:level},{3,unison?level*.5:tuneSecond?level:0},{4,maxLevel>0?noiseLevel/maxLevel:0},{5,unison?detune:tuneSecond?jlimit(-24.,24.,tune):0},{6,cut},{7,res},{8,0},{13,attack},{14,decay},{15,sustain},{16,release},{18,0},{19,.65+.35*drive},{20,va?jlimit(.05,.95,num(s,"SVASym",0,1)):.5},{22,0},{24,0}})
                put(values,String(pair.first),pair.second);
            const String soundName=(va?names[shape]:String("White noise"))+(va&&noise?" + White noise":"");
            auto analog=object();put(analog,"version",2);put(analog,"values",values);
            if(sourceTune!=0||noiseHP!=0||noiseLP!=1){
                auto config=object();put(config,"tune",sourceTune);put(config,"noiseHP",noiseHP);put(config,"noiseLP",noiseLP);
                put(analog,"sourceConfig",config);
            }
            auto layer=object();put(layer,"id",Uuid().toDashedString());put(layer,"name",label+" "+soundName);put(layer,"engine","analog");put(layer,"enabled",true);put(layer,"voices",voices);put(layer,"gain",1.0);put(layer,"pan",0.0);put(layer,"analogPatch",analog);
            auto patch=object();put(patch,"version",1);put(patch,"layers",var(Array<var>{layer}));
            auto n=node(i+1,"source",num(s,"SAmp",0,1)*maxLevel,2*num(s,"SPan",0,1)-1,{});
            put(n,"name",label+" "+soundName);put(n,"source",patch);nodes.add(n);
            if(sourceStage.isObject()){
                auto f=node(8+i,"filter",1,0,Array<var>{var(i+1)},double(sourceStage["cutoff"]));
                put(f,"name",label+" filter");put(f,"filterStage",sourceStage);nodes.add(f);inputs.add(8+i);
            }else inputs.add(i+1);
            report<<label<<": "<<soundName<<" · "<<String(voices)<<" voices";
            if(tuneSecond||sourceTune!=0)report<<" · estimated tune "<<String(tune,2)<<" st";
            if(unison)report<<" · two-oscillator unison approximation";
            if(noiseHP!=0||noiseLP!=1)report<<" · native noise-only HP/LP (estimated cutoff scaling)";
            if(sourceStage.isObject())report<<" · native post-voice "<<sourceStage["label"].toString()<<" "<<String(double(sourceStage["cutoff"]),0)<<" Hz";
            report<<"\n";
        }
        nodes.add(node(5,"mixer",1.0/active,0,inputs));int previous=5;
        if(masterFilter||masterSecond){
            const var primary=masterFilter?first:second;
            auto f=node(6,"filter",1,0,Array<var>{var(5)},double(primary["cutoff"]));
            put(f,"filterStage",primary);
            if(masterFilter&&masterSecond){put(f,"secondFilter",second);put(f,"serialMix",routing);}
            nodes.add(f);previous=6;
            report<<"Native post-mix "<<primary["label"].toString()<<": "<<String(double(primary["cutoff"]),0)<<" Hz, resonance "<<String(double(primary["resonance"]),2)<<"\n";
            if(masterFilter&&masterSecond)report<<"Second "<<second["label"].toString()<<": "<<String(double(second["cutoff"]),0)<<" Hz; estimated serial/parallel blend "<<String(routing,2)<<"\n";
        }
        nodes.add(node(7,"output",num(master,"Volume",0,1)*num(master,"Amp",0,1),2*num(master,"Pan",0,1)-1,Array<var>{var(previous)}));
        auto graph=object();put(graph,"version",1);put(graph,"nodes",var(nodes));
        auto preset=object();put(preset,"id",Uuid().toDashedString());put(preset,"name",name.substring(0,80));put(preset,"patch",graph);
        auto root=object();put(root,"format","studio.obsidian.preset");put(root,"version",1);put(root,"preset",preset);put(root,"factoryID","");put(root,"dirty",true);put(root,"userPreset",true);
        report<<"ADSR (estimated seconds): "<<String(attack,3)<<" / "<<String(decay,3)<<" / "<<String(sustain,2)<<" / "<<String(release,3)<<"\n";
        report<<"Not transferred: modulation routes, performance pads, effects, arpeggiator, envelope hold/curves, exact phase/unison count, oscillator sync, and source routing. Gain, velocity response, tuning, filter/drive and envelope scaling are approximate. Filter IDs and nominal slopes are verified; character, resonance, drive, cutoff, dry/wet and serial/parallel interpretation are native approximations, not calibrated Alchemy models. The 6 dB high-pass ignores resonance because the native one-pole has no resonance. Source routing remains approximate. No Apple samples are read or copied. This is not an exact sound match.";
        put(root,"alchemyReport",report);
        Plan plan;String warning;if(auto r=parsePatch(graph,plan,warning);r.failed())return r;
        prepared=root;return Result::ok();
    }catch(const std::exception& e){return Result::fail("Alchemy A5: "+String(e.what()));}
}
struct AuditResult { int inspected=0, candidates=0, blocked=0; bool limited=false; String report; };
inline AuditResult auditFolder(const File& folder,int limit=2048){
    AuditResult out;String rows;std::map<String,int> reasons,models,waves,noiseWaves,sourceModels,generators;
    if(!folder.isDirectory()){out.report="Not a directory.";return out;}
    for(const auto& entry:RangedDirectoryIterator(folder,true,"*.acp",File::findFiles,File::FollowSymlinks::no)){
        if(out.inspected>=limit){out.limited=true;break;}
        const auto file=entry.getFile();++out.inspected;
        var prepared;String report;
        const bool small=file.getSize()<=2*1024*1024;
        const auto raw=small?file.loadFileAsString():String();
        Section f,source;bool inFilters=false,inSource=false;
        const auto inventorySource=[&](){
            if(field(source,"SOn")!="1")return;
            for(auto k:{"SVAOn","SNsOn","SAdOn","SSpOn","SGrOn","SF3On","SFmtAOn","SFmtSOn"})
                if(field(source,k)=="1")++generators[k];
            if(field(source,"SVAOn")=="1")++waves[field(source,"SVAShpe").substring(0,256)];
            if(field(source,"SNsOn")=="1")++noiseWaves[field(source,"SNsShpe").substring(0,256)];
            for(const auto& prefix:{String("SF1"),String("SF2")})
                if(field(source,prefix+"On")=="1")++sourceModels[prefix+" ID "+field(source,prefix+"Type").upToFirstOccurrenceOf(" ",false,false)];
        };
        for(const auto& line:StringArray::fromLines(raw)){
            const auto t=line.trim();
            if(t.startsWithChar('<')){
                if(inSource)inventorySource();
                source.clear();inSource=t=="<source>";inFilters=t=="<filters>";continue;
            }
            if(inSource&&line.isNotEmpty()&&line[0]!=' '&&line[0]!='\t'&&t.containsChar('=')){
                const auto k=t.upToFirstOccurrenceOf("=",false,false).trim();
                if(k=="SOn"||k=="SVAOn"||k=="SNsOn"||k=="SAdOn"||k=="SSpOn"||k=="SGrOn"||k=="SF3On"||k=="SFmtAOn"||k=="SFmtSOn"||
                   k=="SVAShpe"||k=="SNsShpe"||k=="SF1On"||k=="SF2On"||k=="SF1Type"||k=="SF2Type")
                    source[k]=t.fromFirstOccurrenceOf("=",false,false).trim();
            }
            if(inFilters&&line.isNotEmpty()&&line[0]!=' '&&line[0]!='\t'&&t.containsChar('=')){
                const auto k=t.upToFirstOccurrenceOf("=",false,false).trim();
                if(k=="F1On"||k=="F2On"||k=="F1Type"||k=="F2Type")f[k]=t.fromFirstOccurrenceOf("=",false,false).trim();
            }
        }
        if(inSource)inventorySource();
        for(const auto& prefix:{String("F1"),String("F2")})
            if(field(f,prefix+"On")=="1")++models[prefix+" ID "+field(f,prefix+"Type").upToFirstOccurrenceOf(" ",false,false)];
        auto r=small?translate(raw,file.getFileNameWithoutExtension(),prepared,report):Result::fail("Preset exceeds size limit");
        rows<<file.getRelativePathFrom(folder).replaceCharacters("\r\n\t","   ")<<"\t";
        if(r.wasOk()){++out.candidates;rows<<"REVIEWABLE (approximate)\n";}
        else{++out.blocked;const auto reason=r.getErrorMessage().replaceCharacters("\r\n\t","   ");++reasons[reason];rows<<"BLOCKED\t"<<reason<<"\n";}
    }
    out.report="Studio Alchemy A5 compatibility audit\nRead-only: no samples, presets or project files modified.\n";
    out.report<<"Inspected: "<<String(out.inspected)<<"\nReviewable native analog: "<<String(out.candidates)<<"\nBlocked: "<<String(out.blocked)<<"\n";
    if(out.limited)out.report<<"Scan stopped at safety limit.\n";
    out.report<<"Reviewable means graph validation only; not sound equivalence. First blocker per preset:\n";
    for(const auto& reason:reasons)out.report<<String(reason.second)<<" — "<<reason.first<<"\n";
    out.report<<"\nActive master filter inventory (including blocked presets):\n";
    for(const auto& model:models)out.report<<String(model.second)<<" — "<<model.first<<"\n";
    const auto inventory=[&](const String& label,const std::map<String,int>& entries){
        out.report<<"\n"<<label<<" (all active sources, including blocked presets):\n";
        for(const auto& item:entries)out.report<<String(item.second)<<" — "<<item.first.replaceCharacters("\r\n\t","   ")<<"\n";
    };
    inventory("Oscillator waveform identifiers",waves);inventory("Noise waveform identifiers",noiseWaves);
    inventory("Source filter IDs",sourceModels);inventory("Generator flags",generators);
    out.report<<"\nPreset\tStatus\tFirst blocker\n"<<rows;
    return out;
}

}
