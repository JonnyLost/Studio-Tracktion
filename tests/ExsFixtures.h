// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../StudioExs.h"
#include <fstream>
#include <filesystem>
namespace studio::exs::fixtures
{
inline void number(Bytes& data,std::size_t at,std::uint32_t value,bool big)
{
    for(int i=0;i<4;++i)data.at(at+(big?3-i:i))=static_cast<unsigned char>(value>>(8*i));
}
inline void name(Bytes& data,std::size_t at,std::size_t length,const std::string& value)
{
    for(std::size_t i=0;i<std::min(length,value.size());++i)data.at(at+i)=static_cast<unsigned char>(value[i]);
}
inline void block(Bytes& output,int type,int id,const std::string& label,const Bytes& body,bool big,bool extended)
{
    Bytes h(84);
    h[0]=big?0:1;h[1]=1;h[2]=0;h[3]=static_cast<unsigned char>(type|(extended?(big?128:64):0));
    number(h,4,static_cast<std::uint32_t>(body.size())|(extended&&big?0x8000:0),big);
    number(h,8,static_cast<std::uint32_t>(id),big);
    name(h,16,4,big?"SOBT":"TBOS");name(h,20,64,label);
    output.insert(output.end(),h.begin(),h.end());output.insert(output.end(),body.begin(),body.end());
}
inline Bytes zone(int sample,int group,bool big,bool loop=true,bool reverse=false)
{
    Bytes z(148);
    z[0]=static_cast<unsigned char>(8|(reverse?4:0));z[1]=60;z[2]=static_cast<unsigned char>(-25);z[3]=10;z[4]=static_cast<unsigned char>(-3);
    z[6]=48;z[7]=72;z[9]=20;z[10]=120;
    number(z,12,65536,big);number(z,16,196608,big);
    if(loop)
    {
        number(z,20,70000,big);number(z,24,100000,big);number(z,28,5,big);
        z[33]=7;
    }
    z[80]=1;
    number(z,88,static_cast<std::uint32_t>(group),big);number(z,92,static_cast<std::uint32_t>(sample),big);
    return z;
}
inline Bytes group(bool big,int condition=0,int sequence=-1)
{
    Bytes g(144);
    g[0]=static_cast<unsigned char>(-2);g[1]=static_cast<unsigned char>(-5);g[5]=32;g[6]=100;
    g[32]=128;g[35]=128;
    g[75]=24;
    number(g,80,static_cast<std::uint32_t>(sequence),big);g[84]=static_cast<unsigned char>(condition);
    g[85]=1;g[86]=64;g[87]=127;g[88]=50;g[89]=70;g[90]=2;
    return g;
}
inline Bytes sample(bool big,const std::string& filename="Long C4.wav",bool modern=true)
{
    Bytes s(modern?600:336);
    number(s,4,196608,big);number(s,8,48000,big);number(s,12,24,big);number(s,16,2,big);
    name(s,28,4,"WAVE");
    name(s,80,256,"/old/location/Samples");
    if(modern)name(s,336,256,filename);
    return s;
}
inline Bytes make(bool big=false,bool extended=false,bool badLink=false,bool modern=true)
{
    Bytes out;
    block(out,0,0,"EXS Fixture",Bytes(88),big,extended);
    block(out,1,0,"Long",zone(badLink?9:0,3,big),big,extended);
    block(out,1,1,"Reverse",zone(0,3,big,false,true),big,extended);
    block(out,2,3,"Modulation",group(big,3),big,extended);
    block(out,3,0,modern?"Header alias":"Long C4.wav",sample(big,"Long C4.wav",modern),big,extended);
    block(out,4,0,"Parameters",Bytes(64),big,extended);
    return out;
}
inline Bytes makeAppleCombined(bool mixed=false,bool collision=false,bool duplicateParameter=false,bool advanced=false)
    {
        Bytes out;
        block(out,0,-1,"Combined Fixture",Bytes(40),false,false);
        number(out,12,64,false);
        auto z=zone(0,0,false);
        if(collision)z[6]=0;
        if(advanced){z[9]=32;z[10]=64;}
        block(out,1,0,"First",z,false,false);
        z=zone(0,1,false);
        if(advanced){z=zone(0,0,false);z[9]=65;z[10]=100;}
        block(out,1,1,"Second",z,false,false);
        if(advanced)
        {
            z=zone(0,1,false,false);
            z[33]=1;number(z,20,196608,false);number(z,24,196608,false);
            block(out,1,2,"Empty end loop",z,false,false);
        }
        auto g=group(false,6);
        g[88]=0;g[89]=127;g[91]=1;
        if(advanced){g[2]=4;number(g,56,25,false);number(g,60,static_cast<std::uint32_t>(-100),false);number(g,64,10,false);number(g,68,160,false);}
        block(out,2,42,"Legato",g,false,false);
        g[84]=mixed?0:6;g[91]=2;
        if(advanced){g[73]=1;g[2]=1;}
        block(out,2,7,"Staccato",g,false,false);
        auto start=out.size();
        block(out,3,0,"Long C4.wav",sample(false,"Long C4.wav"),false,false);
        number(out,start+12,0x00020000,false);
        Bytes params(304);number(params,0,100,false);
        const auto add=[&](int at,int id,int value)
        {
            params[4+at]=static_cast<unsigned char>(id);
            params[104+2*at]=static_cast<unsigned char>(value);
            params[105+2*at]=static_cast<unsigned char>(static_cast<unsigned>(value)>>8);
        };
        add(0,7,-1);add(1,0x52,0);add(2,0x54,127);add(3,0x51,64);
        add(4,0x55,37);add(5,0x5a,-30);add(6,0x53,19);
        if(duplicateParameter)add(7,7,-2);
        if(advanced)add(8,0x61,8);
        block(out,4,0,"Parameters",params,false,false);
        return out;
}
inline Bytes makeAppleSplit(bool invalid=false, const std::string& filename="Long C4.wav", bool legacyAiff=false)
{
    Bytes out;
    block(out,0,-1,"Split fixture",Bytes(40),false,false);
    number(out,12,64,false);
    for(int i=0;i<2;++i)
    {
        auto z=zone(0,0,false);
        z[0]=0;z[33]=1;z[34]=0;z[80]=0;
        z[9]=i?64:1;z[10]=i?127:63;
        const int delta=i?34464:0;
        number(z,12,65536+delta,false);number(z,16,66536+delta,false);
        number(z,20,69000+delta,false);number(z,24,69500+delta,false);
        number(z,116,68000,false);number(z,120,invalid&&i?200000:70000,false);
        block(out,1,i,"Attack",z,false,false);
    }
    auto g=group(false);g[88]=0;g[89]=127;
    block(out,2,42,"Piano",g,false,false);
    auto start=out.size();
    auto source=sample(false,filename);
    if(legacyAiff){number(source,8,44100,false);number(source,12,16,false);name(source,28,4,"AIFF");}
    block(out,3,0,filename,source,false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Entirely synthetic profiles: no vendor definitions or recordings.
inline Bytes makeApplePerformance(int profile,bool invalid=false)
{
    Bytes out;
    block(out,0,-1,"Performance Fixture",Bytes(40),false,false);
    number(out,12,64,false);
    std::vector<std::pair<std::string,Bytes>> groups;
    int zoneId=0;
    const auto addZone=[&](int groupId,int key,bool drum)
    {
        auto z=zone(0,groupId,false,false);
        z[0]=drum?11:8;z[1]=key;z[6]=key;z[7]=key;z[9]=1;z[10]=127;
        block(out,1,zoneId++,"Synthetic zone",z,false,false);
    };
    const auto add=[&](std::string label,int key,bool drum,int condition,int channel,int articulation,int extendedRule,int cc,int lo,int hi)
    {
        addZone(int(groups.size()),key,drum);
        auto g=group(false,condition);
        g[5]=1;g[6]=127;g[85]=cc;g[86]=lo;g[87]=hi;
        g[88]=0;g[89]=127;g[90]=channel;g[91]=articulation;g[92]=extendedRule;
        groups.emplace_back(std::move(label),std::move(g));
    };
    if(profile==0)
    {
        for(int a=1;a<=3;++a)for(int t=0;t<3;++t)
            add("Stroke "+std::to_string(a)+" tempo"+std::to_string(60+40*t)+":",70,true,5,t,a,6,0,0,0);
        if(invalid)addZone(0,70,true); // duplicate full velocity range
    }
    else if(profile==1)
    {
        for(int c=0;c<7;++c)
        {
            add("Normal "+std::to_string(c),60,false,5,c,1,3,1,0,79);
            add("Muted "+std::to_string(c),60,false,5,c,1,3,1,80,127);
        }
        for(int c=7;c<13;++c)add("Tap "+std::to_string(c),60,false,5,c,1,0,1,0,60);
        addZone(-1,34,false);
        if(invalid)groups[0].second[92]=9;
    }
    else
    {
        add("Other drum",36,true,0,0,1,0,0,0,0);
        for(int a=1;a<=7;++a)
        {
            add((profile==2?"Fixture":"AnKit1")+std::string(":HH:o")+std::to_string(a)+(profile==2?":Pr":":Xy"),42,true,6,0,a,0,0,0,0);
            if(profile==3)
            {
                auto& b=groups.back().second;b.resize(120);b[3]=1;b[4]=4;b[74]=4;
                number(b,96,1200,false);
            }
            if(profile==4) // Similar names but uncorroborated group layout.
                groups.back().second[93]=5;
        }
        if(invalid)addZone(0,42,true); // overlaps the selectable cohort
    }
    for(int i=0;i<int(groups.size());++i)block(out,2,100+i,groups[i].first,groups[i].second,false,false);
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Two explicit CC1 banks or two full-range manual percussion variants.
inline Bytes makeKeyboardStrokeProfile(int profile,int invalid=0)
{
    Bytes out;
    block(out,0,-1,"Keyboard/stroke fixture",Bytes(40),false,false);
    number(out,12,64,false);
    const int count=profile==2?8:2;
    for(int i=0;i<count;++i)
    {
        auto z=zone(0,i,false,false);
        z[0]=profile==0?8:(profile==1?11:10);
        z[6]=profile==0?38:0;z[7]=127;z[9]=1;z[10]=127;
        if(invalid==1&&i==1)z[10]=126;
        if(invalid==3&&i==1)z[0]|=4;
        block(out,1,i,"Synthetic zone",z,false,false);
    }
    const std::array<std::string,4> speed{"sl","md","ft","sh"};
    for(int i=0;i<count;++i)
    {
        auto g=group(false,profile==0?0:6,profile==0?-1:0);g.resize(132);
        g[3]=profile==0?1:(profile==1?(i?64:0):4);
        g[5]=1;g[6]=127;g[85]=1;
        g[86]=profile==0&&i?80:0;g[87]=profile==0?(i?127:79):0;
        g[88]=0;g[89]=127;g[90]=profile==1?(i?15:0):(profile==2?i%4:0);
        g[91]=profile==1?(i?101:1):(profile==2?i/4+1:1);
        g[92]=profile==0?3:(profile==2?7:0);
        if(invalid==2&&i==1)g[93]=1;
        const std::string label=profile==0?(i?"Mute_GB":"GB_Main"):
            (profile==1?(i?"CajonBass:CajonBass3":"CajonBass:CajonBass"):
                std::string("Chimes:")+(i<4?"up_":"dn_")+speed[i%4]);
        block(out,2,i,label,g,false,false);
    }
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Explicit manual banks, synthetic only; no factory recordings.
inline Bytes makeIsolatedPercussionProfile(bool snaps=false,int invalid=0)
{
    Bytes out;
    block(out,0,-1,"Percussion fixture",Bytes(40),false,false);
    number(out,12,64,false);
    int zoneId=0;
    for(int i=0;i<(snaps?3:12);++i)
        for(int j=0;j<(snaps&&i==2?2:1);++j)
        {
            auto z=zone(0,i,false,false);
            z[0]=11;z[6]=0;z[7]=127;z[9]=1;z[10]=127;
            if(invalid==1&&i==1)z[10]=126;
            block(out,1,zoneId++,"Synthetic",z,false,false);
        }
    for(int i=0;i<(snaps?3:12);++i)
    {
        auto g=group(false,snaps?6:5,0);g.resize(132);
        g[3]=snaps?64:0;g[7]=snaps?0:231+5*(i%4);
        g[5]=1;g[6]=127;g[74]=g[75]=0;
        g[85]=1;g[86]=0;g[87]=snaps?127:0;g[88]=0;g[89]=127;
        g[90]=snaps?15:i%4;g[91]=snaps?i+1:i/4+1;g[92]=snaps?0:6;
        if(snaps){g[94]=128;g[95]=127;}
        if(invalid==2&&i==1)g[96]=1;
        const std::array<std::string,3> labels{"small","big","layered"},actions{"fwd","bwd","acc"};
        auto label=snaps?"Snaps:"+labels[i]:"ShakerStudio:"+actions[i/4]+std::to_string(60+30*(i%4));
        if(invalid==3&&i==1)label+=" unknown";
        block(out,2,i,label,g,false,false);
    }
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Synthetic named six-bank percussion definition with overlapping keys.
inline Bytes makeManualPerformanceBanks(int invalid=0)
{
    Bytes out;
    block(out,0,-1,invalid==3?"Unknown performance":"Cajon Performance.exs",Bytes(40),false,false);
    number(out,12,64,false);
    for(int i=0;i<6;++i)
    {
        auto z=zone(0,i,false,false);
        z[0]=11;z[6]=z[7]=z[1]=36+i%2;z[9]=1;z[10]=127;
        block(out,1,i,"Synthetic",z,false,false);
    }
    for(int i=0;i<6;++i)
    {
        auto g=group(false,6);g.resize(132);
        g[3]=64;g[7]=241;g[5]=1;g[6]=127;g[88]=0;g[89]=127;
        g[90]=15;g[91]=i+1;g[94]=128;g[95]=127;
        if(invalid==1&&i==1)g[96]=1;
        if(invalid==2&&i==1)g[73]=1;
        block(out,2,i,"Synthetic bank "+std::to_string(i),g,false,false);
    }
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Audited shape with entirely synthetic sample references and mappings.
inline Bytes makeEXS14Drum(int invalid=0)
{
    Bytes out;block(out,0,-1,"Synthetic drum",Bytes(40),false,false);number(out,12,64,false);
    int index=0;
    for(int groupId=0;groupId<19;++groupId)
        for(int v=1;v<=(groupId==18?89:87);++v)
        {
            auto z=zone(0,groupId,false,false);
            z[0]=11;z[1]=z[6]=z[7]=groupId==0?36:60;z[9]=z[10]=v;
            if(invalid==2&&groupId==1&&v==2)z[9]=z[10]=1;
            block(out,1,index++,"Synthetic",z,false,false);
        }
    for(int i=0;i<20;++i)
    {
        auto g=group(false,i==0||i==19?0:6);g.resize(120);
        g[3]=1;g[5]=1;g[6]=127;g[88]=0;g[89]=127;g[91]=1;
        number(g,96,1200,false);
        if(invalid==1&&i==1)g[100]=1;
        const auto label=(invalid==3?"Unknown:":"AnKit3:")+std::to_string(i);
        block(out,2,i,label,g,false,false);
    }
    auto start=out.size();block(out,3,0,"Long C4.wav",sample(false),false,false);number(out,start+12,0x20000,false);
    return out;
}
inline Bytes makeEXS14Keyboard(bool invalid=false)
{
    Bytes out;block(out,0,-1,"(null)",Bytes(80),false,false);number(out,12,0x10000040,false);
    const char* names[]={"Toy Piano Sus","Toy Piano Atk","Toy Piano Rel","Toy Piano Res"};
    int index=0;
    for(int g=0;g<4;++g)for(int n=0;n<58;++n)
    {
        auto z=zone(0,g,false,false);z.resize(136);
        z[1]=z[6]=z[7]=n;z[9]=1;z[10]=127;
        if(invalid&&g==0&&n==1)z[1]=z[6]=z[7]=0;
        block(out,1,index++, "Synthetic",z,false,false);
    }
    for(int i=0;i<4;++i)
    {
        auto g=group(false,0);g.resize(132);g[3]=64;g[5]=1;g[6]=127;
        g[7]=i==0?10:i==1?30:i==2?127:0;g[73]=i==2;g[88]=0;g[89]=127;
        g[94]=128;g[95]=127;
        block(out,2,i,names[i],g,false,false);
    }
    auto start=out.size();auto media=sample(false);media.resize(592);
    block(out,3,0,"Long C4.wav",media,false,false);number(out,start+12,0x20000,false);
    return out;
}
// Synthetic full-range percussion and vowel profiles; no vendor media.
inline Bytes makeFullRangeArticulations(bool choir=false,int invalid=0)
{
    Bytes out;
    block(out,0,-1,"Full-range fixture",Bytes(40),false,false);
    number(out,12,64,false);
    const int n=choir?4:2;
    for(int i=0;i<n;++i)
        for(int layer=0;layer<(choir?1:2);++layer)
        {
            auto z=zone(0,i,false,false);
            z[0]=choir?0:11;z[1]=60;z[6]=0;z[7]=127;z[80]=0;
            if(!choir){z[9]=layer?(invalid==1?63:64):1;z[10]=layer?127:63;}
            block(out,1,i*2+layer,"Synthetic",z,false,false);
        }
    const std::array<std::string,4> names{"Aa","Oo","Uu","Mm"};
    const std::array<int,4> ids{1,3,2,4},lo{0,10,64,118},hi{9,63,117,127};
    for(int i=0;i<n;++i)
    {
        auto g=group(false,6);g.resize(choir?124:132);
        g[5]=1;g[6]=127;g[85]=1;g[86]=choir?lo[i]:0;g[87]=choir?hi[i]:0;
        g[88]=0;g[89]=127;g[90]=0;g[91]=choir?ids[i]:2-i;
        if(invalid==2&&i==0)g[92]=7;
        if(choir&&invalid==1&&i==0)g[87]=10;
        block(out,2,i,choir?names[i]:"Synthetic stroke "+std::to_string(i),g,false,false);
    }
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
// Independent linked group chains: two separate note ranges, each with
// two takes. Editor object IDs deliberately differ from group ordinals.
inline Bytes makeLinkedRoundRobin(int invalid=0)
{
    Bytes out;
    block(out,0,-1,"Linked RR Fixture",Bytes(40),false,false);
    number(out,12,64,false);
    for(int i=0;i<4;++i)
    {
        auto z=zone(0,i,false,false);
        z[1]=z[6]=z[7]=static_cast<unsigned char>(i<2||invalid==3?48:60);
        z[9]=1;z[10]=(invalid==2&&i==1)?100:127;
        block(out,1,i,"Take "+std::to_string(i),z,false,false);
    }
    for(int i=0;i<4;++i)
    {
        auto g=group(false,2,(i%2==0)?-1:i-1);
        g.resize(124);g[3]=1;g[5]=0;g[6]=127;
        g[85]=g[86]=g[87]=g[88]=g[90]=0;g[89]=127;g[91]=1;
        if(invalid==1&&i==1)number(g,80,1,false);
        if(invalid==4&&i==3)number(g,80,0,false);
        block(out,2,40+i,"Sequence "+std::to_string(i),g,false,false);
    }
    auto start=out.size();
    block(out,3,0,"Long C4.wav",sample(false),false,false);
    number(out,start+12,0x00020000,false);
    return out;
}
inline Bytes makeEditedSnare(bool badReference=false)
{
    Bytes out;
    block(out,0,-1,"Edited snare fixture",Bytes(40),false,false);
    number(out,12,576,false);
    auto z=zone(0,badReference?2:0,false,false);
    z.resize(128);z[0]=11;z[1]=z[6]=z[7]=38;z[9]=1;z[10]=127;
    auto start=out.size();block(out,1,0,"Snare",z,false,false);
    number(out,start+12,0x80000000u,false);
    auto g=group(false,0);g.resize(120);g[5]=1;g[6]=127;
    g[85]=g[86]=g[87]=g[88]=g[90]=0;g[89]=127;
    start=out.size();block(out,2,1,"Snare group",g,false,false);
    number(out,start+12,0x20000000u,false);
    auto media=sample(false);media.resize(592);
    start=out.size();block(out,3,0,"Long C4.wav",media,false,false);
    number(out,start+12,0x20020000u,false);
    return out;
}
// Synthetic sizes and shared-tail geometry exercise the exact audited profiles.
inline Bytes makeEXS16Erhu(bool invalid=false)
{
    Bytes out;block(out,0,-1,"Erhu.exs",Bytes(40),false,false);number(out,12,64,false);
    int id=0;
    for(int c=0;c<507;++c)
    {
        const int count=c<320?7:6, tailEnd=71000+c*100;
        for(int j=0;j<count;++j)
        {
            auto z=zone(0,c%88,false,true);z.resize(136);z[0]=72;z[33]=1;z[34]=0;
            z[1]=z[6]=z[7]=30+c/88;z[9]=1+j*127/count;z[10]=(j+1)*127/count;
            const int end=12000+j*200,tailStart=tailEnd-1000-j*10;
            number(z,12,end-150,false);number(z,16,end,false);
            number(z,20,end+100+j*10,false);number(z,24,end+600+j*10+(invalid&&c==0&&j==1?1:0),false);
            number(z,28,0,false);number(z,116,tailStart,false);number(z,120,tailEnd,false);
            block(out,1,id++,"Synthetic split",z,false,false);
        }
    }
    // 3362 split regions, plus independent unlooped note ranges.
    while(id<6083)
    {
        int k=id-3362;auto z=zone(0,k%88,false,false);z.resize(136);z[0]=73;
        z[1]=z[6]=z[7]=50+k/88;z[9]=1;z[10]=127;
        block(out,1,id++,"Synthetic attack",z,false,false);
    }
    for(int i=0;i<88;++i)
    {
        auto g=group(false,5);g.resize(132);g[3]=64;g[5]=1;g[6]=127;g[88]=0;g[89]=127;
        g[92]=6;g[94]=128;g[95]=127;
        block(out,2,i,i==0?"Sus D synthetic":"Synthetic group "+std::to_string(i),g,false,false);
    }
    auto start=out.size();block(out,3,0,"Erhu_consolidated.caf",sample(false,"Erhu_consolidated.caf"),false,false);
    number(out,start+12,0x20000,false);return out;
}
inline Bytes makeEXS16Bluebird(bool invalid=false)
{
    Bytes out;block(out,0,-1,"Bluebird Kit.exs",Bytes(40),false,false);number(out,12,64,false);
    int id=0,active=0;
    for(int g=0;g<20;++g)
    {
        if(g==16)continue;
        const int count=89+(active++<12?1:0),key=(g>=8&&g<=14)?46:20+g;
        for(int j=0;j<count;++j)
        {
            auto z=zone(0,g,false,false);z[0]=11;z[1]=z[6]=z[7]=key;
            const int top=g==13?98:127,div=g==13?count-1:count;
            z[9]=j*top/div+1;z[10]=(j+1)*top/div;
            if(g==13&&j==count-1){z[9]=99;z[10]=127;}
            block(out,1,id++,"Synthetic layer",z,false,false);
        }
    }
    for(int j=0;j<2;++j)
    {
        auto z=zone(-1,13,false,false);z[0]=11;z[1]=z[6]=z[7]=46;
        z[9]=j?127:101;z[10]=j?127:126;
        if(invalid&&j==0)z[9]=1;
        block(out,1,id++,"Synthetic unlinked layer",z,false,false);
    }
    for(int i=0;i<20;++i)
    {
        const bool hat=i>=8&&i<=14;
        auto g=group(false,hat?6:0);g.resize(140);g[3]=1;g[5]=1;g[6]=127;g[88]=0;g[89]=127;
        g[91]=hat?i-7:1;number(g,96,1200,false);
        block(out,2,i,hat?"AnKit1:HH:o"+std::to_string(i-7)+":Sm":"AnKit1:Synthetic"+std::to_string(i),g,false,false);
    }
    for(int i=0;i<6;++i){auto start=out.size();block(out,3,0,"Synthetic.wav",sample(false),false,false);number(out,start+12,0x20000,false);}
    return out;
}
inline void write(const std::filesystem::path& path,const Bytes& data)
{
    std::ofstream stream(path,std::ios::binary);
    if(!stream.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size())))
        throw std::runtime_error("Cannot create EXS fixture");
}
}

