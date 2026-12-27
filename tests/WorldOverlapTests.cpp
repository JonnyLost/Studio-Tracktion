// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include "../WorldReview.h"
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
    std::puts("World native note-overlap tests passed");
}
