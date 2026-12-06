// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "RoomTransition.h"
#include <iomanip>
#include <numeric>
#if defined(__APPLE__) || defined(__linux__)
#include <sys/resource.h>
#endif

// Included after shared test helpers in ConvolutionTests.cpp.
static void awaitPhase(RoomTransition& room,RoomTransition::Phase phase)
{
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
    while(room.status()!=phase)
    {
        require(std::chrono::steady_clock::now()<deadline,"worker phase timeout");
        if(room.status()==RoomTransition::Phase::failed && phase!=RoomTransition::Phase::failed)
            throw std::runtime_error(room.lastError().toStdString());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
static void roomTransitions()
{
    using P=RoomTransition::Phase;
    RoomTransition room(48000,256);
    RoomTransition::Settings mono{Layout::dualMono,{},0};
    std::array<float,256> a{},b{};
    a.fill(1);b.fill(1);require(room.process(a.data(),b.data(),256),"unloaded room");
    for(float x:a)close(x,0);
    auto first=impulse(1,6001); first.samples.setSample(0,0,.5f);first.samples.setSample(0,6000,.25f);
    require(room.requestImpulse(std::move(first),mono),"request first");
    require(!room.requestImpulse(impulse(1,1),mono),"bounded busy load");
    awaitPhase(room,P::ready);
    for(int i=0;i<10;++i){a.fill(0);b.fill(0);require(room.process(a.data(),b.data(),256),"first fade");}
    awaitPhase(room,P::idle);
    // Excite old IR BEFORE replacement; its delayed tap must survive unchanged.
    a.fill(0);b.fill(0);a[0]=1;b[0]=-.5f;room.process(a.data(),b.data(),256);
    close(a[0],.5f);close(b[0],-.25f);
    auto next=impulse(4,64);
    next.samples.setSample(0,0,.2f);next.samples.setSample(1,0,.1f);
    next.samples.setSample(2,0,-.3f);next.samples.setSample(3,0,.4f);
    RoomTransition::Settings matrix{Layout::trueStereo,{0,1,2,3},0};
    require(room.requestImpulse(std::move(next),matrix),"request matrix");
    awaitPhase(room,P::ready);
    for(int p=256;p<9216;p+=256)
    {
        a.fill(0);b.fill(0);room.process(a.data(),b.data(),256);
        for(int i=0;i<256;++i)
        {
            close(a[i],p+i==6000?.25f:0.f);
            close(b[i],p+i==6000?-.125f:0.f);
        }
        if(p==512) require(!room.requestImpulse(impulse(1,1),mono),"reject during transition");
    }
    awaitPhase(room,P::idle);
    a.fill(0);b.fill(0);a[0]=1;b[0]=.5f;room.process(a.data(),b.data(),256);
    close(a[0],.05f);close(b[0],.3f);
    require(room.requestFile(juce::File::getSpecialLocation(juce::File::tempDirectory)
             .getNonexistentChildFile("studio-missing-ir",".wav"),mono),"missing file queued");
    awaitPhase(room,P::failed);require(room.lastError().isNotEmpty(),"error recorded");
    a.fill(0);b.fill(0);a[0]=1;room.process(a.data(),b.data(),256);
    close(a[0],.2f);close(b[0],.1f);
    // Smooth input transition under continuous DC with one-tap old/new IRs.
    auto oldOne=impulse(1,1);oldOne.samples.setSample(0,0,.2f);
    RoomTransition smooth(48000,256);
    require(smooth.requestImpulse(std::move(oldOne),mono),"smooth initial");
    awaitPhase(smooth,P::ready);
    for(int i=0;i<10;++i){a.fill(1);b.fill(1);smooth.process(a.data(),b.data(),256);}
    close(a.back(),.2f);awaitPhase(smooth,P::idle);
    auto newOne=impulse(1,1);newOne.samples.setSample(0,0,.8f);
    require(smooth.requestImpulse(std::move(newOne),mono),"smooth next");awaitPhase(smooth,P::ready);
    float last=.2f;
    for(int i=0;i<10;++i)
    {
        a.fill(1);b.fill(1);smooth.process(a.data(),b.data(),256);
        for(float x:a){require(x>=last-.0002f && x-last<.001f,"smooth transition");last=x;}
    }
    close(last,.8f);awaitPhase(smooth,P::idle);
}
static void workerLoaderAndAccounting()
{
    using P=RoomTransition::Phase;
    auto first=impulse(1,1); first.samples.setSample(0,0,.25f);
    auto core=std::make_unique<Core>();
    require(core->prepare(first,48000,256,Layout::dualMono,{},0,{},Output::wetReturn),"initial prepared engine");
    const auto coreBytes=core->wrapperSampleBytes();
    require(coreBytes>=4*256*sizeof(float),"core wrapper sample payload");
    RoomTransition room(48000,256,std::move(core));
    const auto initialBytes=room.wrapperSampleBytes();
    require(initialBytes>=coreBytes+2*256*sizeof(float),"transition scratch payload");
    std::array<float,256> a{},b{};
    a.fill(1);b.fill(1);room.process(a.data(),b.data(),256);
    close(a.back(),.25f);
    RoomTransition::Settings settings{Layout::dualMono,{},0,{.5f,.5f,1.f,false}};
    require(room.requestLoader([](Impulse& ir){ir=impulse(1,1);ir.samples.setSample(0,0,.8f);return juce::Result::ok();},settings),"queue validated loader");
    awaitPhase(room,P::ready);
    require(room.wrapperSampleBytes()>initialBytes,"prepared replacement included in payload");
    require(room.activationCount()==0,"not adopted before process");
    for(int i=0;i<12;++i){a.fill(1);b.fill(1);room.process(a.data(),b.data(),256);}
    awaitPhase(room,P::idle);
    require(room.activationCount()==1&&room.wrapperSampleBytes()==initialBytes,"adoption and retired payload");
    close(a.back(),.2f);
    require(room.requestLoader([](Impulse&){return juce::Result::fail("fixture rejected");},settings),"queue failing loader");
    awaitPhase(room,P::failed);
    require(room.activationCount()==1&&room.wrapperSampleBytes()==initialBytes,"failed load leaves engine");
    room.reset();a.fill(1);b.fill(1);room.process(a.data(),b.data(),256);close(a.back(),.2f);
}
static void resampling()
{
    // Smooth analytic Gaussian pulses avoid a discontinuous ideal impulse
    // resampling target; compare physical timing, integrated gain and all paths.
    for(double source:{44100.,48000.,96000.})
        for(double target:{44100.,48000.,96000.})
        {
            auto h=impulse(4,int(source*.1),source);
            constexpr std::array<double,4> times{.015,.030,.045,.060};
            constexpr std::array<double,4> gains{.2,-.3,.4,.5};
            for(int c=0;c<4;++c)
            {
                double sum=0;
                for(int i=0;i<h.samples.getNumSamples();++i)
                {
                    const double z=(i/source-times[c])/.0006;
                    const float x=float(std::exp(-.5*z*z));
                    h.samples.setSample(c,i,x);sum+=x;
                }
                h.samples.applyGain(c,0,h.samples.getNumSamples(),float(gains[c]/sum));
            }
            Core core;require(core.prepare(h,target,256,Layout::trueStereo,{0,1,2,3}),"resample prepare");
            require(std::abs(core.tailSamples()+1-int(target*.1))<=2,"resampled tail duration");
            for(int input=0;input<2;++input)
            {
                core.reset();
                const int frames=int(target*.12);
                std::vector<float> l(frames),r(frames);
                (input==0?l:r)[0]=1;
                for(int p=0;p<frames;p+=256) core.process(l.data()+p,r.data()+p,std::min(256,frames-p));
                for(int output=0;output<2;++output)
                {
                    const int c=2*input+output;const auto& v=output==0?l:r;
                    double sum=0, weighted=0, energy=0;
                    for(int i=0;i<frames;++i)
                    {
                        require(std::isfinite(v[i]),"finite resampled samples");
                        sum+=v[i];weighted+=std::abs(v[i])*i/target;energy+=std::abs(v[i]);
                    }
                    require(std::abs(sum-gains[c])<.015*std::abs(gains[c]),"resampled path gain");
                    require(energy>0 && std::abs(weighted/energy-times[c])<.0002,"resampled arrival time");
                }
            }
        }
}
static double peakRssMiB()
{
#if defined(__APPLE__) || defined(__linux__)
    rusage usage{};
    if(getrusage(RUSAGE_SELF,&usage)!=0)return -1;
#if defined(__APPLE__)
    return double(usage.ru_maxrss)/1048576.;
#else
    return double(usage.ru_maxrss)/1024.;
#endif
#else
    return -1;
#endif
}
static void benchmark()
{
    using Clock=std::chrono::steady_clock;
    using Ms=std::chrono::duration<double,std::milli>;
    std::cout<<"rate,block,ir_seconds,paths,prepare_ms,raw_ir_mib,process_peak_rss_mib,p50_us,p95_us,p99_us,max_us,budget_us,overruns,blocks\n";
    // Fixed seed dense exponentially decaying synthetic room, no proprietary IR.
    struct Case{int rate,block,seconds;};
    for(auto c:{Case{48000,64,4},Case{48000,256,4},Case{48000,512,4},
                Case{48000,256,1},Case{48000,256,12},Case{48000,256,30},
                Case{44100,256,4},Case{96000,256,4}})
        for(int channels:{2,4})
        {
            auto h=impulse(channels,c.rate*c.seconds,c.rate);
            uint32_t seed=1234567;
            for(int ch=0;ch<channels;++ch)
                for(int i=0;i<h.samples.getNumSamples();++i)
                {
                    seed=1664525u*seed+1013904223u;
                    const auto noise=float(double(seed)/4294967296.0*2.-1.);
                    h.samples.setSample(ch,i,noise*.004f*std::exp(-6.9f*float(i)/float(h.samples.getNumSamples())));
                }
            Core core;const auto t0=Clock::now();
            require(core.prepare(h,c.rate,c.block,channels==4?Layout::trueStereo:Layout::stereo,{0,1,2,3}),"benchmark prepare");
            const auto prep=Ms(Clock::now()-t0).count();
            std::vector<float> a(c.block),b(c.block);std::vector<double> times;
            // Warm through the complete IR before measurement; dense input
            // exercises all partitions. Times exclude fixture generation.
            const int warm=(c.rate*c.seconds+c.block-1)/c.block;
            constexpr int measured=1024;
            times.reserve(measured);
            for(int k=0;k<warm+measured;++k)
            {
                for(int i=0;i<c.block;++i)
                {
                    seed=1664525u*seed+1013904223u;a[i]=float(double(seed)/4294967296.0-.5)*.2f;
                    seed=1664525u*seed+1013904223u;b[i]=float(double(seed)/4294967296.0-.5)*.2f;
                }
                auto start=Clock::now();core.process(a.data(),b.data(),c.block);
                auto elapsed=Ms(Clock::now()-start).count()*1000.;
                if(k>=warm)times.push_back(elapsed);
                for(int i=0;i<c.block;++i)require(std::isfinite(a[i])&&std::isfinite(b[i]),"finite benchmark render");
            }
            std::sort(times.begin(),times.end());
            auto pct=[&](double p){return times[size_t(p*(times.size()-1))];};
            const auto budget=1e6*c.block/c.rate;
            const auto overruns=std::count_if(times.begin(),times.end(),[&](double t){return t>budget;});
            std::cout<<c.rate<<','<<c.block<<','<<c.seconds<<','<<channels<<','<<std::fixed<<std::setprecision(3)
                     <<prep<<','<<double(channels)*c.rate*c.seconds*4/1048576.<<','<<peakRssMiB()<<','
                     <<pct(.5)<<','<<pct(.95)<<','<<pct(.99)<<','<<times.back()<<','<<budget<<','<<overruns<<','<<measured<<'\n';
        }
}
