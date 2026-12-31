// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerSharedPool.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <thread>
using namespace studio::sampler;
int main()
{
    SharedSamplePool pool(8192);
    std::atomic<int> decoded{0};
    auto factory=[&]()->std::shared_ptr<const Sample>
    {
        ++decoded;auto s=std::make_shared<Sample>();s->rate=48000;s->left.resize(1024,0.1f);return s;
    };
    const SharedSamplePool::Key key{"/recording.wav",123,1};
    std::shared_ptr<const Sample> a,b,c;
    std::thread x([&]{assert(pool.acquire(key,8192,4096,a,factory)==SharedSamplePool::Outcome::ready);});
    std::thread y([&]{assert(pool.acquire(key,8192,4096,b,factory)==SharedSamplePool::Outcome::ready);});
    x.join();y.join();
    assert(a==b&&decoded==1&&pool.snapshot().bytes==4096&&pool.snapshot().count==1);
    assert(pool.acquire(key,1024,4096,c,factory)==SharedSamplePool::Outcome::budgetExceeded);
    assert(pool.acquire({key.path,123,2},8192,4096,c,factory)==SharedSamplePool::Outcome::ready&&c!=a);
    assert(pool.acquire({"/other.wav",123,1},8192,4096,c,factory)==SharedSamplePool::Outcome::budgetExceeded);
    a.reset();b.reset();c.reset();assert(pool.snapshot().bytes==0);
    assert(StreamCache::capacityBytes(true,streamPreloadFrames+17)==2*sizeof(float)*streamPageFrames);
    assert(StreamCache::capacityBytes(true,20*streamPageFrames)==2*sizeof(float)*streamPageFrames*streamCachePages);

    auto sample=std::make_shared<Sample>();sample->rate=48000;sample->left.resize(8192,0.01f);
    Bank bank;bank.sampleRevision=1;bank.settings.polyphony=maxVoices;bank.settings.attack=0;bank.settings.gainDb=0;
    constexpr int layers=maxZones/128;
    static_assert(maxZones%128==0&&layers>0);
    constexpr int velocityLayers=layers<=127?layers:127;
    constexpr int overlapVelocity=32;
    // MIDI note-on has 127 nonzero velocities. At larger bank limits,
    // keep all bins valid and put surplus zones at a deliberate overlap,
    // away from the velocity-100 playback/stress workload.
    for(int note=0;note<128;++note)for(int layer=0;layer<layers;++layer)
    {
        Zone z;z.sample=sample;z.root=z.low=z.high=note;
        if(layer<velocityLayers)
        {
            z.soft=layer*127/velocityLayers+1;z.hard=(layer+1)*127/velocityLayers;
        }
        else z.soft=z.hard=overlapVelocity;
        assert(z.soft>=1&&z.soft<=z.hard&&z.hard<=127);
        bank.zones.push_back(z);
    }
    assert(bank.zones.size()==maxZones);
    {
        auto oversized=bank;
        oversized.zones.push_back(bank.zones.back());
        try { oversized.buildIndex(); assert(false); }
        catch(const std::length_error&) { assert(!oversized.indexed); }
    }
    auto slow=bank;bank.buildIndex();assert(bank.indexed&&bank.eventZones[0][60].size()==layers);
    Engine indexed,reference;indexed.prepare(48000);reference.prepare(48000);
    constexpr int block=128;
    std::array<float,block> il{},rl{};
    for(int t=0;t<16;++t)
    {
        indexed.use(bank);reference.use(slow);
        if(t==0)for(int n=0;n<128;++n){indexed.midi(0x90,n,100);reference.midi(0x90,n,100);}
        if(t==8)for(int n=0;n<128;++n){indexed.midi(0x80,n,0);reference.midi(0x80,n,0);}
        il.fill(0);rl.fill(0);indexed.render(il.data(),nullptr,block);reference.render(rl.data(),nullptr,block);
        indexed.publishMeters();reference.publishMeters();
        assert(indexed.activeVoices()==reference.activeVoices());
        if(t==0)assert(indexed.activeVoices()==128);
        for(int i=0;i<block;++i)assert(std::abs(il[i]-rl[i])<1e-7f);
    }
    // Exercise the intentional overlap separately: both the indexed and
    // reference paths must select every matching zone, with audible parity.
    indexed.panic();reference.panic();
    indexed.use(bank);reference.use(slow);
    indexed.midi(0x90,60,overlapVelocity);reference.midi(0x90,60,overlapVelocity);
    il.fill(0);rl.fill(0);indexed.render(il.data(),nullptr,block);reference.render(rl.data(),nullptr,block);
    indexed.publishMeters();reference.publishMeters();
    assert(indexed.activeVoices()==1+layers-velocityLayers);
    assert(indexed.activeVoices()==reference.activeVoices());
    bool audible=false;
    for(int i=0;i<block;++i){assert(std::abs(il[i]-rl[i])<1e-7f);audible=audible||std::abs(il[i])>0;}
    assert(audible);
    // 32 sampler instances, same immutable mapped recording and bank.
    // This is an engine workload, not an actual DAW/SSD benchmark.
    std::vector<std::unique_ptr<Engine>> tracks;
    for(int i=0;i<32;++i){auto e=std::make_unique<Engine>();e->prepare(48000);tracks.push_back(std::move(e));}
    const auto start=std::chrono::steady_clock::now();
    for(int b=0;b<128;++b)
        for(auto& e:tracks)
        {
            e->use(bank);
            if(b==0)for(int n=48;n<64;++n)e->midi(0x90,n,100);
            il.fill(0);e->render(il.data(),nullptr,block);e->publishMeters();
            for(auto v:il)assert(std::isfinite(v));
        }
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    // NL3.2: measure a real active modulation workload separately from
    // the legacy 32-engine fixture. No hard wall-clock threshold on CI hosts.
    Bank modBank;modBank.sampleRevision=2;modBank.settings=bank.settings;
    Zone z;z.sample=sample;z.loop=true;z.loopEnd=8192;z.sfz.enabled=true;z.sfz.velocityTrack=0;
    auto& p=z.sfz.mod;p.active=true;p.count=2;
    p.lfos[0].enabled=true;p.lfos[1].enabled=true;p.lfos[1].wave=-1;
    p.base[lfoParam(0,0)]=5;p.base[lfoParam(0,1)]=12;p.base[lfoParam(1,0)]=.2f;p.base[lfoParam(1,2)]=1;
    for(int i=0;i<2;++i){auto& route=p.routes[i];route.source=22;route.target=lfoParam(i,1);route.depth=30;route.smoothMs=100;for(int n=0;n<128;++n)route.curve[n]=static_cast<std::int16_t>(n*32767/127);}
    p.egs[0].count=2;p.egs[0].sustain=1;p.base[egParam(0,1)]=.1f;p.base[egParam(0,4)]=-1;p.base[egParam(0,8)]=25;
    z.sfz.timbre.eqEnabled={true,true,true};z.sfz.timbre.lowpass=4;
    p.base[modCutoff]=10000;
    for(int i=0;i<3;++i){p.base[eqParam(i,0)]=float(500*(i+1));p.base[eqParam(i,1)]=3;p.base[eqParam(i,2)]=-4;}
    p.count=3;p.routes[2]=p.routes[0];p.routes[2].source=22;p.routes[2].target=eqLfoParam(1,0);p.routes[2].depth=150000;
    modBank.zones={z};modBank.buildIndex();
    for(int i=0;i<4;++i){auto& e=*tracks[i];e.panic();e.use(modBank);for(int n=48;n<64;++n)e.midi(0x90,n,100);}
    const auto modStart=std::chrono::steady_clock::now();
    for(int b=0;b<64;++b)for(int i=0;i<4;++i){
        auto& e=*tracks[i];e.use(modBank);e.midi(0xb0,22,b*2);il.fill(0);e.render(il.data(),nullptr,block);e.publishMeters();
        assert(e.activeVoices()==16);for(auto v:il)assert(std::isfinite(v));
    }
    const auto modMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-modStart).count();
    std::printf("NL3.3: 64 active modulated voices, 3 EQ bands, four-pole filters, EQ LFO sweep and flexible envelope (%.1f ms synthetic workload).\\n",modMs);
    std::printf("Sampler M26: shared allocation, budget, adaptive page capacity, %d-zone indexed parity, 128 voices, 32-engine stress passed (%.1f ms synthetic workload).\n",maxZones,ms);
}
