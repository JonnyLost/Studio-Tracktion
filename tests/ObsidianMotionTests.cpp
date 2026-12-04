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
// Z2 uses the original procedural source fixtures so a changed render is
// attributable to the evolution field rather than a different instrument.
std::vector<float> evolutionRender(int block,EvolutionControls controls,bool enabled=true,bool sync=false,double beatsPerSample=1.0/8000,FieldShape shape=FieldShape::legacy){
    auto d=fixture(0);d.version=2;d.evolution={enabled,sync,8,16,.9f,.17f};
    if(shape!=FieldShape::legacy){
        d.nodes[0].field={shape,1,0,.6f,.35f,.65f,-.3f,.4f,.2f};
        d.nodes[1].field={FieldShape::drift,1.4f,.2f,.45f,.5f,.6f,.4f,.3f,.3f};
        d.nodes[3].field={FieldShape::orbit,.8f,.2f,.1f,.1f,1.5f,0,.5f,.2f};
    }
    Plan p;std::string error;assert(compile(d,p,error));Runtime r(p,16000);
    assert(r.valid());r.midi(0x90,48,96);r.midi(0x90,55,78);
    constexpr int total=16000*16;
    std::vector<float> l(total),right(total),stereo(total*2);
    for(int at=0;at<total;){
        const int n=std::min(block,total-at);
        if(sync){controls.beatStart=double(at)*beatsPerSample;controls.beatStep=beatsPerSample;}
        r.render(l.data()+at,right.data()+at,n,1,0,nullptr,controls);at+=n;
    }
    float peak=0;for(int i=0;i<total;++i){assert(std::isfinite(l[i])&&std::isfinite(right[i]));peak=std::max(peak,std::max(std::abs(l[i]),std::abs(right[i])));stereo[2*i]=l[i];stereo[2*i+1]=right[i];}
    assert(peak>1e-5f&&peak<1);return stereo;
}
double difference(const std::vector<float>& a,const std::vector<float>& b){
    assert(a.size()==b.size());double sum=0;for(size_t i=0;i<a.size();++i){const double d=a[i]-b[i];sum+=d*d;}return std::sqrt(sum/a.size());
}
void verifyFields(){
    using Shape=FieldShape;
    assert(evaluateField(Shape::morph,-1)==-1&&evaluateField(Shape::morph,2)==1);
    assert(evaluateField(Shape::arc,0)==-1&&std::abs(evaluateField(Shape::arc,.5)-1)<1e-6f&&evaluateField(Shape::arc,2)==-1);
    assert(std::abs(evaluateField(Shape::drift,.32)-evaluateField(Shape::drift,1.32))>.01f);
    for(auto shape:{Shape::morph,Shape::drift,Shape::breath,Shape::pulse,Shape::arc,Shape::orbit}){
        for(int i=-200;i<2000;++i){const auto v=evaluateField(shape,i*.013);assert(std::isfinite(v)&&std::abs(v)<=1.00001f);}
        assert(evaluateField(shape,std::numeric_limits<double>::infinity())==0);
    }
    EvolutionControls c;
    const auto morph=evolutionRender(256,c,true,false,1.0/8000,Shape::morph);
    assert(difference(morph,evolutionRender(127,c,true,false,1.0/8000,Shape::morph))<1e-6);
    const auto pulse=evolutionRender(256,c,true,true,1.0/8000,Shape::pulse);
    assert(difference(pulse,evolutionRender(127,c,true,true,1.0/8000,Shape::pulse))<1e-6);
    assert(difference(morph,pulse)>1e-5);
    auto d=fixture(0);d.version=2;d.nodes[0].field.shape=Shape::orbit;d.nodes[0].field.speed=0;
    Plan p;std::string error;assert(!compile(d,p,error));
    d.nodes[0].field.speed=1;d.nodes[0].field.gain=std::numeric_limits<float>::quiet_NaN();assert(!compile(d,p,error));
    d.nodes[0].field.gain=0;d.version=1;assert(!compile(d,p,error));
}
void verifyEvolution(){
    EvolutionControls c;
    const auto base=evolutionRender(256,c),partition=evolutionRender(127,c);
    assert(difference(base,partition)<1e-6);
    auto variant=c;variant.evolution=0;assert(difference(base,evolutionRender(256,variant))>1e-5);
    variant=c;variant.tension=1;assert(difference(base,evolutionRender(256,variant))>1e-5);
    variant=c;variant.texture=1;assert(difference(base,evolutionRender(256,variant))>1e-5);
    variant=c;variant.space=1;assert(difference(base,evolutionRender(256,variant))>1e-5);
    variant=c;variant.intensity=1;assert(difference(base,evolutionRender(256,variant))>1e-5);
    const auto synced=evolutionRender(256,c,true,true);
    assert(difference(synced,evolutionRender(127,c,true,true))<1e-6);
    assert(difference(synced,evolutionRender(256,c,true,true,1.0/16000))>1e-5);
    assert(difference(base,evolutionRender(256,c,false))>1e-5);
    auto d=fixture(0);d.version=2;d.evolution.seconds=0;
    Plan p;std::string error;assert(!compile(d,p,error));
    d.evolution.seconds=60;d.evolution.phase=std::numeric_limits<float>::quiet_NaN();assert(!compile(d,p,error));
}
int main(){
    verifyEvolution();verifyFields();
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
