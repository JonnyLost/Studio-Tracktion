// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
using namespace studio::sampler;
namespace { bool guard = false; unsigned allocations = 0; }
void* operator new (std::size_t bytes) { if (guard) ++allocations; if (auto* p = std::malloc (bytes ? bytes : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void check (bool ok, const char* message) { if (! ok) { std::cerr << message << '\n'; std::exit (1); } }
std::shared_ptr<Sample> sample (float value)
{
    auto p = std::make_shared<Sample>(); p->rate = 48000; p->left.assign (48000, value); return p;
}
struct Rig
{
    Engine e; Bank b; float audio[2048] {};
    Rig() { e.prepare (48000); b.settings.attack = b.settings.decay = b.settings.release = 0; b.settings.gainDb = 0; b.sampleRevision = 1; }
    void use() { if (! guard) b.buildIndex(); e.use (b); }
    float render (int count = 64) { std::fill_n (audio, count, 0); e.render (audio, nullptr, count); e.publishMeters(); use(); return audio[count - 1]; }
    void on (int note = 60, int velocity = 127, int ch = 0) { e.midi (0x90 | ch, note, velocity); }
    void off (int note = 60, int ch = 0) { e.midi (0x80 | ch, note, 0); }
    void cc (int number, int value, int ch = 0) { e.midi (0xb0 | ch, number, value); }
};
int main()
{
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    {
        Rig tail; tail.b.groups.push_back ({}); Zone z; z.sample = sample (1); tail.b.zones = { z }; tail.b.settings.release = 1;
        tail.use(); tail.on(); tail.render(); tail.off(); check (tail.render() > .9f, "long release is audible");
        tail.b.groups[0].mute = true; tail.use(); check (tail.render() == 0, "mute fades voices already in release");
    }
    Rig r;
    for (int i = 0; i < 3; ++i)
    {
        Group g; g.id = i; g.trigger = GroupTrigger::keyswitch; g.key = 24 + i;
        r.b.groups.push_back (g);
        Zone z; z.folder = i; z.sample = sample (float (i + 1) / 4); r.b.zones.push_back (z);
    }
    r.use();
    r.on(); check (r.render() == .25f, "first keyswitch group is the default"); r.off(); r.render();
    r.on (25); check (r.render() == 0, "keyswitch cannot sound even inside mapped key range");
    r.off (25); r.on(); check (r.render() == .5f, "latched staccato after switch note-off");
    r.off(); r.render(); r.on (26, 127, 1); r.on (60, 127, 1);
    check (r.render() == .75f, "per-channel articulation selection"); r.off (60, 1); r.render();
    r.b.groups[1].mute = true; r.use(); r.on(); check (r.render() == 0, "muted selected articulation is silent");
    r.b.groups[1].mute = false; r.b.groups[0].solo = true; r.use(); r.on(); check (r.render() == 0, "solo excludes other groups");
    r.on (24); r.on(); check (r.render() == .25f, "solo group plays"); r.off(); r.render();
    r.b.groups[0].solo = false;
    for (auto& g : r.b.groups) { g.trigger = GroupTrigger::controller; g.controller = 20; g.ccLow = g.id * 40; g.ccHigh = g.id == 2 ? 127 : g.ccLow + 39; }
    r.use(); r.cc (20, 90); r.on(); check (r.render() == .75f, "CC value range selects group"); r.off(); r.render();
    r.cc (20, 12); r.on(); check (r.render() == .25f, "CC switching changes next strike"); r.off(); r.render();
    // Release trigger follows the original strike even if articulation changes while held.
    auto release = r.b.groups[0]; release.id = 3; release.releaseTrigger = true; r.b.groups.push_back (release);
    Zone releaseZone; releaseZone.folder = 3; releaseZone.sample = sample (.125f); r.b.zones.push_back (releaseZone);
    ++r.b.sampleRevision; r.use(); r.cc (20, 12); r.on(); r.render(); r.cc (20, 90); r.off();
    check (r.render() == .125f, "release uses original group activation");
    r.e.panic(); r.cc (20, 12); r.cc (64, 127); r.on(); r.render(); r.off();
    check (r.render() == .25f, "pedal delays release sample"); r.cc (64, 0); check (r.render() == .125f, "pedal lift fires release sample");
    r.e.panic(); r.on(); r.render(); r.cc (120, 0); check (r.render() == 0, "all sound off clears release history"); r.off(); check (r.render() == 0, "no release resurrection after panic");
    // NL7.3.8: explicitly live omni switches share state across keyboards;
    // sequenced switches and explicit channel maps remain independent.
    {
        Rig x;
        for(int i=0;i<2;++i){
            Group g;g.id=i;g.trigger=GroupTrigger::keyswitch;g.key=24+i;
            Zone z;z.folder=i;z.low=48;z.high=84;z.sample=sample(float(i+1)*.125f);
            x.b.groups.push_back(g);x.b.zones.push_back(z);
        }
        x.use();
        x.e.midi(0x91,25,100,true);x.e.midi(0x81,25,0,true);x.render();
        check(x.e.activeKeyswitch(1)==25&&x.e.activeKeyswitch(16)==25,"live omni key shared");
        x.on(60,127,5);check(x.render()==.25f,"other keyboard channel sounds selected switch");x.off(60,5);x.render();
        x.on(24,127,0);x.off(24,0);x.render();
        check(x.e.activeKeyswitch(1)==24&&x.e.activeKeyswitch(6)==25,"sequenced state stays independent");
        x.b.groups[1].channel=2;++x.b.switchRevision;x.use();
        x.e.midi(0x91,25,100,true);x.render();
        check(x.e.activeKeyswitch(2)==25&&x.e.activeKeyswitch(1)!=25,"explicit channel not shared");
    }
    // NL7.3.6: standard C-1 aliases never overwrite authored notes.
    {
        Rig x;
        for(int i=0;i<3;++i){
            Group g;g.id=i;g.trigger=GroupTrigger::keyswitch;g.key=24+i;
            if(i==2)g.channel=2;
            Zone z;z.folder=i;z.low=48;z.high=84;z.sample=sample(float(i+1)*.125f);
            x.b.groups.push_back(g);x.b.zones.push_back(z);
        }
        Zone low;low.low=low.high=0;low.root=0;low.sample=sample(.1f);
        Group normal;normal.id=3;low.folder=3;
        x.b.groups.push_back(normal);x.b.zones.push_back(low);x.use();
        check(x.b.switchAliases[0][0]==-1&&x.b.switchAliases[0][1]==24
            &&x.b.switchAliases[0][2]==25&&x.b.switchAliases[0][3]==-1
            &&x.b.switchAliases[1][3]==26,"safe channel-specific low aliases");
        x.on(0);check(x.render()==.1f,"low musical key is preserved");x.off(0);x.render();
        x.on(2);check(x.render()==0&&x.e.activeKeyswitch(1)==25,"alias selects original switch silently");
        x.off(2);x.on();check(x.render()==.25f,"aliased articulation plays");x.off();x.render();
        x.on(3,127,1);x.off(3,1);x.on(60,127,1);
        check(x.render()==.375f&&x.e.activeKeyswitch(2)==26,"channel-specific alias");
        x.off(60,1);x.render();x.on(24);x.off(24);x.on();check(x.render()==.125f,"authored switch retained");
    }
    // NL7.3.2: explicit piano policy. The damper is per pitch, not per
    // strike; ordinary release samples fire once for the latest strike.
    {
        Rig x;
        x.b.settings.pedalMode=PedalMode::piano;
        Zone a; a.low=a.high=a.root=60; a.sample=sample(.25f);
        Group attack; attack.id=0;
        Group key; key.id=1; key.releaseTrigger=key.releaseKey=true;
        key.trigger=GroupTrigger::controller; key.controller=64; key.ccLow=64;
        key.extraCcCount=1; key.extraCc[0]={67,64,127};
        Zone k=a; k.folder=1; k.sample=sample(.125f); k.end=128;
        Group damper; damper.id=2; damper.releaseTrigger=true;
        damper.trigger=GroupTrigger::controller; damper.controller=20; damper.ccHigh=63;
        damper.extraCcCount=1; damper.extraCc[0]={64,0,63};
        Zone d=a; d.folder=2; d.sample=sample(.5f); d.end=128;
        x.b.groups={attack,key,damper}; x.b.zones={a,k,d}; x.use();
        x.on(); check(x.render()==.25f,"piano initial strike");
        x.cc(64,127); x.cc(67,127); x.cc(20,127); x.off();
        check(x.render()==.375f,"physical key release uses event-time sustain and soft pedal");
        x.render(128);
        check(x.render()==.25f,"piano sustained first strike");
        x.cc(20,0); x.on(); check(std::abs(x.render(512)-.375f)<1e-5f,"repeated piano strikes overlap with gradual damping");
        x.cc(64,0); check(std::abs(x.render()-.375f)<1e-5f,"held key keeps damper raised on pedal lift");
        x.cc(20,127); x.off();
        check(x.render()==.5f,"one damper release uses original non-pedal gate and current pedal");
        x.render(128); x.off(); check(x.render()==0,"duplicate key off does not repeat damper sample");
        x.e.panic(); x.use(); x.cc(64,127); x.on(); x.render(); x.off(); x.render();
        x.on(); x.render(512); x.off(); check(std::abs(x.render()-.375f)<1e-5f,"two released strikes sustain until pedal lift");
        x.cc(64,0); check(x.render()==.5f,"one release for damped pitch after repeated strikes");
        x.render(128); x.cc(64,0); check(x.render()==0,"duplicate pedal lift does not retrigger release");
        x.e.panic(); x.use(); x.on(); x.render(); x.cc(64,127); x.off(); x.render();
        x.cc(120,0); x.cc(64,0); check(x.render()==0,"piano all sound off clears held strikes");
        // Policy is opt-in, and changing it clears prior event snapshots.
        x.on(); x.render(); x.b.settings.pedalMode=PedalMode::sustain; x.use();
        check(x.render()==0,"piano policy change clears sounding notes");
        x.cc(64,127); x.on(); x.render(); x.off(); x.render();
        x.on(); check(x.render()==.25f,"legacy sustain retains replacement retrigger");
    }
    // NL7.3.5: repeated piano attacks cannot build an unlimited stack
    // of undamped copies. Preserve a different held pitch and legacy mode.
    {
        Rig x; x.b.settings.pedalMode=PedalMode::piano; x.b.settings.polyphony=64;
        Zone a; a.low=a.high=a.root=60; a.sample=sample(.25f);
        Zone b=a; b.low=b.high=b.root=62; b.sample=sample(.125f);
        x.b.zones={a,b};x.use();
        allocations=0;guard=true;
        x.on(62);x.cc(64,127);
        for(int strike=0;strike<50;++strike){
            x.on(); const auto end=x.render(512);
            check(end>=.375f&&end<.6251f,"repeated pitch settled amplitude bounded");
            for(int i=0;i<512;++i)check(std::abs(x.audio[i])<.8751f,"restrike transition bounded");
            x.off();x.render(64);
            check(x.e.activeVoices()<=7,"old restrained strikes retire");
        }
        x.cc(64,0);check(x.render()==.125f,"other physically held pitch unaffected");
        x.off(62);check(x.render()==0,"all notes release");
        guard=false;
        check(allocations==0,"restrike damping allocates nothing");
    }
    // NL7.3.3: independent live stops, compound gates and channel isolation.
    {
        Rig x;
        x.b.settings.pedalMode=PedalMode::liveLayers;
        x.b.settings.release=.05f;
        Group main; main.id=0;
        Group stop; stop.id=1; stop.trigger=GroupTrigger::controller; stop.controller=20; stop.ccLow=64;
        Group vowel=stop; vowel.id=2; vowel.controller=21; vowel.extraCcCount=1; vowel.extraCc[0]={22,64,127};
        Group complex=stop; complex.id=3; complex.controller=23;
        Zone a; a.low=a.high=a.root=60; a.sample=sample(.125f);
        Zone b=a; b.folder=1; b.sample=sample(.25f);
        Zone c=a; c.folder=2; c.sample=sample(.5f);
        Zone d=a; d.folder=3; d.sample=sample(.0625f); d.oneShot=true;
        x.b.groups={main,stop,vowel,complex}; x.b.zones={a,b,c,d}; x.use();
        check(x.b.liveLayerGroups.test(1)&&x.b.liveLayerGroups.test(2)&&!x.b.liveLayerGroups.test(3),"only compatible whole groups can switch live");
        allocations=0; guard=true;
        x.on(); check(x.render(512)==.125f,"initial stop combination");
        x.cc(20,127); check(x.render(512)==.375f,"new stop opens while held");
        x.cc(20,127); check(x.render(512)==.375f,"duplicate controller does not retrigger");
        x.cc(21,127); check(x.render(512)==.375f,"compound gate still closed");
        x.cc(22,127); check(x.render(512)==.875f,"additional live layer opens after both conditions");
        x.cc(23,127); check(x.render(512)==.875f,"one-shot group retains note-on policy");
        x.cc(20,0); check(x.render(512)==.625f,"closing a stop preserves other layers");
        x.cc(21,0,1); check(x.render(512)==.625f,"other MIDI channel cannot change held stops");
        x.cc(121,0); check(x.render(512)==.125f,"controller reset closes live layers");
        x.off(); x.render(2048); check(x.render(512)==0,"released keys do not reopen");
        x.cc(20,127); check(x.render(512)==0,"controller cannot sound an unheld key");
        x.on(); check(x.render(512)==.375f,"next strike selects current registration");
        x.cc(120,0); check(x.render(512)==0,"all sound off clears live note state");
        x.cc(20,0); x.cc(20,127); check(x.render(512)==0,"no live note resurrection");
        guard=false;
        check(allocations==0,"live controller layer changes allocate nothing on audio thread");
        x.b.settings.pedalMode=PedalMode::sustain; x.use();
        x.cc(20,0); x.on(); check(x.render(512)==.125f,"legacy note-on gate");
        x.cc(20,127); check(x.render(512)==.125f,"legacy mode does not switch held layers");
        x.e.panic();
    }
    // NL3.1: range keyswitch AND two controller conditions, high group ids,
    // and separate release_key / pedal-delayed release events.
    {
        Rig x;
        Group attack; attack.id=64; attack.trigger=GroupTrigger::keyswitch; attack.key=24; attack.keyHigh=26;
        attack.switchLow=24; attack.switchHigh=28; attack.switchDefault=-1;
        attack.extraCcCount=2; attack.extraCc[0]={1,64,127}; attack.extraCc[1]={20,10,40};
        auto keyRelease=attack; keyRelease.id=100; keyRelease.releaseTrigger=true; keyRelease.releaseKey=true;
        auto pedalRelease=attack; pedalRelease.id=127; pedalRelease.releaseTrigger=true;
        Zone a; a.folder=64; a.sample=sample(.25f); a.low=a.high=60;
        Zone k=a; k.folder=100; k.sample=sample(.125f); k.end=128;
        Zone p=a; p.folder=127; p.sample=sample(.5f); p.end=128;
        x.b.groups={attack,keyRelease,pedalRelease}; x.b.zones={a,k,p}; x.use();
        x.on(25); x.off(25); x.cc(1,100); x.cc(20,0); x.on(); check(x.render()==0,"combined CC rejects unmatched condition"); x.off();
        x.cc(20,20); x.on(28); x.off(28); x.on(); check(x.render()==0,"unused switch within domain deselects range"); x.off();
        x.on(25); x.off(25); x.cc(64,127); x.on(); check(x.render()==.25f,"range switch AND controller gates");
        x.on(28); x.off(28); x.cc(20,0); x.off(); check(x.render()==.375f,"physical key release retains original strike and ignores sustain");
        x.off(); x.render(128); check(x.render()==.25f,"repeated key-up does not retrigger key release");
        x.cc(64,0); check(x.render()==.5f,"high-id release fires once at pedal lift");
        x.render(128); x.cc(64,0); check(x.render()==0,"repeated pedal lift has no release");
        Group invalid=attack; invalid.keyHigh=23; check(!validGroup(invalid),"invalid range rejected");
        invalid=attack; invalid.extraCc[0].controller=128; check(!validGroup(invalid),"invalid CC rejected");
        invalid=attack; invalid.releaseKey=true; check(!validGroup(invalid),"key release must also be a release trigger");
        x.e.panic(); x.b.groups.clear(); x.b.zones.assign(1189,a); 
        for(auto& z:x.b.zones){z.folder=0;z.low=z.high=61;}
        x.b.zones.back().low=x.b.zones.back().high=60;
        ++x.b.sampleRevision; x.use(); check(x.b.indexed&&x.b.eventZones[0][60].size()==1,"large instrument builds complete index");
        x.on(); check(x.render()==.25f,"region beyond old limit plays");
        x.e.panic();
        // Independent sequence id beyond old sixteen-group ceiling.
        x.b.zones={a,a}; for(auto& z:x.b.zones){z.folder=0;z.group=128;}
        x.b.zones[1].sample=sample(.5f); ++x.b.sampleRevision;x.use();
        x.on(); check(x.render()==.25f,"high-id sequence first");x.off();x.render();
        x.on();check(x.render()==.5f,"high-id sequence second");
    }
    {
        Rig x; auto victim=Zone{}, incoming=Zone{};
        victim.sample=sample(.25f); victim.low=victim.high=victim.root=60;
        victim.oneShot=true; victim.chokeGroup=2; victim.offBy=1; victim.chokeSeconds=.01f;
        incoming.sample=sample(.5f); incoming.low=incoming.high=incoming.root=61;incoming.chokeGroup=1;
        x.b.zones={victim,incoming};x.use();x.on(60);check(x.render()==.25f,"choke victim sounds");
        x.on(61,127,1);check(x.render()==.75f,"other MIDI channel does not choke");
        x.off(61,1);x.render();x.on(61);const auto first=x.render();
        check(first>.5f&&first<.75f,"timed choke begins a gradual fade");
        check(x.render(512)==.5f,"timed choke silences victim within duration");
    }
    // Complementary linear velocity ramps sum to one across their overlap.
    Zone soft, loud; soft.soft = 1; soft.hard = 95; soft.fadeOut = 32; loud.soft = 64; loud.hard = 127; loud.fadeIn = 32;
    for (int v = 64; v <= 95; ++v) check (std::abs (velocityWeight (soft, v) + velocityWeight (loud, v) - 1) < .00001f, "complementary velocity crossfade");
    r.b.groups.clear(); soft.sample = sample (1); loud.sample = soft.sample; r.b.zones = { soft, loud }; ++r.b.sampleRevision; r.use();
    r.on (60, 80); check (std::abs (r.render() - 80.0f / 127) < .00001f, "crossfade affects rendered audio");
    r.e.panic(); r.e.preview (3, 0, 60, 100, 0); check (r.render() > 0, "selected-zone audition bypasses velocity limits");
    // Adjustable loop blend produces a real, measurable change in the tail.
    auto wave = sample (0); std::fill (wave->left.begin() + 100, wave->left.begin() + 200, 1);
    Zone loop; loop.sample = wave; loop.loop = true; loop.loopStart = 0; loop.loopEnd = 200; loop.loopCrossfade = 0;
    r.e.panic(); r.b.zones = { loop }; ++r.b.sampleRevision; r.use(); r.on(); const float hard = r.render (190);
    r.e.panic(); r.b.zones[0].loopCrossfade = 40; ++r.b.sampleRevision; r.use(); r.on(); const float blended = r.render (190);
    check (hard == 1 && blended < .5f, "loop crossfade has an audible effect");
    // Exercise publication, controllers, note/release triggers and rendering while global new is guarded.
    r.e.panic(); r.b.zones.assign (maxZones, loop); r.b.settings.polyphony = maxVoices;
    Group attackGroup; attackGroup.trigger = GroupTrigger::keyswitch; attackGroup.key = 24;
    Group releaseGroup; releaseGroup.id = 1; releaseGroup.releaseTrigger = true;
    r.b.groups = { attackGroup, releaseGroup };
    for (int i = 64; i < maxZones; ++i) r.b.zones[static_cast<std::size_t> (i)].folder = 1;
    r.use();
    guard = true;
    for (int i = 0; i < 100; ++i) { r.use(); r.on (24); r.on (60 + i % 12); r.cc (1, i % 128); r.render(); r.off (60 + i % 12); }
    r.e.panic(); guard = false;
    check (allocations == 0, "audio operations must not allocate");
    // Exercise the new modulation path with active continuous routing, a
    // flexible envelope and per-voice oscillator under the allocation guard.
    Zone modZone=loop;modZone.sfz.enabled=true;modZone.sfz.velocityTrack=0;
    auto& program=modZone.sfz.mod;program.active=true;program.count=1;
    program.routes[0].source=22;program.routes[0].target=lfoParam(0,1);program.routes[0].depth=50;program.routes[0].smoothMs=100;
    for(int i=0;i<128;++i)program.routes[0].curve[i]=static_cast<std::int16_t>(i*32767/127);
    program.lfos[0].enabled=true;program.base[lfoParam(0,0)]=5;
    program.egs[0].count=2;program.egs[0].sustain=1;program.base[egParam(0,1)]=.1f;
    program.base[egParam(0,4)]=-1;program.base[egParam(0,8)]=50;
    modZone.sfz.timbre.eqEnabled[0]=true;modZone.sfz.timbre.lowpass=4;
    program.base[eqParam(0,0)]=2000;program.base[eqParam(0,1)]=4;program.base[eqParam(0,2)]=-12;program.base[modCutoff]=10000;
    program.count=2;program.routes[1]=program.routes[0];program.routes[1].source=1;program.routes[1].target=eqParam(0,2);program.routes[1].depth=18;
    r.b.groups.clear();r.b.zones={modZone};++r.b.sampleRevision;r.use();
    guard=true;
    for(int n=48;n<64;++n)r.on(n);
    for(int i=0;i<64;++i){r.use();r.cc(22,i*2);r.render();}
    for(int n=48;n<64;++n)r.off(n);
    r.render();r.e.panic();guard=false;
    check(allocations==0,"active native modulation must not allocate on the audio thread");

    // NL4.2: a positive source group is shared by distinct articulation
    // folders, while unrelated groups and MIDI channels remain independent.
    {
        auto rig=std::make_unique<Rig>();
        auto& q=*rig;q.b.settings.polyphony=16;
        Group g;g.id=0;g.trigger=GroupTrigger::keyswitch;g.key=24;
        Group next=g;next.id=1;next.key=25;
        Group other=g;other.id=2;other.key=26;
        Group tail=next;tail.id=3;tail.releaseTrigger=true;
        q.b.groups={g,next,other,tail};
        Zone a;a.folder=0;a.sample=sample(.125f);a.sfz.enabled=true;a.sfz.velocityTrack=0;
        a.sfz.release=.5f;a.sfz.sourcePolyGroup=1;a.sfz.sourcePolyphony=1;a.sfz.sourceNotePolyphony=1;
        Zone b=a;b.folder=1;b.sample=sample(.25f);
        Zone c=a;c.folder=2;c.sample=sample(.0625f);c.sfz.sourcePolyGroup=2;
        Zone t=b;t.folder=3;t.sample=sample(.03125f);
        q.b.zones={a,b,c,t};q.use();
        q.on(60);check(std::abs(q.render()-.125f)<1e-5f,"NL4.2 first quota attack");
        q.on(25);q.on(62);q.render(300);
        check(std::abs(q.render()-.25f)<1e-5f,"NL4.2 shared group quota across switches");
        q.on(26);q.on(64);q.render();
        check(std::abs(q.render()-.3125f)<1e-5f,"NL4.2 unrelated source group retained");
        q.on(24,127,1);q.on(65,127,1);q.render();
        check(std::abs(q.render()-.4375f)<1e-5f,"NL4.2 independent MIDI channel");
        q.off(62);q.render();
        check(q.e.activeVoices()==4,"NL4.2 natural release plus separate recorded tail retained");
        q.on(25);q.on(67);q.render(300);
        check(q.e.activeVoices()==5,"NL4.2 new attack does not consume recorded release quota");
        q.e.panic();q.b.groups.clear();Zone p=a;p.folder=0;p.oneShot=true;p.sfz.sourcePolyphony=0;p.sfz.sourceNotePolyphony=1;
        q.b.zones={p};++q.b.sampleRevision;q.use();
        allocations=0;guard=true;
        q.on(60);q.render();q.on(62);q.render();q.on(60);q.render(300);
        guard=false;
        check(q.e.activeVoices()==2&&std::abs(q.render()-.25f)<1e-5f,"NL4.2 per-note quota preserves other pitch");
        check(allocations==0,"NL4.2 voice quotas allocate nothing on audio thread");
    }
    std::cout << "Keyswitch/CC groups, mute/solo, releases, crossfades and allocation-free rendering passed.\n";
}
