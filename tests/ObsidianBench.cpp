// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ObsidianEngine.h"
#include "ObsidianBenchFixtures.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
using namespace studio::obsidian;
int main(int argc,char**){
    std::puts("preset,rate,block,instances,scenario,mean_us,p95_us,p99_us,misses,cpp_runtime_bytes_min");
    for(int preset=0;preset<2;++preset)for(int rate:{44100,48000,96000})for(int block:{64,128,256,512,1024})
    for(int count:{1,4,8})for(int scenario=0;scenario<4;++scenario){
        if((rate!=48000||block!=256)&&(count!=1||scenario!=2))continue;
        Plan p;std::string error;if(!compile(fixture(preset),p,error))return 1;
        std::vector<std::unique_ptr<Runtime>> engines;for(int i=0;i<count;++i)engines.push_back(std::make_unique<Runtime>(p,rate));
        std::vector<float> l(block),r(block);std::vector<double> times;int misses=0;
        if(scenario)for(auto& e:engines){e->midi(0x90,48,100);if(scenario>=2){e->midi(0x90,55,85);e->midi(0x90,60,75);}}
        for(int b=0;b<192;++b){
            if(scenario==3&&b==64)for(auto& e:engines){e->midi(0x80,48,0);e->midi(0x80,55,0);e->midi(0x80,60,0);}
            auto begin=std::chrono::steady_clock::now();
            for(auto& e:engines){std::fill(l.begin(),l.end(),0);std::fill(r.begin(),r.end(),0);e->render(l.data(),r.data(),block);}
            double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();
            if(b>=64){times.push_back(us);misses+=us>block*1e6/rate;}
        }
        std::sort(times.begin(),times.end());double sum=0;for(double t:times)sum+=t;
        std::printf("%d,%d,%d,%d,%s,%.3f,%.3f,%.3f,%d,%zu\n",preset,rate,block,count,std::array{"idle","note","chord","release"}[scenario],sum/times.size(),times[times.size()*95/100],times[times.size()*99/100],misses,sizeof(Runtime)*count);
    }
}
