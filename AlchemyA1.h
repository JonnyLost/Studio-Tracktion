// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "NativePatch.h"
#include "AlchemyLibrary.h"
#include "AlchemyWaves.h"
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
// By default references are inventory only. The interactive importer may
// explicitly select direct or granular playback from the local sample pool.
enum class Playback { inventory, sample, grains, library, directLibrary, grainLibrary };
inline Result translate(const String& text,String name,var& prepared,String& report,Playback playback=Playback::inventory,const File& pool={},Plan* validated=nullptr){
    prepared=var();report.clear();
    if(text.getNumBytesAsUTF8()>2*1024*1024)return Result::fail("Alchemy document exceeds A8 size limit.");
    struct Source{Section values;std::vector<Section> zones;};
    Section header,master,filters;std::vector<Source> sources;std::vector<Section> envelopes;
    std::array<StringArray,4> performance;
    const StringArray performanceKeys{"_EnvAtt","_EnvDec","_EnvSust","_EnvRel"};
    const StringArray envelopeKeys{"AhdAttck","AhdDecay","AhdSustn","AhdRelse"};
    std::array<Section,4> links;
    bool inPerformance=false;int selected=0,link=-1;
    Section* current=nullptr;Source* source=nullptr;
    try{
        for(auto line:StringArray::fromLines(text)){
            if(line.length()>16384)throw std::runtime_error("Alchemy line too long");
            const auto t=line.trim();if(t.isEmpty())continue;
            if(t.startsWithChar('<')){
                inPerformance=t=="<perform>";link=-1;
                current=nullptr;
                if(t=="<alchemypreset>")current=&header;
                else if(t=="<master>")current=&master;
                else if(t=="<filters>")current=&filters;
                else if(t=="<source>"){if(sources.size()>=4)throw std::runtime_error("Too many sources");sources.emplace_back();source=&sources.back();current=&source->values;}
                else if(t=="<zone>"&&source){if(source->zones.size()>=256)throw std::runtime_error("Too many zones");source->zones.emplace_back();current=&source->zones.back();}
                else if(t=="<ahdsr>"){if(envelopes.size()>=32)throw std::runtime_error("Too many envelopes");envelopes.emplace_back();current=&envelopes.back();}
                continue;
            }
            if(inPerformance&&t.containsChar('=')){
                const auto k=t.upToFirstOccurrenceOf("=",false,false).trim();
                const auto v=t.fromFirstOccurrenceOf("=",false,false).trim();
                const int index=performanceKeys.indexOf(k);
                if(index>=0&&performance[index].size()<9)performance[index].add(v);
                if(k=="PerCur")selected=v.getIntValue();
            }
            if(current&&!envelopes.empty()&&current==&envelopes.front()&&t.containsChar('=')){
                const auto k=t.upToFirstOccurrenceOf("=",false,false).trim();
                if(line.startsWith("  ")&&!line.startsWith("   ")&&link>=0)
                    links[link][k]=t.fromFirstOccurrenceOf("=",false,false).trim();
                else if(!line.startsWithChar(' '))link=envelopeKeys.indexOf(k);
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
        if(num(header,"Version",166,166)!=166||sources.size()!=4||envelopes.empty())throw std::runtime_error("A8 requires a version 166 preset with four source records and an amplitude envelope");
        auto env=envelopes.front();
        // Repeated, one-to-one performance ADSR links in version 166. Only
        // resolve a single identity map with a zero base and full depth.
        int resolved=0;
        for(int i=0;i<4;++i){
            const auto& r=links[i];
            const auto& key=envelopeKeys[i];
            if(field(r,"Type")!="6"||field(r,"Id")!=String(12+i)||field(r,"ModMap")!="0"||
               field(r,"Depth")!="1.0000"||field(env,key)!="0.0000 0.0000 1"||
               selected<0||selected>=performance[i].size())continue;
            env[key]=performance[i][selected];++resolved;
        }
        const bool synced=flag(env,"AhdSync");
        auto time=[&](const String& k){return jlimit(.001,10.,.001*std::pow(100000.,jlimit(0.,1.,num(env,k,-.0001,1.0001))));};
        const double attack=time("AhdAttck"),decay=time("AhdDecay"),release=time("AhdRelse"),sustain=num(env,"AhdSustn",0,1);
        const double hold=num(env,"AhdHold",-.0001,1.0001,0)>0?time("AhdHold"):0;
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
                {8,1,5,0,false,"LP 60 dB Smooth"},
                {9,3,1,0,false,"BP 6 dB Smooth"},{10,3,1,1,false,"BP 6 dB Edgy"},
                {11,3,1,2,false,"BP 6 dB Rich"},{12,3,1,3,false,"BP 6 dB Sharp"},
                {13,3,1,4,false,"BP 6 dB Clean"},{14,3,1,5,false,"BP 6 dB Gritty"},
                {15,3,2,1,false,"BP 12 dB Edgy"},{16,3,2,2,false,"BP 12 dB Rich"},
                {17,2,1,0,false,"HP 12 dB Smooth"},{18,2,1,1,false,"HP 12 dB Edgy"},
                {19,2,1,2,false,"HP 12 dB Rich"},{20,2,1,3,true,"HP 6 dB Sharp"},
                {21,2,1,4,false,"HP 12 dB Clean"},{22,2,1,5,false,"HP 12 dB Gritty"},
                {23,2,2,1,false,"HP 24 dB Edgy"},{24,2,2,2,false,"HP 24 dB Rich"},
                {25,2,2,0,false,"HP Smooth (ID 25; slope unverified)"},
                {26,5,1,0,false,"Bitcrusher"},{27,14,1,0,false,"Comb PM"},
                {31,15,1,0,false,"FM"},{33,16,1,0,false,"Mech"},
                {28,6,1,0,false,"Comb Negative"},{29,7,1,0,false,"Comb Positive"},
                {30,8,1,0,false,"Compressor"},{32,9,1,0,false,"Formant"},
                {34,4,1,0,false,"Notch"},{35,10,1,0,false,"Peaking"},
                {36,11,1,0,false,"Ring Mod"},{37,12,1,0,false,"Tube"},
                {38,13,1,0,false,"Downsample"}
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
        report="A8 native synthesis (approximation)\n";
        for(int i=0;i<int(sources.size());++i){
            const auto& s=sources[size_t(i)].values;if(!flag(s,"SOn"))continue;
            const String label="Source "+String::charToString(juce_wchar('A'+i));
            const bool va=flag(s,"SVAOn"),noise=flag(s,"SNsOn");
            const bool additive=flag(s,"SAdOn");
            auto reject=[&](String message){throw std::runtime_error((label+": "+message).toStdString());};
            if(flag(s,"SSpOn"))reject("spectral analysis required");
            String reference=field(s,"SFile");
            for(const auto& zone:sources[size_t(i)].zones){
                const auto path=field(zone,"ZnFile");
                if(path.endsWithIgnoreCase(".aaz"))reject("external AAZ analysis required");
                if(path.isNotEmpty())reference=path;
            }
            if(reference.endsWithIgnoreCase(".aaz"))reject("external AAZ analysis required");
            const bool recording=reference.isNotEmpty();
            if(recording&&playback==Playback::inventory)reject("external recording required");
            const bool registered=playback==Playback::library||playback==Playback::directLibrary||playback==Playback::grainLibrary;
            bool grains=playback==Playback::grains||playback==Playback::grainLibrary;
            Array<var> zones;
            if(recording){
                if(!flag(s,"SGrOn"))reject("recording present but sample playback disabled");
                if(flag(s,"SGrSRev"))reject("reverse sample playback unsupported");
                if(registered){
                    const double mode=num(s,"SGrMode",0,1,0);
                    if(mode!=0&&mode!=1)reject("unsupported sample mode");
                    if(playback==Playback::library)grains=mode==1;
                }
                for(const auto& z:sources[size_t(i)].zones){
                    const auto file=field(z,"ZnFile");
                    if(file.isEmpty())reject("missing zone recording");
                    if(zones.size()>=32)reject("more than 32 zones");
                    auto zone=object();
                    if(registered){
                        const auto relative=alchemy::relativeRecording(file);
                        if(relative.isEmpty())reject("unsupported recording reference");
                        put(zone,"library","alchemy");
                        put(zone,"file",relative);
                    }else put(zone,"file",file.fromLastOccurrenceOf("/",false,false));
                    for(auto [key,dest]:{std::pair{"ZnKey","root"},{"ZnLoKey","loKey"},{"ZnHiKey","hiKey"},
                                         {"ZnLoVel","loVel"},{"ZnHiVel","hiVel"}})
                        put(zone,dest,num(z,key,0,127));
                    put(zone,"gain",num(z,"ZnVolume",0,1));
                    put(zone,"tune",(num(z,"ZnTunCrs",0,1)-.5)*96+(num(z,"ZnTunFin",0,1)-.5)*2);
                    put(zone,"grain",grains?.01*std::pow(40.,num(s,"SGrSize",0,1)):0.);
                    zones.add(zone);
                }
                if(zones.isEmpty())reject("missing sample zone map");
            }
            if(!recording&&flag(s,"SGrOn"))reject("granular audio required");
            if((!recording&&flag(s,"SFmtAOn"))||flag(s,"SFmtSOn"))reject("source formant processing");
            if(!recording&&!va&&!noise&&!additive)reject("no supported generator");
            if(additive&&num(s,"SAdMode",0,1)!=0)reject("additive analysis required");
            const double tracking=num(s,"SKeyTrk",0,2);
            if((tracking!=0&&tracking!=1)||num(s,"SMorph",0,1)!=0)reject("unsupported tracking or morph");
            const double tune=masterTune+(num(s,"STunCrs",0,1)-.5)*96+(num(s,"STunFin",0,1)-.5)*2;
            if(std::abs(tune)>98.00001)throw std::runtime_error((label+": tuning exceeds native +/-98 semitones").toStdString());
            const double oscillatorCount=va?num(s,"SVANOsc",0,1):0;
            const bool unison=oscillatorCount>0;
            const double sync=va?num(s,"SVASync",0,1):0;
            const double phase=va?num(s,"SVAPhas",0,1,0):0;
            const bool useSourceTune=recording||additive||unison||std::abs(tune)>24;
            const double sourceTune=useSourceTune?jlimit(-98.,98.,tune):0;
            const auto wave=field(s,"SVAShpe");
            const StringArray names{"Sine","Triangle","Saw","Square"};
            auto basicShape=[&](const String& wave){
                int shape=-1;for(int j=0;j<names.size();++j)if(wave=="Alchemy/Libraries/WaveOsc/Basic/"+names[j]+".raw")shape=j;
            if(shape<0) {
                // Named analog families are approximated by native mathematical waveforms;
                // no proprietary waveform data is read.
                for(const auto* suffix:{"Bl","DC","Arp","Basic Mg","Cs5","Eml","Mg","Vintage 1","Vintage 2"})
                    if(wave==String("Alchemy/Libraries/WaveOsc/Saw/Saw - ")+suffix+".raw")shape=2;
                for(const auto* suffix:{"Bl","DC","Arp","Cs5","Eml","Jp4","Mg","Smooth","Vintage"})
                    if(wave==String("Alchemy/Libraries/WaveOsc/Square/Square - ")+suffix+".raw")shape=3;
                for(const auto* suffix:{"Arp","Eml"})
                    if(wave==String("Alchemy/Libraries/WaveOsc/Sine/Triangle - ")+suffix+".raw")shape=1;
                for(const auto* suffix:{"Arp","DC","Mg"})
                    if(wave==String("Alchemy/Libraries/WaveOsc/Sine/Sine - ")+suffix+".raw")shape=0;
                if(wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - DC.raw")shape=3;
                if(wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 25 Arp.raw"||wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 50 Arp.raw"||wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 50 Cs5.raw")shape=3;
            }
                return shape;
            };
            const auto spectrum=va?originalSpectrum(wave):Spectrum{};
            const bool table=spectrum!=Spectrum{};
            const int shape=va&&!table?basicShape(wave):0;
            if(shape<0)reject("unsupported oscillator shape");
            const StringArray colors{"White","Pink","Brown","Carpet","Crinkle","Fan","Fire","Hair","Liquid","Ocean","Radio","Straw","Vinyl"};
            int noiseColor=0;
            if(noise) {
                noiseColor=-1;
                for(int j=0;j<colors.size();++j)if(field(s,"SNsShpe")=="Alchemy/Libraries/WaveNoise/"+colors[j]+".wav")noiseColor=j;
                if(noiseColor<0)throw std::runtime_error((label+": unsupported noise waveform").toStdString());
            }
            const double noiseHP=noise?num(s,"SNsHp",0,1):0;
            const double noiseLP=noise?num(s,"SNsLp",0,1):1;
            Array<var> stages;
            for(const auto* id:{"SF1","SF2","SF3"})
                if(flag(s,String(id)+"On"))stages.add(stage(s,id,true));
            const bool parallel=stages.size()>1&&flag(s,"SFiPar");
            // The mapped stage runs after the native source voices, before the common mixer.
            const double cut=20000,res=0,drive=0;
            const double pulseWidth=wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 25 Arp.raw"?.25:
                (wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 50 Arp.raw"||wave=="Alchemy/Libraries/WaveOsc/Pulse/Pulse - 50 Cs5.raw")?.5:
                va?jlimit(.05,.95,num(s,"SVASym",0,1)):.5;
            const double detune=unison?.03+.47*num(s,"SVAUnis",0,1,.5):0;
            const double vaLevel=va?num(s,"SVAVol",0,1):0;
            const double noiseLevel=noise?num(s,"SNsVol",0,1):0;
            const double adLevel=additive?num(s,"SAdVol",0,1):0;
            const double sampleLevel=recording?num(s,grains?"SGrVol":"SSampVl",0,1):0;
            const double maxLevel=jmax(vaLevel,noiseLevel,adLevel,sampleLevel);
            for(auto& z:zones)put(z,"gain",maxLevel>0?double(z["gain"])*sampleLevel/maxLevel:0.);
            const double level=maxLevel>0?vaLevel/maxLevel:0;
            const bool tuneSecond=!useSourceTune&&std::abs(tune)>.001;
            auto values=object();
            for(auto pair:std::initializer_list<std::pair<int,double>>{{0,double(shape)},{1,double(shape)},{2,unison?level*.5:tuneSecond?0:level},{3,unison?level*.5:tuneSecond?level:0},{4,maxLevel>0?noiseLevel/maxLevel:0},{5,unison?detune:tuneSecond?jlimit(-24.,24.,tune):0},{6,cut},{7,res},{8,0},{13,attack},{14,decay},{15,sustain},{16,release},{18,0},{19,.65+.35*drive},{20,pulseWidth},{22,0},{24,0}})
                put(values,String(pair.first),pair.second);
            const String noiseName=colors[noiseColor]+" noise";
            StringArray components;
            if(va)components.add(table?String("Table ")+wave.fromLastOccurrenceOf("/",false,false).dropLastCharacters(4):names[shape]);
            if(additive)components.add("Additive");
            if(recording)components.add(grains?"Local grains":"Local sample");
            if(noise)components.add(noiseName);
            const auto soundName=components.joinIntoString(" + ");
            auto analog=object();put(analog,"version",2);put(analog,"values",values);
            {
                auto config=object();put(config,"tune",sourceTune);put(config,"noiseHP",noiseHP);put(config,"noiseLP",noiseLP);put(config,"noiseColor",noiseColor);
                put(config,"sync",sync);put(config,"phase",phase);put(config,"fixedKey",tracking==0);
                put(config,"hold",hold);put(config,"tempoSync",synced);
                if(table)put(config,"wave",spectrumValues(spectrum));
                if(additive){
                    // Only self-generated banks. No analyzed partial or sample data.
                    const auto shapeName=field(s,"SAdShpe");
                    const int basis=basicShape(shapeName);
                    Spectrum partials=originalSpectrum(shapeName);
                    if(basis<0&&partials==Spectrum{})reject("unknown additive oscillator");
                    const auto pitch=field(s,"SAdPitS"),amp=field(s,"SAdAmpS");
                    const bool stack=pitch=="Alchemy/Libraries/OscillatorPitch/Unison.csv";
                    if(!stack&&pitch.isNotEmpty()&&pitch!="Alchemy/Libraries/OscillatorPitch/Harmonic.csv")reject("unknown partial tuning");
                    if(amp.isNotEmpty()&&amp!="Alchemy/Libraries/OscillatorAmp/Fundamental.csv"&&
                        amp!="Alchemy/Libraries/OscillatorAmp/OddEven.csv"&&amp!="Alchemy/Libraries/OscillatorAmp/Fifths.csv")reject("unknown partial amplitudes");
                    const int count=stack?1:1+int(std::round(15*num(s,"SAdNOsc",0,1)));
                    const double slope=1.8-1.3*num(s,"SAdAmp",0,1);
                    // Sum the harmonics of each bank member into one 16-bin table.
                    if(basis>=0){
                        partials[0]=1;
                        for(int h=2;h<=16;++h){
                            if(basis==1&&h%2)partials[h-1]=(h%4==1?1.:-1.)/(h*h);
                            if(basis==2||(basis==3&&h%2))partials[h-1]=1./h;
                        }
                    }
                    Spectrum bank{};
                    for(int k=1;k<=count;++k){
                        double gain=std::pow(k,-slope);
                        if(amp.endsWith("OddEven.csv")&&k%2==0)gain*=.25;
                        if(amp.endsWith("Fifths.csv")&&k%3!=0&&k>1)gain*=.15;
                        for(int h=1;h*k<=16;++h)bank[h*k-1]+=gain*partials[h-1];
                    }
                    double peak=1;for(auto v:bank)peak=jmax(peak,std::abs(v));
                    for(auto& v:bank)v/=peak;
                    put(config,"additive",spectrumValues(bank));
                    put(config,"additiveGain",maxLevel>0?adLevel/maxLevel:0.);
                    put(config,"spread",stack?num(s,"SAdDet",0,1):0.);
                }
                put(analog,"sourceConfig",config);
            }
            auto layer=object();put(layer,"id",Uuid().toDashedString());put(layer,"name",label+" "+soundName);put(layer,"engine","analog");put(layer,"enabled",true);put(layer,"voices",voices);put(layer,"gain",1.0);put(layer,"pan",0.0);put(layer,"analogPatch",analog);
            auto patch=object();put(patch,"version",1);put(patch,"layers",var(Array<var>{layer}));
            // User-editable native routes start neutral. ACP modulator identity
            // and depth conventions have not been calibrated.
            auto modulation=object();put(modulation,"version",1);
            put(modulation,"lfo1Rate",.45);put(modulation,"lfo2Rate",.18);
            Array<var> routes;
            for(auto [sourceName,id]:{std::pair{"lfo1",20},{"lfo2",6},{"modWheel",20},{"envelope",6}}){
                auto route=object(),destination=object(),index=object();
                put(index,"_0",id);put(destination,"analog",index);
                put(route,"layerID",layer["id"]);put(route,"source",sourceName);put(route,"enabled",true);
                put(route,"depth",0.);put(route,"destination",destination);routes.add(route);
            }
            put(modulation,"routes",var(routes));put(patch,"modulation",modulation);
            put(patch,"editableRoutes",true);
            auto n=node(i+1,"source",num(s,"SAmp",0,1)*maxLevel,2*num(s,"SPan",0,1)-1,{});
            if(recording){
                put(n,"localZones",var(zones));
                report<<String(zones.size())<<(registered?" registered":" local")<<" zones, mono, first matching zone. WAV/AIFF first forward sustain loop only. ACP markers, offsets, fades, zone pan, formants, warp and grain motion omitted. "
                      <<(playback==Playback::library?"Mode inferred (0 sample, 1 grains). ":"")<<"Recordings stay external.\n";
            }
            put(n,"name",label+" "+soundName);put(n,"source",patch);nodes.add(n);
            if(!stages.isEmpty()){
                const auto sourceStage=stages[0];
                auto f=node(8+i,"filter",1,0,Array<var>{var(i+1)},double(sourceStage["cutoff"]));
                put(f,"name",label+" filter");put(f,"filterStage",sourceStage);put(f,"motionOctaves",2.);
                if(stages.size()>1){put(f,"secondFilter",stages[1]);put(f,"serialMix",parallel?0.:1.);}
                if(stages.size()==3)put(f,"thirdFilter",stages[2]);
                nodes.add(f);inputs.add(8+i);
            }else inputs.add(i+1);
            report<<label<<": "<<soundName<<" · "<<String(voices)<<" voices";
            if(tuneSecond||sourceTune!=0)report<<" · estimated tune "<<String(tune,2)<<" st";
            if(va&&!wave.startsWith("Alchemy/Libraries/WaveOsc/Basic/"))report<<" · original waveform-family approximation";
            if(additive)report<<" · original partial bank";
            if(sync>0)report<<" · hard sync";
            if(tracking==0)report<<" · fixed C4";
            if(unison)report<<" · two-oscillator unison approximation";
            if(noiseHP!=0||noiseLP!=1)report<<" · native noise-only HP/LP (estimated cutoff scaling)";
            if(stages.size()>1)report<<(parallel?" · parallel":" · serial");
            for(const auto& fx:stages)report<<" · "<<fx["label"].toString()<<" "<<String(double(fx["cutoff"]),0)<<" Hz";
            report<<"\n";
        }
        nodes.add(node(5,"mixer",1.0/active,0,inputs));int previous=5;
        if(masterFilter||masterSecond){
            const var primary=masterFilter?first:second;
            auto f=node(6,"filter",1,0,Array<var>{var(5)},double(primary["cutoff"]));
            put(f,"filterStage",primary);put(f,"motionOctaves",2.);
            if(masterFilter&&masterSecond){put(f,"secondFilter",second);put(f,"serialMix",routing);}
            nodes.add(f);previous=6;
            report<<"Native post-mix "<<primary["label"].toString()<<": "<<String(double(primary["cutoff"]),0)<<" Hz, resonance "<<String(double(primary["resonance"]),2)<<"\n";
            if(masterFilter&&masterSecond)report<<"Second "<<second["label"].toString()<<": "<<String(double(second["cutoff"]),0)<<" Hz; estimated serial/parallel blend "<<String(routing,2)<<"\n";
        }
        nodes.add(node(7,"output",num(master,"Volume",0,1)*num(master,"Amp",0,1),2*num(master,"Pan",0,1)-1,Array<var>{var(previous)}));
        auto graph=object();put(graph,"version",2);put(graph,"protectOutput",true);put(graph,"nodes",var(nodes));
        auto evo=object();put(evo,"enabled",false);put(evo,"sync",false);put(evo,"seconds",60.);
        put(evo,"beats",64.);put(evo,"depth",.75);put(evo,"phase",0.);put(graph,"evolution",evo);
        auto preset=object();put(preset,"id",Uuid().toDashedString());put(preset,"name",name.substring(0,80));put(preset,"patch",graph);
        auto root=object();put(root,"format","studio.obsidian.preset");put(root,"version",1);put(root,"preset",preset);put(root,"factoryID","");put(root,"dirty",true);put(root,"userPreset",true);
        if(resolved)report<<"Estimated "<<String(resolved)<<" direct envelope assignments from performance slot "<<String(selected+1)<<".\n";
        report<<(synced?"AHDSR (tempo-relative, estimated seconds at 120 BPM): ":"AHDSR (estimated seconds): ")<<String(attack,3)<<" / "<<String(hold,3)<<" / "<<String(decay,3)<<" / "<<String(sustain,2)<<" / "<<String(release,3)<<"\n";
        report<<"Omitted: original modulation matrix, performance pads, effects, arp, partial effects, envelope curves and source-to-master bus sends. Timing, tuning, phase, unison, sync ratio and levels are estimated. Filter IDs follow controlled exports. ID 25 slope is unverified. Routing, filter responses, wave spectra and procedural noise are original approximations. Native Motion opens filters. Stereo soft limiting above 0.9. No library audio is copied. Audition before saving.";
        put(root,"alchemyReport",report);
        Plan plan;String warning;if(auto r=parsePatchWithSamples(graph,plan,warning,pool);r.failed())return r;
        if(validated)*validated=std::move(plan);
        prepared=root;return Result::ok();
    }catch(const std::exception& e){return Result::fail("Alchemy A8: "+String(e.what()));}
}
struct AuditResult { int inspected=0, candidates=0, blocked=0, failures=0; bool limited=false; String report; };
inline Result checkRender(const var& root,float& peak){
    Plan p;String warning;
    const auto reopened=JSON::parse(JSON::toString(root));
    if(auto r=parsePatchWithSamples(reopened["preset"]["patch"],p,warning,{});r.failed())return r;
    Runtime engine(p,48000);
    if(!engine.valid())return Result::fail("Cannot prepare runtime");
    for(int note:{48,55,60})engine.midi(0x90,note,100);
    peak=0;
    for(int block=0;block<250;++block){
        float l[256]{},r[256]{};
        if(block==188)for(int note:{48,55,60})engine.midi(0x80,note,0);
        engine.render(l,r,256);
        for(int i=0;i<256;++i)for(float v:{l[i],r[i]}){
            if(!std::isfinite(v))return Result::fail("Nonfinite audio");
            peak=jmax(peak,std::abs(v));
        }
    }
    return Result::ok();
}
inline AuditResult auditFolder(const File& folder,int limit=2048,bool render=false,Playback playback=Playback::inventory){
    String checks;int quiet=0,over=0;float highest=0;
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
            for(const auto& prefix:{String("SF1"),String("SF2"),String("SF3")})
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
                   k=="SVAShpe"||k=="SNsShpe"||k=="SF1On"||k=="SF2On"||k=="SF1Type"||k=="SF2Type"||k=="SF3On"||k=="SF3Type")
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
        auto r=small?translate(raw,file.getFileNameWithoutExtension(),prepared,report,playback):Result::fail("Preset exceeds size limit");
        rows<<file.getRelativePathFrom(folder).replaceCharacters("\r\n\t","   ")<<"\t";
        if(r.wasOk()){
            ++out.candidates;rows<<"REVIEWABLE (approximate)\n";
            if(render){
                float peak=0;
                auto result=checkRender(prepared,peak);
                highest=jmax(highest,peak);
                if(result.failed()||peak<1.e-6f||peak>=1){
                    if(result.failed())++out.failures;
                    else if(peak<1.e-6f)++quiet;
                    else ++over;
                    checks<<file.getRelativePathFrom(folder).replaceCharacters("\r\n\t","   ")<<" — "
                          <<(result.failed()?result.getErrorMessage():"peak "+String(peak,9))<<"\n";
                }
            }
        }
        else{++out.blocked;const auto reason=r.getErrorMessage().replaceCharacters("\r\n\t","   ");++reasons[reason];rows<<"BLOCKED\t"<<reason<<"\n";}
    }
    out.report="Studio Alchemy A8 compatibility audit\nRead-only: no samples, presets or project files modified.\n";
    out.report<<(playback==Playback::inventory?"Recording lookup disabled.\n":"Registered WAV/AIFF only. Estimated modes, envelopes and tuning. No ACP warp, analysis data or effects.\n");
    out.report<<"Inspected: "<<String(out.inspected)<<"\nReviewable native graphs: "<<String(out.candidates)<<"\nBlocked: "<<String(out.blocked)<<"\n";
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
    if(render)out.report<<"\nJSON reopen and render probe (48 kHz, notes 48/55/60, velocity 100, 64000 frames):\n"
        <<"Runtime or finite-output failures: "<<String(out.failures)<<"\nBelow 0.000001 peak: "<<String(quiet)
        <<"\nAt or above full scale: "<<String(over)<<"\nMaximum peak: "<<String(highest,7)<<"\n"<<checks;
    out.report<<"\nPreset\tStatus\tFirst blocker\n"<<rows;
    return out;
}

}
