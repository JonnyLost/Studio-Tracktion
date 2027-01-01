// SPDX-License-Identifier: GPL-3.0-or-later
#include "ExsFixtures.h"
#include <cassert>
#include <cstdio>
using namespace studio::exs;
int main()
{
    for(bool big:{false,true}) for(bool extended:{false,true}) for(bool modern:{false,true})
    {
        const auto d=Parser::parse(fixtures::make(big,extended,false,modern));
        assert(d.name=="EXS Fixture"&&d.regions.size()==2&&d.samples.size()==1&&d.groups.size()==1);
        const auto& r=d.regions[0];const auto& g=d.groups.at(3);const auto& s=d.samples.at(0);
        assert(r.root==60&&r.low==48&&r.high==72&&r.soft==20&&r.hard==120);
        assert(r.start==65536&&r.end==196608&&r.loopStart==70000&&r.loopEnd==100000&&r.crossfadeMs==5);
        assert(r.loop&&r.releaseTail&&r.equalPower&&r.fine==-25&&r.coarse==1&&r.gain==-3&&r.pan==10);
        assert(r.group==3&&r.source==0&&d.regions[1].unsupported);
        assert(g.condition==3&&g.controller==1&&g.ccLow==64&&g.ccHigh==127);
        assert(g.volume==-2&&g.pan==-5&&g.low==50&&g.high==70&&g.soft==32&&g.hard==100);
        assert(s.filename=="Long C4.wav"&&s.frames==196608&&s.rate==48000&&s.channels==2);
        assert(d.warnings.count("Instrument-wide EXS synthesis parameters not converted"));
    }
    auto reject=[](Bytes data,int limit=128)
    {
        bool rejected=false;try{Parser::parse(data,limit);}catch(const std::exception&){rejected=true;}assert(rejected);
    };
    reject(fixtures::make(false,false,true));
    reject(fixtures::make(),1);
    auto data=fixtures::make();data.pop_back();reject(data);
    data=fixtures::make();data[16]='X';reject(data);
    data=fixtures::make();fixtures::number(data,4,0xffffffffu,false);reject(data);
    // Synthetic Apple factory profile: unrelated editor IDs, ordinal
    // references, and repeated zero sample IDs. No factory files in CI.
    auto factory=[](bool invalidLink=false)
    {
        Bytes out;
        fixtures::block(out,0,-1,"Factory Fixture",Bytes(40),false,false);
        fixtures::number(out,12,64,false);
        fixtures::block(out,1,90,"First",fixtures::zone(1,0,false),false,false);
        fixtures::block(out,1,12,"Second",fixtures::zone(invalidLink?2:0,1,false),false,false);
        auto loop=fixtures::zone(0,0,false);
        fixtures::number(loop,24,200000,false);
        fixtures::block(out,1,13,"Unresolved trim",loop,false,false);
        auto g=fixtures::group(false,3);
        fixtures::block(out,2,42,"First group",g,false,false);
        g[84]=5;g[90]=0;
        fixtures::block(out,2,7,"Unresolved condition",g,false,false);
        for(auto name:{"A.wav","B.wav"})
        {
            const auto start=out.size();
            fixtures::block(out,3,0,name,fixtures::sample(false,name),false,false);
            fixtures::number(out,start+12,0x00020000,false);
        }
        return out;
    };
    auto zeroZones=[](bool modern, bool identical, int repeatedId, bool invalidLink)
    {
        Bytes out;
        fixtures::block(out,0,-1,"Ordinal fixture",Bytes(40),false,false);
        if(modern)fixtures::number(out,12,64,false);
        auto z=fixtures::zone(0,-1,false,false);
        fixtures::block(out,1,repeatedId,"First",z,false,false);
        if(!identical){z[1]=61;z[6]=61;z[7]=61;}
        if(invalidLink)fixtures::number(z,92,3,false);
        fixtures::block(out,1,repeatedId,"Second",z,false,false);
        auto start=out.size();
        fixtures::block(out,3,0,"Sample",fixtures::sample(false),false,false);
        if(modern)fixtures::number(out,start+12,0x00020000,false);
        return out;
    };
    for(bool reverseMode:{false,true})
    {
        Bytes out;
        fixtures::block(out,0,-1,reverseMode?"Deep End Kit":"Dreamy Smooth Vox",Bytes(40),false,false);
        fixtures::number(out,12,64,false);
        auto z=fixtures::zone(0,-1,false,!reverseMode,reverseMode);
        if(!reverseMode){z[34]=2;fixtures::number(z,28,0,false);}
        fixtures::block(out,1,1,"Directional",z,false,false);
        const auto start=out.size();
        fixtures::block(out,3,0,"Sample",fixtures::sample(false),false,false);
        fixtures::number(out,start+12,0x00020000,false);
        const auto d=Parser::parse(out);
        assert(d.regions[0].reverse==reverseMode&&d.regions[0].pingPong!=reverseMode&&!d.regions[0].unsupported);
    }
    auto ordinal=Parser::parse(zeroZones(true,false,0,false));
    assert(ordinal.regions.size()==2&&ordinal.regions[0].root==60&&ordinal.regions[1].root==61);
    reject(zeroZones(false,false,0,false));
    reject(zeroZones(true,true,0,false));
    reject(zeroZones(true,false,7,false));
    reject(zeroZones(true,false,0,true));
    reject(zeroZones(true,false,-1,false));
    const auto apple=Parser::parse(factory());
    assert(apple.samples.size()==2&&apple.groups.size()==2&&apple.regions.size()==3);
    assert(apple.samples.at(apple.regions[0].source).filename=="B.wav");
    assert(apple.groups.at(apple.regions[0].group).name=="First group");
    assert(apple.samples.at(apple.regions[1].source).filename=="A.wav");
    assert(apple.groups.at(apple.regions[1].group).unsupported);
    assert(apple.regions[2].unsupported);
    reject(factory(true));
    auto legacy=factory();fixtures::number(legacy,12,0,false);reject(legacy);
    auto program=Parser::parse(fixtures::makeAppleCombined());
    assert(program.articulationSwitches.size()==2&&program.articulationSwitches.at(1)==0&&program.articulationSwitches.at(2)==1);
    assert(!program.groups.at(0).unsupported&&!program.groups.at(1).unsupported&&program.groups.at(1).key==1);
    assert(program.amplitude.gainKnown&&program.amplitude.gainDb==-1);
    assert(program.amplitude.envelopeKnown&&program.amplitude.attack==0&&program.amplitude.decay==10);
    assert(program.amplitude.release>0.07f&&program.amplitude.release<0.08f);
    assert(program.amplitude.sustain>0.5f&&program.amplitude.sustain<0.51f);
    assert(program.amplitude.velocityKnown&&program.amplitude.velocity==50);
    assert(Parser::parse(fixtures::makeAppleCombined(true)).articulationSwitches.empty());
    assert(Parser::parse(fixtures::makeAppleCombined(false,true)).articulationSwitches.empty());
    assert(!Parser::parse(fixtures::makeAppleCombined(false,false,true)).amplitude.gainKnown);
    const auto advanced=Parser::parse(fixtures::makeAppleCombined(false,false,false,true));
    const std::array<int,4> expectedOffsets{25,-100,10,160};
    assert(advanced.groups.at(0).envelopeOffset==expectedOffsets);
    assert(advanced.groups.at(0).polyphony==4&&advanced.groups.at(1).release);
    assert(advanced.regions.size()==3&&!advanced.regions[2].loop&&!advanced.regions[2].unsupported);
    assert(advanced.regions[0].soft==32&&advanced.regions[0].hard==72);
    assert(advanced.regions[1].soft==57&&advanced.regions[1].hard==100);
    assert(advanced.regions[0].fadeOutLow==57&&advanced.regions[0].fadeOutHigh==72);
    assert(advanced.regions[1].fadeInLow==57&&advanced.regions[1].fadeInHigh==72);
    {
        const auto erhu=Parser::parse(fixtures::makeEXS16Erhu(),16384);
        assert(erhu.regions.size()==6083&&erhu.regions[0].loopStart==70100&&erhu.regions[1].loopStart==70100);
        assert(!erhu.regions[0].unsupported&&!erhu.groups.at(0).unsupported);
        const auto invalid=Parser::parse(fixtures::makeEXS16Erhu(true),16384);
        assert(invalid.regions[0].unsupported);
        const auto blue=Parser::parse(fixtures::makeEXS16Bluebird(),16384);
        assert(blue.regions.size()==1703&&blue.groups.at(8).condition==3&&blue.groups.at(14).ccHigh==127);
        const auto incomplete=Parser::parse(fixtures::makeEXS16Bluebird(true),16384);
        assert(incomplete.regions.size()==1705&&incomplete.groups.at(8).unsupported);
    }
    const auto split=Parser::parse(fixtures::makeAppleSplit());
    assert(split.regions.size()==2);
    for(const auto& r:split.regions)
        assert(!r.unsupported&&r.loop&&r.tailStart==68000&&r.tailEnd==70000&&r.loopStart==69000&&r.loopEnd==69500);
    assert(Parser::parse(fixtures::makeAppleSplit(true)).regions[1].unsupported);
    const auto percussion=Parser::parse(fixtures::makeApplePerformance(0));
    assert(percussion.regions.size()==9);
    for(int i=0;i<9;++i)
    {
        assert(!percussion.groups.at(i).unsupported&&percussion.groups.at(i).condition==0);
        assert(percussion.regions[i].low==69+i&&percussion.regions[i].high==69+i&&!percussion.regions[i].pitch);
    }
    assert(Parser::parse(fixtures::makeApplePerformance(0,true)).groups.at(0).unsupported);
    const auto guitar=Parser::parse(fixtures::makeApplePerformance(1));
    assert(guitar.ungroupedSelector==13&&guitar.groups.at(0).nativeSelector==0&&guitar.groups.at(1).ccLow==80);
    assert(guitar.groups.at(14).nativeSelector==7&&guitar.groups.at(19).nativeSelector==12);
    assert(Parser::parse(fixtures::makeApplePerformance(1,true)).groups.at(0).unsupported);
    const auto hat=Parser::parse(fixtures::makeApplePerformance(2));
    assert(hat.groups.at(0).condition==0);
    assert(hat.groups.at(1).condition==3&&hat.groups.at(1).controller==4&&hat.groups.at(1).ccLow==0);
    assert(hat.groups.at(7).condition==3&&hat.groups.at(7).ccHigh==127);
    assert(Parser::parse(fixtures::makeApplePerformance(2,true)).groups.at(1).unsupported);
    const auto strokes=Parser::parse(fixtures::makeFullRangeArticulations());
    assert(strokes.regions.size()==4&&strokes.articulationSwitches.empty());
    for(int i=0;i<4;++i)
    {
        const auto& r=strokes.regions[i];const auto& g=strokes.groups.at(r.group);
        assert(!g.unsupported&&g.condition==0&&r.low==37-i/2&&r.high==r.low&&!r.pitch);
        assert(r.soft==(i%2?64:1)&&r.hard==(i%2?127:63));
    }
    assert(Parser::parse(fixtures::makeFullRangeArticulations(false,1)).groups.at(0).unsupported);
    assert(Parser::parse(fixtures::makeFullRangeArticulations(false,2)).groups.at(0).unsupported);
    const auto choir=Parser::parse(fixtures::makeFullRangeArticulations(true));
    assert(choir.regions.size()==4&&choir.articulationSwitches.empty());
    for(int i=0;i<4;++i)
    {
        const auto& g=choir.groups.at(i);
        assert(!g.unsupported&&g.condition==3&&g.controller==1);
        assert(choir.regions[i].low==0&&choir.regions[i].high==127);
    }
    assert(choir.groups.at(0).ccHigh==9&&choir.groups.at(1).ccLow==10&&choir.groups.at(3).ccHigh==127);
    assert(Parser::parse(fixtures::makeFullRangeArticulations(true,1)).groups.at(0).unsupported);
    assert(Parser::parse(fixtures::makeFullRangeArticulations(true,2)).groups.at(0).unsupported);
    const auto editSnare=Parser::parse(fixtures::makeEditedSnare());
    assert(editSnare.groups.count(0)&&editSnare.regions.size()==1&&editSnare.regions[0].group==0);
    reject(fixtures::makeEditedSnare(true));
    const auto stereoKit=Parser::parse(fixtures::makeApplePerformance(3));
    for(int i=1;i<=7;++i)
    {
        const auto& g=stereoKit.groups.at(i);
        assert(g.stereoKitOpenness&&!g.unsupported&&g.condition==3&&g.controller==4);
        assert(g.ccLow==(i-1)*128/7&&g.ccHigh==i*128/7-1);
    }
    assert(!stereoKit.groups.at(0).unsupported&&stereoKit.groups.at(0).condition==0);
    assert(Parser::parse(fixtures::makeApplePerformance(3,true)).groups.at(1).unsupported);
    assert(Parser::parse(fixtures::makeApplePerformance(4)).groups.at(1).unsupported);
    const auto keyboard=Parser::parse(fixtures::makeKeyboardStrokeProfile(0));
    assert(keyboard.groups.at(0).condition==3&&keyboard.groups.at(1).condition==3);
    assert(!keyboard.groups.at(0).unsupported&&!keyboard.groups.at(1).unsupported);
    assert(keyboard.groups.at(0).ccHigh==79&&keyboard.groups.at(1).ccLow==80);
    for(int profile=1;profile<=2;++profile)
    {
        auto strokes=Parser::parse(fixtures::makeKeyboardStrokeProfile(profile));
        for(int i=0;i<int(strokes.regions.size());++i)
        {
            assert(!strokes.groups.at(i).unsupported&&strokes.groups.at(i).condition==0);
            assert(strokes.regions[i].low==36+i&&strokes.regions[i].high==36+i);
            assert(strokes.regions[i].oneShot==(profile==1));
        }
    }
    for(int profile=0;profile<=2;++profile)
        for(int invalid=1;invalid<=3;++invalid)
        {
            const auto rejected=Parser::parse(fixtures::makeKeyboardStrokeProfile(profile,invalid));
            assert(rejected.groups.at(0).condition!=(profile==0?3:0));
        }
    for(bool snaps:{false,true})
    {
        const auto banks=Parser::parse(fixtures::makeIsolatedPercussionProfile(snaps));
        assert(banks.regions.size()==(snaps?4u:12u));
        for(const auto& r:banks.regions)
        {
            assert(!banks.groups.at(r.group).unsupported&&banks.groups.at(r.group).condition==0);
            assert(r.low==36+r.group&&r.high==r.low&&r.soft==1&&r.hard==127&&r.oneShot&&!r.pitch);
        }
        for(int invalid=1;invalid<=3;++invalid)
        {
            const auto bad=Parser::parse(fixtures::makeIsolatedPercussionProfile(snaps,invalid));
            assert(bad.groups.at(0).condition!=0);
        }
    }
    // EXS13: conflicting keys are never active in the same CC20 bank.
    {
        const auto d=Parser::parse(fixtures::makeManualPerformanceBanks());
        for(int i=0;i<6;++i)
        {
            const auto& g=d.groups.at(i);
            assert(!g.unsupported&&g.condition==3&&g.controller==20);
            assert(g.ccLow==(i/2)*128/3&&g.ccHigh==((i/2+1)*128/3)-1);
            assert(d.regions[i].low==36+i%2&&d.regions[i].high==d.regions[i].low);
        }
        for(int invalid=1;invalid<=3;++invalid)
            assert(Parser::parse(fixtures::makeManualPerformanceBanks(invalid)).groups.at(0).unsupported);
    }
    // EXS14: normal drums remain live, alternate groups never share a key/page,
    // unsupported variant or duplicate articulation layer cannot be promoted.
    {
        const auto d=Parser::parse(fixtures::makeEXS14Drum(),9216);
        assert(d.regions.size()==1655&&d.groups.at(0).condition==0);
        for(int i=1;i<19;++i)
        {
            const auto& g=d.groups.at(i);
            assert(!g.unsupported&&g.condition==3&&g.controller==20);
            assert(g.ccLow==(i-1)*128/18&&g.ccHigh==i*128/18-1);
        }
        for(int i=1;i<=3;++i)
            assert(Parser::parse(fixtures::makeEXS14Drum(i),9216).groups.at(1).condition==6);
        const auto keyboard=Parser::parse(fixtures::makeEXS14Keyboard(),9216);
        assert(keyboard.regions.size()==232&&keyboard.groups.at(2).release);
        for(const auto& [id,g]:keyboard.groups)assert(!g.unsupported);
        assert(Parser::parse(fixtures::makeEXS14Keyboard(true),9216).groups.at(1).unsupported);
    }
    const auto linked=Parser::parse(fixtures::makeLinkedRoundRobin());
    for(int i=0;i<4;++i)
    {
        const auto& g=linked.groups.at(i);
        assert(g.rrChain==i-i%2&&g.rrPosition==i%2&&g.rrLength==2);
    }
    for(int invalid=1;invalid<=4;++invalid)
    {
        const auto bad=Parser::parse(fixtures::makeLinkedRoundRobin(invalid));
        for(const auto& [id,g]:bad.groups)assert(g.rrChain<0);
    }
    // EXS17: only exact audited local headers, non-looping whole-file zones
    // and instrument/folder identity can override a stale frame count.
    for(const auto& a:auditedDrumRevisions)
    {
        Source s;s.filename=a.filename;s.frames=a.sourceFrames;s.rate=44100;s.channels=a.channels;
        Region r;r.start=0;r.end=a.authoredEnd;
        const auto check=[&](int frames,double rate,int channels,const std::string& folder){
            return auditedDrumEnd(a.definition,a.instrument,folder,a.filename,s,r,frames,rate,channels);
        };
        assert(check(a.actualFrames,44100,a.channels,a.directory)==a.actualFrames);
        assert(check(a.actualFrames+1,44100,a.channels,a.directory)==0);
        assert(check(a.actualFrames,48000,a.channels,a.directory)==0);
        assert(check(a.actualFrames,44100,3-a.channels,a.directory)==0);
        assert(check(a.actualFrames,44100,a.channels,"Unrelated")==0);
        assert(auditedDrumEnd("Other.exs",a.instrument,a.directory,a.filename,s,r,a.actualFrames,44100,a.channels)==0);
        assert(auditedDrumEnd(a.definition,"Other",a.directory,a.filename,s,r,a.actualFrames,44100,a.channels)==0);
        r.loop=true;assert(check(a.actualFrames,44100,a.channels,a.directory)==0);r.loop=false;
        r.start=1;assert(check(a.actualFrames,44100,a.channels,a.directory)==0);r.start=0;
        ++r.end;assert(check(a.actualFrames,44100,a.channels,a.directory)==0);--r.end;
        ++s.frames;assert(check(a.actualFrames,44100,a.channels,a.directory)==0);
    }
    {
        Document d;d.name="PLANET 3 PIANO";d.regions.resize(688);
        for(int i=0;i<477;++i)d.samples.emplace(i,Source{});
        for(int i=0;i<8;++i)d.groups.emplace(i,Group{});
        assert(auditedCompactPiano("Yamaha Grand Piano.exs",d));
        assert(!auditedCompactPiano("Other.exs",d));
        d.regions.pop_back();assert(!auditedCompactPiano("Yamaha Grand Piano.exs",d));
    }
    std::puts("EXS: little/big endian, extended blocks, legacy/long names, groups, loops, bounds and malformed links passed.");
}


