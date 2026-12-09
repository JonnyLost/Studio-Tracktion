// SPDX-License-Identifier: GPL-3.0-or-later
// Same source compiled against NL7.3 and the candidate engine. Synthetic
// decoder work is serviced outside the callback; this is not a disk test.
#include "SamplerEngine.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace studio::sampler;
namespace {
using Clock = std::chrono::steady_clock;
constexpr int warmup = 32, measured = 384, length = 65536;
constexpr int firstNote = 48, noteCount = 32;
double us(Clock::time_point start) {
    return std::chrono::duration<double,std::micro>(Clock::now()-start).count();
}
void require(bool ok, const char* why) { if(!ok) throw std::runtime_error(why); }
float signal(int frame, int channel) {
    return float((frame + 17*channel)%127 - 63)*0.0005f;
}
std::shared_ptr<Sample> recording(bool streaming) {
    auto s=std::make_shared<Sample>();
    s->rate=48000; s->totalFrames=length;
    const auto n=streaming ? 2*pageFramesFor(StreamLayout::compact) : length;
    s->left.resize(n); s->right.resize(n);
    for(int i=0;i<n;++i){s->left[i]=signal(i,0);s->right[i]=signal(i,1);}
    if(streaming) s->stream=std::make_shared<StreamCache>(length,true,
        [](int first,int count,float* l,float* r){
            for(int i=0;i<count;++i){l[i]=signal(first+i,0);r[i]=signal(first+i,1);}
            return true;
        },StreamLayout::compact);
    return s;
}
struct Fixture {
    Bank bank;
    std::vector<std::shared_ptr<Sample>> samples;
    double setupUs=0;
    std::size_t resident=0, cache=0;
    Fixture(bool console, PedalMode policy) {
        const auto begin=Clock::now();
        bank.sampleRevision=1; bank.settings.polyphony=maxVoices;
        bank.settings.attack=0; bank.settings.release=.05f;
        bank.settings.gainDb=-24; bank.settings.pedalMode=policy;
        const int sampleCount=console?1302:32;
        const int zoneCount=console?6916:2223;
        const int groupCount=console?432:3;
        samples.reserve(sampleCount);
        for(int i=0;i<sampleCount;++i){
            auto s=recording(console);
            if(console&&i<128){
                require(s->stream->prime(2*pageFramesFor(StreamLayout::compact)),"prime first stream page");
                require(s->stream->prime(3*pageFramesFor(StreamLayout::compact)),"prime second stream page");
            }
            resident+=s->residentBytes();cache+=s->cacheBytes();
            samples.push_back(std::move(s));
        }
        for(int i=0;i<groupCount;++i){
            Group g;g.id=i;
            if(console&&i>0){
                g.trigger=GroupTrigger::controller;g.ccLow=64;
                g.controller=i<=3?19+i:24+i%10;
            }else if(!console&&i>0){
                g.releaseTrigger=true;g.releaseKey=i==1;
            }
            bank.groups.push_back(g);
        }
        bank.zones.reserve(zoneCount);
        for(int i=0;i<zoneCount;++i){
            Zone z;const int note=firstNote+i%noteCount;
            z.root=z.low=z.high=note;z.sample=samples[i%sampleCount];
            z.folder=console?(i<128?i/noteCount:i%groupCount):(i<96?i/noteCount:0);
            z.loop=true;z.loopStart=12325;z.loopEnd=61387;z.loopCrossfade=64;
            if(!console&&i>=32&&i<96){
                z.loop=false;z.oneShot=true;z.end=1024;
                z.gainDb=-12;
            }
            if(i>=(console?128:96))z.hard=40; // structurally mapped, excluded by velocity 100
            bank.zones.push_back(z);
        }
        bank.buildIndex();
        require(bank.indexed&&int(bank.zones.size())==zoneCount,"complete indexed fixture");
        require(resident+cache<=maxBankBytes,"sample and cache budget");
        setupUs=us(begin);
    }
};
struct Stats {
    std::vector<double> values;
    void add(double value){values.push_back(value);}
    void sort(){std::sort(values.begin(),values.end());}
    double quantile(double q) const {
        const auto rank=std::max<std::size_t>(1,std::size_t(std::ceil(q*values.size())));
        return values[rank-1];
    }
};
void run(std::string_view engineName, std::string_view workload, bool console,
         PedalMode policy, bool changeStops, int rate, int frames) {
    Fixture f(console,policy);
    auto engine=std::make_unique<Engine>();engine->prepare(rate);
    std::array<float,256> left{},right{};
    Stats callback, service;
    callback.values.reserve(measured);service.values.reserve(measured);
    const auto budget=frames*1.e6/rate;
    unsigned peak=0, deadlineMisses=0;
    double energy=0;
    std::uint64_t misses=0,drops=0,errors=0;
    for(int b=0;b<warmup+measured;++b){
        left.fill(0);right.fill(0);
        const auto begin=Clock::now();
        engine->use(f.bank);
        if(b==0){
            if(console)for(int cc=20;cc<=22;++cc)engine->midi(0xb0,cc,127);
            else engine->midi(0xb0,64,127);
            for(int note=firstNote;note<firstNote+noteCount;++note)engine->midi(0x90,note,100);
        }
        if(console){
            if(changeStops&&b>=warmup&&b%16==0){
                const int cc=20+(b/16)%3;
                engine->midi(0xb0,cc,(b/48)%2?127:0);
            }else if(!changeStops&&b>0&&b%128==0){
                for(int note=firstNote;note<firstNote+noteCount;++note){
                    engine->midi(0x80,note,0);engine->midi(0x90,note,100);
                }
            }
        }else if(b>0){
            if(b%128==0)engine->midi(0xb0,64,0);
            if(b%128==1)engine->midi(0xb0,64,127);
            if(b%4==0){
                const int note=firstNote+(b/4)%noteCount;
                engine->midi(0x80,note,0);engine->midi(0x90,note,100);
            }
        }
        engine->render(left.data(),right.data(),frames);
        engine->publishMeters();
        const double elapsed=us(begin);
        const auto voices=engine->activeVoices();
        require(voices<=maxVoices,"voice capacity exceeded");
        if(b==0)require(voices==unsigned(console?128:noteCount),"unexpected initial voice count");
        if(b>=warmup){callback.add(elapsed);peak=std::max(peak,voices);deadlineMisses+=elapsed>budget;}
        // Decoder and cache service is deterministic, not measured as callback time.
        const auto decodeStart=Clock::now();
        if(console)for(const auto& s:f.samples)s->stream->service();
        const auto decodeElapsed=us(decodeStart);
        if(b>=warmup)service.add(decodeElapsed);
        for(int i=0;i<frames;++i){
            require(std::isfinite(left[i])&&std::isfinite(right[i]),"nonfinite audio");
            if(b>=warmup)energy+=double(left[i])*left[i]+double(right[i])*right[i];
        }
        if(b==warmup-1&&console){
            for(const auto& s:f.samples){
                misses+=s->stream->misses();errors+=s->stream->errors();
#ifdef STUDIO_NL734_EXTENDED
                drops+=s->stream->requestDrops();
#endif
            }
        }
    }
    if(console){
        std::uint64_t totalMiss=0,totalError=0,totalDrop=0;
        for(const auto& s:f.samples){
            totalMiss+=s->stream->misses();totalError+=s->stream->errors();
            require(s->stream->offlineErrors()==0,"unexpected offline decode error");
#ifdef STUDIO_NL734_EXTENDED
            totalDrop+=s->stream->requestDrops();
#endif
        }
        misses=totalMiss-misses;errors=totalError-errors;drops=totalDrop-drops;
        require(totalError==0,"synthetic decoder failed");
    }
    require(peak>0&&energy>0,"silent or empty benchmark");
    callback.sort();service.sort();
    std::cout<<engineName<<'\t'<<workload<<'\t'<<rate<<'\t'<<frames<<'\t'
        <<f.bank.zones.size()<<'\t'<<f.bank.groups.size()<<'\t'<<f.samples.size()<<'\t'
        <<peak<<'\t'<<f.resident<<'\t'<<f.cache<<'\t'<<f.setupUs/1000<<'\t'
        <<budget<<'\t'<<callback.quantile(.5)<<'\t'<<callback.quantile(.99)<<'\t'
        <<callback.values.back()<<'\t'<<deadlineMisses<<'\t'<<service.quantile(.99)<<'\t'<<misses<<'\t';
#ifdef STUDIO_NL734_EXTENDED
    std::cout<<drops;
#else
    (void)drops;std::cout<<"NA";
#endif
    std::cout<<'\t'<<errors<<'\t'<<energy<<'\n';
}
}
int main(int argc,char** argv){
    try{
        const std::string_view engineName=argc>1?argv[1]:"unknown";
        std::cout<<std::fixed<<std::setprecision(3);
        std::cout<<"engine\tworkload\trate\tframes\tregions\tgroups\tsamples\tpeak_voices\tresident_bytes\tcache_bytes\tfixture_setup_ms\tbudget_us\tmedian_us\tp99_us\tmax_us\tdeadline_misses\tservice_p99_us\tstream_misses\trequest_drops\tdecode_errors\tenergy\n";
        for(int rate:{44100,48000})for(int frames:{64,128,256}){
            run(engineName,"console_legacy",true,PedalMode::sustain,false,rate,frames);
            run(engineName,"piano_legacy",false,PedalMode::sustain,false,rate,frames);
#ifdef STUDIO_NL734_EXTENDED
            run(engineName,"console_live",true,PedalMode::liveLayers,true,rate,frames);
            run(engineName,"piano_native",false,PedalMode::piano,false,rate,frames);
#endif
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
