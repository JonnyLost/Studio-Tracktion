// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioObsidian.h"
#include "../StudioSampler.h"
#include <cstdlib>
#include "../AlchemyA1.h"
#include "../AlchemyBatch.h"
#include <filesystem>
#include "../InstrumentWorkspace.h"
#include <cstdio>
#include <thread>
namespace studio::obsidian {
using namespace juce;
namespace te=tracktion;
using namespace tracktion::literals;
struct ObsidianProps final:te::PropertyStorage {
    explicit ObsidianProps(File f):PropertyStorage("Obsidian validation"),folder(f){}
    File folder;File getAppPrefsFolder() override{return folder;}
};
struct ObsidianBehaviour final:te::EngineBehaviour {bool autoInitialiseDeviceManager()override{return false;}};
int runObsidianIntegrationTest(){
    const auto fail=[](String s){std::fprintf(stderr,"%s\n",s.toRawUTF8());return 1;};
    // Independently authored text fixture; no external factory content is required.
    auto acp=[](String wave,double cut,double attack,bool second,bool unsupported){
        String text="<alchemypreset>\nVersion = 166\n<master>\nNmVoices = 8\nAmp = 1\nVolume = .7\nPan = .5\nTuneCrs = .5\nTuneFine = .5\n<filters>\nF1On = 1\nF1Type = 0\nF1Res = 0\nF1Drive = 0\nF2On = 0\nF1Cut = "+String(cut,4)+" 0 1\n  Type = 9\n";
        for(int i=0;i<4;++i){
            text<<"<source>\nSOn = "<<String(i==0||(second&&i==1)?1:0)<<"\nSVAOn = 1\nSVAShpe = Alchemy/Libraries/WaveOsc/Basic/"<<(i==1?String("Square"):wave)<<".raw\n";
            text<<"SKeyTrk = 1\nSMorph = 0\nSAdOn = 0\nSNsOn = 0\nSSpOn = 0\nSGrOn = "<<String(unsupported&&i==0?1:0)<<"\nSF1On = 0\nSF2On = 0\nSF3On = 0\nSFmtAOn = 0\nSFmtSOn = 0\nSVASync = 0\nSVANOsc = 0\nSTunCrs = .5\nSTunFin = .5\nSAmp = .8\nSVAVol = .8\nSPan = .5\nSVASym = .5\n<zone>\nZnFile = \n";
        }
        text<<"<ahdsr>\nAhdSync = 0\nAhdAttck = "<<String(attack,4)<<"\nAhdDecay = .5\nAhdRelse = .5\nAhdSustn = 1\n";return text;
    };
    for(int i=0;i<5;++i){
        var root;String report;const auto raw=acp(i==1?"Square":"Saw",i==2?.5171:1.,i==3?.6001:.008,i==4,false);
        auto r=alchemyA1::translate(raw,"A1 test",root,report);if(r.failed())return fail(r.getErrorMessage());
        Plan p;String warning;if(parsePatch(root["preset"]["patch"],p,warning).failed()||report.isEmpty())return fail("Alchemy graph");
        if(p.definition.nodes[0].source.layers[0].values[0]!=(i==1?3:2))return fail("Alchemy oscillator");
        if(i==2&&p.definition.nodes[2].cutoff>=1000)return fail("Alchemy cutoff");
        if(i==3&&p.definition.nodes[0].source.layers[0].values[13]<.9f)return fail("Alchemy attack");
        if(i==4&&(p.definition.nodes[1].kind!=Kind::source||p.definition.nodes[1].source.layers[0].values[0]!=3))return fail("Alchemy second oscillator");
        Runtime runtime(p,48000);if(!runtime.valid())return fail("Alchemy native engine");
        runtime.midi(0x90,60,100);float peak=0;
        for(int b=0;b<300;++b){float l[256]{},rr[256]{};runtime.render(l,rr,256);for(auto x:l){if(!std::isfinite(x))return fail("Alchemy nonfinite");peak=jmax(peak,std::abs(x));}}
        if(peak<1e-5f)return fail("Alchemy silent");
    }
    {var root;String report;if(alchemyA1::translate(acp("Saw",1,.008,false,true),"Blocked",root,report).wasOk()||!root.isVoid())return fail("Alchemy accepted unsupported source");
      if(alchemyA1::translate(acp("Unknown",1,.008,false,false),"Blocked",root,report).wasOk())return fail("Alchemy accepted unknown oscillator");}
    // A2: native tuned oscillator, two-oscillator unison, white noise and resonant low-pass.
    {
        const auto base=acp("Saw",1,.008,false,false);
        const auto tuned=base.replace("STunCrs = .5","STunCrs = .6250");
        const auto unison=base.replace("SVANOsc = 0","SVANOsc = .2");
        const auto noise=base.replace("SNsOn = 0","SNsOn = 1\nSNsShpe = Alchemy/Libraries/WaveNoise/White.wav\nSNsVol = .4\nSNsHp = 0\nSNsLp = 1");
        const auto resonant=base.replace("F1Res = 0","F1Res = .4").replace("F1Drive = 0","F1Drive = .2");
        const StringArray cases{tuned,unison,noise,resonant};
        for(int i=0;i<cases.size();++i){
            var root;String report;auto r=alchemyA1::translate(cases[i],"A2 test",root,report);if(r.failed())return fail(r.getErrorMessage());
            Plan p;String warning;if(parsePatch(root["preset"]["patch"],p,warning).failed())return fail("A2 graph");
            const auto& v=p.definition.nodes[0].source.layers[0].values;
            if(i==0&&(std::abs(v[5]-12)>1e-4||v[2]!=0||v[3]<=0))return fail("A2 tuning");
            if(i==1&&(v[2]<=0||v[3]<=0||v[5]<=0))return fail("A2 unison");
            if(i==2&&v[4]<=0)return fail("A2 noise");
            if(i==3&&(p.definition.nodes[2].filter.resonance<.39f||p.definition.nodes[2].filter.drive<.19f))return fail("A3 post-mix resonance/drive");
            Runtime rt(p,48000);if(!rt.valid())return fail("A2 native runtime");rt.midi(0x90,60,100);
            float peak=0;for(int b=0;b<100;++b){float l[256]{},rr[256]{};rt.render(l,rr,256);for(float x:l){if(!std::isfinite(x))return fail("A2 nonfinite");peak=jmax(peak,std::abs(x));}}
            if(peak<1e-5f)return fail("A2 silent");
        }
    }
    // A3: dual master stages, serial/parallel routing, strict unknown-model rejection.
    {
        const auto base=acp("Saw",.65,.008,false,false);
        const auto dual=base.replace("\nF2On = 0\n","\nF2On = 1\nF2Type = 0\nF2Cut = .58\nF2Res = .5\nF2Drive = .2\nF2FxMix = .8\nFSerMix = .25\n");
        var root;String report;
        if(auto r=alchemyA1::translate(dual,"A3 dual",root,report);r.failed())return fail(r.getErrorMessage());
        Plan p;String warning;
        if(parsePatch(root["preset"]["patch"],p,warning).failed())return fail("A3 graph");
        const auto& f=p.definition.nodes[2];
        if(!f.dualFilter||f.filter.model!=FilterModel::lowpass||f.secondFilter.model!=FilterModel::lowpass
            ||std::abs(f.serialMix-.25f)>1e-5f||f.secondFilter.resonance<.49f)return fail("A3 filter metadata");
        auto render=[&](Plan plan){Runtime rt(plan,48000);rt.midi(0x90,60,100);double energy=0;
            for(int b=0;b<80;++b){float l[256]{},r[256]{};rt.render(l,r,256);for(float x:l){if(!std::isfinite(x))return -1.;energy+=x*x;}}return energy;};
        auto serial=p;serial.definition.nodes[2].serialMix=1;
        auto parallel=p;parallel.definition.nodes[2].serialMix=0;
        const auto a=render(serial),b=render(parallel);
        if(a<=0||b<=0||std::abs(a-b)<1e-6)return fail("A3 distinct routing");
        for(auto model:{FilterModel::highpass,FilterModel::bandpass,FilterModel::notch}){
            auto other=p;other.definition.nodes[2].filter.model=model;
            if(render(other)<=0)return fail("A3 native filter model");
        }
        if(alchemyA1::translate(dual.replace("F2Type = 0","F2Type = 99"),"Unknown model",root,report).wasOk()||!root.isVoid())return fail("A3 unknown filter was accepted");
        if(alchemyA1::translate(dual.replace("AhdDecay = .5","AhdDecay = -0.0001"),"Rounding",root,report).failed())return fail("A3 rounded envelope");
    }
    // A4: verified source IDs; bounded filter cascades and native character variants.
    {
        const auto base=acp("Saw",.5,.008,false,false);
        struct Expected {int id,stages,character;FilterModel model;bool onePole;};
        const Expected expected[]{
            {0,1,0,FilterModel::lowpass,false},{1,1,1,FilterModel::lowpass,false},
            {2,1,2,FilterModel::lowpass,false},{3,1,3,FilterModel::lowpass,false},
            {4,1,4,FilterModel::lowpass,false},{5,1,5,FilterModel::lowpass,false},
            {6,2,1,FilterModel::lowpass,false},{7,2,2,FilterModel::lowpass,false},
            {8,5,0,FilterModel::lowpass,false},{12,1,3,FilterModel::bandpass,false},
            {20,1,3,FilterModel::highpass,true},{34,1,0,FilterModel::notch,false},
            {9,1,0,FilterModel::bandpass,false},{10,1,1,FilterModel::bandpass,false},{11,1,2,FilterModel::bandpass,false},
            {13,1,4,FilterModel::bandpass,false},{14,1,5,FilterModel::bandpass,false},{15,2,1,FilterModel::bandpass,false},{16,2,2,FilterModel::bandpass,false},
            {17,1,0,FilterModel::highpass,false},{18,1,1,FilterModel::highpass,false},{19,1,2,FilterModel::highpass,false},
            {21,1,4,FilterModel::highpass,false},{22,1,5,FilterModel::highpass,false},{23,2,1,FilterModel::highpass,false},
            {24,2,2,FilterModel::highpass,false},{25,2,0,FilterModel::highpass,false},
            {27,1,0,FilterModel::combPM,false},{31,1,0,FilterModel::fm,false},{33,1,0,FilterModel::mech,false},
            {26,1,0,FilterModel::bitcrusher,false},{28,1,0,FilterModel::combNegative,false},{29,1,0,FilterModel::combPositive,false},
            {30,1,0,FilterModel::compressor,false},{32,1,0,FilterModel::formant,false},{35,1,0,FilterModel::peaking,false},
            {36,1,0,FilterModel::ringMod,false},{37,1,0,FilterModel::tube,false},{38,1,0,FilterModel::downsample,false}};
        double shallow=0,steep=0;
        for(const auto& e:expected){
            auto raw=base.replace("\nF1Type = 0\n","\nF1Type = "+String(e.id)+"\n");
            if(e.id==26)raw=raw.replace("F1Cut = 0.5000","F1Cut = 0.9000").replace("F1Cut = .5","F1Cut = .9");
            var root;String report,warning;Plan p;
            if(auto r=alchemyA1::translate(raw,"A4 filter",root,report);r.failed())return fail(r.getErrorMessage());
            if(parsePatch(root["preset"]["patch"],p,warning).failed())return fail("A4 filter graph");
            const auto& f=p.definition.nodes[2].filter;
            if(f.model!=e.model||f.stages!=e.stages||f.character!=e.character||f.onePole!=e.onePole)return fail("A4 filter mapping "+String(e.id));
            Runtime rt(p,48000);if(!rt.valid())return fail("A4 filter runtime");
            rt.midi(0x90,84,100);double energy=0;
            for(int block=0;block<120;++block){float l[256]{},r[256]{};rt.render(l,r,256);
                for(float v:l){if(!std::isfinite(v))return fail("A4 nonfinite");energy+=double(v)*v;}}
            if(energy<=0)return fail("A4 silent filter "+String(e.id));
            if(e.id==0)shallow=energy;if(e.id==8)steep=energy;
        }
        if(!(steep<shallow*.8))return fail("A4 slope response");
        // A single active source filter becomes a separate bounded graph stage.
        const auto single=base.replace("\nSF1On = 0\n","\nSF1On = 1\nSF1Type = 7\nSF1Cut = .5\nSF1Res = .1\nSF1Drv = 0\n");
        var root;String report,warning;Plan p;
        if(auto r=alchemyA1::translate(single,"A4 source filter",root,report);r.failed())return fail(r.getErrorMessage());
        if(parsePatch(root["preset"]["patch"],p,warning).failed()||p.definition.nodes[1].filter.stages!=2||p.definition.nodes[1].inputs!=std::vector<int>{1})return fail("A4 source routing");
        if(alchemyA1::translate(single.replace("\nSF2On = 0\n","\nSF2On = 1\n"),"A4 unsupported source routing",root,report).wasOk())return fail("A4 uncalibrated source routing accepted");
    }
    // A5: independent pitch and detune; white-noise-only HP/LP; preserved JSON.
    {
        const auto base=acp("Saw",1,.008,false,false);
        const auto tuned=base.replace("STunCrs = .5","STunCrs = .875").replace("SVANOsc = 0","SVANOsc = .2");
        const auto noisy=base.replace("SNsOn = 0","SNsOn = 1\nSNsShpe = Alchemy/Libraries/WaveNoise/White.wav\nSNsVol = .4\nSNsHp = .3\nSNsLp = .7");
        const StringArray cases{tuned,noisy,base.replace("STunCrs = .5","STunCrs = .875")};
        for(int i=0;i<cases.size();++i){
            var root;String report,warning;Plan p;
            if(auto r=alchemyA1::translate(cases[i],"A5 source",root,report);r.failed())return fail(r.getErrorMessage());
            if(parsePatch(JSON::parse(JSON::toString(root))["preset"]["patch"],p,warning).failed())return fail("A5 source graph");
            const auto& layer=p.definition.nodes[0].source.layers[0];
            if(i!=1&&std::abs(layer.analogTune-36)>1e-4)return fail("A5 source pitch");
            if(i==0&&(layer.values[2]<=0||layer.values[3]<=0||layer.values[5]<=0))return fail("A5 independent unison");
            if(i==1&&(std::abs(layer.analogNoiseHP-.3f)>1e-5||std::abs(layer.analogNoiseLP-.7f)>1e-5))return fail("A5 noise filter");
            Runtime rt(p,48000);if(!rt.valid())return fail("A5 runtime");
            rt.midi(0x90,60,100);double energy=0;
            for(int b=0;b<80;++b){float l[256]{},r[256]{};rt.render(l,r,256);for(float v:l){if(!std::isfinite(v))return fail("A5 nonfinite");energy+=v*v;}}
            if(energy<=0)return fail("A5 silent source");
        }
        var root;String report;
        for(int color=1;color<=2;++color){
            const auto raw=noisy.replace("White.wav",color==1?"Pink.wav":"Brown.wav");
            Plan p;String warning;
            if(alchemyA1::translate(raw,"A6 color",root,report).failed()||parsePatch(JSON::parse(JSON::toString(root))["preset"]["patch"],p,warning).failed()||
                p.definition.nodes[0].source.layers[0].analogNoiseColor!=color)return fail("A6 noise color");
        }
        {
            Plan p;String warning;
            auto raw=base.replace("Basic/Saw.raw","Pulse/Pulse - 25 Arp.raw");
            if(alchemyA1::translate(raw,"A6 pulse",root,report).failed()||parsePatch(root["preset"]["patch"],p,warning).failed()||
                p.definition.nodes[0].source.layers[0].values[0]!=3||p.definition.nodes[0].source.layers[0].values[20]!=.25f)return fail("A6 pulse");
        }
        if(alchemyA1::translate(noisy.replace("White.wav","Unknown.wav"),"Unknown noise",root,report).wasOk())return fail("A5 unknown noise accepted");
        if(alchemyA1::translate(base.replace("SVASync = 0","SVASync = 1.1"),"Invalid sync",root,report).wasOk())return fail("Out-of-range sync accepted");
    }
    const auto hybrid=acp("Saw",.72,.18,false,false)
        .replace("Basic/Saw.raw","Complex/Buzz.raw")
        .replace("SAdOn = 0","SAdOn = 1\nSAdMode = 0\nSAdShpe = Alchemy/Libraries/WaveOsc/Basic/Sine.raw\nSAdVol = .5\nSAdNOsc = .6\nSAdAmp = .4")
        .replace("SVASync = 0","SVASync = .3\nSVAPhas = .25")
        .replace("AhdSync = 0","AhdSync = 1\nAhdHold = .3")
        .replace("SF1On = 0","SFiPar = 1\nSF1On = 1\nSF1Type = 27\nSF1Cut = .52\nSF1Res = .4\nSF1Drv = .1")
        .replace("SF2On = 0","SF2On = 1\nSF2Type = 31\nSF2Cut = .4\nSF2Res = .25\nSF2Drv = .05")
        .replace("SF3On = 0","SF3On = 1\nSF3Type = 33\nSF3Cut = .7\nSF3Res = .5\nSF3Drv = .12");
    var translated;
    {
        String report,warning;Plan p;
        if(auto r=alchemyA1::translate(hybrid,"Synthetic bank",translated,report);r.failed())return fail(r.getErrorMessage());
        const auto graph=JSON::parse(JSON::toString(translated))["preset"]["patch"];
        if(parsePatch(graph,p,warning).failed()||!p.followsTempo||!p.definition.nodes[1].tripleFilter||
           p.definition.nodes[1].serialMix!=0||p.definition.nodes[0].source.routeCount!=4)return fail("A7 routing");
        const auto& c=p.definition.nodes[0].source.layers[0].character;
        if(c.wave[3]==0||c.additive[3]==0||c.sync<.29f||c.phase!=.25f||c.hold<=0)return fail("A7 missing oscillator data");
        auto play=[](const Plan& plan,double tempo,int block){
            Runtime rt(plan,48000);rt.midi(0x90,60,100);EvolutionControls e;e.beatStep=tempo/(60.*48000);
            std::vector<float> a(24000);
            for(int i=0;i<24000;i+=block)rt.render(a.data()+i,nullptr,jmin(block,24000-i),1,0,nullptr,e);
            return a;
        };
        if(!p.definition.protectOutput)return fail("Missing A7 stereo protection");
        const auto a=play(p,120,127);
        if(a!=play(p,120,256)||a==play(p,60,127))return fail("A7 tempo or block partitioning");
        auto serial=p;serial.definition.nodes[1].serialMix=1;
        if(a==play(serial,120,127))return fail("A7 parallel/serial paths identical");
        auto invalid=graph.clone();invalid["nodes"][1].getDynamicObject()->removeProperty("secondFilter");
        if(parsePatch(invalid,p,warning).wasOk())return fail("Orphan third stage accepted");
        var assigned;
        const auto linked=String("<perform>\nPerCur = 0\n_EnvSust = .75\n")+acp("Saw",.5,.08,false,false)
            .replace("AhdSustn = 1","AhdSustn = 0.0000 0.0000 1\n  Type = 6\n  Id = 14\n  ModMap = 0\n  Depth = 1.0000");
        if(alchemyA1::translate(linked,"Linked",assigned,report).failed()||parsePatch(assigned["preset"]["patch"],p,warning).failed()
           ||p.definition.nodes[0].source.layers[0].values[15]!=.75f)return fail("Performance envelope link");
    }
    if(factoryPresetCount()!=22)return fail("Expected two legacy and twenty Z2 factory recipes");
    std::array<int,5> sourceHistogram{};std::array<bool,7> usedShapes{};
    std::vector<std::vector<float>> signatures;
    for(int preset=0;preset<factoryPresetCount();++preset){
        Plan p;String warning;
        auto root=factoryPreset(preset);
        auto r=parsePatch(JSON::parse(JSON::toString(root))["preset"]["patch"],p,warning);
        if(r.failed())return fail(r.getErrorMessage());
        Runtime engine(p,48000);if(!engine.valid())return fail("DSP rejected factory recipe: "+root["preset"]["name"].toString());
        if(preset>=2){
            int sources=0,voices=0;
            for(const auto& node:p.definition.nodes){usedShapes[unsigned(node.field.shape)]=true;if(node.kind==Kind::source){++sources;voices+=node.source.layers[0].voices;}}
            if(sources<1||sources>4||voices>16)return fail("Factory voice budget");
            ++sourceHistogram[sources];
        }
        engine.midi(0x90,48,96);engine.midi(0x90,55,80);float peak=0;
        std::vector<float> signature;signature.reserve(1200*16);
        double energy=0;
        for(int i=0;i<1200;++i){float l[256]{},rr[256]{};engine.render(l,rr,256);
            for(int j=0;j<256;++j){const float x=l[j],y=rr[j];if(!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>1||std::abs(y)>1)return fail("Invalid factory audio: "+root["preset"]["name"].toString());peak=jmax(peak,std::abs(x),std::abs(y));
                if(j%32==0){signature.push_back(x);signature.push_back(y);energy+=double(x)*x+double(y)*y;}}}
        if(peak<1e-5f||energy<=1e-12)return fail("Silent factory sound: "+root["preset"]["name"].toString());
        if(preset>=2){
            const float norm=float(std::sqrt(energy));for(auto& x:signature)x/=norm;
            for(const auto& prior:signatures){double delta=0;for(size_t j=0;j<signature.size();++j){const double v=signature[j]-prior[j];delta+=v*v;}if(delta<.0004)return fail("Near-identical level-normalized factory render: "+root["preset"]["name"].toString());}
            signatures.push_back(std::move(signature));
            auto malformed=root["preset"]["patch"].clone();malformed["nodes"][0]["field"].getDynamicObject()->setProperty("speed",0);
            if(parsePatch(malformed,p,warning).wasOk())return fail("Accepted malformed module field");
        }
        auto invalid=root["preset"]["patch"].clone();invalid.getDynamicObject()->setProperty("version",99);
        if(parsePatch(invalid,p,warning).wasOk())return fail("Accepted future schema");
    }
    if(sourceHistogram!=std::array<int,5>{0,4,6,6,4})return fail("Z2.1 source diversity target");
    for(int i=1;i<7;++i)if(!usedShapes[i])return fail("Missing Evolution behavior");
    auto dir=File::getSpecialLocation(File::tempDirectory).getNonexistentChildFile("obsidian-test",{},false);
    if(dir.createDirectory().failed())return fail("Cannot create temporary directory");
    {auto auditDir=dir.getChildFile("ACP Audit");if(auditDir.createDirectory().failed())return fail("A2 audit directory");
     if(!auditDir.getChildFile("Good.acp").replaceWithText(acp("Saw",1,.008,false,false))||
        !auditDir.getChildFile("Blocked.acp").replaceWithText(acp("Unknown",1,.008,false,false)))return fail("A2 audit fixture");
     auto audit=alchemyA1::auditFolder(auditDir);
     if(audit.inspected!=2||audit.candidates!=1||audit.blocked!=1||!audit.report.contains("Blocked.acp"))return fail("A2 audit report");
     if(!alchemyA1::auditFolder(auditDir,1).limited)return fail("A2 audit limit");}

    {
        // Use a canonical temporary root on macOS (/var is an OS symlink).
        const File base(String::fromUTF8(std::filesystem::canonical(dir.getFullPathName().toStdString()).c_str()));
        const auto src=base.getChildFile("A9 inputs"),dest=base.getChildFile("A9 native");
        const auto pack=src.getChildFile("Pack/Pads");
        if(pack.createDirectory().failed()||!pack.getChildFile("Good.acp").replaceWithText(acp("Saw",1,.008,false,false))
            ||!pack.getChildFile("Blocked.acp").replaceWithText(acp("Unknown",1,.008,false,false)))return fail("A9 fixtures");
        alchemyBatch::Progress first;String report;
        if(alchemyBatch::run(src,dest,first,report).failed()||first.converted!=1||first.blocked!=1)return fail("A9 batch counts: "+report);
        const auto catalog=alchemyBatch::entries(dest);
        if(catalog.size()!=1||catalog[0].pack!="Pack"||catalog[0].category!="Pads"||catalog[0].name!="Good")return fail("A9 catalog");
        auto native=JSON::parse(catalog[0].file.loadFileAsString());
        Plan plan;String warning;
        if(parsePatch(native["preset"]["patch"],plan,warning).failed())return fail("A9 reopen");
        alchemyBatch::Progress again;
        if(alchemyBatch::run(src,dest,again,report).failed()||again.reused!=1||again.converted!=0||again.blocked!=1)return fail("A9 resume: "+report);
        alchemyA1::put(native,"editedForTest",true);
        if(!catalog[0].file.replaceWithText(JSON::toString(native)))return fail("A9 edit fixture");
        alchemyBatch::Progress edited;
        if(alchemyBatch::run(src,dest,edited,report).failed()||edited.conflicts!=1||edited.converted!=0
            ||!bool(JSON::parse(catalog[0].file.loadFileAsString())["editedForTest"]))return fail("A9 preserve existing edit");
        alchemyBatch::Progress stopped;stopped.stop=true;
        if(alchemyBatch::run(src,dest,stopped,report).wasOk()||stopped.completed()!=0)return fail("A9 cancellation");
    }

    te::Engine engine(std::make_unique<ObsidianProps>(dir),{},std::make_unique<ObsidianBehaviour>());
    registerPlugin(engine);synth::registerPlugin(engine);sampler::registerPlugin(engine);
    auto& devices=engine.getDeviceManager();auto& hosted=devices.getHostedAudioDeviceInterface();
    hosted.initialise({.sampleRate=48000,.blockSize=256,.inputChannels=0,.outputChannels=2});hosted.prepareToPlay(48000,256);devices.dispatchPendingUpdates();
    const ScopeGuard cleanup{[&]{devices.deviceManager.closeAudioDevice();devices.removeHostedAudioDeviceInterface();}};
    auto edit=te::createEmptyEdit(engine,dir.getChildFile("Obsidian.tracktionedit"));
    if(!edit)return fail("Create edit");
    edit->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*edit),nullptr);
    auto instance=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});
    auto* plugin=dynamic_cast<Plugin*>(instance.get());if(!plugin)return fail("Obsidian registration failed");
    auto tracks=te::getAudioTracks(*edit);if(tracks.isEmpty())return fail("No track");
    tracks[0]->pluginList.insertPlugin(instance,0,nullptr);
    if(!isNativeInstrument(*plugin)||plugin->warning().isNotEmpty())return fail("Native workspace integration failed");
    if(plugin->selectFactory(1).failed())return fail("Select factory");
    plugin->initialise({0_tp,48000,256});
    AudioBuffer<float> timed(2,256);timed.clear();te::MidiMessageArray midi;
    midi.addMidiMessage(MidiMessage::noteOn(1,48,uint8(100)),32.0/48000,{});
    te::PluginRenderContext context(&timed,0,256,&midi,0,te::TimeRange(0_tp,1_tp),false,false,false,false);
    plugin->applyToBuffer(context);
    for(int i=0;i<32;++i)if(timed.getSample(0,i)!=0||timed.getSample(1,i)!=0)return fail("MIDI sounded before its sample offset");
    // Real audio consumer alongside message-thread graph preparation/publication.
    std::atomic<bool> running{true},finite{true};std::atomic<unsigned> blocks{0};
    std::thread audioThread([&]{
        AudioBuffer<float> audio(2,256);te::PluginRenderContext pc(&audio,0,256,nullptr,0,te::TimeRange(0_tp,1_tp),false,false,false,false);
        while(running.load()){audio.clear();plugin->applyToBuffer(pc);for(int c=0;c<2;++c)for(int i=0;i<256;++i)if(!std::isfinite(audio.getSample(c,i)))finite=false;++blocks;}
    });
    bool validEdits=true;
    for(int i=0;i<40;++i){
        if(i%10==0)validEdits &= plugin->selectFactory((i/10)%2).wasOk();
        auto changed=plugin->getPatch().clone();changed["nodes"][0].getDynamicObject()->setProperty("pan",double(i%10)/10-.5);
        validEdits &= plugin->editPatch(changed,false).wasOk();
        auto invalid=changed.clone();invalid["nodes"][2].getDynamicObject()->setProperty("inputs",Array<var>{99});
        validEdits &= plugin->editPatch(invalid,true).failed();
        plugin->preview(48,i%2?0:80);
    }
    running=false;audioThread.join();
    if(!finite||!validEdits||blocks==0)return fail("Concurrent graph publication failed");
    plugin->selectFactory(1);plugin->reset();
    const auto legacyExpected=JSON::toString(plugin->getPatch(),true);
    const auto preset=dir.getChildFile("Organic.obsidian");
    if(plugin->savePreset(preset).failed()||plugin->selectFactory(0).failed()||plugin->loadPreset(preset).failed()
        ||JSON::toString(plugin->getPatch(),true)!=legacyExpected)return fail("Preset round trip failed");
    {
        const auto file=dir.getChildFile("Synthetic.obsidian"),saved=dir.getChildFile("A7.tracktionedit");
        if(plugin->importAlchemy(translated).failed()||plugin->savePreset(file).failed()||
           plugin->selectFactory(0).failed()||plugin->loadPreset(file).failed())return fail("A7 preset round trip");
        const auto graph=JSON::toString(translated["preset"]["patch"],true);
        if(JSON::toString(plugin->getPatch(),true)!=graph||!te::EditFileOperations(*edit).writeToFile(saved,false))
            return fail("A7 save translated project");
        auto copy=te::loadEditFromFile(engine,saved);bool found=false;
        if(copy)for(auto* inst:te::getAllPlugins(*copy,true))if(auto* o=dynamic_cast<Plugin*>(inst))
            found=JSON::toString(o->getPatch(),true)==graph;
        if(!found)return fail("A7 reopen translated project");
    }
    // A synchronized Z2 sound must persist the six macro base values in a
    // portable preset and the graph/automation in a complete project.
    if(plugin->selectFactory(7).failed()||!bool(plugin->getPatch()["evolution"]["sync"]))return fail("Select synchronized Z2 recipe");
    const auto expected=JSON::toString(plugin->getPatch(),true);
    std::array<float,6> macroValues{.31f,.72f,.19f,.65f,.37f,.54f};
    std::array<const char*,6> macroIDs{"obsidianMacroOffset",evolutionParameterIDs[0],evolutionParameterIDs[1],evolutionParameterIDs[2],evolutionParameterIDs[3],evolutionParameterIDs[4]};
    for(int i=0;i<6;++i){auto p=plugin->getAutomatableParameterByID(macroIDs[i]);if(!p)return fail("Missing Z2 macro parameter");p->setParameter(macroValues[i],sendNotification);}
    const auto z2Preset=dir.getChildFile("Evolution.obsidian");
    if(plugin->savePreset(z2Preset).failed()||plugin->selectFactory(0).failed())return fail("Save Z2 preset");
    for(auto id:macroIDs)plugin->getAutomatableParameterByID(id)->setParameter(0,sendNotification);
    if(plugin->loadPreset(z2Preset).failed()||JSON::toString(plugin->getPatch(),true)!=expected)return fail("Z2 preset graph round trip");
    for(int i=0;i<6;++i)if(std::abs(plugin->getAutomatableParameterByID(macroIDs[i])->getCurrentValue()-macroValues[i])>.011f)return fail("Z2 macro round trip");
    auto clip=tracks[0]->insertMIDIClip("Obsidian notes",{0_tp,5_tp},nullptr);
    if(!clip)return fail("Create MIDI clip");
    clip->getSequence().addNote(48,0_bp,6_bd,96,0,nullptr);
    clip->getSequence().addNote(55,0_bp,6_bd,80,0,nullptr);
    auto trim=plugin->getAutomatableParameterByID("obsidianTrim");
    if(!trim)return fail("Missing automation");trim->getCurve().addPoint(te::EditPosition(0_tp),-3,0,nullptr);
    auto evolution=plugin->getAutomatableParameterByID(evolutionParameterIDs[0]);if(!evolution)return fail("Missing Evolution automation");
    evolution->getCurve().addPoint(te::EditPosition(0_tp),.3f,0,nullptr);
    evolution->getCurve().addPoint(te::EditPosition(4_tp),.9f,0,nullptr);
    auto project=dir.getChildFile("Obsidian.tracktionedit");
    if(!te::EditFileOperations(*edit).writeToFile(project,false))return fail("Write project");
    auto state=edit->state.createCopy();
    auto reopened=te::Edit::createEdit({.engine=engine,.editState=state,.editProjectItemID={},.role=te::Edit::forEditing});
    bool restored=false;
    for(auto* inst:te::getAllPlugins(*reopened,true))if(auto* o=dynamic_cast<Plugin*>(inst))restored=JSON::toString(o->getPatch(),true)==expected;
    if(!restored)return fail("Project state did not restore");
    auto disk=te::loadEditFromFile(engine,project);if(!disk)return fail("Reopen saved project");
    bool diskRestored=false;for(auto* inst:te::getAllPlugins(*disk,true))if(auto* o=dynamic_cast<Plugin*>(inst))diskRestored=JSON::toString(o->getPatch(),true)==expected&&o->getAutomatableParameterByID("obsidianTrim")->hasAutomationPoints()&&o->getAutomatableParameterByID(evolutionParameterIDs[0])->hasAutomationPoints();
    if(!diskRestored)return fail("Disk project/automation restoration");
    const auto bounce=[&](te::Edit& e,const File& f){
        if(!te::Renderer::renderToFile(e,f,false))return std::vector<float>{};
        WavAudioFormat wav;auto stream=f.createInputStream();std::unique_ptr<AudioFormatReader> reader(wav.createReaderFor(stream.release(),true));
        if(!reader||reader->numChannels!=2)return std::vector<float>{};
        AudioBuffer<float> b(2,int(reader->lengthInSamples));if(!reader->read(&b,0,b.getNumSamples(),0,true,true))return std::vector<float>{};
        std::vector<float> samples;float peak=0;
        for(int c=0;c<2;++c)for(int i=0;i<b.getNumSamples();++i){float v=b.getSample(c,i);if(!std::isfinite(v))return std::vector<float>{};peak=jmax(peak,std::abs(v));samples.push_back(v);}
        return peak>1e-5f?samples:std::vector<float>{};
    };
    auto audio=bounce(*disk,dir.getChildFile("first.wav"));disk.reset();disk=te::loadEditFromFile(engine,project);
    if(audio.empty()||audio!=bounce(*disk,dir.getChildFile("second.wav")))return fail("Hosted offline render differs or is silent");
    // Z2.2: prepare an actual generated WAV fixture, not a procedural fallback.
    // The WAV is removed before reopening the portable preset/project.
    const auto input=dir.getChildFile("Recorded source.wav");
    {
        constexpr int n=48000;MemoryOutputStream w;w.write("RIFF",4);w.writeInt(36+n*2);w.write("WAVEfmt ",8);
        w.writeInt(16);w.writeShort(1);w.writeShort(1);w.writeInt(48000);w.writeInt(96000);w.writeShort(2);w.writeShort(16);
        w.write("data",4);w.writeInt(n*2);
        for(int i=0;i<n;++i){const double t=double(i)/48000;w.writeShort(short(14000*std::sin(2*3.141592653589793*110*t)+6000*std::sin(2*3.141592653589793*330*t)));}
        if(!input.replaceWithData(w.getData(),w.getDataSize()))return fail("Write source WAV");
    }
    {
        const auto zones=acp("Saw",.8,.01,false,true).replace("SVAOn = 1","SVAOn = 0")
          .replace("SGrOn = 1","SGrOn = 1\nSGrSize = .4\nSGrSRev = 0\nSGrVol = .8\nSSampVl = .8")
          .replace("ZnFile = ","ZnFile = Recorded source.wav\nZnKey = 60\nZnLoKey = 40\nZnHiKey = 70\nZnLoVel = 50\nZnHiVel = 127\nZnVolume = .8\nZnTunCrs = .5\nZnTunFin = .5");
        var root;String report,warning;Plan p;
        if(alchemyA1::translate(zones,"Inventory",root,report).wasOk())return fail("Audit opened external sample");
        for(auto mode:{alchemyA1::Playback::sample,alchemyA1::Playback::grains}){
            if(auto r=alchemyA1::translate(zones,"Zones",root,report,mode,dir);r.failed())return fail(r.getErrorMessage());
            auto graph=JSON::parse(JSON::toString(root))["preset"]["patch"];
            if(parsePatchWithSamples(graph,p,warning,dir).failed())return fail("Zone JSON");
            auto measure=[&](int note,int velocity){
                Runtime rt(p,48000);rt.midi(0x90,note,velocity);
                float a[4096]{};rt.render(a,nullptr,4096);
                float peak=0;for(auto x:a)peak=jmax(peak,std::abs(x));return peak;
            };
            if(measure(60,100)<.0001f||measure(30,100)!=0||measure(60,20)!=0)return fail("Zone selection");
            graph["nodes"][0]["localZones"][0].getDynamicObject()->setProperty("file","../Recorded source.wav");
            if(parsePatchWithSamples(graph,p,warning,dir).wasOk())return fail("Zone traversal");
        }
        // A8. The registry lives in the test directory and never touches user preferences.
        const auto oldRegistry=SystemStats::getEnvironmentVariable("STUDIO_ALCHEMY_REGISTRY",{});
        const auto registry=dir.getChildFile("test-registration.json");
        if(setenv("STUDIO_ALCHEMY_REGISTRY",registry.getFullPathName().toRawUTF8(),1)!=0)return fail("Temporary registration");
        const ScopeGuard resetRegistry{[&]{
            if(oldRegistry.isEmpty())unsetenv("STUDIO_ALCHEMY_REGISTRY");
            else setenv("STUDIO_ALCHEMY_REGISTRY",oldRegistry.toRawUTF8(),1);
        }};
        const auto src=dir.getChildFile("Originals"),dest=dir.getChildFile("Studio/Alchemy");
        const String ref="Keys/Layer A/Recorded source.wav";
        const auto original=src.getChildFile(ref),target=dest.getChildFile(ref);
        const auto other=src.getChildFile("Bass/Recorded source.wav");
        if(original.getParentDirectory().createDirectory().failed()||other.getParentDirectory().createDirectory().failed()
           ||!input.copyFileTo(original)||!input.copyFileTo(other)||!src.getChildFile("Ignore.raw").replaceWithText("Skip"))
            return fail("Create synthetic recording tree");
        alchemy::Import job;alchemy::Progress progress;
        if(job.scan(src,src.getChildFile("nested"),progress).wasOk()||job.scan(src,dest,progress).failed()
           ||job.required!=2*input.getSize()||job.run(progress).failed()||job.copied!=2||job.skipped!=1
           ||!original.hasIdenticalContentTo(input)||!target.hasIdenticalContentTo(input))
            return fail("Import tree or changed originals");
        if(job.scan(src,dest,progress).failed()||job.required||job.run(progress).failed()||job.reused!=2||job.copied)
            return fail("Identical reimport");
        const auto conflict=dest.getChildFile("Bass/Recorded source.wav");
        MemoryBlock changed;
        if(!input.loadFileAsData(changed))return fail("Read fixture");
        changed[100]^=1;
        if(!conflict.replaceWithData(changed.getData(),changed.getSize())||job.scan(src,dest,progress).failed()
           ||job.run(progress).failed()||job.conflicts!=1||job.reused!=1||conflict.hasIdenticalContentTo(input))
            return fail("Conflict overwritten");
        File resolved;
        auto library=alchemy::Library::read();
        if(library.resolve(ref,resolved).failed()||library.resolve("Bass/Recorded source.wav",resolved).wasOk()
           ||library.resolve("Recorded source.wav",resolved).wasOk()||library.resolve("../Keys/x.wav",resolved).wasOk()
           ||alchemy::relativeRecording("/tmp/test.wav").isNotEmpty())return fail("Unsafe or ambiguous resolution");
        const auto document=dir.getChildFile("Tree.acp");
        const auto text=zones.replace("ZnFile = Recorded source.wav","ZnFile = "+String(alchemy::appleRoot)+"/"+ref)
            .replace("SGrSize = .4","SGrMode = 1\nSGrSize = .4");
        if(!document.replaceWithText(text))return fail("Synthetic ACP");
        if(auto r=plugin->prepareAlchemy(document,root,report);r.failed())return fail(r.getErrorMessage());
        const auto graph=root["preset"]["patch"];
        if(parsePatch(graph,p,warning).failed()||p.definition.nodes.front().source.layers[0].bank->zones.front().grainSeconds<=0
           ||JSON::toString(graph).contains(alchemy::appleRoot))return fail("Registered grain or nonportable reference");
        const auto native=dir.getChildFile("Tree.obsidian"),project8=dir.getChildFile("A8.tracktionedit");
        if(plugin->importAlchemy(root).failed()||plugin->savePreset(native).failed()||plugin->selectFactory(0).failed()
           ||plugin->loadPreset(native).failed()||JSON::toString(plugin->getPatch())!=JSON::toString(graph)
           ||!te::EditFileOperations(*edit).writeToFile(project8,false))return fail("A8 Obsidian preset/project");
        auto loaded=te::loadEditFromFile(engine,project8);
        bool matched=false;
        if(loaded)for(auto* inst:te::getAllPlugins(*loaded,true))if(auto* o=dynamic_cast<Plugin*>(inst))
            matched=o->warning().isEmpty()&&JSON::toString(o->getPatch())==JSON::toString(graph);
        if(!matched||bounce(*loaded,dir.getChildFile("grains.wav")).empty())return fail("A8 project grain playback");
        sampler::Instrument samples;
        if(auto r=sampler::Plugin::prepareAlchemy(document,samples,report);r.failed())return fail(r.getErrorMessage());
        if(samples.zones.size()!=1||!samples.zones[0].mapping.sample||samples.zones[0].mapping.root!=60
           ||samples.zones[0].mapping.soft!=50||samples.zones[0].mapping.low!=40||samples.zones[0].mapping.high!=70)
            return fail("Sampler zone conversion");
        const auto samplerFile=dir.getChildFile("Tree.studiosampler"),samplerProject=dir.getChildFile("Sampler8.tracktionedit");
        auto se=te::createEmptyEdit(engine,samplerProject);
        if(!se)return fail("Sampler edit");
        se->insertNewAudioTrack(te::TrackInsertPoint::getEndOfTracks(*se),nullptr);
        auto si=se->getPluginCache().createNewPlugin(sampler::Plugin::xmlTypeName,{});
        auto* sp=dynamic_cast<sampler::Plugin*>(si.get());
        if(!sp)return fail("Sampler registration");
        auto* t=te::getAudioTracks(*se)[0];
        t->pluginList.insertPlugin(si,0,nullptr);
        sp->commitImport(std::move(samples));
        auto notes=t->insertMIDIClip("Sample notes",{0_tp,2_tp},nullptr);
        if(!notes)return fail("Sampler MIDI clip");
        notes->getSequence().addNote(60,0_bp,1_bd,96,0,nullptr);
        if(sp->savePreset(samplerFile).failed()||sp->loadPreset(samplerFile).failed()
           ||sp->instrument().zones.size()!=1||sp->instrument().zones[0].alchemyPath!=ref
           ||!te::EditFileOperations(*se).writeToFile(samplerProject,false))return fail("Sampler preset/project");
        auto restoredSampler=te::loadEditFromFile(engine,samplerProject);
        if(!restoredSampler||bounce(*restoredSampler,dir.getChildFile("sample.wav")).empty())return fail("Sampler project playback");
        if(!target.deleteFile()||plugin->loadPreset(native).wasOk()||parsePatch(graph,p,warning).wasOk()
           ||sampler::Plugin::prepareAlchemy(document,samples,report).wasOk())return fail("Missing library audio accepted");
        if(sp->loadPreset(samplerFile).wasOk()&&(sp->instrument().zones.empty()||sp->instrument().zones[0].mapping.sample
           ||sp->instrument().zones[0].problem.isEmpty()))return fail("Missing sample reused or undisclosed");
        if(!original.createSymbolicLink(target,false)||library.resolve(ref,resolved).wasOk())return fail("Symlink escape");
        if(!target.deleteFile()||job.scan(src,dir.getChildFile("Moved"),progress).failed()||job.run(progress).failed()
           ||plugin->loadPreset(native).failed()||sp->loadPreset(samplerFile).failed()
           ||!sp->instrument().zones[0].mapping.sample)return fail("Relocation");
        // Bounded PCM. Three separately registered assets exceed the combined
        // budget. Three zones referencing one asset must share its PCM.
        {
            auto large=dir.getChildFile("Synthetic bank");
            if(large.createDirectory().failed())return fail("Large fixture folder");
            const auto writeWave=[&](String path,int frames){
                MemoryOutputStream out;
                out.write("RIFF",4);out.writeInt(36+68+frames*2);out.write("WAVEfmt ",8);
                out.writeInt(16);out.writeShort(1);out.writeShort(1);out.writeInt(48000);
                out.writeInt(96000);out.writeShort(2);out.writeShort(16);
                out.write("smpl",4);out.writeInt(60);
                for(int value:{0,0,20833,60,0,0,0,1,0,0,0,128,1023,0,0})out.writeInt(value);
                out.write("data",4);out.writeInt(frames*2);out.writeRepeatedByte(0,size_t(frames*2));
                return large.getChildFile(path).replaceWithData(out.getData(),out.getDataSize());
            };
            for(auto path:{"one.wav","two.wav","three.wav"})if(!writeWave(path,1400000))return fail("Bank fixture");
            if(!writeWave("oversize.wav",2000001))return fail("Oversize fixture");
            const auto bankDir=dir.getChildFile("Bank copy");
            alchemy::Progress bankProgress;
            if(job.scan(large,bankDir,bankProgress).failed()||job.run(bankProgress).failed())return fail("Bank import");
            auto testGraph=graph.clone();
            auto* list=testGraph["nodes"][0]["localZones"].getArray();
            auto first=(*list)[0].clone();
            first.getDynamicObject()->setProperty("file","one.wav");
            list->clear();
            for(int i=0;i<3;++i)list->add(first.clone());
            if(parsePatch(testGraph,p,warning).failed())return fail("Duplicate recording charged more than once");
            const auto& bank=*p.definition.nodes.front().source.layers[0].bank;
            if(bank.zones[0].loopStart!=128||bank.zones[0].loopEnd!=1024||bank.zones[0].samples!=bank.zones[2].samples)
                return fail("Forward loop or PCM sharing");
            (*list)[1].getDynamicObject()->setProperty("file","two.wav");
            (*list)[2].getDynamicObject()->setProperty("file","three.wav");
            if(parsePatch(testGraph,p,warning).wasOk())return fail("Combined memory bound");
            (*list)[0].getDynamicObject()->setProperty("file","oversize.wav");
            if(parsePatch(testGraph,p,warning).wasOk())return fail("Single recording bound");
        }
        if(plugin->selectFactory(0).failed())return fail("Return from Alchemy");
    }
    AudioInfo info;if(inspectAudio(input,info).failed()||info.rate!=48000||std::abs(info.seconds-1)>.001)return fail("Inspect recording");
    AudioImportOptions importOptions;importOptions.durationSeconds=.8;importOptions.referenceHz=110;importOptions.reverse=true;importOptions.seam=true;importOptions.credit="Synthetic integration fixture";
    for(auto method:{AudioMethod::granular,AudioMethod::wavetable,AudioMethod::additive,AudioMethod::hybrid}){
        importOptions.method=method;var root;Plan p;String warning;
        if(makeAudioPreset(input,importOptions,root).failed()||parsePatch(root["preset"]["patch"],p,warning).failed())return fail("Prepare audio-derived synthesis method");
        const auto* pcm=p.definition.nodes[0].source.layers[0].pcm.get();
        if((method==AudioMethod::granular||method==AudioMethod::hybrid)!=bool(pcm))return fail("Recording was not embedded");
        if(pcm&&sspcm_frames(pcm)!=38160)return fail("Trim/crossfade frame count");
        Runtime runtime(p,48000);if(!runtime.valid())return fail("Audio-derived DSP preparation");runtime.midi(0x90,48,96);
        float peak=0;for(int block=0;block<400;++block){float l[256]{},r[256]{};runtime.render(l,r,256);
            for(int i=0;i<256;++i){if(!std::isfinite(l[i])||!std::isfinite(r[i])||std::abs(l[i])>1||std::abs(r[i])>1)return fail("Invalid audio-derived output");peak=jmax(peak,std::abs(l[i]),std::abs(r[i]));}}
        if(peak<1e-5f)return fail("Silent audio-derived source");
        if(pcm){auto bad=root["preset"]["patch"].clone();bad["nodes"][0]["embeddedAudio"].getDynamicObject()->setProperty("frames",524289);
            if(parsePatch(bad,p,warning).wasOk())return fail("Accepted malformed embedded audio");}
    }
    importOptions.method=AudioMethod::hybrid;
    if(plugin->importAudio(input,importOptions).failed())return fail("Hosted audio import");
    const auto imported=JSON::toString(plugin->getPatch(),true);const auto portable=dir.getChildFile("Portable recording.obsidian");
    if(plugin->savePreset(portable).failed()||!input.deleteFile()||plugin->selectFactory(0).failed()||plugin->loadPreset(portable).failed()||
       JSON::toString(plugin->getPatch(),true)!=imported)return fail("Portable audio preset after deleting original");
    auto bad=plugin->getPatch().clone();bad["nodes"][0]["embeddedAudio"].getDynamicObject()->setProperty("data","bad");
    if(plugin->editPatch(bad,true).wasOk()||JSON::toString(plugin->getPatch(),true)!=imported)return fail("Invalid audio replaced valid instrument");
    const auto embeddedProject=dir.getChildFile("Embedded.tracktionedit");
    if(!te::EditFileOperations(*edit).writeToFile(embeddedProject,false))return fail("Write embedded project");
    auto embedded=te::loadEditFromFile(engine,embeddedProject);if(!embedded)return fail("Open embedded project");
    bool embeddedRestored=false;for(auto* inst:te::getAllPlugins(*embedded,true))if(auto* o=dynamic_cast<Plugin*>(inst))
        embeddedRestored=JSON::toString(o->getPatch(),true)==imported&&o->warning().isEmpty();
    if(!embeddedRestored||bounce(*embedded,dir.getChildFile("embedded.wav")).empty())return fail("Embedded source project restore/render");
    if(plugin->selectFactory(1).failed())return fail("Return to factory after audio import");
    auto old=edit->getPluginCache().createNewPlugin(synth::Plugin::xmlTypeName,{});
    if(!dynamic_cast<synth::Plugin*>(old.get()))return fail("Studio Synth identity regressed");
    auto editor=plugin->createEditor();
    editor->addToDesktop(0);editor->setVisible(true);
    if(!verifyObsidianEditor(*editor,dir.getChildFile("Workflow.obsidian")))return fail("Factory selector confirmation/identity workflow failed");
    editor->removeFromDesktop();
    auto resources=plugin->resourceSnapshot();
    if(resources.attribution!=ResourceAttribution::estimated||!resources.memoryBytes||*resources.memoryBytes<sizeof(Plugin)||!resources.activeVoices)return fail("Obsidian diagnostics missing");
    // Equal processing with and without a no-op continuous bank publication during a topology crossfade.
    // Isolated peers: the earlier project fixture intentionally has a -3 dB automation curve.
    // Comparing that instance against an unautomated peer would not isolate a bank publication.
    auto reference=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});auto* primary=dynamic_cast<Plugin*>(reference.get());
    auto other=edit->getPluginCache().createNewPlugin(Plugin::xmlTypeName,{});auto* peer=dynamic_cast<Plugin*>(other.get());
    if(!primary||!peer)return fail("Crossfade peers");
    primary->selectFactory(0);peer->selectFactory(0);primary->initialise({0_tp,48000,64});peer->initialise({0_tp,48000,64});
    primary->preview(48,90);peer->preview(48,90);
    const auto process=[](Plugin& p){AudioBuffer<float> b(2,64);b.clear();te::PluginRenderContext pc(&b,0,64,nullptr,0,te::TimeRange(0_tp,1_tp),false,false,false,false);p.applyToBuffer(pc);return b;};
    for(int i=0;i<120;++i){auto a=process(*primary),b=process(*peer);for(int c=0;c<2;++c)for(int j=0;j<64;++j)if(a.getSample(c,j)!=b.getSample(c,j))return fail("Crossfade peers differ before publication");}
    primary->selectFactory(1);peer->selectFactory(1);process(*primary);process(*peer);
    if(peer->editPatch(peer->getPatch().clone(),false).failed())return fail("Continuous crossfade edit");
    for(int i=0;i<20;++i){auto a=process(*primary),b=process(*peer);for(int c=0;c<2;++c)for(int j=0;j<64;++j)if(std::abs(a.getSample(c,j)-b.getSample(c,j))>1e-7f)return fail("Continuous edit interrupted active crossfade");}
    if(primary->resourceSnapshot().activeVoices.value_or(0)==0)return fail("Held notes were not replayed after factory switching");
    // Many held keys must chase only the native voice-stealing budget rather than overflow MIDI queues.
    plugin->reset();process(*plugin);te::MidiMessageArray many;
    for(int key=90;key>=30;--key)many.addMidiMessage(MidiMessage::noteOn(1,key,uint8(80)),0.0,{});
    AudioBuffer<float> chord(2,64);chord.clear();te::PluginRenderContext manyContext(&chord,0,64,&many,0,te::TimeRange(0_tp,1_tp),false,false,false,false);
    plugin->applyToBuffer(manyContext);if(plugin->selectFactory(1).failed())return fail("Held budget replacement");
    for(int i=0;i<20;++i)process(*plugin);
    if(plugin->resourceSnapshot().activeVoices.value_or(0)==0||plugin->resourceSnapshot().activeVoices.value_or(99)>8)return fail("Held-note chase queue/budget");

    const auto output=SystemStats::getEnvironmentVariable("STUDIO_OBSIDIAN_SCREENSHOTS",{});
    const auto originalAppearance=appearance;const int originalTheme=activeTheme;
    for(int theme:{themes::deepBlackIndex,themes::graphiteIndex}){installTheme(theme);
    for(int text:{100,130}) {appearance.set(100,text);
    if(auto* native=dynamic_cast<NativeInstrumentEditor*>(editor.get()))native->appearanceChanged();
    for(auto size: {Point<int>(1024,640),Point<int>(1280,800)}){
        editor->setSize(size.x,size.y);
        if(output.isNotEmpty()){
            File folder(output);folder.createDirectory();FileOutputStream stream(folder.getChildFile("obsidian-"+String(size.x)+"-text"+String(text)+"-theme"+String(theme)+".png"));
            if(!PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),stream))return fail("Screenshot failed");
        }
    }
    }}appearance=originalAppearance;installTheme(originalTheme);
    PropertiesFile::Options options;options.applicationName="Obsidian Z2 test";options.filenameSuffix="settings";options.folderName="Studio Obsidian Validation";
    PropertiesFile preferences(dir.getChildFile("workspace.settings"),options);
    InstrumentWorkspace workspace(preferences);Component host;host.addAndMakeVisible(workspace);host.setSize(1024,640);host.addToDesktop(0);host.setVisible(true);
    if(!workspace.open(*plugin,*tracks[0]))return fail("Dock Obsidian through InstrumentWorkspace");
    for(int text:{100,130}){appearance.set(100,text);workspace.appearanceChanged();
        for(auto bounds:{Rectangle<int>(0,390,1024,250),Rectangle<int>(0,280,1024,360),Rectangle<int>(0,40,1024,600),Rectangle<int>(0,200,440,280)}){
            workspace.setBounds(bounds);MessageManager::getInstance()->runDispatchLoopUntil(20);
            auto* native=workspace.getEditor();
            if(!native||native->getHeight()<=0)return fail("Dock geometry");
            // The keyboard is pinned to the actual editor; the module body scrolls independently.
            MidiKeyboardComponent* keys=nullptr;for(auto* child:native->getChildren())if(auto* k=dynamic_cast<MidiKeyboardComponent*>(child))keys=k;
            if(!keys||!native->getLocalBounds().contains(keys->getBounds())||keys->getHeight()<40)return fail("Docked keyboard clipping");
            if(output.isNotEmpty()){FileOutputStream stream(File(output).getChildFile("obsidian-docked-"+String(bounds.getWidth())+"-"+String(bounds.getHeight())+"-text"+String(text)+".png"));if(!PNGImageFormat().writeImageToStream(host.createComponentSnapshot(host.getLocalBounds()),stream))return fail("Dock screenshot");}
        }
    }
    workspace.setFloating(true);MessageManager::getInstance()->runDispatchLoopUntil(30);
    if(!workspace.isFloating()||!workspace.getEditor()->isShowing())return fail("Native floating peer");
    if(output.isNotEmpty()){FileOutputStream stream(File(output).getChildFile("obsidian-floating.png"));auto* top=workspace.getEditor()->getTopLevelComponent();if(!PNGImageFormat().writeImageToStream(top->createComponentSnapshot(top->getLocalBounds()),stream))return fail("Floating capture");}
    workspace.setFloating(false);if(workspace.isFloating()||workspace.getPlugin()!=plugin)return fail("Return to dock preserved identity");
    workspace.clear();host.removeFromDesktop();appearance=originalAppearance;
    // O1: verify genuine output capture and source mixing without changing the legacy graph schema.
    if(plugin->selectFactory(1).failed())return fail("Blend test preset");
    plugin->reset();process(*plugin);plugin->preview(48,96);
    std::array<float,Plugin::scopeSize> sl{},sr{};unsigned version=0;
    for(int i=0;i<24;++i)process(*plugin);
    if(!plugin->readScope(sl,sr,version)||!std::any_of(sl.begin(),sl.end(),[](float v){return std::abs(v)>1e-6f;}))return fail("Live scope missing rendered signal");
    Plan blendPlan;String blendWarning;if(parsePatch(plugin->getPatch(),blendPlan,blendWarning).failed())return fail("Blend graph");
    const auto renderCorner=[&](float x,float mix){Runtime rt(blendPlan,48000);rt.midi(0x90,48,96);EvolutionControls c;c.blendX=x;c.blendAmount=mix;
        std::vector<float> result;for(int i=0;i<40;++i){float l[256]{},r[256]{};rt.render(l,r,256,1,0,nullptr,c);result.insert(result.end(),l,l+256);}return result;};
    if(renderCorner(0,0)!=renderCorner(1,0))return fail("Blend bypass changed audio");
    if(renderCorner(0,1)==renderCorner(1,1))return fail("Blend corners did not change audio");
    for(int i=0;i<3;++i){auto param=plugin->getAutomatableParameterByID(blendParameterIDs[i]);if(!param)return fail("Missing blend automation");param->setParameter(.2f+.3f*i,sendNotification);}
    const auto blendFile=dir.getChildFile("Blend.obsidian");
    if(plugin->savePreset(blendFile).failed()||plugin->selectFactory(0).failed()||plugin->loadPreset(blendFile).failed())return fail("Blend preset round trip");
    for(int i=0;i<3;++i)if(std::abs(plugin->getAutomatableParameterByID(blendParameterIDs[i])->getCurrentValue()-(.2f+.3f*i))>.002f)return fail("Blend snapshot loss");
    // O2: scenes are optional, persist alongside the graph and interpolate only
    // the existing continuous parameters. No source topology is changed.
    if(plugin->morphScenes(.5f,.5f))return fail("Empty scene field changed sound");
    auto blendX=plugin->getAutomatableParameterByID(blendParameterIDs[0]);
    blendX->setParameter(0,sendNotification);
    if(plugin->captureScene(0).failed()||!plugin->hasScene(0))return fail("Capture first scene");
    blendX->setParameter(1,sendNotification);
    if(plugin->captureScene(3).failed()||!plugin->hasScene(3))return fail("Capture second scene");
    const auto sceneGraph=JSON::toString(plugin->getPatch(),true);
    if(!plugin->morphScenes(0,0)||std::abs(blendX->getCurrentValue())>.002f||
       !plugin->morphScenes(.5f,0)||std::abs(blendX->getCurrentValue()-.5f)>.002f||
       !plugin->morphScenes(1,0)||std::abs(blendX->getCurrentValue()-1)>.002f)
        return fail("Scene endpoint/interpolation");
    for(int i=0;i<32;++i){plugin->morphScenes(float(i)/31.f,0);process(*plugin);}
    if(JSON::toString(plugin->getPatch(),true)!=sceneGraph||plugin->resourceSnapshot().activeVoices.value_or(0)==0)
        return fail("Scene morph replaced graph or released held notes");
    const auto sceneFile=dir.getChildFile("Scenes.obsidian");
    if(plugin->savePreset(sceneFile).failed()||plugin->selectFactory(0).failed()||plugin->hasScene(0)||
        plugin->loadPreset(sceneFile).failed()||!plugin->hasScene(0)||!plugin->hasScene(3)||plugin->hasScene(7))
        return fail("Scene persistence or isolation");
    if(!plugin->morphScenes(.5f,0)||std::abs(blendX->getCurrentValue()-.5f)>.002f)return fail("Restored scene interpolation");
    peer->state.setProperty("studioObsidianState",plugin->state.getProperty("studioObsidianState"),nullptr);
    if(!peer->hasScene(0)||!peer->hasScene(3)||!peer->morphScenes(.5f,0)||
       std::abs(peer->getAutomatableParameterByID(blendParameterIDs[0])->getCurrentValue()-.5f)>.002f)
        return fail("Scene project state restoration");
    if(plugin->clearScene(3).failed()||plugin->hasScene(3)||!plugin->morphScenes(1,0)||std::abs(blendX->getCurrentValue())>.002f)return fail("Clear scene");
    const auto invalidScene=dir.getChildFile("InvalidScenes.obsidian");auto invalid=JSON::parse(sceneFile.loadFileAsString());
    invalid["scenes"][0].getArray()->set(0,var(99.0));invalidScene.replaceWithText(JSON::toString(invalid));
    if(plugin->loadPreset(invalidScene).wasOk()||!plugin->hasScene(0)||plugin->hasScene(3))return fail("Invalid scene replaced valid patch");
    plugin->preview(48,0);process(*plugin);
    const auto savedText=preset.loadFileAsString();
    plugin->state.setProperty("studioObsidianState","{}",nullptr);
    if(plugin->savePreset(preset).wasOk()||preset.loadFileAsString()!=savedText)return fail("Invalid project state overwrote a valid preset");
    std::puts("Obsidian factory render, schema, native identity, preset/project restoration and editor construction passed.");
    return 0;
}
}


