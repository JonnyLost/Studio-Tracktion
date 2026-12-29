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
    std::array<int,4> envelopeOffset{}; // attack/decay/release milliseconds, sustain percentage points
    bool mute=false, release=false, unsupported=false;
};
struct Region
{
    std::string name;
    int source=-1, group=-1, root=60, low=0, high=127, soft=1, hard=127;
    int start=0, end=0, loopStart=0, loopEnd=0, crossfadeMs=0, fine=0, coarse=0, gain=0, pan=0;
    bool pitch=true, oneShot=false, loop=false, releaseTail=false, equalPower=false, unsupported=false;
    bool emptyEndLoop=false, splitCandidate=false;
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
    int velocityCrossfade=0;
    std::map<int,int> articulationSwitches; // Source articulation ID -> assigned native MIDI note.
};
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
                if(id<0||!ids.insert(id).second)fail("Duplicate/invalid EXS zone ID");
                if(static_cast<int>(out.regions.size())>=limit)fail("EXS exceeds Studio zone limit; no partial import");
                Region r;
                r.name=name;r.root=body[1];r.fine=signed8(body[2]);r.pan=signed8(body[3]);r.gain=signed8(body[4]);
                r.low=body[6];r.high=body[7];
                const auto flags=body[0],loopFlags=body[33];
                r.pitch=(flags&2)==0;r.oneShot=(flags&1)!=0;r.loop=(loopFlags&1)!=0;
                r.releaseTail=(loopFlags&4)!=0;r.equalPower=(loopFlags&2)!=0;
                if(flags&8){r.soft=std::max(1,int(body[9]));r.hard=body[10];}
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
                        if((body.size()==128||body.size()==148)&&r.end>r.start&&r.loopStart>=r.end
                            &&r.loopEnd-r.loopStart>=2&&flags==0&&loopFlags==1&&body[34]==0&&body[77]==0&&body[79]==0)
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
                if((flags&4)||(r.loop&&body[34]!=0)||(r.oneShot&&r.loop))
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
                if(appleFactory && (g.condition==5 || (body.size()>92 && body[92]!=0)))
                {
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
            if(r.source>=0&&!out.samples.count(r.source))fail("EXS zone references missing sample object");
            if(r.group>=0&&!out.groups.count(r.group))fail("EXS zone references missing group object");
            if(r.emptyEndLoop)
            {
                if(r.source>=0&&out.samples.at(r.source).frames==r.end&&!r.oneShot)
                {
                    r.loop=false;r.releaseTail=false;r.loopStart=0;r.loopEnd=0;r.crossfadeMs=0;
                    out.warnings.insert("Empty loop at verified source end treated as unlooped playback");
                }
                else {r.unsupported=true;out.warnings.insert("Empty loop without matching source length omitted");}
            }
        }
        if(appleFactory)
        {
            resolveSplitTails(out);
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
        }
        return out;
    }
private:
    // Apple's consolidated-piano layouts use an attack plus a separately
    // addressed sustain segment. Sibling zones share the same physical tail
    // while their loop coordinates are translated by the attack displacement.
    // Require a same-source/same-root anchor with physical loop bounds; never
    // guess a destination by extending into the next recording.
    static void resolveSplitTails(Document& out)
    {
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
        if(data.size()<84 || u32(data,12,false)!=64) return false;
        bool sample=false;
        int blocks=0;
        for(std::size_t p=0;p<data.size();)
        {
            if(++blocks>65536 || data.size()-p<84) return false;
            const auto magic=std::string(data.begin()+p+16,data.begin()+p+20);
            if(magic!="TBOS" && magic!="JBOS") return false;
            auto length=u32(data,p+4,false);
            if(data[p+3]&0x80) length&=0x7fffu;
            if(length>data.size()-p-84) return false;
            if((data[p+3]&15)==3)
            {
                if(u32(data,p+8,false)!=0 || !(u32(data,p+12,false)&0x00020000u)) return false;
                sample=true;
            }
            p+=84+length;
        }
        return sample;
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


