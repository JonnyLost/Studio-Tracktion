// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <tuple>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace studio::exs
{
// Binary EXS24 field layout cross-checked against public reverse-engineering
// references (see docs/exs24-importer.md). No third-party parser dependency.
using Bytes = std::vector<unsigned char>;
struct Source
{
    std::string name, directory, filename;
    int frames=0, rate=0, channels=0;
};
struct Group
{
    std::string name;
    int volume=0, pan=0, soft=1, hard=127, low=0, high=127;
    int condition=0, key=0, controller=0, ccLow=0, ccHigh=127, channel=0, sequence=-1, articulationId=0;
    int polyphony=0;
    int extendedRule=-1, nativeSelector=-1, nativePercussionNote=-1;
    int rrChain=-1, rrPosition=-1, rrLength=0;
    bool simpleRoundRobin=false;
    bool stereoKitOpenness=false; // Audited older stereo-kit group layout.
    bool simpleArticulation=false; // Audited condition-6 layout with no secondary rule.
    bool simpleGuitarCC=false, manualStroke=false, manualChime=false;
    bool isolatedTempo=false, isolatedStroke=false;
    int sourceSelection=0, sourceGroupFlags=0, sourceRule=0;
    bool manualBankLayout=false, classicDrumLayout=false;
    bool manual15Edited=false;
    bool exs16Bluebird=false;
    bool manual14Drum=false, manual14World=false, manual14Shaker=false, manual14Liverpool=false, manual14Keyboard=false;
    bool extendedOnly=false; // No other unresolved group condition was found.

    std::array<int,4> envelopeOffset{}; // attack/decay/release milliseconds, sustain percentage points
    bool mute=false, release=false, unsupported=false;
};
struct Region
{
    std::string name;
    int source=-1, group=-1, root=60, low=0, high=127, soft=1, hard=127;
    int start=0, end=0, loopStart=0, loopEnd=0, crossfadeMs=0, fine=0, coarse=0, gain=0, pan=0;
    bool pitch=true, oneShot=false, loop=false, releaseTail=false, equalPower=false, unsupported=false;
    bool reverse=false, pingPong=false, inactive=false;
    bool emptyEndLoop=false, splitCandidate=false, oneShotLoopCandidate=false;
    int tailStart=0,tailEnd=0; // physical second segment, loop normalized after reference audit
    
    int fadeInLow=0, fadeInHigh=0, fadeOutLow=127, fadeOutHigh=127;
};
struct Amplitude
{
    bool gainKnown=false, envelopeKnown=false, velocityKnown=false;
    float gainDb=-6, attack=0.005f, decay=0.12f, sustain=1, release=0.12f, hold=0, velocity=100;
};
struct Document
{
    std::string name;
    std::map<int,Source> samples;
    std::map<int,Group> groups;
    std::vector<Region> regions;
    std::set<std::string> warnings;
    Amplitude amplitude;
    int velocityCrossfade=0, ungroupedSelector=-1;
    std::map<int,int> articulationSwitches; // Source articulation ID -> assigned native MIDI note.
};
// EXS17: exact, locally audited factory-file revisions. Scope corrections to
// the instrument, recording directory, source metadata and observed header.
// Other lengths, formats, trim rules and unrelated names remain blocked.
struct AuditedDrumRevision
{
    const char* definition;
    const char* instrument;
    const char* directory;
    const char* filename;
    int sourceFrames, authoredEnd, actualFrames, channels;
};
inline constexpr std::array<AuditedDrumRevision,17> auditedDrumRevisions {{
    {"Battle Blocks.exs","Battle Blocks","Battle Blocks Kit","Shaker 2 - Battle Blocks.aif",22280,30774,22280,2},
    {"Clicks and Sticks Kit.exs","Clicks and Sticks Kit","Clicks and Sticks Kit","Tom High - Clicks and Sticks.aif",13782,13782,22050,2},
    {"Dark Magic.exs","Dark Magic","Dark Magic","Kick 2 - Dark Magic.aif",6110,6110,4007,2},
    {"Dark Magic.exs","Dark Magic","Dark Magic","Rim - Dark Magic.aif",5167,5167,2955,2},
    {"Dark Magic.exs","Dark Magic","Dark Magic","Snare 2 - Dark Magic.aif",15472,15472,11652,2},
    {"Dark Magic.exs","Dark Magic","Dark Magic","Shaker 1 - Dark Magic.aif",10606,10606,5145,2},
    {"Dark Magic.exs","Dark Magic","Dark Magic","Hi-Hat 2 - Dark Magic.aif",19293,19293,9722,2},
    {"Doing Science.exs","Doing Science","Doing Science","Kick 3 Sub - Doing Science.aif",132300,176400,132300,1},
    {"Hardwired.exs","Hardwired","Hardwired","Snare 2 - Hardwired.aif",12854,12854,17448,2},
    {"Hardwired.exs","Hardwired","Hardwired","Hi-Hat 2 - Hardwired.aif",9224,9224,5318,2},
    {"Heavy Industry.exs","Heavy Industry","Heavy Industry","Shaker - Heavy Industry.aif",8828,8828,7235,2},
    {"Heavy Industry.exs","Heavy Industry","Heavy Industry","Hi-Hat 2 - Heavy Industry.aif",19293,19293,10296,2},
    {"Heavy Industry.exs","Heavy Industry","Heavy Industry","Kick 2 - Heavy Industry.aif",6110,6110,4053,2},
    {"Knick Knack Kit.exs","Knick Knack Kit.exs","Knick Knack Kit","PercFX_3_KnickKnack.aif",48917,48917,50837,2},
    {"Modern Chiptune.exs","Modern Chiptune","Modern Chiptune Kit","Shaker 1 - Modern Chiptune.aif",19475,23887,19475,2},
    {"Old School 8-Bit.exs","Old School 8-Bit","Old School 8-Bit Kit","Shaker 1 - Old School 8-Bit.aif",5069,9884,5069,2},
    {"Radium Strobe.exs","Radium Strobe","Radium Strobe","Snare 2 - Radium Strobe.aif",19986,19986,9853,2}
}};
inline int auditedDrumEnd(const std::string& definition,const std::string& instrument,
                          const std::string& directory,const std::string& filename,
                          const Source& source,const Region& region,int actualFrames,
                          double actualRate,int actualChannels)
{
    if(region.start!=0||region.loop||region.reverse||region.pingPong||
       region.tailStart!=0||region.tailEnd!=0||region.unsupported||
       source.rate!=44100||actualRate!=44100||source.channels!=actualChannels)return 0;
    for(const auto& r:auditedDrumRevisions)
        if(definition==r.definition&&instrument==r.instrument&&directory==r.directory&&
           filename==r.filename&&source.filename==r.filename&&source.frames==r.sourceFrames&&
           region.end==r.authoredEnd&&actualFrames==r.actualFrames&&actualChannels==r.channels)
            return actualFrames;
    return 0;
}
inline bool auditedCompactPiano(const std::string& definition,const Document& source)
{
    return definition=="Yamaha Grand Piano.exs"&&source.name=="PLANET 3 PIANO"&&
           source.regions.size()==688&&source.samples.size()==477&&source.groups.size()==8;
}

class Parser
{
public:
    static Document parse(const Bytes& data,int limit=128)
    {
        if(data.size()<84 || data.size()>32u*1024u*1024u || limit<1) fail("EXS file size or region limit invalid");
        Document out;
        bool instrument=false;
        const bool appleFactory=isAppleFactory(data);
        int blocks=0;
        std::set<int> ids;
        std::set<Bytes> appleZeroZoneBodies;
        bool appleZeroZoneProfile=true;
        for(std::size_t p=0;p<data.size();)
        {
            if(++blocks>65536 || data.size()-p<84) fail("Truncated or excessive EXS blocks");
            const auto magic=std::string(data.begin()+p+16,data.begin()+p+20);
            const bool big=magic=="SOBT"||magic=="SOBJ";
            if(!big && magic!="TBOS" && magic!="JBOS") fail("Unsupported EXS block magic");
            // The marker is a version word with the object type in the high
            // byte on little endian files, or the final byte on legacy files.
            const auto a=data[p],b=data[p+1],c=data[p+2],d=data[p+3];
            if(!((!big && a==1 && b==1 && c==0) ||
                 (big && ((a==0&&b==1&&c==0)||(a==1&&b==1&&c==0)))))
                fail("Unrecognized EXS binary marker");
            const int type=d&15;
            if(d&0x30) fail("Unknown EXS block flags");
            auto length=u32(data,p+4,big);
            if(d&0x80) length &= 0x7fffu;
            if(length>data.size()-p-84) fail("EXS block exceeds file length");
            const int id=signed32(u32(data,p+8,big));
            const std::string name=string(data,p+20,64);
            const auto begin=p+84;
            const Bytes body(data.begin()+begin,data.begin()+begin+length);
            const auto field=[&](std::size_t pos){return u32(body,pos,big);};
            const auto require=[&](std::size_t size){if(body.size()<size)fail("Truncated EXS object");};
            if(type==0)
            {
                if(instrument||p!=0) fail("Invalid EXS instrument header order");
                instrument=true;out.name=name;
            }
            else if(!instrument) fail("Missing EXS instrument header");
            else if(type==1)
            {
                require(96);
                // Modern Apple 148-byte zones may use zero as an unset editor ID.
                // They have no incoming zone-ID links; regions retain their file order.
                // Only accept repeated zero IDs in the audited ordinal format with
                // distinct zone bodies. Legacy IDs and nonzero duplicates stay strict.
                const bool repeated=!ids.insert(id).second;
                if(id==0)
                {
                    const auto headerFlags=u32(data,p+12,big);
                    appleZeroZoneProfile=appleZeroZoneProfile && appleFactory && magic=="TBOS"
                        && body.size()==148 && (headerFlags==0||headerFlags==1||headerFlags==2049);
                    if(appleZeroZoneProfile && !appleZeroZoneBodies.insert(body).second)
                        fail("Duplicate Apple zone body");
                }
                if(id<0||(repeated&&!(id==0&&appleZeroZoneProfile)))fail("Duplicate/invalid EXS zone ID");
                if(static_cast<int>(out.regions.size())>=limit)fail("EXS exceeds Studio zone limit; no partial import");
                Region r;
                r.name=name;r.root=body[1];r.fine=signed8(body[2]);r.pan=signed8(body[3]);r.gain=signed8(body[4]);
                r.low=body[6];r.high=body[7];
                const auto flags=body[0],loopFlags=body[33];
                r.pitch=(flags&2)==0;r.oneShot=(flags&1)!=0;r.loop=(loopFlags&1)!=0;
                r.releaseTail=(loopFlags&4)!=0;r.equalPower=(loopFlags&2)!=0;
                if(flags&8){r.soft=std::max(1,int(body[9]));r.hard=body[10];}
                // MIDI note-on velocity zero is note-off, never a playable region.
                r.inactive=appleFactory && out.name=="(null)" && body.size()==136 && id==361
                    && (flags&8) && body[9]==0 && body[10]==0;
                if(r.inactive)r.soft=r.hard=1;
                r.start=frame(field(12));r.end=frame(field(16));
                if(r.loop)
                {
                    r.loopStart=frame(field(20));r.loopEnd=frame(field(24));r.crossfadeMs=frame(field(28));
                    // Some Apple files mark an empty loop exactly at the recorded end.
                    // Only resolve after independent source metadata validation below.
                    r.emptyEndLoop=appleFactory && r.end>r.start && r.loopStart==r.end && r.loopEnd==r.end && body[34]==0;
                    if(!r.emptyEndLoop&&(r.loopEnd-r.loopStart<2||r.loopStart<r.start||(r.end&&r.loopEnd>r.end)))
                    {
                        if(!appleFactory) fail("Invalid EXS forward loop bounds");
                        if((((body.size()==128||body.size()==148)&&flags==0) ||
                            (out.name=="Erhu.exs"&&body.size()==136&&flags==72))&&r.end>r.start&&r.loopStart>=r.end
                            &&r.loopEnd-r.loopStart>=2&&loopFlags==1&&body[34]==0&&body[77]==0&&body[79]==0)
                        {
                            r.tailStart=frame(field(116));r.tailEnd=frame(field(120));
                            r.splitCandidate=r.tailEnd>r.tailStart&&
                                (r.tailStart>=r.end||r.tailEnd<=r.start);
                        }
                        if(!r.splitCandidate)
                        {r.unsupported=true;out.warnings.insert("Apple extended loop/trim bounds unresolved; affected regions omitted");}
                    }
                }
                r.coarse=signed8(body[80]);r.group=signed32(field(88));r.source=signed32(field(92));
                if(r.root>127||r.low>r.high||r.high>127||r.soft>r.hard||r.hard>127||
                   (r.end&&r.start>=r.end)||r.group< -1||r.source< -1)
                    fail("Invalid EXS zone mapping");
                r.oneShotLoopCandidate=appleFactory && flags==9 && loopFlags==1 && body[34]==0 && r.loop && r.oneShot && !r.unsupported && !r.emptyEndLoop;
                // Only Apple ordinal files with valid trims can opt into the native modes.
                r.reverse=appleFactory && (out.name=="Deep End Kit"||out.name=="Muted Clank Keys"||out.name=="Pop Producer Keys") && (flags&4) && !r.loop && r.end>r.start;
                r.pingPong=appleFactory && (out.name=="Dreamy Smooth Vox"||out.name=="Washington Street Credit Synth") && r.loop && body[34]==2 && !(flags&4) && !r.oneShot
                    && !r.splitCandidate && r.loopStart>=r.start && r.loopEnd<=r.end && r.loopEnd-r.loopStart>=2;
                if(r.pingPong&&r.crossfadeMs)
                {r.crossfadeMs=0;out.warnings.insert("Alternating loop direction retained; source loop crossfade not reproduced");}
                if(((flags&4)&&!r.reverse)||(r.loop&&body[34]!=0&&!r.pingPong)||(r.oneShot&&r.loop))
                {r.unsupported=true;out.warnings.insert("Reverse, non-forward or one-shot loop region omitted");}
                if(flags&64)out.warnings.insert("Zone output assignment not converted");
                if(body[77]!=0)out.warnings.insert("Flex playback parameters not converted");
                if(r.loop&&(body[32]!=0||body[79]!=0))out.warnings.insert("Loop or tail tuning not converted");
                if(r.equalPower&&r.crossfadeMs)out.warnings.insert("Equal-power loop crossfade approximated by native linear fade");
                if(body.size()>96)out.warnings.insert("Extended zone parameters not fully converted");
                out.regions.push_back(std::move(r));
            }
            else if(type==2)
            {
                require(76);
                const int groupIndex=appleFactory?static_cast<int>(out.groups.size()):id;
                if(id<0||out.groups.count(groupIndex))fail("Duplicate/invalid EXS group ID");
                Group g;g.name=name;g.volume=signed8(body[0]);g.pan=signed8(body[1]);
                g.mute=(body[3]&16)!=0;g.release=body[73]!=0;
                g.soft=std::max(1,int(body[5]));g.hard=body[6];
                if(g.soft>g.hard||g.hard>127)fail("Invalid EXS group velocity range");
                g.polyphony=body[2];
                if(g.polyphony>128){g.polyphony=128;out.warnings.insert("Group voice limit capped at 128 native voices");}
                if(body[4]!=0)out.warnings.insert("Exclusive/choke groups not converted");
                if(body[7]!=0||(body[3]&128))
                {g.unsupported=true;out.warnings.insert("Random/fixed sample selection group omitted");}
                if(g.release&&(body[3]&64))out.warnings.insert("Release-trigger decay approximated by native release playback");
                if((body[32]!=128||body[35]!=128)&&!(appleFactory&&body[32]==0&&body[35]==0))
                    out.warnings.insert("Group velocity/key crossfades not converted");
                if(appleFactory)
                {
                    const std::array<int,4> offset{signed32(field(56)),signed32(field(60)),signed32(field(64)),signed32(field(68))};
                    if(offset[0]>=-9999&&offset[0]<=9999&&offset[1]>=-9999&&offset[1]<=9999
                        &&offset[2]>=-50&&offset[2]<=50&&offset[3]>=-9999&&offset[3]<=9999)
                        g.envelopeOffset=offset;
                    else out.warnings.insert("Group envelope offsets outside documented bounds; native base retained");
                }
                g.key=body[75];
                if(body.size()>76)
                {
                    require(92);
                    g.sequence=signed32(field(80));g.condition=body[84];
                    g.controller=body[85];g.ccLow=body[86];g.ccHigh=body[87];
                    g.low=body[88];g.high=body[89];g.channel=body[90];g.articulationId=body[91];
                    // Zero/zero is an unset range in older group records.
                    if(g.low==0&&g.high==0)g.high=127;
                    if(g.low>g.high||g.high>127)fail("Invalid EXS group key range");
                }
                g.sourceSelection=body[7];g.sourceGroupFlags=body[3];
                g.sourceRule=body.size()>92?body[92]:0;
                if(appleFactory && (body.size()==120||body.size()==132||body.size()==140) &&
                    !g.release&&!g.mute && (g.condition==0||g.condition==2||g.condition==5||g.condition==6) &&
                    (body[3]==0||body[3]==1||body[3]==4||body[3]==64||body[3]==65) &&
                    (body[7]==0||body[7]==129||body[7]==224||body[7]==226||body[7]==228||
                     body[7]==231||body[7]==236||body[7]==241||body[7]==246) &&
                    (g.sourceRule==0||g.sourceRule==2||g.sourceRule==6||g.sourceRule==7) &&
                    body[93]==0 && ((body[94]==0&&body[95]==0)||(body[94]==128&&body[95]==127)) &&
                    std::all_of(body.begin()+96,body.begin()+std::min<std::size_t>(132,body.size()),[](unsigned char v){return v==0;}))
                    g.manualBankLayout=true;
                if(appleFactory && body.size()==124 && g.condition==0 && body[7]==0 &&
                    body[3]==129&&!g.release&&!g.mute &&
                    std::all_of(body.begin()+92,body.end(),[](unsigned char v){return v==0;}))
                    g.classicDrumLayout=true;
                if(appleFactory && g.condition==2 && (body.size()==120||body.size()==124||body.size()==132) &&
                   (body[3]==0||body[3]==1) && body[7]==0 && !g.release &&
                   g.channel==0 && g.controller<=1 && g.ccLow==0 && g.ccHigh==0 &&
                   std::all_of(body.begin()+92,body.end(),[](unsigned char v){return v==0;}))
                    g.simpleRoundRobin=true;
                // Older stereo kit openness banks have a 120-byte group
                // layout, no secondary selector, and the same static 1200
                // field for every bank. Treat only the corroborated layout
                // as eligible for the seven-position CC4 profile.
                if(appleFactory && g.condition==6 && g.articulationId>=1 && g.articulationId<=7 &&
                   body.size()==120 && body[3]==1 && body[7]==0 && !g.release &&
                   g.sequence==-1 && g.channel==0 && g.controller==0 && g.ccLow==0 && g.ccHigh==0 &&
                   field(92)==0 && field(96)==1200 &&
                   std::all_of(body.begin()+100,body.end(),[](unsigned char v){return v==0;}))
                    g.stereoKitOpenness=true;
                if(appleFactory && g.condition==6 && g.articulationId>0 &&
                   (body.size()==124||body.size()==132) && (body[3]==0||body[3]==1) &&
                   body[7]==0 && !g.release && g.channel==0 &&
                   std::all_of(body.begin()+92,body.end(),[](unsigned char v){return v==0;}))
                    g.simpleArticulation=true;
                // Corroborated two-bank keyboard guitar layout. Rule 3 carries
                // the same CC1 ranges as native condition 3, no other selector.
                if(appleFactory && body.size()==132 && body[3]==1 && body[7]==0
                    && !g.release && g.condition==0 && g.sequence==-1
                    && g.channel==0 && g.articulationId==1 && g.controller==1
                    && body[92]==3 && std::all_of(body.begin()+93,body.end(),[](unsigned char v){return v==0;}))
                    g.simpleGuitarCC=true;
                // Named Cajon stroke variants use an isolated full-key-range
                // bank (including the performance variant with selector 15).
                // Chime direction/speed banks have another explicit layout.
                if(appleFactory && body.size()==132 && body[7]==0 && !g.release
                    && g.condition==6 && g.controller==1 && g.ccLow==0 && g.ccHigh==0
                    && g.low==0 && g.high==127 && g.soft==1 && g.hard==127
                    && (g.sequence==0||g.sequence==-1))
                {
                    const auto zeroTail=std::all_of(body.begin()+93,body.end(),[](unsigned char v){return v==0;});
                    g.manualStroke=body[92]==0 && zeroTail &&
                        ((body[3]==0 && g.channel==0)||(body[3]==64 && g.channel==15));
                    g.manualChime=body[92]==7 && zeroTail && body[3]==4 &&
                        g.channel<=3 && (g.articulationId==1||g.articulationId==2);
                }
                // EXS12: bounded source layouts for explicit manual stroke
                // banks; the source's automatic selector is not emulated.
                if(appleFactory && body.size()==132 && !g.release && !g.mute
                    && g.controller==1 && g.ccLow==0 && g.low==0 && g.high==127
                    && g.soft==1 && g.hard==127 && body[74]==0 && body[75]==0)
                {
                    const bool plain=body[3]==0 && g.ccHigh==0 &&
                        std::all_of(body.begin()+93,body.end(),[](unsigned char v){return v==0;});
                    const bool extended=body[3]==64 && g.ccHigh==127 && body[93]==0
                        && body[94]==128 && body[95]==127 &&
                        std::all_of(body.begin()+96,body.end(),[](unsigned char v){return v==0;});
                    g.sourceSelection=body[7];g.sourceGroupFlags=body[3];
                    g.isolatedTempo=(plain||extended) && g.condition==5 && body[92]==6
                        && g.sequence==0 && g.channel<=3 && g.articulationId>=1 && g.articulationId<=3
                        && body[7]>=226 && body[7]<=246;
                    g.isolatedStroke=(plain||extended) && g.condition==6 && body[92]==0
                        && (g.sequence==0||g.sequence==-1) && ((plain&&g.channel==0)||(extended&&g.channel==15));
                }
                // EXS14: audited raw layouts for manual bank recovery.
                if(appleFactory && body.size()>=120 && !g.mute)
                {
                    const auto zero=[&](std::size_t a,std::size_t b){
                        return std::all_of(body.begin()+a,body.begin()+b,[](unsigned char v){return v==0;});};
                    const bool plainTail=body[93]==0&&((body[94]==0&&body[95]==0)||(body[94]==128&&body[95]==127));
                    g.exs16Bluebird=body.size()==140 && body[3]==1 && body[7]==0 && !g.release &&
                        (g.condition==0||g.condition==6) && body[92]==0 && plainTail && zero(98,132) &&
                        (field(96)==800||field(96)==1200||field(96)==2400);
                    g.manual14Drum=(body.size()==120||body.size()==132||body.size()==140)
                        && !g.release && (body[3]==1||body[3]==64||body[3]==65)
                        && (body[7]==0||body[7]==246) && (g.condition==0||g.condition==6)
                        && body[92]==0 && plainTail && zero(98,std::min<std::size_t>(132,body.size()))
                        && (field(96)==800||field(96)==1200||field(96)==1600||field(96)==2400||field(96)==9600);
                    g.manual15Edited=body.size()==132 && (body[3]==64||body[3]==68) && body[7]==0
                        && (g.condition==2||g.condition==5||g.condition==6)
                        && (body[92]==0||body[92]==5||body[92]==6) && plainTail &&
                        (zero(96,132)||((body[3]==68||body[3]==64) && g.condition==6 &&
                        (body[96]==0||body[96]==70||body[96]==89)&&zero(97,124)&&
                        (body[124]==0||body[124]==90||body[124]==20)&&zero(125,132)));
                    g.manual14World=body.size()==132 && !g.release
                        && (body[3]==2||body[3]==64||body[3]==66||body[3]==96)
                        && body[7]==0 && (g.condition==2||g.condition==5||g.condition==6)
                        && (body[92]==0||body[92]==5||body[92]==6)
                        && (body[93]==0||body[93]==6)
                        && ((body[94]==0&&body[95]==0)||(body[94]==128&&body[95]==127)) && zero(96,132);
                    g.manual14Shaker=body.size()==132 && (body[3]==0||body[3]==1||body[3]==4||body[3]==64)
                        && (body[7]==216||body[7]==231||body[7]==236) && (g.condition==0||g.condition==5)
                        && (body[92]==0||body[92]==6) && plainTail && zero(96,132);
                    g.manual14Keyboard=body.size()==132 && body[3]==64 && g.condition==0 &&
                        (body[7]==0||body[7]==10||body[7]==30||body[7]==127)&&body[92]==0&&plainTail&&zero(96,132);
                    g.manual14Liverpool=body.size()==120 && body[3]==1 && body[7]==0 && !g.release
                        && g.condition==3 && g.controller==1 && body[92]==2 && zero(93,120);
                    if(out.name=="Cory's Rose Kit" && body.size()==140 && g.condition==2
                        && g.name.rfind("Clap RR",0)==0 && body[3]==1 && body[7]==0 && !g.release && zero(92,132))
                        g.simpleRoundRobin=true;
                }
                if(appleFactory && (g.condition==5 || (body.size()>92 && body[92]!=0)))
                {
                    g.extendedRule=body.size()>92?body[92]:-1;
                    g.extendedOnly=!g.unsupported&&g.condition==5&&body.size()>92&&
                        std::all_of(body.begin()+93,body.end(),[](unsigned char v){return v==0;});
                    g.unsupported=true;
                    out.warnings.insert("Apple extended or combined group condition unresolved; affected regions omitted");
                }
                else if(g.condition==1)
                {if(g.key>127)fail("Invalid EXS switch key");out.warnings.insert("Note-enabled groups use Studio's latched keyswitch behavior");}
                else if(g.condition==3)
                {if(g.controller>=120||g.ccLow>g.ccHigh||g.ccHigh>127)fail("Invalid EXS controller range");}
                else if(g.condition==5)
                {if(g.channel<1||g.channel>16)fail("Invalid EXS MIDI channel");}
                else if(g.condition!=0&&g.condition!=2&&!(appleFactory&&g.condition==6&&g.articulationId>0))
                {g.unsupported=true;out.warnings.insert("Unsupported bend, tempo or articulation-ID group omitted");}
                if(g.condition==2 && g.sequence < -1)fail("Invalid EXS round-robin index");
                out.groups.emplace(groupIndex,std::move(g));
            }
            else if(type==3)
            {
                require(336);
                const int sampleIndex=appleFactory?static_cast<int>(out.samples.size()):id;
                if(id<0||out.samples.count(sampleIndex))fail("Duplicate/invalid EXS sample ID");
                if(appleFactory && (u32(data,p+12,big)&0x00020000u)==0)
                    fail("Unrecognized Apple sample reference layout");
                Source s;s.name=name;s.frames=frame(field(4));s.rate=frame(field(8));s.channels=frame(field(16));
                s.directory=string(body,80,256);
                if(body.size()>=592)s.filename=string(body,336,256);
                if(s.filename.empty())s.filename=name;
                if(s.filename.empty())fail("EXS sample has no filename");
                out.samples.emplace(sampleIndex,std::move(s));
            }
            else if(type==4)
            {
                if(appleFactory) readAmplitude(body,big,out);
                else out.warnings.insert("Instrument-wide EXS synthesis parameters not converted");
            }
            else out.warnings.insert("Unrecognized or extended EXS block type "+std::to_string(type)+" not converted");
            p=begin+length;
        }
        if(!instrument||out.regions.empty()||out.samples.empty())fail("No supported EXS binary zones/sample references");
        // Apple factory files use block order; legacy EXS uses explicit object IDs.
        // Reject missing references in either layout.
        for(auto& r:out.regions)
        {
            if((r.reverse||r.pingPong) && (r.source<0||!out.samples.count(r.source)||out.samples.at(r.source).frames<r.end))
                {r.unsupported=true;r.reverse=r.pingPong=false;out.warnings.insert("Directional playback requires verified source trim");}
            if(r.source>=0&&!out.samples.count(r.source))fail("EXS zone references missing sample object");
            if(r.group>=0&&!out.groups.count(r.group))fail("EXS zone references missing group object");
            if(r.emptyEndLoop)
            {
                if(r.source>=0&&out.samples.at(r.source).frames>=r.end&&!r.oneShot)
                {
                    r.loop=false;r.releaseTail=false;r.loopStart=0;r.loopEnd=0;r.crossfadeMs=0;
                    out.warnings.insert("Empty loop at verified trim end treated as unlooped playback");
                }
                else {r.unsupported=true;out.warnings.insert("Empty loop without matching source length omitted");}
            }
        }
        if(appleFactory)
        {
            resolveSplitTails(out);
            resolveBluebird(out);
            resolvePerformanceProfiles(out);
            resolveKeyboardAndStrokeProfiles(out);
            resolveIsolatedPercussionBanks(out);
            resolveConsolidatedBanks(out);
            resolveRemainingBanks(out);
            resolveLargeBank(out);
            if(std::any_of(out.regions.begin(),out.regions.end(),[](const Region& r){return r.inactive;}))
                fail("Unverified velocity-zero-only region");
            if(out.regions.size()==24 && out.name=="Absolute Zero")
            {
                const auto empty=[](const Region& r){return r.source==-1 && r.start==0 && r.end==0 && !r.loop;};
                if(std::count_if(out.regions.begin(),out.regions.end(),empty)==1)
                {
                    std::erase_if(out.regions,empty);
                    out.warnings.insert("Explicit empty source-less pad left silent");
                }
            }
            resolveHiHatProfile(out);
            resolveFullRangeArticulationProfiles(out);
            assignArticulations(out);
            if(out.amplitude.envelopeKnown)
            {
                for(const auto& [id,g]:out.groups)
                    if(g.envelopeOffset!=std::array<int,4>{})
                    {out.warnings.insert("Group amplitude offsets applied in milliseconds / percentage points; curve approximated");break;}
            }
            else for(auto& [id,g]:out.groups)
                if(g.envelopeOffset!=std::array<int,4>{})
                {g.envelopeOffset={};out.warnings.insert("Group envelope offsets not applied without source base envelope");}
            applyVelocityCrossfades(out);
            resolveMarimbaChains(out);
            resolveIndependentRoundRobin(out);
        }
        return out;
    }
private:
    // The audited marimba stores two later takes as a mutual link.
    // Names, three dynamic bands and identical note ranges corroborate a
    // three-take sequence. Normalize only those complete chains.
    static void resolveMarimbaChains(Document& out)
    {
        if(out.name!="Instrument #4692"||out.groups.size()!=9||out.regions.size()!=162)return;
        std::map<std::string,std::array<int,3>> bands;
        for(const auto& band:{"p","mf","f"})bands.emplace(band,std::array<int,3>{-1,-1,-1});
        for(const auto& [id,g]:out.groups)
        {
            if(!g.simpleRoundRobin||g.unsupported||g.condition!=2||g.release||g.mute)return;
            for(auto& [band,ids]:bands)for(int n=0;n<3;++n)
                if(g.name=="Marimba "+band+" "+std::to_string(n+1))ids[n]=id;
        }
        for(const auto& [band,ids]:bands)
        {
            if(std::find(ids.begin(),ids.end(),-1)!=ids.end())return;
            const auto& a=out.groups.at(ids[0]);const auto& b=out.groups.at(ids[1]);const auto& c=out.groups.at(ids[2]);
            if(a.sequence!=-1||b.sequence!=ids[2]||c.sequence!=ids[1]||
                a.soft!=b.soft||a.soft!=c.soft||a.hard!=b.hard||a.hard!=c.hard)return;
            std::array<std::set<std::tuple<int,int,int,int>>,3> maps;
            for(const auto& r:out.regions)for(int n=0;n<3;++n)if(r.group==ids[n])
                if(r.unsupported||r.source<0||!r.pitch||!maps[n].emplace(r.low,r.high,r.soft,r.hard).second)return;
            if(maps[0].size()!=18||maps[0]!=maps[1]||maps[0]!=maps[2])return;
        }
        for(const auto& [band,ids]:bands)
        {
            out.groups.at(ids[1]).sequence=ids[0];
            out.groups.at(ids[2]).sequence=ids[1];
        }
        out.warnings.insert("Audited Marimba three-take links normalized by named dynamic bank");
    }
    // Apple condition 2 can reference a previous group ordinal, rather
    // than a global take number. Only accept complete, disjoint chains
    // with identical effective note/velocity zones at every step.
    static void resolveIndependentRoundRobin(Document& out)
    {
        using Range=std::tuple<int,int,int,int>;
        std::map<int,std::set<Range>> ranges;
        std::map<int,int> next;
        std::set<int> roots, ids, visited;
        for(const auto& [id,g]:out.groups)
        {
            if(g.condition!=2||g.mute)continue;
            if(!g.simpleRoundRobin||g.unsupported||g.release)return;
            ids.insert(id);
            if(g.sequence==-1)roots.insert(id);
            else if(g.sequence==id||!next.emplace(g.sequence,id).second)return;
        }
        if(ids.empty()||roots.empty())return;
        for(const auto& [from,to]:next)if(!ids.count(from))return;
        for(const auto& r:out.regions)
        {
            if(!ids.count(r.group))continue;
            const auto& g=out.groups.at(r.group);
            if(r.unsupported||r.source<0)return;
            const int lo=std::max(r.low,g.low), hi=std::min(r.high,g.high);
            const int soft=std::max(r.soft,g.soft), hard=std::min(r.hard,g.hard);
            if(lo>hi||soft>hard||!ranges[r.group].emplace(lo,hi,soft,hard).second)return;
        }
        std::map<int,std::vector<int>> chains;
        std::array<bool,128*128> occupied{};
        for(int root:roots)
        {
            if(ranges[root].empty())return;
            auto& chain=chains[root];
            for(int id=root;;)
            {
                if(!visited.insert(id).second||ranges[id]!=ranges[root])return;
                chain.push_back(id);
                auto n=next.find(id);
                if(n==next.end())break;
                id=n->second;
            }
            if(chain.size()<2)return;
            for(const auto& [lo,hi,soft,hard]:ranges[root])
                for(int k=lo;k<=hi;++k)for(int v=soft;v<=hard;++v)
                {
                    auto& used=occupied[k*128+v];
                    if(used)return;
                    used=true;
                }
        }
        if(visited!=ids)return;
        for(const auto& [root,chain]:chains)
            for(std::size_t i=0;i<chain.size();++i)
            {
                auto& g=out.groups.at(chain[i]);
                g.rrChain=root;g.rrPosition=int(i);g.rrLength=int(chain.size());
            }
        out.warnings.insert("Apple linked round-robin groups mapped to independent native note/velocity counters");
    }

    // Do not interpret the factory selector byte as a MIDI channel. The
    // corroborated extended profiles use selector / articulation pairs.
    // Expose these via ordinary Studio MIDI rather than emulate the source
    // performance engine. No original recording data is changed.
    static void resolvePerformanceProfiles(Document& out)
    {
        std::map<int,std::vector<Region*>> referenced;
        std::vector<Region*> ungrouped;
        for(auto& r:out.regions)
        {
            if(r.source<0)return;
            if(r.group<0)ungrouped.push_back(&r);
            else referenced[r.group].push_back(&r);
        }
        if(referenced.empty())return;
        const auto eligible=[&](int id){const auto& g=out.groups.at(id);return g.extendedOnly&&!g.mute&&!g.release;};
        if(!std::all_of(referenced.begin(),referenced.end(),[&](const auto& e){return eligible(e.first);}))return;
        const auto clearWarning=[&]{
            // Unreferenced groups do not contribute playback.
            out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
        };

        // Percussion: complete three-tempo matrix per articulation, with
        // unpitched one-shot zones and an exact 1..127 velocity partition.
        // Assign consecutive trigger notes; original note remains the
        // middle-tempo variant of the first articulation.
        std::map<std::pair<int,int>,int> matrix;
        std::map<int,int> tempos;
        int original=-1;
        bool percussion=ungrouped.empty();
        for(const auto& [id,regions]:referenced)
        {
            const auto& g=out.groups.at(id);
            if(g.extendedRule!=6||g.channel<0||g.channel>2||g.articulationId<1||g.articulationId>4||
               g.controller!=0||g.ccLow!=0||g.ccHigh!=0||g.low!=0||g.high!=127||g.soft!=1||g.hard!=127||
               !matrix.emplace(std::pair{g.articulationId,g.channel},id).second){percussion=false;break;}
            const auto t=g.name.rfind(" tempo");
            if(t==std::string::npos||t+6>=g.name.size()||g.name.back()!=':'){percussion=false;break;}
            const auto digits=g.name.substr(t+6,g.name.size()-t-7);
            if(digits.empty()||digits.size()>3||!std::all_of(digits.begin(),digits.end(),[](char c){return c>='0'&&c<='9';})){percussion=false;break;}
            const int bpm=std::stoi(digits);
            if(bpm<20||bpm>300){percussion=false;break;}
            if(auto [it,newTempo]=tempos.emplace(g.channel,bpm);!newTempo&&it->second!=bpm){percussion=false;break;}
            std::array<int,128> coverage{};
            for(const auto* r:regions)
            {
                if(original<0)original=r->low;
                if(r->unsupported||r->pitch||!r->oneShot||r->loop||r->low!=original||r->high!=original||r->root!=original)
                {percussion=false;break;}
                for(int v=r->soft;v<=r->hard;++v)++coverage[static_cast<std::size_t>(v)];
            }
            if(!percussion||!std::all_of(coverage.begin()+1,coverage.end(),[](int v){return v==1;})){percussion=false;break;}
        }
        if(percussion&&tempos.size()==3&&tempos.at(0)<tempos.at(1)&&tempos.at(1)<tempos.at(2)&&
           (matrix.size()==9||matrix.size()==12)&&original>=1&&original+int(matrix.size())-2<=127)
        {
            const int articulations=int(matrix.size()/3);
            for(int a=1;a<=articulations;++a)for(int v=0;v<3;++v)
                if(!matrix.count({a,v}))return;
            for(const auto& [pair,id]:matrix)
            {
                auto& g=out.groups.at(id);
                g.nativePercussionNote=original-1+(pair.first-1)*3+pair.second;
                g.condition=0;g.unsupported=false;
                for(auto* r:referenced.at(id))r->low=r->high=g.nativePercussionNote;
                out.warnings.insert("MIDI note "+std::to_string(g.nativePercussionNote)+" -> "+g.name);
            }
            clearWarning();
            out.warnings.insert("Percussion tempo/stroke variants mapped to separate MIDI notes; automatic performance and tempo switching not reproduced");
            return;
        }

        // Guitar: seven main/mute selector cohorts, six independent tap
        // cohorts, optional unconditioned chord zones. CC20 picks a cohort;
        // original CC1 range is an independent, note-on-only condition.
        std::array<std::array<int,2>,7> pairs{};
        std::array<bool,6> taps{};
        bool guitar=true;
        for(const auto& [id,regions]:referenced)
        {
            const auto& g=out.groups.at(id);
            if(g.articulationId!=1||g.channel<0||g.channel>12||
               (g.extendedRule!=0&&g.extendedRule!=3)){guitar=false;break;}
            if(g.extendedRule==3)
            {
                if(g.channel>6||g.controller!=1||
                   !((g.ccLow==0&&g.ccHigh==79)||(g.ccLow==80&&g.ccHigh==127))){guitar=false;break;}
                ++pairs[static_cast<std::size_t>(g.channel)][g.ccLow==80?1:0];
            }
            else if(g.channel>=7)
            {
                if(g.controller!=1||g.ccLow!=0||g.ccHigh!=60){guitar=false;break;}
                taps[static_cast<std::size_t>(g.channel-7)]=true;
            }
            else if(g.channel!=0||g.controller!=0||g.ccLow!=0||g.ccHigh!=0){guitar=false;break;}
            for(const auto* r:regions)if(!r->pitch||r->oneShot){guitar=false;break;}
            if(!guitar)break;
        }
        if(!guitar||!std::all_of(pairs.begin(),pairs.end(),[](const auto& p){return p[0]==1&&p[1]==1;})||
           !std::all_of(taps.begin(),taps.end(),[](bool v){return v;}))return;
        // A chord or split tap subgroup must not unintentionally double an
        // existing cohort. Only compare effective key ranges across groups.
        std::array<std::array<int,128>,13> regular{},unconditional{};
        for(const auto& [id,regions]:referenced)
        {
            const auto& g=out.groups.at(id);
            std::array<bool,128> keys{};
            for(const auto* r:regions)
                for(int k=std::max(r->low,g.low);k<=std::min(r->high,g.high);++k)keys[static_cast<std::size_t>(k)]=true;
            auto& mask=g.extendedRule==3?regular[static_cast<std::size_t>(g.channel)]:unconditional[static_cast<std::size_t>(g.channel)];
            for(int k=0;k<128;++k)if(keys[static_cast<std::size_t>(k)])++mask[static_cast<std::size_t>(k)];
        }
        for(int c=0;c<13;++c)for(int k=0;k<128;++k)
            if(unconditional[c][k]>1||(unconditional[c][k]&&regular[c][k]))return;
        if(!ungrouped.empty())
        {
            // A separate low-key chord bank overlaps the low strings. Keep
            // it on its own selector rather than double-triggering chords.
            if(!std::all_of(ungrouped.begin(),ungrouped.end(),[](const Region* r){
                return !r->unsupported&&r->pitch&&!r->oneShot&&r->high<40;
            }))return;
            out.ungroupedSelector=13;
            out.warnings.insert("CC20 117-127 -> separate low-key chord bank");
        }
        for(const auto& [id,regions]:referenced)
        {
            auto& g=out.groups.at(id);
            g.nativeSelector=g.channel;g.unsupported=false;
            const int lo=g.nativeSelector*9,hi=lo+8;
            out.warnings.insert("CC20 "+std::to_string(lo)+"-"+std::to_string(hi)+" -> "+g.name+
                (g.extendedRule==3?"; CC1 "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh):""));
        }
        clearWarning();
        out.warnings.insert("Guitar: CC20 selects keyboard/string/tap cohort (0-8 default); CC1 selects normal/muted for matching cohorts; automatic guitar performance not reproduced");
    }

    // EXS11: preserve all zones and isolate explicitly identified manual
    // stroke variants. Never enable a group with an unknown selection rule.
    static void resolveKeyboardAndStrokeProfiles(Document& out)
    {
        std::map<int,std::vector<Region*>> refs;
        for(auto& r:out.regions)
        {
            if(r.source<0||r.unsupported||r.group<0)return;
            refs[r.group].push_back(&r);
        }
        if(refs.empty())return;
        using Grid=std::array<int,128*128>;
        Grid normal{},muted{};
        bool guitar=refs.size()==2;
        std::map<int,int> banks;
        for(const auto& [id,regions]:refs)
        {
            const auto& g=out.groups.at(id);
            if(!g.simpleGuitarCC||g.mute||g.release||g.soft!=1||g.hard!=127||
                !((g.name=="GB_Main"&&g.ccLow==0&&g.ccHigh==79)||
                  (g.name=="Mute_GB"&&g.ccLow==80&&g.ccHigh==127))||
                !banks.emplace(g.ccLow,id).second){guitar=false;break;}
            auto& grid=g.ccLow==0?normal:muted;
            for(const auto* r:regions)
            {
                if(!r->pitch||r->oneShot||r->loop){guitar=false;break;}
                for(int k=std::max(g.low,r->low);k<=std::min(g.high,r->high);++k)
                    for(int v=r->soft;v<=r->hard;++v)
                        if(++grid[k*128+v]!=1)guitar=false;
            }
        }
        if(guitar&&banks.size()==2&&normal==muted&&
            std::any_of(normal.begin(),normal.end(),[](int n){return n==1;}))
        {
            for(const auto& [lo,id]:banks)
            {
                auto& g=out.groups.at(id);g.condition=3;g.unsupported=false;
            }
            out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
            out.warnings.insert("Keyboard guitar normal/mute banks retain authored CC1 note-on ranges");
            return;
        }
        // Only these fully corroborated named variants; no arbitrary groups
        // or partial subsets. Native notes select strokes instead of invoking
        // Apple's performance logic.
        const std::map<std::string,int> cajonBass{{"CajonBass:CajonBass",1},{"CajonBass:CajonBass3",101}};
        const std::map<std::string,int> cajonSnare{{"CajonSnare:CenterHit",1},{"CajonSnare:SideHit",2},
            {"CajonSnare:TipTone",3},{"CajonSnare:CenterHit3",101}};
        const std::map<std::string,std::pair<int,int>> chimes{
            {"Chimes:up_sl",{1,0}},{"Chimes:up_md",{1,1}},{"Chimes:up_ft",{1,2}},{"Chimes:up_sh",{1,3}},
            {"Chimes:dn_sl",{2,0}},{"Chimes:dn_md",{2,1}},{"Chimes:dn_ft",{2,2}},{"Chimes:dn_sh",{2,3}}};
        for(int profile=0;profile<3;++profile)
        {
            const auto& names=profile==0?cajonBass:cajonSnare;
            if(refs.size()!=(profile==2?chimes.size():names.size()))continue;
            std::map<int,int> ordered;
            bool valid=true;
            for(const auto& [id,regions]:refs)
            {
                const auto& g=out.groups.at(id);
                if(g.mute||g.release){valid=false;break;}
                int order=0;
                if(profile==2)
                {
                    auto it=chimes.find(g.name);
                    if(!g.manualChime||it==chimes.end()||it->second!=std::pair{g.articulationId,g.channel})
                    {valid=false;break;}
                    order=(g.articulationId-1)*4+g.channel;
                }
                else
                {
                    auto it=names.find(g.name);
                    if(!g.manualStroke||it==names.end()||it->second!=g.articulationId||
                        g.channel!=(g.articulationId==101?15:0)){valid=false;break;}
                    order=g.articulationId;
                }
                if(!ordered.emplace(order,id).second){valid=false;break;}
                std::array<int,128> coverage{};
                for(const auto* r:regions)
                {
                    if(r->pitch||r->loop||r->low!=0||r->high!=127||r->oneShot!=(profile!=2))
                    {valid=false;break;}
                    for(int v=r->soft;v<=r->hard;++v)++coverage[v];
                }
                if(!valid||!std::all_of(coverage.begin()+1,coverage.end(),[](int n){return n==1;}))
                {valid=false;break;}
            }
            if(!valid)continue;
            int note=36;
            for(const auto& [order,id]:ordered)
            {
                auto& g=out.groups.at(id);g.condition=0;g.unsupported=false;g.nativePercussionNote=note;
                for(auto* r:refs.at(id))r->low=r->high=note;
                out.warnings.insert("MIDI note "+std::to_string(note++)+" -> "+g.name);
            }
            out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
            out.warnings.insert("Manual percussion stroke variants use separate MIDI notes; automatic stroke selection not reproduced");
            return;
        }
    }

    // All banks must match a complete known matrix; a manual note selects
    // exactly one recorded variant (or an explicitly named layered stroke).
    // Source random / tempo / performance events and choke behavior are not
    // silently interpreted as native playback rules.
    static void resolveIsolatedPercussionBanks(Document& out)
    {
        std::map<int,std::vector<Region*>> refs;
        for(auto& r:out.regions)
        {
            if(r.source<0||r.unsupported||r.group<0)return;
            refs[r.group].push_back(&r);
        }
        if(refs.empty()||refs.size()>13)return;
        std::string family;
        for(const auto& [id,regions]:refs)
        {
            const auto& name=out.groups.at(id).name;
            const auto colon=name.find(':');
            if(colon==std::string::npos)return;
            const auto f=name.substr(0,colon);
            if(family.empty())family=f;
            if(f!=family)return;
        }
        const std::set<std::string> tempoFamilies{
            "Maracas","Maracas Dark","Shaker Caxixi","ShakerHeavy","ShakerStudio",
            "Tambourine","Tambourine Vintage","Tambourine Dimple","Shekere"};
        const bool tempo=tempoFamilies.count(family)!=0;
        const bool shekere=family=="Shekere";
        const bool dimple=family=="Tambourine Dimple";
        const bool snaps=family=="Snaps", stomps=family=="Stomps", cabasa=family=="Cabasa";
        const bool conga=family=="Conga Bright High";
        if(!tempo&&!snaps&&!stomps&&!cabasa&&!conga)return;
        if(refs.size()!=(tempo?(shekere?13u:12u):(cabasa?4u:(conga?12u:3u))))return;
        std::map<int,int> bank;
        for(const auto& [id,regions]:refs)
        {
            const auto& g=out.groups.at(id);
            if(g.mute||g.release)return;
            auto suffix=g.name.substr(family.size()+1);
            suffix.erase(std::remove(suffix.begin(),suffix.end(),' '),suffix.end());
            int order=-1;
            bool oneShot=true;
            int maxLayers=1,minLayers=1;
            if(tempo)
            {
                if(shekere&&suffix=="hit")
                {
                    if(!g.isolatedStroke||g.articulationId!=4||g.channel!=0||g.sourceSelection!=226)return;
                    order=12;
                }
                else
                {
                    if(!g.isolatedTempo)return;
                    const std::array<std::string,3> actions=shekere?std::array<std::string,3>{"dn","up","acc"}:
                        family=="Shaker Caxixi"?std::array<std::string,3>{"dn","up","hit"}:
                        std::array<std::string,3>{"fwd","bwd","acc"};
                    const int a=g.articulationId-1,t=g.channel;
                    const auto label=actions[a];
                    if(suffix.rfind(label,0)!=0)return;
                    auto digits=suffix.substr(label.size());
                    const int expectedBpm=(shekere&&t==0)?70:60+30*t;
                    const int selection=shekere?std::array<int,4>{226,231,236,246}[t]:231+5*t;
                    if(digits.empty()||digits.size()>3||
                        !std::all_of(digits.begin(),digits.end(),[](char c){return c>='0'&&c<='9';})||
                        std::stoi(digits)!=expectedBpm||g.sourceSelection!=selection)return;
                    order=a*4+t;
                }
            }
            else
            {
                if(!g.isolatedStroke)return;
                if(snaps||stomps)
                {
                    if(g.channel!=15||g.sourceSelection!=0||g.sourceGroupFlags!=64)return;
                    if(snaps)
                    {
                        if(suffix=="small"&&g.articulationId==1)order=0;
                        if(suffix=="big"&&g.articulationId==2)order=1;
                        if(suffix=="layered"&&g.articulationId==3){order=2;minLayers=maxLayers=2;}
                    }
                    else
                    {
                        if(suffix=="tight(main)"&&g.articulationId==20)order=0;
                        if(suffix=="loose(main)"&&g.articulationId==21)order=1;
                        if(suffix=="loose&add"&&g.articulationId==1){order=2;maxLayers=2;}
                    }
                }
                else if(cabasa)
                {
                    if(g.channel!=15||g.sourceSelection!=231||g.sourceGroupFlags!=64)return;
                    const std::array<std::string,4> names{"accshort","acclong","acc_rollshort","acc_rolllong"};
                    if(g.articulationId>=1&&g.articulationId<=4&&suffix==names[g.articulationId-1])
                    {order=g.articulationId-1;oneShot=order<2;}
                }
                else if(conga)
                {
                    if(g.sourceSelection!=0)return;
                    const std::map<std::string,int> names{{"qt_opentone_s1",1},{"qt_openslap_s1",2},
                        {"qt_closeslap_s1",3},{"qt_muffledslap",4},{"qt_basstone",5},{"qt_fh_heel",6},
                        {"qt_fh_fingertip",7},{"qt_tiptones_oc",8},{"qt_tiptones_rim",9},
                        {"qt_opentone_s3",101},{"qt_openslap_s3",102},{"qt_closeslap_s3",103}};
                    const auto it=names.find(suffix);
                    if(it==names.end()||it->second!=g.articulationId||
                       g.channel!=((g.articulationId==5||g.articulationId==9)?15:0))return;
                    order=g.articulationId;
                }
            }
            if(order<0||!bank.emplace(order,id).second)return;
            std::array<int,128> coverage{};
            for(const auto* r:regions)
            {
                if(r->pitch||r->loop||r->low!=0||r->high!=(dimple?126:127)||r->oneShot!=oneShot)return;
                for(int v=r->soft;v<=r->hard;++v)++coverage[v];
            }
            if(!std::all_of(coverage.begin()+1,coverage.end(),[&](int n){return n>=minLayers&&n<=maxLayers;}))return;
        }
        if(bank.size()!=refs.size())return;
        int note=36;
        for(const auto& [order,id]:bank)
        {
            auto& g=out.groups.at(id);g.condition=0;g.unsupported=false;g.nativePercussionNote=note;
            for(auto* r:refs.at(id))r->low=r->high=note;
            out.warnings.insert("MIDI note "+std::to_string(note++)+" -> "+g.name);
        }
        out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
        out.warnings.erase("Random/fixed sample selection group omitted");
        out.warnings.insert("Manual percussion banks preserve velocity layers; automatic tempo, selection and performance events not reproduced");
    }

    // EXS13: audited named Apple performance definitions. Replace unresolved
    // automatic selectors with explicit CC20 pages, never merge overlapping
    // groups in one page. Preserve recorded key/velocity ranges and loops.
    static void resolveConsolidatedBanks(Document& out)
    {
        const std::map<std::string,int> percussion{
            {"Latin Percussion.exs",157},{"Studio Percussion.exs",157},{"Coffee Shop Percussion.exs",157},
            {"Blocks & Bells Performance.exs",35},{"Bongos Performance.exs",14},
            {"Bongo Stick Performance.exs",14},{"Conga Performance.exs",26},
            {"Conga Bright Performance.exs",26},{"Cajon Performance.exs",6},{"Timbales Performance.exs",30},
            {"Timbale High.exs",9},{"Timbale Low.exs",9},{"Timbale Mid.exs",9}};
        const auto found=percussion.find(out.name);
        const bool strings=out.name=="Strings", ios=out.name=="Strings Pizzicato.exs"||out.name=="Strings Staccato.exs";
        const bool tron=out.name=="Vintage Tron.exs";
        const bool classic=out.name=="Classic Drum Machine"||out.name=="Basic Classic Drum Machine";
        if(found==percussion.end()&&!strings&&!ios&&!tron&&!classic)return;
        std::map<int,std::vector<Region*>> refs;
        for(auto& r:out.regions)
        {
            if(r.source<0||r.group<0||r.unsupported)return;
            refs[r.group].push_back(&r);
        }
        if(classic)
        {
            if(refs.size()!=(out.name=="Classic Drum Machine"?10u:9u))return;
            for(const auto& [id,regions]:refs)
            {
                const auto& g=out.groups.at(id);
                if(g.mute||g.release||g.condition!=0||(g.unsupported&&!g.classicDrumLayout))return;
                for(const auto* r:regions)if(r->pitch||!r->oneShot||r->loop)return;
            }
            for(const auto& [id,regions]:refs)out.groups.at(id).unsupported=false;
            out.warnings.erase("Random/fixed sample selection group omitted");
            out.warnings.insert("Classic drum groups retain their mapped layers; source random selection not reproduced");
            return;
        }
        const auto count=found!=percussion.end()?found->second:strings?34:ios?2:20;
        if(refs.size()!=static_cast<std::size_t>(count)||out.groups.size()!=refs.size())return;
        std::map<int,std::set<int>> keys;
        std::set<std::string> names;
        for(const auto& [id,regions]:refs)
        {
            const auto& g=out.groups.at(id);
            if(!g.manualBankLayout||g.name.empty()||!names.insert(g.name).second)return;
            for(const auto* r:regions)
            {
                if(found!=percussion.end()&&(r->loop||(r->pitch&&r->low!=r->high)))return;
                if((strings||ios||tron)&&!r->pitch)return;
                const int lo=std::max(r->low,g.low),hi=std::min(r->high,g.high);
                const int soft=std::max(r->soft,g.soft),hard=std::min(r->hard,g.hard);
                if(lo>hi||soft>hard)return;
                for(int k=lo;k<=hi;++k)keys[id].insert(k);
            }
            if(keys[id].empty())return;
        }
        // Isolated timbales use distinct notes rather than dozens of CC pages.
        if(found!=percussion.end()&&count==9)
        {
            const std::map<std::string,int> strokes{{"c_s1",0},{"_c_s1",0},{"oc_s1",1},{"rs_s1",2},
                {"mrs_s1",3},{"sh_s1xr",4},{"sh_s1xl",5},{"sh_s1xl (copy xr)",5},
                {"c_s3",6},{"oc_s3",7},{"rs_s3",8}};
            std::map<int,int> bins;
            for(const auto& [id,regions]:refs)
            {
                const auto& g=out.groups.at(id);
                const auto prefix=out.name.substr(0,out.name.size()-4)+":";
                if(g.name.rfind(prefix,0)!=0)return;
                const auto it=strokes.find(g.name.substr(prefix.size()));
                if(it==strokes.end()||!bins.emplace(it->second,id).second)return;
                for(const auto* r:regions)if(r->pitch||!r->oneShot||r->low!=0||r->high!=127)return;
            }
            for(const auto& [n,id]:bins)
            {
                auto& g=out.groups.at(id);g.condition=0;g.unsupported=false;g.nativePercussionNote=36+n;
                for(auto* r:refs.at(id))r->low=r->high=36+n;
                out.warnings.insert("MIDI note "+std::to_string(36+n)+" -> "+g.name);
            }
        }
        else
        {
            std::vector<int> order;
            for(const auto& [id,regions]:refs)order.push_back(id);
            // Prefer ordinary/default compatibility groups on the first page.
            std::stable_sort(order.begin(),order.end(),[&](int a,int b){
                const auto priority=[&](int id){
                    const auto& g=out.groups.at(id);
                    if(strings&&g.name.rfind("Compatibility Legato",0)==0)return 0;
                    if(g.condition==0&&!g.unsupported)return 1;
                    return 2;
                };
                return priority(a)<priority(b);
            });
            std::vector<std::set<int>> occupied;
            std::vector<std::vector<int>> pages;
            std::map<std::string,std::size_t> pairedLegato;
            for(int id:order)
            {
                std::size_t page=0;
                if(strings||ios||tron)
                {
                    page=pages.size();
                    const auto& g=out.groups.at(id);
                    // Preserve disjoint soft/loud legato layers in one manual
                    // articulation. Short alternating takes remain selectable.
                    if(strings&&g.name.find("Legato")!=std::string::npos&&
                       ((g.soft==1&&g.hard==63)||(g.soft==64&&g.hard==127)))
                    {
                        auto key=g.name.substr(0,g.name.size()-1);
                        auto [it,inserted]=pairedLegato.emplace(key,page);
                        if(!inserted)
                        {
                            const auto& prev=out.groups.at(pages[it->second].front());
                            if(prev.soft<=g.hard&&g.soft<=prev.hard)return;
                            page=it->second;
                        }
                    }
                }
                else for(;page<pages.size();++page)
                {
                    bool overlap=false;
                    for(int k:keys.at(id))if(occupied[page].count(k)){overlap=true;break;}
                    if(!overlap)break;
                }
                if(page==pages.size()){occupied.emplace_back();pages.emplace_back();}
                occupied[page].insert(keys.at(id).begin(),keys.at(id).end());
                pages[page].push_back(id);
            }
            if(pages.empty()||pages.size()>128)return;
            for(std::size_t n=0;n<pages.size();++n)
            {
                const int low=int(n*128/pages.size()),high=int((n+1)*128/pages.size())-1;
                for(int id:pages[n])
                {
                    auto& g=out.groups.at(id);g.condition=3;g.controller=20;g.ccLow=low;g.ccHigh=high;
                    g.unsupported=false;g.extendedRule=-1;
                    out.warnings.insert("CC20 "+std::to_string(low)+"-"+std::to_string(high)+" -> "+g.name);
                }
            }
        }
        out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
        out.warnings.erase("Random/fixed sample selection group omitted");
        out.warnings.insert("Manual EXS performance banks; automatic gestures, tempo, sample selection and slot blending not reproduced");
    }

    // Explicit manual selectors for audited combined group layouts. Never
    // layer unrelated gestures; reject overlapping velocity maps inside a group.
    static void resolveLargeBank(Document& out)
    {
        if(out.groups.empty())return;
        const auto n=out.groups.size(),z=out.regions.size();
        const auto& first=out.groups.begin()->second.name;
        const bool guzheng=out.name=="(null)"&&n==161&&z==12514&&first=="Tremolo Notes [up String 20]";
        const bool chinese=out.name=="Chinese Kit.exs"&&n==45&&z==1081&&first=="Mu Yu 3-01";
        const bool taiko=out.name=="(null)"&&n==145&&z==748&&first=="GB Taiko-01";
        const bool pbass=out.name=="(null)"&&n==30&&z==2106&&first=="~S3 Middle - Post Attack";
        const bool upright=out.name=="Upright iOS small.exs"&&n==86&&z==5758&&first=="~Rattle-d66-rr-01";
        if(!guzheng&&!chinese&&!taiko&&!pbass&&!upright)return;
        std::map<int,std::set<int>> keys,velocities;
        const auto unreachable=[&](const Region& r){return upright&&r.group==65&&out.groups.at(65).name=="Slap"&&r.low>out.groups.at(65).high;};
        if(upright&&std::count_if(out.regions.begin(),out.regions.end(),unreachable)!=3)return;
        for(const auto& [id,g]:out.groups)
            if(g.mute||g.name.empty()||!(guzheng?g.manual14World:g.manual15Edited))return;
        for(const auto& r:out.regions)
        {
            if(r.inactive){if(!taiko)return;continue;}
            if(unreachable(r))continue;
            if(r.group<0||r.source<0||r.unsupported)return;
            const auto& g=out.groups.at(r.group);
            const int lo=std::max(r.low,g.low),hi=std::min(r.high,g.high);
            const int soft=std::max(g.soft,r.soft),hard=std::min(g.hard,r.hard);
            if(lo>hi||soft>hard)return;
            for(int k=lo;k<=hi;++k)
            {
                keys[r.group].insert(k);
                for(int v=soft;v<=hard;++v)if(!velocities[r.group].insert(k*128+v).second)return;
            }
        }
        std::vector<int> order;
        for(const auto& [id,g]:out.groups)if(keys.count(id))order.push_back(id);
        if(order.empty())return;
        const auto priority=[&](int id){
            const auto& g=out.groups.at(id);
            if(g.name=="Standard"||g.name=="Main Notes Plucked"||g.name=="GB Taiko-01")return 0;
            if(g.name.rfind("GB ",0)==0||g.name.find("Sustain")!=std::string::npos)return 1;
            return g.release?3:2;
        };
        std::stable_sort(order.begin(),order.end(),[&](int a,int b){return priority(a)<priority(b);});
        std::vector<std::set<int>> occupied;
        std::vector<std::vector<int>> pages;
        for(int id:order)
        {
            std::size_t page=0;
            if(!chinese&&!taiko)page=pages.size();
            else for(;page<pages.size();++page)
            {
                bool overlap=false;
                for(int k:keys.at(id))if(occupied[page].count(k)){overlap=true;break;}
                if(!overlap)break;
            }
            if(page==pages.size()){pages.emplace_back();occupied.emplace_back();}
            pages[page].push_back(id);occupied[page].insert(keys.at(id).begin(),keys.at(id).end());
        }
        if(pages.empty()||pages.size()>256)return;
        const size_t banks=pages.size()>128?2:1;
        for(size_t p=0;p<pages.size();++p)
        {
            const size_t bank=p*banks/pages.size();
            const size_t begin=(bank*pages.size()+banks-1)/banks,end=((bank+1)*pages.size()+banks-1)/banks;
            for(int id:pages[p])
            {
                auto& g=out.groups.at(id);
                const bool release=g.release;g.release=false;g.unsupported=false;g.condition=3;
                g.controller=banks==1?20:21;g.ccLow=int((p-begin)*128/(end-begin));g.ccHigh=int((p+1-begin)*128/(end-begin))-1;
                g.nativeSelector=banks==1?-1:int(bank);g.extendedRule=banks==1?-1:3;
                out.warnings.insert((banks==1?std::string{}:"CC20 "+std::to_string(bank*9)+"-"+std::to_string(bank*9+8)+", ")+"CC"+std::to_string(g.controller)+" "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh)+" -> "+g.name+(release?" (manual release stroke)":""));
            }
        }
        if(upright){std::erase_if(out.regions,unreachable);out.warnings.insert("Three Slap zones outside the authored group key range remain silent");}
        if(taiko&&std::count_if(out.regions.begin(),out.regions.end(),[](const Region& r){return r.inactive;})==1)
        {std::erase_if(out.regions,[](const Region& r){return r.inactive;});out.warnings.insert("Velocity-zero-only region remains silent");}
        out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
        out.warnings.erase("Unsupported bend, tempo or articulation-ID group omitted");
        out.warnings.erase("Apple articulation-ID groups require a safe exclusive native switch domain; unresolved groups omitted");
        out.warnings.insert("EXS15 manual performance banks: automatic gestures/round robin/channel selection not reproduced");
    }

    // EXS14: recover bounded, independently corroborated performance layouts.
    // Source note/velocity/sample ranges are retained; manual selection is explicit.
    static void resolveRemainingBanks(Document& out)
    {
        if((out.name=="PLANET 3 PIANO"||out.name=="Grand Piano.exs")&&out.groups.size()==2&&out.regions.size()==184)
        {
            bool valid=true;int candidates=0;
            for(const auto& [id,g]:out.groups)
                valid=valid&&g.condition==3&&g.controller==64&&g.name.rfind("Sustain pedal #",0)==0&&!g.unsupported;
            for(const auto& r:out.regions)
                if(r.oneShotLoopCandidate)
                {++candidates;valid=valid&&r.source>=0&&r.group>=0&&out.samples.at(r.source).frames>=r.end;}
                else if(r.unsupported)valid=false;
            if(valid&&candidates==12)
            {
                for(auto& r:out.regions)if(r.oneShotLoopCandidate)
                {r.unsupported=false;r.loop=false;r.releaseTail=false;r.loopStart=r.loopEnd=r.crossfadeMs=0;}
                out.warnings.erase("Reverse, non-forward or one-shot loop region omitted");
                out.warnings.insert("One-shot piano regions use their verified full trim without sustain looping");
            }
        }
        if(out.name=="Instrument #5502"&&out.groups.size()==7&&out.regions.size()==108)
        {
            std::map<std::string,int> takes{{"Sustain 1",0},{"Sustain 2",1},{"Mutes 1",0},{"Mutes 2",1}};
            int matched=0;bool valid=true;
            for(const auto& [id,g]:out.groups)
                if(takes.count(g.name))
                {++matched;valid=valid&&g.manual14Liverpool&&((g.name.rfind("Sustain",0)==0&&g.ccLow==0&&g.ccHigh==64)||(g.name.rfind("Mutes",0)==0&&g.ccLow==65&&g.ccHigh==127));}
                else valid=valid&&!g.unsupported;
            if(valid&&matched==4)
            {
                for(auto& [id,g]:out.groups)if(takes.count(g.name))
                {g.nativeSelector=takes.at(g.name);g.extendedRule=3;g.unsupported=false;}
                out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
                out.warnings.insert("Liverpool manual takes: CC20 0-8 take 1, 9-17 take 2; original CC1 sustain/mute ranges retained");
            }
        }
        const bool toy=out.name=="(null)"&&out.groups.size()==4&&out.regions.size()==232;
        const bool xylo=out.name=="(null)"&&out.groups.size()==3&&out.regions.size()==810;
        if(toy||xylo)
        {
            const auto prefix=toy?"Toy Piano ":"Xylo Keyboard ";
            std::set<std::string> names;
            bool valid=true;
            std::map<int,std::set<int>> occupied;
            for(const auto& [id,g]:out.groups)
            {
                const auto suffix=g.name.size()>=std::string(prefix).size()?g.name.substr(std::string(prefix).size()):"";
                valid=valid&&g.manual14Keyboard&&g.name.rfind(prefix,0)==0&&names.insert(suffix).second&&
                    (suffix=="Sus"||suffix=="Atk"||suffix=="Rel"||(toy&&suffix=="Res"))&&(g.release==(suffix=="Rel"));
            }
            for(const auto& r:out.regions)
            {
                if(r.unsupported||r.source<0||r.group<0){valid=false;break;}
                const auto& g=out.groups.at(r.group);
                const auto lo=std::max(r.low,g.low),hi=std::min(r.high,g.high);
                const auto soft=std::max(r.soft,g.soft),hard=std::min(r.hard,g.hard);
                if(lo>hi||soft>hard){valid=false;break;}
                for(int k=lo;k<=hi;++k)for(int v=soft;v<=hard;++v)
                    if(!occupied[r.group].insert(k*128+v).second)valid=false;
            }
            if(valid)
            {
                for(auto& [id,g]:out.groups)g.unsupported=false;
                out.warnings.erase("Random/fixed sample selection group omitted");
                out.warnings.insert("Toy/Xylo sustain, attack and release layers retained; source sample-selection behavior not reproduced");
            }
        }
        const auto n=out.groups.size(),z=out.regions.size();
        const auto first=out.groups.begin();
        if(first==out.groups.end())return;
        const auto starts=[](const std::string& name,const char* prefix){return name.rfind(prefix,0)==0;};
        const auto& f=first->second.name;
        const bool drum=(n==19&&z==1620&&starts(f,"RodsKit:"))||
            (n==20&&z==1705&&starts(f,"AnKit1:"))||(n==20&&z==1655&&starts(f,"AnKit3:"))||
            (n==52&&z==2984&&starts(f,"VintageKitBrushes:"))||
            (n==20&&(z==2014||z==2064||z==2136)&&starts(f,"Vintage"));
        const bool world=(out.name=="Erhu.exs"&&n==88&&z==6083&&starts(f,"Sus D"))||
            (out.name=="(null)"&&n==73&&z==3685&&f=="GB Open rr1")||
            (out.name=="(null)"&&n==105&&z==7119&&starts(f,"Tremolo Notes"));
        const bool shaker=(out.name=="Shaker Performance1.exs"&&n==90&&z==1877)||
            (out.name=="Shaker Performance2.exs"&&n==30&&z==588)||
            (out.name=="Tambourines Performance.exs"&&n==54&&z==1358);
        if(!drum&&!world&&!shaker)return;
        std::map<int,std::set<int>> keys;
        std::map<int,std::set<int>> velocities;
        std::set<std::string> names;
        for(const auto& [id,g]:out.groups)
        {
            if(g.mute||g.name.empty()||!names.insert(g.name).second)return;
            if(drum&&(!g.manual14Drum||!(starts(g.name,"RodsKit:")||starts(g.name,"AnKit")||starts(g.name,"Vintage"))))return;
            if(world&&!g.manual14World)return;
            if(shaker&&!g.manual14Shaker)return;
        }
        for(const auto& r:out.regions)
        {
            if(r.group<0||r.source<0||r.unsupported)return;
            const auto& g=out.groups.at(r.group);
            const int lo=std::max(r.low,g.low),hi=std::min(r.high,g.high);
            if(lo>hi||(!shaker&&std::max(g.soft,r.soft)>std::min(g.hard,r.hard)))return;
            for(int k=lo;k<=hi;++k)
            {
                keys[r.group].insert(k);
                const int soft=shaker?r.soft:std::max(g.soft,r.soft);
                const int hard=shaker?r.hard:std::min(g.hard,r.hard);
                for(int v=soft;v<=hard;++v)
                    if(!velocities[r.group].insert(k*128+v).second)return;
            }
        }
        if(keys.size()!=n&&!(drum&&n==20&&keys.size()==19))return;
        std::vector<int> order,always;
        for(const auto& [id,g]:out.groups)
        {
            // A conventional drum remains active on every page only if its
            // original key range is disjoint from every other group.
            if(!keys.count(id))continue;
            bool unique=drum&&g.condition==0;
            if(unique)for(const auto& [other,k]:keys)if(other!=id)
                for(int note:keys.at(id))if(k.count(note))unique=false;
            if(unique)always.push_back(id);
            else order.push_back(id);
        }
        std::stable_sort(order.begin(),order.end(),[&](int a,int b){
            const auto priority=[&](int id){
                const auto& g=out.groups.at(id);
                if(g.name=="GB Open rr1"||g.name=="Sus GB Up rr1"||g.name.find("Tap_O")!=std::string::npos||
                   g.name.find(":o1:")!=std::string::npos||g.name.find("Brush_o1")!=std::string::npos||
                   g.name=="Main Notes Plucked")return 0;
                return g.release?3:g.condition==0?1:2;
            };return priority(a)<priority(b);
        });
        std::vector<std::set<int>> occupied;
        std::vector<std::vector<int>> pages;
        for(int id:order)
        {
            std::size_t page=0;
            if(world)page=pages.size(); // do not mix different instrumental articulations
            else for(;page<pages.size();++page)
            {
                bool overlap=false;
                for(int k:keys.at(id))if(occupied[page].count(k)){overlap=true;break;}
                if(!overlap)break;
            }
            if(page==pages.size()){pages.emplace_back();occupied.emplace_back();}
            pages[page].push_back(id);occupied[page].insert(keys.at(id).begin(),keys.at(id).end());
        }
        if(pages.empty()||pages.size()>128)return;
        for(int id:always){auto& g=out.groups.at(id);g.unsupported=false;g.extendedRule=-1;}
        for(std::size_t p=0;p<pages.size();++p)
            for(int id:pages[p])
            {
                auto& g=out.groups.at(id);
                g.condition=3;g.controller=20;g.ccLow=int(p*128/pages.size());g.ccHigh=int((p+1)*128/pages.size())-1;
                g.unsupported=false;g.extendedRule=-1;
                // Source release-only gestures can be auditioned explicitly
                // instead of being fired by an unrelated attack bank.
                const bool release=g.release;g.release=false;
                // Gesture thresholds become explicit CC20 choices. Keep
                // recorded zone velocity layers rather than truncating them.
                if(shaker){g.soft=1;g.hard=127;}
                out.warnings.insert("CC20 "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh)+" -> "+g.name+(release?" (manual release stroke)":""));
            }
        out.warnings.erase("Apple extended or combined group condition unresolved; affected regions omitted");
        out.warnings.erase("Random/fixed sample selection group omitted");
        out.warnings.erase("Unsupported bend, tempo or articulation-ID group omitted");
        out.warnings.insert("EXS14 manual performance banks: original automatic gestures, round robin, tempo and slot blending not reproduced");
        if(shaker)out.warnings.insert("Release gestures are independently played as manual strokes, not automatic note-off triggers; group accent thresholds replaced by manual selection");
    }

    // A mixed drum kit can expose seven isolated hi-hat openness banks
    // without blocking its other drums. Use CC4 as manual selection; the
    // uniform thresholds are a native approximation, not source pedal DSP.
    static void resolveHiHatProfile(Document& out)
    {
        std::map<int,std::set<int>> keys;
        std::map<int,std::set<std::pair<int,int>>> coverage;
        std::map<int,int> groupById;
        std::set<int> ordinary;
        std::string family,suffix;
        for(const auto& r:out.regions)
        {
            if(r.source<0||r.unsupported)return;
            if(r.group<0)return;
            const auto& g=out.groups.at(r.group);
            if(g.unsupported||g.mute||g.release)return;
            if(g.condition==0)
            {
                for(int k=std::max(r.low,g.low);k<=std::min(r.high,g.high);++k)ordinary.insert(k);
                continue;
            }
            if(g.condition!=6||g.articulationId<1||g.articulationId>7||
               r.pitch||!r.oneShot||r.loop||r.low!=r.high||g.low!=0||g.high!=127||g.soft!=1||g.hard!=127)return;
            const auto token=":HH:o"+std::to_string(g.articulationId)+":";
            if(g.name.size()<token.size()+3)return;
            const auto at=g.name.size()-token.size()-2;
            if(g.name.compare(at,token.size(),token)!=0)return;
            const auto name=g.name.substr(0,at),variant=g.name.substr(g.name.size()-2);
            const auto letter=[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z');};
            // Retain the established Pr profile. Other stereo kit suffixes
            // require the independently validated older layout and naming.
            if(variant!="Pr"&&(!g.stereoKitOpenness||name.size()!=6||
                !name.starts_with("AnKit")||name.back()<'1'||name.back()>'9'||
                !std::all_of(variant.begin(),variant.end(),letter)))return;
            if(family.empty()){family=name;suffix=variant;}
            if(name.empty()||family!=name||suffix!=variant)return;
            if(auto [it,inserted]=groupById.emplace(g.articulationId,r.group);!inserted&&it->second!=r.group)return;
            keys[r.group].insert(r.low);
            for(int v=r.soft;v<=r.hard;++v)if(!coverage[r.group].emplace(r.low,v).second)return;
        }
        if(groupById.size()!=7||ordinary.empty())return;
        const auto& first=keys.at(groupById.at(1));
        if(first.empty()||std::any_of(first.begin(),first.end(),[&](int k){return ordinary.count(k)!=0;}))return;
        for(int id=1;id<=7;++id)
        {
            const int group=groupById.at(id);
            if(keys.at(group)!=first||coverage.at(group).size()!=first.size()*127)return;
        }
        for(const auto& [id,group]:groupById)
        {
            auto& g=out.groups.at(group);
            g.condition=3;g.controller=4;
            g.ccLow=(id-1)*128/7;g.ccHigh=id*128/7-1;
            out.warnings.insert("CC4 "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh)+" -> "+g.name);
        }
        out.warnings.insert("Hi-hat openness banks use manual CC4 selection on note-on; uniform thresholds approximate source performance control");
    }

    // Fully velocity-partitioned, unpitched strokes occupy the whole keyboard
    // in some factory definitions. There is no unused keyswitch domain.
    // Preserve each stroke and its dynamic samples on a separate MIDI note.
    // Separately, four named choir vowels have explicit, contiguous CC1 ranges.
    // Preserve these ranges rather than consuming playable notes as switches.
    static void resolveFullRangeArticulationProfiles(Document& out)
    {
        std::map<int,std::vector<Region*>> refs;
        for(auto& r:out.regions)
        {
            if(r.source<0||r.unsupported||r.group<0)return;
            const auto& g=out.groups.at(r.group);
            if(g.condition!=6||!g.simpleArticulation||g.unsupported||g.mute||g.release||
               g.controller!=1||g.low!=0||g.high!=127||g.soft!=1||g.hard!=127)return;
            refs[r.group].push_back(&r);
        }
        if(refs.empty())return;
        std::map<int,int> strokeIds;
        bool strokes=refs.size()<=32;
        int commonHigh=-1;
        for(const auto& [id,regions]:refs)
        {
            const auto& g=out.groups.at(id);
            if(g.ccLow!=0||g.ccHigh!=0||(g.sequence!=-1&&g.sequence!=0)||g.name.empty()||
               !strokeIds.emplace(g.articulationId,id).second){strokes=false;break;}
            std::array<int,128> coverage{};
            for(const auto* r:regions)
            {
                if(commonHigh<0)commonHigh=r->high;
                if(r->pitch||!r->oneShot||r->loop||r->low!=0||r->high!=commonHigh||
                   (r->high!=126&&r->high!=127)){strokes=false;break;}
                for(int v=r->soft;v<=r->hard;++v)++coverage[static_cast<std::size_t>(v)];
            }
            if(!strokes||!std::all_of(coverage.begin()+1,coverage.end(),[](int n){return n==1;}))
            {strokes=false;break;}
        }
        if(strokes)
        {
            int note=36;
            for(const auto& [art,id]:strokeIds)
            {
                auto& g=out.groups.at(id);
                g.condition=0;g.nativePercussionNote=note;
                for(auto* r:refs.at(id))r->low=r->high=note;
                out.warnings.insert("MIDI note "+std::to_string(note++)+" -> "+g.name);
            }
            out.warnings.insert("Full-range percussion articulations mapped to consecutive MIDI notes starting at 36; source velocity layers preserved, automatic articulation selection not reproduced");
            return;
        }
        // The audited choir vowels must be present once each, or as complete
        // male and female banks. No unknown groups, ranges or rules are accepted.
        const std::map<int,std::tuple<std::string,int,int>> vowels{
            {1,{"Aa",0,9}},{2,{"Uu",64,117}},{3,{"Oo",10,63}},{4,{"Mm",118,127}}};
        std::map<std::string,std::set<int>> banks;
        if(refs.size()!=4&&refs.size()!=8)return;
        for(const auto& [id,regions]:refs)
        {
            const auto& g=out.groups.at(id);
            auto v=vowels.find(g.articulationId);
            if(v==vowels.end()||g.sequence!=-1)return;
            const auto& [name,lo,hi]=v->second;
            if(g.ccLow!=lo||g.ccHigh!=hi)return;
            std::string bank;
            if(g.name==name)bank="";
            else if(g.name==name+":Male")bank="Male";
            else if(g.name==name+":Female")bank="Female";
            else return;
            if(!banks[bank].insert(g.articulationId).second)return;
            for(const auto* r:regions)if(!r->pitch||r->oneShot)return;
        }
        if(!((banks.size()==1&&banks.begin()->first.empty())||
             (banks.size()==2&&banks.count("Male")&&banks.count("Female"))))return;
        for(const auto& [name,ids]:banks)if(ids.size()!=4)return;
        for(const auto& [id,regions]:refs)
        {
            auto& g=out.groups.at(id);g.condition=3;
            out.warnings.insert("CC1 "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh)+" -> "+g.name);
        }
        out.warnings.insert("Choir vowels selected by original CC1 ranges at note-on; original articulation events and continuous vowel transitions not reproduced");
    }

    // Apple's consolidated-piano layouts use an attack plus a separately
    // addressed sustain segment. Sibling zones share the same physical tail
    // while their loop coordinates are translated by the attack displacement.
    // Require a same-source/same-root anchor with physical loop bounds; never
    // guess a destination by extending into the next recording.
    // Erhu uses a concatenated attack + sustain timeline, not the
    // older piano's equal-length offset convention. Prove the coordinates
    // across every shared tail cohort before rewriting any region.
    static bool resolveErhuTails(Document& out)
    {
        if(out.name!="Erhu.exs"||out.regions.size()!=6083||out.groups.size()!=88||out.samples.size()!=1||
            out.samples.begin()->second.filename!="Erhu_consolidated.caf")return false;
        using Key=std::tuple<int,int,int,int>;
        std::map<Key,std::pair<int,int>> cohorts;
        std::vector<std::tuple<std::size_t,int,int>> mapped;
        for(std::size_t i=0;i<out.regions.size();++i)
        {
            const auto& r=out.regions[i];
            if(!r.splitCandidate)continue;
            if(r.unsupported||r.source<0||r.group<0||r.end>out.samples.at(r.source).frames||
               r.tailEnd>out.samples.at(r.source).frames)return false;
            const auto lo=std::int64_t(r.loopStart)-r.end+r.tailStart;
            const auto hi=std::int64_t(r.loopEnd)-r.end+r.tailStart;
            if(lo<r.tailStart||hi>r.tailEnd||hi-lo<2)return false;
            const auto k=Key{r.source,r.group,r.root,r.tailEnd};
            const std::pair<int,int> bounds{int(lo),int(hi)};
            if(auto [it,added]=cohorts.emplace(k,bounds);!added&&it->second!=bounds)return false;
            mapped.emplace_back(i,int(lo),int(hi));
        }
        if(mapped.size()!=3362||cohorts.size()!=507)return false;
        for(const auto& [i,lo,hi]:mapped){out.regions[i].loopStart=lo;out.regions[i].loopEnd=hi;}
        out.warnings.insert("Erhu virtual sustain timeline normalized to physical tail: 3362 zones, 507 consistent cohorts; splice needs auditory verification");
        return true;
    }
    // Two Bluebird zones have no source object at all. Their complete
    // note/velocity coverage is already supplied by one referenced zone
    // in the exact same openness group. Do not invent recording links.
    static void resolveBluebird(Document& out)
    {
        if(out.name!="Bluebird Kit.exs"||out.regions.size()!=1705||out.groups.size()!=20||out.samples.size()!=6)return;
        const auto prefix=std::string("AnKit1:");
        for(const auto& [id,g]:out.groups)
            if(!g.exs16Bluebird||g.unsupported||g.mute||!g.name.starts_with(prefix))return;
        std::map<int,std::set<std::pair<int,int>>> coverage;
        std::map<int,std::set<int>> keys;
        std::vector<std::size_t> missing;
        for(std::size_t i=0;i<out.regions.size();++i)
        {
            const auto& r=out.regions[i];
            if(r.group<0||r.unsupported||r.loop||r.pitch||!r.oneShot||r.low!=r.high||r.start>=r.end)return;
            if(r.source<0){missing.push_back(i);continue;}
            if(out.samples.at(r.source).frames<r.end)return;
            for(int v=r.soft;v<=r.hard;++v)
                if(!coverage[r.group].emplace(r.low,v).second)return;
            keys[r.group].insert(r.low);
        }
        if(missing.size()!=2||keys.size()!=19||keys.count(16))return;
        for(auto i:missing)
        {
            const auto& r=out.regions[i];
            if(r.group!=13||r.low!=46)return;
            int cover=0;
            for(const auto& other:out.regions)
                if(other.source>=0&&other.group==r.group&&other.low==r.low&&other.high==r.high&&
                   other.soft<=r.soft&&other.hard>=r.hard&&other.root==r.root&&other.end-other.start==r.end-r.start)
                    ++cover;
            if(cover!=1)return;
        }
        std::set<int> ordinary;
        const auto hatKeys=keys.at(8);
        if(hatKeys.empty())return;
        for(const auto& [id,g]:out.groups)
        {
            if(id>=8&&id<=14)
            {
                if(g.condition!=6||g.articulationId!=id-7||g.name!="AnKit1:HH:o"+std::to_string(id-7)+":Sm"||
                   keys.at(id)!=hatKeys||coverage.at(id).size()!=hatKeys.size()*127)return;
            }
            else
            {
                if(g.condition!=0)return;
                if(!keys.count(id))continue;
                for(int k:keys.at(id))if(hatKeys.count(k)||!ordinary.insert(k).second)return;
                if(coverage.at(id).size()!=keys.at(id).size()*127)return;
            }
        }
        std::erase_if(out.regions,[](const Region& r){return r.source<0;});
        for(int id=8;id<=14;++id)
        {
            auto& g=out.groups.at(id);
            g.condition=3;g.controller=4;g.ccLow=(id-8)*128/7;g.ccHigh=(id-7)*128/7-1;
            out.warnings.insert("CC4 "+std::to_string(g.ccLow)+"-"+std::to_string(g.ccHigh)+" -> "+g.name);
        }
        out.warnings.insert("Bluebird: two unlinked overlapping hi-hat zones omitted; existing linked velocity layer covers their entire range; no sample references invented");
        out.warnings.insert("Bluebird hi-hat openness uses manual CC4 selection; source pedal DSP not reproduced");
    }

    static void resolveSplitTails(Document& out)
    {
        if(resolveErhuTails(out))return;
        using Key=std::tuple<int,int,int,int>;
        std::map<Key,const Region*> anchors;
        std::set<Key> ambiguous;
        auto key=[](const Region& r){return Key{r.source,r.root,r.tailStart,r.tailEnd};};
        for(const auto& r:out.regions)
            if(r.splitCandidate&&!r.unsupported&&r.source>=0&&r.tailStart>=r.end
                &&r.tailEnd<=out.samples.at(r.source).frames&&r.tailStart<=r.loopStart&&r.loopEnd<=r.tailEnd)
            {
                const auto k=key(r);
                if(auto [it,inserted]=anchors.emplace(k,&r);!inserted&&
                   (it->second->start!=r.start||it->second->end!=r.end||
                    it->second->loopStart!=r.loopStart||it->second->loopEnd!=r.loopEnd))ambiguous.insert(k);
            }
        // Anchors are read-only until all candidates have been normalized.
        std::vector<std::pair<int,int>> mapped(out.regions.size(),{-1,-1});
        for(std::size_t i=0;i<out.regions.size();++i)
        {
            const auto& r=out.regions[i];if(!r.splitCandidate||r.unsupported)continue;
            const auto k=key(r);const auto it=anchors.find(k);
            if(it==anchors.end()||ambiguous.count(k)||r.source<0||
               r.tailEnd>out.samples.at(r.source).frames||r.end>out.samples.at(r.source).frames)continue;
            const auto& a=*it->second;
            // Equal attack lengths corroborate the displacement. Keep each
            // layer's authored loop length, including intentional variations.
            if(r.end-r.start!=a.end-a.start)continue;
            const auto delta=std::int64_t(r.end)-a.end;
            const auto lo=std::int64_t(r.loopStart)-delta,hi=std::int64_t(r.loopEnd)-delta;
            if(lo<r.tailStart||hi>r.tailEnd||hi-lo<2)continue;
            mapped[i]={int(lo),int(hi)};
        }
        for(std::size_t i=0;i<out.regions.size();++i)
        {
            auto& r=out.regions[i];if(!r.splitCandidate)continue;
            const auto [lo,hi]=mapped[i];
            if(lo<0)
            {
                r.unsupported=true;r.tailStart=r.tailEnd=0;
                out.warnings.insert("Uncorroborated consolidated sustain segment omitted");
            }
            else
            {
                r.loopStart=lo;r.loopEnd=hi;
                out.warnings.insert("Consolidated attack and shared sustain segments mapped directly; splice needs auditory verification");
            }
        }
    }
    // Only exact adjacent velocity stacks within one group, identical key ranges,
    // no RR/unsupported rule. Avoid inventing links between different groups.
    static void applyVelocityCrossfades(Document& out)
    {
        if(out.velocityCrossfade<=0)return;
        using Key=std::tuple<int,int,int>;
        std::map<Key,std::vector<Region*>> stacks;
        for(auto& r:out.regions)
            if(!r.unsupported&&r.source>=0&&r.group>=0)
                stacks[{r.group,r.low,r.high}].push_back(&r);
        bool applied=false, skipped=false;
        for(auto& [key,list]:stacks)
        {
            const auto& g=out.groups.at(std::get<0>(key));
            if(g.unsupported||g.release||g.condition==2||list.size()<2){skipped=true;continue;}
            std::sort(list.begin(),list.end(),[](auto a,auto b){return a->soft<b->soft;});
            bool safe=true;
            // Require all actual key ranges in this group to be disjoint or
            // identical; differently shaped overlaps have ambiguous neighbors.
            for(const auto& [other,unused]:stacks)
                if(other!=key&&std::get<0>(other)==std::get<0>(key)
                   &&std::get<1>(other)<=std::get<2>(key)&&std::get<2>(other)>=std::get<1>(key))
                    {safe=false;break;}
            for(std::size_t i=0;i<list.size();++i)
                if(list[i]->soft<g.soft||list[i]->hard>g.hard||
                   (i&&list[i-1]->hard+1!=list[i]->soft))safe=false;
            if(!safe){skipped=true;continue;}
            // Bound the overlap by both adjacent layer widths. No three-way fade.
            for(std::size_t i=1;i<list.size();++i)
            {
                auto& a=*list[i-1];auto& b=*list[i];
                const int left=a.hard, right=b.soft;
                const int originalSoft=a.fadeInHigh>a.fadeInLow ? (a.fadeInLow+a.fadeInHigh+1)/2 : a.soft;
                const int width=std::min({out.velocityCrossfade,(left-originalSoft+1)/2,(b.hard-right+1)/2});
                if(width<=0){skipped=true;continue;}
                const int lo=left-width+1,hi=right+width-1;
                a.hard=hi;a.fadeOutLow=lo;a.fadeOutHigh=hi;
                b.soft=lo;b.fadeInLow=lo;b.fadeInHigh=hi;
                applied=true;
            }
        }
        if(applied)out.warnings.insert("Adjacent velocity layers use approximate native equal-power crossfades");
        if(skipped||!applied)out.warnings.insert("Some velocity crossfade stacks could not be safely mapped; original ranges retained where unresolved");
    }
    // A native keyswitch is not Apple's articulation ID event. Offer a
    // deterministic mapping only when every referenced group is exclusively
    // articulation-selected, and an unused low-note domain exists.
    static void assignArticulations(Document& out)
    {
        std::set<int> ids;
        int firstPlayable=128;
        bool mixed=false;
        for(const auto& r:out.regions)
        {
            if(r.source<0) continue;
            if(r.group<0){mixed=true;continue;}
            const auto& g=out.groups.at(r.group);
            if(g.condition!=6||g.articulationId<=0){mixed=true;continue;}
            if(!g.unsupported&&!r.unsupported)
            {
                ids.insert(g.articulationId);
                firstPlayable=std::min(firstPlayable,std::max(r.low,g.low));
            }
        }
        if(mixed || ids.empty() || ids.size()>12 || firstPlayable<static_cast<int>(ids.size()))
        {
            for(auto& [id,g]:out.groups) if(g.condition==6)
            {
                g.unsupported=true;
                out.warnings.insert("Apple articulation-ID groups require a safe exclusive native switch domain; unresolved groups omitted");
            }
            return;
        }
        int key=0;
        for(int id:ids)out.articulationSwitches.emplace(id,key++);
        for(auto& [id,g]:out.groups)if(g.condition==6)
        {
            const auto it=out.articulationSwitches.find(g.articulationId);
            if(it==out.articulationSwitches.end())g.unsupported=true;
            else g.key=it->second;
        }
        out.warnings.insert("Apple articulation IDs mapped to new Studio latched keyswitches; lowest source ID is the native default");
    }
    static void readAmplitude(const Bytes& body,bool big,Document& out)
    {
        // Apple factory parameter chunks: 100 one-byte IDs, then signed
        // 16-bit values; optional 200 16-bit ID/value pairs. Only import
        // the documented classic amplitude fields. Unknown layouts retain
        // the existing safe defaults.
        if((body.size()!=304 && body.size()!=1108) || u32(body,0,big)!=100
            || (body.size()==1108 && u32(body,304,big)!=200))
        {
            out.warnings.insert("Unknown EXS amplitude parameter layout; native defaults retained");
            return;
        }
        std::map<int,int> p;
        for(std::size_t i=0;i<100;++i)
        {
            const int id=body[4+i];
            if(!id)continue;
            const std::size_t at=104+2*i;
            const int raw=big ? (int(body[at])<<8)|body[at+1] : (int(body[at+1])<<8)|body[at];
            if(!p.emplace(id,raw<32768?raw:raw-65536).second)
            {
                out.warnings.insert("Duplicate EXS amplitude parameter ID; native defaults retained");
                return;
            }
        }
        auto get=[&](int id,int lo,int hi,int& value)
        {
            const auto it=p.find(id);
            if(it==p.end()||it->second<lo||it->second>hi) return false;
            value=it->second;return true;
        };
        int crossfade=0;
        if(get(0x61,0,127,crossfade))out.velocityCrossfade=crossfade;
        auto& a=out.amplitude;
        int gain=0,attack=0,decay=0,sustain=0,release=0,hold=0,velocity=0,lowAttack=0;
        if(get(0x07,-60,0,gain)){a.gainKnown=true;a.gainDb=static_cast<float>(gain);}
        if(get(0x52,0,127,attack)&&get(0x54,0,127,decay)&&get(0x51,0,127,sustain)&&get(0x55,0,127,release))
        {
            // Calibrated approximate EXS envelope knob law, not an exact
            // Apple DSP emulation. Normalized fourth-power, ten-second max.
            auto seconds=[](int v){const float x=static_cast<float>(v)/127.f;const float squared=x*x;return 10.f*squared*squared;};
            a.envelopeKnown=true;a.attack=seconds(attack);a.decay=seconds(decay);a.sustain=static_cast<float>(sustain)/127.f;a.release=seconds(release);
            if(get(0x58,0,127,hold))a.hold=seconds(hold);
            if(get(0x53,0,127,lowAttack)&&lowAttack!=attack)out.warnings.insert("Velocity-dependent attack approximated by high-velocity attack time");
        }
        if(get(0x5a,-60,0,velocity)){a.velocityKnown=true;a.velocity=static_cast<float>(-velocity)*100.f/60.f;}
        out.warnings.insert("EXS amplitude timing and velocity response approximated; other synthesis/modulation parameters not converted");
    }
    // Require the observed Apple factory header *and* zero-ID sample
    // blocks with the Apple sample-reference flag. Preserve the legacy
    // explicit-ID parser for any other layout. The full parse independently
    // validates object sizes, markers and links.
    static bool isAppleFactory(const Bytes& data)
    {
        if(data.size()<84)return false;
        const auto header=u32(data,12,false);
        const bool editedKeyboard=header==0x10000040u;
        if(header!=64&&header!=576&&!editedKeyboard)return false;
        const auto instrumentName=string(data,20,64);
        if(editedKeyboard&&((instrumentName!="(null)"&&instrumentName!="Chinese Kit.exs"&&instrumentName!="Upright iOS small.exs")||u32(data,4,false)!=80))return false;
        std::set<int> editedZoneIds,editedGroupIds;
        std::set<std::string> editedGroupNames;std::string firstEditedGroup;bool ordinalIds=true;
        // Alternate edited stereo snare header: accept only the complete
        // single-group/recording ordinal profile; do not weaken legacy IDs.
        const bool editedSnare=header==576;
        bool sample=false;
        int blocks=0, zones=0, groups=0, samples=0;
        for(std::size_t p=0;p<data.size();)
        {
            if(++blocks>65536 || data.size()-p<84) return false;
            const auto magic=std::string(data.begin()+p+16,data.begin()+p+20);
            if(magic!="TBOS" && magic!="JBOS") return false;
            auto length=u32(data,p+4,false);
            if(data[p+3]&0x80) length&=0x7fffu;
            if(length>data.size()-p-84) return false;
            const int type=data[p+3]&15;
            const auto body=p+84;
            if(editedKeyboard)
            {
                if(magic!="TBOS")return false;
                if(type==1)
                {
                    ++zones;
                    if(length!=136||!editedZoneIds.insert(signed32(u32(data,p+8,false))).second)return false;
                }
                if(type==2)
                {
                    if(groups==0)firstEditedGroup=string(data,p+20,64);
                    ordinalIds=ordinalIds&&u32(data,p+8,false)==static_cast<unsigned>(groups);
                    ++groups;
                    if(length!=132||!editedGroupIds.insert(signed32(u32(data,p+8,false))).second)return false;
                    editedGroupNames.insert(string(data,p+20,64));
                }
                if(type==3&&length!=592)return false;
            }
            if(editedSnare)
            {
                if(magic!="TBOS")return false;
                if(type==0&&(p!=0||length!=40||u32(data,p+8,false)!=0xffffffffu))return false;
                if(type==1)
                {
                    ++zones;
                    if(length!=128||u32(data,p+12,false)!=0x80000000u||
                       data[body]!=11||data[body+6]!=data[body+7]||
                       u32(data,body+88,false)!=0||u32(data,body+92,false)!=0)return false;
                }
                if(type==2)
                {
                    ++groups;
                    if(length!=120||u32(data,p+8,false)!=1||u32(data,p+12,false)!=0x20000000u||
                       data[body+84]!=0||data[body+73]!=0)return false;
                }
                if(type==3&&(length!=592||u32(data,p+12,false)!=0x20020000u))return false;
            }
            if(type==3)
            {
                ++samples;
                if(u32(data,p+8,false)!=0 || !(u32(data,p+12,false)&0x00020000u)) return false;
                sample=true;
            }
            p+=84+length;
        }
        if(editedKeyboard)
        {
            const std::set<std::string> toy{"Toy Piano Sus","Toy Piano Atk","Toy Piano Rel","Toy Piano Res"};
            const std::set<std::string> xylo{"Xylo Keyboard Sus","Xylo Keyboard Atk","Xylo Keyboard Rel"};
            return sample&&samples==1&&(
                (ordinalIds&&((zones==232&&groups==4&&editedGroupNames==toy)||
                (zones==810&&groups==3&&editedGroupNames==xylo)||
                (instrumentName=="Chinese Kit.exs"&&zones==1081&&groups==45&&firstEditedGroup=="Mu Yu 3-01")||
                (instrumentName=="Upright iOS small.exs"&&zones==5758&&groups==86&&firstEditedGroup=="~Rattle-d66-rr-01")||
                (instrumentName=="(null)"&&zones==748&&groups==145&&firstEditedGroup=="GB Taiko-01")))||
                (instrumentName=="(null)"&&zones==2106&&groups==30&&firstEditedGroup=="~S3 Middle - Post Attack"));
        }
        return sample&&(!editedSnare||(zones>0&&groups==1&&samples==1));
    }
    [[noreturn]] static void fail(const char* message){throw std::runtime_error(message);}
    static std::uint32_t u32(const Bytes& b,std::size_t p,bool big)
    {
        if(p>b.size()||b.size()-p<4)fail("Truncated EXS field");
        std::uint32_t value=0;
        for(int j=0;j<4;++j)value=(value<<8)|b[p+(big?j:3-j)];
        return value;
    }
    static int frame(std::uint32_t v)
    {if(v>=std::uint32_t(std::numeric_limits<int>::max()))fail("EXS frame value exceeds Studio limit");return int(v);}
    static int signed8(unsigned char v){return v<128?int(v):int(v)-256;}
    static int signed32(std::uint32_t v)
    {return v<0x80000000u?int(v):static_cast<int>(std::int64_t(v)-0x100000000ll);}
    static std::string string(const Bytes& b,std::size_t pos,std::size_t size)
    {
        if(pos>b.size()||size>b.size()-pos)fail("Truncated EXS string");
        std::string s(b.begin()+pos,b.begin()+pos+size);
        if(auto n=s.find('\0');n!=std::string::npos)s.resize(n);
        return s;
    }
};
}


