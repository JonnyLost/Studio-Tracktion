// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ObsidianEngine.h"
#include "ObsidianFixtures.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
using namespace studio::obsidian;
std::vector<float> render(int preset,float motion,bool held,int block=256){
    Plan p;std::string error;assert(compile(fixture(preset),p,error));Runtime r(p,48000);
    r.midi(0x90,48,96);r.midi(0x90,55,78);
    constexpr int total=48000*8,change=48000*3+17;
    std::vector<float> stereo(total*2),l(total),right(total);
    for(int at=0;at<total;){int end=std::min(total,at+block);if(at<change)end=std::min(end,change);
        r.render(l.data()+at,right.data()+at,end-at,1,held&&at<change?0:motion);at=end;
    }
    float peak=0;for(int i=0;i<total;++i){assert(std::isfinite(l[i])&&std::isfinite(right[i]));stereo[i*2]=l[i];stereo[i*2+1]=right[i];peak=std::max(peak,std::max(std::abs(l[i]),std::abs(right[i])));}
    assert(peak<1&&peak>1e-5f);return stereo;
}
void wav(const std::filesystem::path& path,const std::vector<float>& audio){
    FILE* f=fopen(path.string().c_str(),"wb");assert(f);auto u16=[&](unsigned v){unsigned char b[]{(unsigned char)v,(unsigned char)(v>>8)};fwrite(b,1,2,f);};
    auto u32=[&](unsigned v){u16(v&65535);u16(v>>16);};
    fwrite("RIFF",1,4,f);u32(36+audio.size()*2);fwrite("WAVEfmt ",1,8,f);u32(16);u16(1);u16(2);u32(48000);u32(192000);u16(4);u16(16);fwrite("data",1,4,f);u32(audio.size()*2);
    for(float x:audio)u16(unsigned(int(std::lrint(std::clamp(x,-1.0f,1.0f)*32767)))&65535);fclose(f);
}
int main(){
    auto* output=std::getenv("STUDIO_OBSIDIAN_AUDIO");if(output)std::filesystem::create_directories(output);
    std::puts("preset,held,motion,rms_after_change,delta_rms_vs_0,max_adjacent_step");
    for(int preset=0;preset<2;++preset)for(bool held:{false,true}){
        auto zero=render(preset,0,held);
        for(float motion:{0.0f,.5f,1.0f}){
            auto samples=motion==0?zero:render(preset,motion,held);double energy=0,difference=0;float step=0;
            for(size_t i=48000*4*2;i<samples.size();++i){energy+=samples[i]*samples[i];auto d=samples[i]-zero[i];difference+=d*d;if(i>=2)step=std::max(step,std::abs(samples[i]-samples[i-2]));}
            for(size_t i=2;i<samples.size();++i)step=std::max(step,std::abs(samples[i]-samples[i-2]));
            if(held)for(size_t i=0;i<size_t((48000*3+17)*2);++i)assert(samples[i]==zero[i]);
            const double count=48000*4*2,rms=std::sqrt(energy/count),delta=std::sqrt(difference/count);
            if(motion>0)assert(delta>1e-4&&delta/rms>.05);assert(step<.03f);
            printf("%d,%d,%.1f,%.7f,%.7f,%.7f\n",preset,held,motion,rms,delta,step);
            if(output)wav(std::filesystem::path(output)/("preset-"+std::to_string(preset)+(held?"-held":"-new")+"-motion-"+std::to_string(int(motion*100))+".wav"),samples);
            if(motion==1)assert(samples==render(preset,motion,held,127));
        }
    }
}
