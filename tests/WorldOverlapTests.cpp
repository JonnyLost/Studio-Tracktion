// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include "../WorldReview.h"
#include "../StudioSfzModulation.h"
#include <cassert>
#include <cstdio>
using namespace studio::sampler;
int main(){
    using namespace studio::sfz;
    assert(worldOverlapGate({})==-1);
    assert(worldOverlapGate({{"locc264","0"},{"hicc264","63"}})==0);
    assert(worldOverlapGate({{"locc264","64"},{"hicc264","127"}})==1);
    assert(!worldOverlapGate({{"locc264","1"},{"hicc264","63"}}));
    assert(!worldOverlapGate({{"locc264","64"}}));
    // Source bend units and exact missing-curve templates.
    Opcodes bend{{"eg15_pitch","200"},{"eg15_sustain","2"},{"eg15_curve0","4"},{"eg15_curve1","4"},
      {"eg15_time0","0"},{"eg15_time1","0.0625"},{"eg15_time2","0.0859375"},{"eg15_time2_oncc13","1.3"},
      {"eg15_level0","-200"},{"eg15_level1","-100"},{"eg15_level2","0"}};
    auto unknown=bend;unknown["eg15_level1_oncc1"]="10";assert(!worldNormalizePitchBend(unknown));
    assert(worldNormalizePitchBend(bend));assert(bend.at("eg15_level0")=="-1"&&bend.at("eg15_level1")=="-0.5");
    auto translated=translateModulation(Document{},bend);
    assert(translated.program.active&&translated.program.base[egParam(0,8)]==200);
    assert(translated.program.base[egParam(0,4)]==-1&&translated.program.base[egParam(0,5)]==-.5f);
    Document noise;
    Opcodes bell{{"sample","ACCWind_noise_0001102C.audio"},{"loop_start","4748"},{"loop_end","42594"},
      {"ampeg_attack_oncc131","0.12239"},{"ampeg_release","0.0799222"},{"amplitude_oncc1","100"},
      {"amplitude_smoothcc1","50"},{"ampeg_attack_curvecc131","10"},{"amplitude_curvecc1","11"}};
    auto different=bell;different["loop_start"]="4749";
    noise.regions.push_back({bell});noise.regions.push_back({different});
    worldRepairNoiseCurves(noise);
    assert(noise.curves.size()==2&&noise.regions[1].ops==different);
    const auto& repaired=noise.regions[0].ops;
    assert(repaired.at("ampeg_attack_curvecc131")!="10"&&repaired.at("amplitude_curvecc1")!="11");
    assert(translateModulation(noise,repaired).program.active);
    bool approximate=false;auto curve=cc1Curve(noise,*integer(repaired.at("amplitude_curvecc1")),approximate);
    assert(std::abs(curve.front()-.05)<1e-6&&curve.back()==1);
    Opcodes air{{"sample","Airflow01_0001102C.audio"},{"loop_start","13824"},{"loop_end","47692"},
      {"ampeg_attack_oncc131","0.0929452"},{"eg06_amplitude","100"},{"eg06_sustain","2"},
      {"eg06_level1_oncc131","0.606742"},{"eg06_time1","0.001"},{"eg06_time2","0.210867"},{"eg06_time3","0.944813"},
      {"eg06_curve1","10"},{"eg06_curve2","10"},{"eg06_curve3","10"},{"eg06_level1_curvecc131","10"},{"ampeg_attack_curvecc131","11"}};
    Document combined;combined.regions.push_back({bell});combined.regions.push_back({air});
    worldRepairNoiseCurves(combined);
    assert(combined.curves.size()==4);
    assert(combined.regions[0].ops.at("ampeg_attack_curvecc131")!=combined.regions[1].ops.at("eg06_curve1"));
    assert(combined.regions[1].ops.at("eg06_curve1")==combined.regions[1].ops.at("eg06_level1_curvecc131"));
    Document ambiguous;ambiguous.ambiguousCurves={10,11};ambiguous.regions.push_back({bell});worldRepairNoiseCurves(ambiguous);
    assert(ambiguous.regions[0].ops==bell&&ambiguous.curves.empty());
    Group g;g.noteOverlap=2;assert(!validGroup(g));
    auto sample=std::make_shared<Sample>();sample->rate=48000;sample->left.resize(4096,.2f);
    Bank bank;bank.settings.gainDb=0;bank.settings.pedalMode=PedalMode::disabled;
    // Mode CC102 distinguishes poly/auto-legato. The first attack is left;
    // connected attacks are right. A held note on a different channel is not overlap.
    for(int i=0;i<2;++i){
        Group group;group.id=i;group.noteOverlap=i;group.trigger=GroupTrigger::controller;
        group.controller=102;group.ccLow=64;group.ccHigh=127;group.ccInitial=127;
        bank.groups.push_back(group);
        Zone z;z.folder=i;z.sample=sample;z.sfz.enabled=true;z.sfz.velocityTrack=0;
        z.sfz.attack=z.sfz.decay=z.sfz.release=0;z.sfz.pan=i?100:-100;
        bank.zones.push_back(z);
    }
    bank.buildIndex();assert(bank.liveLayerGroups.none());
    Engine e;e.prepare(48000);
    std::array<float,256> l{},r{};
    auto render=[&]{l.fill(0);r.fill(0);e.render(l.data(),r.data(),256);e.publishMeters();};
    e.use(bank);e.midi(0x90,60,100);render();assert(l[200]>.1f&&r[200]==0);
    e.use(bank);e.midi(0x90,62,100);render();assert(r[200]>.1f);
    e.use(bank);e.midi(0x80,60,0);e.midi(0x80,62,0);render();
    e.use(bank);e.midi(0x91,64,100);render();assert(l[200]>.1f&&r[200]==0);
    e.use(bank);e.midi(0x90,65,100);render();assert(r[200]==0);
    e.panic();e.use(bank);e.midi(0xB0,102,0);e.midi(0x90,60,100);render();assert(l[200]==0&&r[200]==0);
    // Reviewed syntax repair preserves line count and refuses a different source.
    std::string entry;for(int i=1;i<17;++i)entry+="\n";entry+=" set_cc01=99 // Expression\n";
    assert(repairWorldEntrySyntax(entry,1)&&entry.find("<control>")!=std::string::npos);
    assert(!repairWorldEntrySyntax(entry,1));
    std::string junk;for(int i=1;i<=596;++i)junk+=(i==292||i==425||i==596)?"a\n":"\n";
    assert(repairWorldEntrySyntax(junk,2)&&junk.find('a')==std::string::npos);
    std::string effect;for(int i=1;i<59;++i)effect+="\n";effect+="<effect>\xcb\x99\n";
    assert(repairWorldEntrySyntax(effect,3)&&effect.ends_with("<effect>\n"));
    std::string doira;for(int i=1;i<=157;++i)doira+=i==46?"<global>\r\n":i==157?"sw_lokey=24  sw_hikey=36  sw_default=24\r\n":"\r\n";
    assert(repairWorldEntrySyntax(doira,4)&&doira.find("<global> sw_lokey=24")!=std::string::npos);
    std::string dense="<group> sample=x.wav\n";for(int i=0;i<8958;++i)dense+="<region> key=60\n";
    auto loader=[&](const Path&)->std::optional<std::string>{return dense;};
    assert(!Parser{}.parse("x.sfz",loader,9216).error.empty());
    SourceSyntax syntax;syntax.worldDense=true;auto parsed=Parser{}.parse("x.sfz",loader,9216,false,{}, {},syntax);
    assert(parsed.error.empty()&&parsed.regions.size()==8958);
    Bank denseBank;denseBank.zones.resize(8958);denseBank.buildIndex();
    Opcodes pan{{"pan_oncc10","150"},{"pan_curvecc10","1"},{"set_cc10","64"}};
    bool rejected=false;try{(void)translateModulation({},pan);}catch(const std::exception&){rejected=true;}
    assert(rejected&&translateModulation({},pan,false,false,false,false,true).program.active);
    // Physical strike-velocity offsets, independent of MIDI CC array.
    auto offsetSample=std::make_shared<Sample>();offsetSample->rate=48000;offsetSample->left.resize(4096,.2f);
    for(int i=1024;i<4096;++i)offsetSample->left[i]=-.2f;
    Zone offsetZone;offsetZone.sample=offsetSample;offsetZone.sfz.enabled=true;offsetZone.sfz.velocityTrack=0;
    offsetZone.sfz.attack=offsetZone.sfz.decay=0;offsetZone.offsetController=131;offsetZone.offsetDepth=2048;
    assert(validStartRange(offsetZone));offsetZone.offsetController=130;assert(!validStartRange(offsetZone));offsetZone.offsetController=131;
    Bank offsetBank;offsetBank.settings.gainDb=0;offsetBank.zones.push_back(offsetZone);offsetBank.groups.push_back(Group{});
    offsetBank.buildIndex();e.panic();e.use(offsetBank);e.midi(0x90,60,1);render();assert(l[200]>0);
    e.panic();e.use(offsetBank);e.midi(0x90,60,127);render();assert(l[200]<0);
    std::puts("World native overlap, syntax, capacity, pan and velocity-offset tests passed");
}
