// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEffectsDsp.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace studio::sampler;
namespace {
void require(bool ok,const char* name){if(!ok){std::cerr<<name<<'\n';std::exit(1);}}
constexpr int frames=512;
using Audio=std::array<float,frames>;
float peak(const Audio& a,int lo=0)
{
    float result=0;
    for(int i=lo;i<frames;++i)result=std::max(result,std::abs(a[static_cast<std::size_t>(i)]));
    return result;
}
}
int main()
{
    Audio l{},r{};
    l.fill(.3f);r.fill(.3f);
    balanceStereo(l.data(),r.data(),frames,.5f,-1);
    require(l[0]==.15f && r[0]==0.f,"left balance and level");
    l.fill(.3f);r.fill(.3f);
    balanceStereo(l.data(),r.data(),frames,1,1);
    require(l[0]==0.f && r[0]==.3f,"right balance");
    FxRack rack;
    auto filter=makeFxSlot(FxKind::filter);filter.values[1]=300;
    rack[0].push_back(filter);
    rack[0].push_back(filter);
    auto rooms=prepareRackRoomPlans(rack);
    {
        FxRackRuntime runtime(rack,rooms,48000);
        for(int i=0;i<frames;++i)l[i]=r[i]=(i&1)?.5f:-.5f;
        runtime.process(rack,rooms,0,l.data(),r.data(),frames,120);
        require(peak(l,128)<.01f,"two active filters attenuate the Samples lane");
        l.fill(.5f);r.fill(.25f);
        runtime.process(rack,rooms,1,l.data(),r.data(),frames,120);
        require(l.back()==.5f && r.back()==.25f,"Synth lane ignores Samples inserts");
    }
    rack[0].clear();
    rack[0].push_back(makeFxSlot(FxKind::saturation));
    rack[0][0].bypassed=true;
    rack[1].push_back(makeFxSlot(FxKind::limiter));
    rack[1][0].bypassed=true;
    rooms=prepareRackRoomPlans(rack);
    {
        FxRackRuntime runtime(rack,rooms,48000);
        const int latency=runtime.latencySamples();
        require(latency>16 && latency<frames,"parallel racks report join latency");
        for(std::size_t lane : {0,1})
        {
            l={};r={};l[0]=r[0]=.25f;
            runtime.process(rack,rooms,lane,l.data(),r.data(),frames,120);
            require(l[0]==0 && l[latency]==.25f && r[latency]==.25f,"bypass retains matched parallel timing");
        }
    }
    rack[0].clear();rack[1].clear();rack[2].push_back(makeFxSlot(FxKind::reverb));
    rooms=prepareRackRoomPlans(rack);
    {
        FxRackRuntime runtime(rack,rooms,48000);
        l={};r={};l[0]=r[0]=.5f;
        bool tail=false;
        for(int i=0;i<24;++i)
        {
            runtime.process(rack,rooms,2,l.data(),r.data(),frames,120);
            if(i>0 && peak(l)>1.e-6f)tail=true;
            l={};r={};
        }
        require(tail,"native room reverb tail continues after dry signal");
    }
    std::cout<<"Sampler rack lane isolation, panning, serial filtering, latency alignment and tails passed.\n";
}
