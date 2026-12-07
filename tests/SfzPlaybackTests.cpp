// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace studio::sampler;

int main()
{
    auto sample = std::make_shared<Sample>();
    sample->rate = 48000;
    sample->left.resize (4096, 0.5f);
    for (int i = 128; i < 4096; ++i) sample->left[static_cast<std::size_t> (i)] = 0.25f;
    Bank bank;
    bank.sampleRevision = 1;
    bank.settings.gainDb = 0;
    Zone z;
    z.sample = sample;
    z.sfz.enabled = true;
    z.sfz.attack = z.sfz.decay = 0;
    z.sfz.release = 0.05f;
    z.sfz.velocityTrack = 0;
    z.sfz.pan = -100;
    z.sfz.fadeInLow = 20; z.sfz.fadeInHigh = 80; z.sfz.powerFade = false;
    assert (velocityWeight (z, 20) == 0.0f && velocityWeight (z, 50) == 0.5f && velocityWeight (z, 80) == 1.0f);
    z.sfz.powerFade = true;
    assert (std::abs (velocityWeight (z, 50) - std::sqrt (0.5f)) < 1e-6f);
    z.sfz.fadeInLow = z.sfz.fadeInHigh = 0;
    z.loop = true; z.loopStart = 0; z.loopEnd = 128; z.loopCrossfade = 0;
    z.sfz.sustainLoop = true;
    bank.zones.push_back (z);
    Group group; group.trigger = GroupTrigger::keyswitch; group.key = 24; group.switchDefault = -1;
    bank.groups.push_back (group);
    Engine engine;
    engine.prepare (48000);
    std::array<float, 256> left {}, right {};
    auto render = [&]
    {
        left.fill (0); right.fill (0);
        engine.render (left.data(), right.data(), 256);
        engine.publishMeters();
    };
    engine.use (bank); engine.midi (0x90, 60, 70); render();
    assert (left[100] == 0.0f);
    engine.use (bank); engine.midi (0x90, 24, 100); engine.midi (0x90, 60, 70); render();
    assert (std::abs (left[200] - 0.5f) < 1e-6f && right[200] == 0.0f);
    engine.use (bank); engine.midi (0x80, 60, 0); render();
    assert (left[200] > 0.1f && left[200] < 0.25f); // sustain loop exits into quieter tail
    engine.panic();
    bank.groups[0].switchDefault = 24;
    bank.zones[0].sfz.velocityTrack = 100;
    engine.use (bank); engine.midi (0x90, 60, 64); render();
    const auto expected = 0.5f * (64.0f / 127.0f) * (64.0f / 127.0f);
    assert (std::abs (left[200] - expected) < 1e-6f);

    // Mirror the hosted audio block lifecycle: publishMeters releases
    // the borrowed bank; each new block reacquires it before MIDI/render.
    engine.panic();
    auto& mapped=bank.zones[0].sfz;
    mapped.velocityTrack=0;mapped.cc1GainEnabled=true;mapped.cc1Default=64;
    for(int i=0;i<128;++i)mapped.cc1Gain[std::size_t(i)]=float(i)/127;
    auto block=[&](int status=0,int data1=0,int data2=0){
        engine.use(bank);
        if(status)engine.midi(status,data1,data2);
        render();
    };
    block(0x90,60,100);
    const float atDefault=left[200];
    block(0xb0,1,127);
    for(int i=0;i<12;++i)block();
    const float atFull=left[200];
    block(0xb0,1,0);
    for(int i=0;i<12;++i)block();
    const float atZero=left[200];
    if(!(atDefault>.24f&&atDefault<.26f&&atFull>.49f&&atZero<.001f)){
        std::fprintf(stderr,"CC1 sustained dynamics: default=%g full=%g zero=%g\n",double(atDefault),double(atFull),double(atZero));
        return 1;
    }
    block(0xb0,1,127);for(int i=0;i<12;++i)block();
    block(0xb1,1,0);
    if(left[200]<.49f){std::fprintf(stderr,"CC1 channel isolation: %g\n",double(left[200]));return 1;}
    block(0xb0,11,64);
    if(!(left[200]>.24f&&left[200]<.26f)){std::fprintf(stderr,"CC11 independence: %g\n",double(left[200]));return 1;}
    engine.panic();mapped.cc1GainEnabled=false;
    engine.use(bank);engine.midi(0xb0,1,0);engine.midi(0x90,60,100);render();
    if(std::abs(left[200]-.5f)>1e-6f){std::fprintf(stderr,"Unmapped CC1 legacy response: %g\n",double(left[200]));return 1;}
    // G1.10: musical dynamics never silence the sounding note at wheel minimum.
    engine.panic();mapped.cc1GainEnabled=true;mapped.cc1Default=127;
    for(int i=0;i<128;++i)mapped.cc1Gain[std::size_t(i)]=float(std::max(1,i)+1)/128;
    block(0x90,60,100);
    if(std::abs(left[200]-.5f)>1e-6f)return 1;
    block(0xb0,1,0);for(int i=0;i<16;++i)block();
    const float ppp=left[200];
    if(std::abs(ppp-.5f*2.f/128)>1e-5f||ppp<=0)return 1;
    block(0xb0,1,1);for(int i=0;i<16;++i)block();
    if(std::abs(left[200]-ppp)>1e-5f)return 1;
    block(0xb0,1,127);for(int i=0;i<16;++i)block();
    if(std::abs(left[200]-.5f)>1e-5f)return 1;
    // Channel volume and expression can still intentionally mute the note.
    block(0xb0,11,0);if(left[200]!=0)return 1;
    std::puts ("G1.10: ppp floor, fff ceiling, held-note dynamics and independent mute passed.");
    // Compare an ordinary tongued note with CC64 legato. The fixture
    // has a pronounced first 128 frames, followed by a quieter body.
    engine.panic();mapped.cc1GainEnabled=false;mapped.attack=0;mapped.release=.005f;
    bank.zones[0].loopEnd=2048;
    bank.zones[0].sfz.sustainLoop=false;
    bank.settings.pedalMode=PedalMode::legato;
    block(0x90,60,100);
    if(std::abs(left[10]-.5f)>1e-6f)return 1;
    block(0xb0,64,127);
    block(0x90,62,100);
    if(engine.activeVoices()!=2)return 1; // manual overlap remains polyphonic
    block(0x80,60,0);for(int i=0;i<4;++i)block();
    if(engine.activeVoices()!=1||engine.noteActive(60)||!engine.noteActive(62))return 1;
    block(0x80,62,0);for(int i=0;i<4;++i)block();
    if(engine.activeVoices()!=0)return 1; // pedal down, no held-note latch
    block(0x90,60,100);
    if(!(left[10]>0&&left[10]<.05f&&std::abs(left[250]-.25f)<.001f)){
        std::fprintf(stderr,"Legato attack: early=%g body=%g\n",double(left[10]),double(left[250]));return 1;
    }
    block(0x80,60,0);for(int i=0;i<4;++i)block();
    block(0xb0,64,0);block(0x90,60,100);
    if(std::abs(left[10]-.5f)>1e-6f)return 1;
    // Keyboard mode must retain true sustain and release when pedal lifts.
    engine.panic();bank.settings.pedalMode=PedalMode::sustain;
    block(0xb0,64,127);block(0x90,60,100);block(0x80,60,0);
    for(int i=0;i<4;++i)block();
    if(engine.activeVoices()!=1)return 1;
    block(0xb0,64,0);for(int i=0;i<4;++i)block();
    if(engine.activeVoices()!=0)return 1;
    std::puts ("G1.10: CC64 manual legato attack, note-off, overlap and keyboard sustain passed.");
    // G1.11: constant body samples make overlap gain measurable.
    engine.panic();bank.settings.pedalMode=PedalMode::legato;
    auto body=std::make_shared<Sample>();body->rate=48000;
    body->left.resize(4096,.5f);
    bank.zones[0].sample=body;bank.zones[0].loopEnd=2048;
    mapped.attack=0;mapped.release=.001f;
    mapped.cc1GainEnabled=true;mapped.cc1Default=127;
    for(int i=0;i<128;++i)mapped.cc1Gain[i]=float(std::max(1,i)+1)/128;
    block(0xb0,64,127);block(0x90,60,100);block();
    if(std::abs(left[250]-.5f)>1e-5f)return 1;
    block(0x90,62,100);block();
    if(std::abs(left[250]-.5f)>1e-5f){
        std::fprintf(stderr,"G1.11 legato overlap=%g\n",double(left[250]));return 1;
    }
    block(0x80,60,0);for(int i=0;i<4;++i)block();
    if(std::abs(left[250]-.5f)>1e-5f)return 1;
    block(0x80,62,0);
    if(left[0]<.49f||left[100]<.2f||left[250]!=0){
        std::fprintf(stderr,"G1.11 release fade: %g %g %g\n",double(left[0]),double(left[100]),double(left[250]));return 1;
    }

    // Recorded tail starts smoothly and inherits a quiet held note's
    // CC1 only when the release region lacks its own authored mapping.
    engine.panic();Group tailGroup;tailGroup.id=1;tailGroup.releaseTrigger=true;
    bank.groups.push_back(tailGroup);
    Zone tail=bank.zones[0];tail.folder=1;tail.loop=false;tail.oneShot=true;
    tail.sfz.cc1GainEnabled=false;tail.sfz.attack=0;
    bank.zones.push_back(tail);
    block(0xb0,1,0);block(0x90,60,100);block(0x80,60,0);block();
    if(std::abs(left[250]-.5f*2.f/128)>1e-5f){
        std::fprintf(stderr,"G1.11 release CC1 inheritance=%g\n",double(left[250]));return 1;
    }
    engine.panic();bank.zones.pop_back();bank.groups.pop_back();

    // Release while already inside a source loop blend. The first
    // post-release frame must equal the previous rendered frame.
    auto& sustainZone=bank.zones[0];
    auto wave=std::make_shared<Sample>();wave->rate=48000;
    wave->left.resize(4096,.5f);
    for(int i=0;i<128;++i)wave->left[i]=-.5f;
    sustainZone.sample=wave;sustainZone.loopStart=0;sustainZone.loopEnd=300;
    sustainZone.loopCrossfade=75;sustainZone.sfz.sustainLoop=true;
    sustainZone.sfz.cc1GainEnabled=false;sustainZone.sfz.release=.05f;
    block(0x90,60,100);const float previous=left[255];
    block(0x80,60,0);
    if(std::abs(left[0]-previous)>1e-6f){
        std::fprintf(stderr,"G1.11 loop exit=%g previous=%g\n",double(left[0]),double(previous));return 1;
    }
    if(left[200]<.25f)return 1; // physical tail still plays
    std::puts ("G1.11: legato overlap, minimum release fade, recorded tail CC1 and loop-exit continuity passed.");
    // G1.12: sample the CC21 release at note-off, including initial default
    // and live controller override. Original CC64 groups select authored
    // offsets without a second generic attack or overlap compensation.
    engine.panic();
    sustainZone.sample=body;sustainZone.loopStart=0;sustainZone.loopEnd=2048;
    sustainZone.loopCrossfade=0;sustainZone.sfz.sustainLoop=false;
    sustainZone.sfz.release=0;sustainZone.sfz.cc21ReleaseEnabled=true;
    sustainZone.sfz.cc21Default=62;
    for(int i=0;i<128;++i)sustainZone.sfz.cc21ReleaseSeconds[i]=.02f+.1f*float(i)/127;
    block(0x90,60,100);block(0x80,60,0);
    if(left[250]<.4f)return 1;
    for(int i=0;i<16;++i)block();
    if(engine.activeVoices()!=0)return 1;
    engine.panic();block(0x90,60,100);block(0xb0,21,127);
    block(0x80,60,0);for(int i=0;i<16;++i)block();
    if(engine.activeVoices()!=1)return 1;
    for(int i=0;i<10;++i)block();
    if(engine.activeVoices()!=0)return 1;
    engine.panic();sustainZone.sfz.cc21ReleaseEnabled=false;
    bank.groups.clear();
    Group normalGroup;normalGroup.id=1;normalGroup.trigger=GroupTrigger::controller;normalGroup.controller=64;normalGroup.ccHigh=64;
    Group legatoGroup=normalGroup;legatoGroup.id=2;legatoGroup.ccLow=65;legatoGroup.ccHigh=127;
    bank.groups={normalGroup,legatoGroup};
    sustainZone.folder=1;sustainZone.sample=sample;sustainZone.loopEnd=2048;
    Zone authored=sustainZone;authored.folder=2;authored.start=128;authored.gainDb=-6;
    bank.zones.push_back(authored);
    block(0xb0,64,127);block(0x90,60,100);
    if(std::abs(left[10]-.25f*std::pow(10.f,-6.f/20.f))>1e-5f)return 1;
    block(0x90,62,100);block();
    if(std::abs(left[250]-.5f*std::pow(10.f,-6.f/20.f))>1e-5f)return 1;
    std::puts ("G1.12: CC21 release timing and authored CC64 group treatment passed.");
    std::puts ("SFZ playback: velocity curves, keyswitch defaults, pan, and sustain-loop release passed.");
}
