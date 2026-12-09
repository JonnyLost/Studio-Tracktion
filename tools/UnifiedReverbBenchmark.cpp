// SPDX-License-Identifier: GPL-3.0-or-later
#include "../UnifiedAcousticSpace.h"
#include <chrono>
#include <iostream>
#include <sys/resource.h>
#include <time.h>
using namespace studio;
int main(int argc,char** argv)
{
    using namespace std::chrono;
    const std::string mode = argc > 1 ? argv[1] : "legacy";
    constexpr int count=4000, frames=128, rate=48000;
    acoustics::Impulse ir;
    ir.rate=rate;
    ir.samples.setSize(4,rate*2);
    for(int ch=0;ch<4;++ch)
        for(int i=0;i<ir.samples.getNumSamples();++i)
            ir.samples.setSample(ch,i,i<500 ? 0.f : .008f*std::sin(float(i)*(ch+1)*1.319f)*std::exp(-i/21000.f));
    const auto start=steady_clock::now();
    auto layout=acoustics::Layout::trueStereo;
    acoustics::Mapping map {0,1,2,3};
    if(mode=="hybrid")
    {
        spatial::convolution::Selection selection;
        selection.hybrid=true;
        if(spatial::convolution::shapeTail(selection,ir).failed())return 1;
        spatial::acoustic::addModeledEarly(ir,layout,map,{},80);
    }
    acoustics::Core core;
    if(!core.prepare(ir,rate,frames,layout,map,0,{.25f,1,1,false}))return 1;
    std::array<float,128> l{},r{};
    const auto prepare=duration<double,std::milli>(steady_clock::now()-start).count();
    std::vector<double> timings;
    timings.reserve(count);
    const auto cpuMicros=[]
    {
        timespec t{};
        if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)std::abort();
        return double(t.tv_sec)*1.e6+double(t.tv_nsec)*1.e-3;
    };
    for(int i=0;i<count+100;++i)
    {
        l.fill(.07f);r.fill(-.13f);
        const auto b=cpuMicros();
        core.process(l.data(),r.data(),frames);
        if(i>=100)timings.push_back(cpuMicros()-b);
    }
    std::sort(timings.begin(),timings.end());
    rusage usage{};
    getrusage(RUSAGE_SELF,&usage);
    std::cout<<mode<<" prepare_ms="<<prepare<<" median_us="<<timings[count/2]<<" p99_us="<<timings[count*99/100]
             <<" max_us="<<timings.back()<<" rss_kib="<<usage.ru_maxrss
             <<" wrapper_bytes="<<core.wrapperSampleBytes()<<" impulse_bytes="<<sizeof(float)*ir.samples.getNumSamples()*ir.samples.getNumChannels()<<"\n";
}
