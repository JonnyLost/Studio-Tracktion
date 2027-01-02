// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ObsidianEngine.h"
#include "StudioAnalogDSP.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <algorithm>
#include "ObsidianFixtures.h"
using namespace studio::obsidian;
std::vector<float> bounce(const Plan& p,int rate,int block) {
    Runtime r(p,rate);assert(r.valid());r.midi(0x92,48,90);r.midi(0x92,55,80);
    const int total=rate*5;std::vector<float> l(total),right(total);
    for(int i=0;i<total;) {
        if(i==rate*3)r.midi(0xb2,11,64);
        if(i==rate*4){r.midi(0x82,48,0);r.midi(0x82,55,0);}
        int end=std::min(total,i+block);
        if(i<rate*3)end=std::min(end,rate*3);else if(i<rate*4)end=std::min(end,rate*4);
        r.render(l.data()+i,right.data()+i,end-i);i=end;
    }
    float peak=0;bool stereo=false;for(int i=0;i<total;++i){assert(std::isfinite(l[i])&&std::isfinite(right[i]));peak=std::max(peak,std::abs(l[i]));stereo|=l[i]!=right[i];}
    assert(peak>1e-5f && peak<1 && stereo);
    r.clear();float a[64]{},b[64]{};r.render(a,b,64);for(float x:a)assert(x==0);
    l.insert(l.end(),right.begin(),right.end());return l;
}
int main(){
    // A5: actual native oscillator pitch and filtered noise, not just metadata.
    auto source=[](float pitch,float hp,float lp,bool noise,int note,int color=0){
        auto* h=sa_create(48000,1);assert(h);
        assert(sa_configure_source_stopped(h,pitch,hp,lp));
        assert(sa_configure_noise_color_stopped(h,color));assert(!sa_configure_noise_color_stopped(h,13));
        assert(!sa_configure_source_stopped(h,99,0,1));
        assert(!sa_configure_source_stopped(h,0,std::nanf(""),1));
        assert(sa_set_parameter(h,SA_PARAM_OSC1_WAVE,0));
        assert(sa_set_parameter(h,SA_PARAM_OSC1_LEVEL,noise?0:1));
        assert(sa_set_parameter(h,SA_PARAM_OSC2_LEVEL,0));
        assert(sa_set_parameter(h,SA_PARAM_NOISE_LEVEL,noise?1:0));
        assert(sa_set_parameter(h,SA_PARAM_CUTOFF_HZ,20000));
        assert(sa_set_parameter(h,SA_PARAM_FILTER_ENV_DEPTH,0));
        assert(sa_set_parameter(h,SA_PARAM_AMP_SUSTAIN,1));
        assert(sa_note_on(h,note,100));
        std::vector<float> a(48000),b(48000);sa_render(h,a.data(),b.data(),48000);sa_destroy(h);
        for(float v:a)assert(std::isfinite(v));return a;
    };
    auto crossings=[](const auto& a){int count=0;for(int i=24001;i<48000;++i)if(a[i-1]<=0&&a[i]>0)++count;return count;};
    const auto normal=source(0,0,1,false,45),tuned=source(36,0,1,false,45);
    assert(std::abs(crossings(tuned)-8*crossings(normal))<=8);
    const auto white=source(0,0,1,true,60),low=source(0,0,.25f,true,60);
    auto diffEnergy=[](const auto& a){double e=0;for(int i=24001;i<48000;++i){double d=a[i]-a[i-1];e+=d*d;}return e;};
    assert(diffEnergy(low)<diffEnergy(white)*.1);
    const auto pink=source(0,0,1,true,60,1),brown=source(0,0,1,true,60,2);
    assert(pink!=white&&brown!=pink&&brown!=white);
    assert(diffEnergy(brown)<diffEnergy(white));
    assert(source(0,0,1,true,60,1)==pink);
    assert(source(36,0,.25f,true,60)==source(36,0,.25f,true,60));
    Plan p;std::string error;Runtime uncompiled(p,48000);assert(!uncompiled.valid());
    auto d=fixture(0);assert(compile(d,p,error));const auto previous=p.order;
    auto bad=d;bad.nodes[0].inputs={5};assert(!compile(bad,p,error));assert(p.order==previous);
    bad=d;bad.nodes[2].inputs={1,2,4};assert(!compile(bad,p,error));
    bad=d;bad.nodes[2].inputs={1,1,2};assert(!compile(bad,p,error));
    bad=d;bad.nodes[1].id=1;assert(!compile(bad,p,error));
    bad=d;bad.nodes[2].inputs={99};assert(!compile(bad,p,error));
    bad=d;bad.nodes[4].kind=Kind::mixer;assert(!compile(bad,p,error));
    bad=d;bad.nodes[0].gain=std::nanf("");assert(!compile(bad,p,error));
    bad=d;bad.version=4;assert(!compile(bad,p,error));
    bad=d;bad.evolution.enabled=true;assert(!compile(bad,p,error));
    bad=d;bad.nodes[4].inputs={1};assert(!compile(bad,p,error));
    for(int preset=0;preset<2;++preset)for(int rate:{44100,48000,96000}){
        assert(compile(fixture(preset),p,error));auto a=bounce(p,rate,256);
        for(int block:{17,64,127,128,512,1024})assert(a==bounce(p,rate,block));
        assert(a==bounce(p,rate,256));
        auto legacy=fixture(preset);legacy.version=2;
        Plan disabled;assert(compile(legacy,disabled,error));assert(a==bounce(disabled,rate,256));
    }
    assert(compile(fixture(1),p,error));
    Runtime r(p,48000);assert(r.memoryLowerBound()>sizeof(Runtime));assert(r.activeVoices()==0);for(int n=0;n<32;++n)r.midi(0x90,40+n,100);r.midi(0xb0,64,127);
    float l[256]{},rr[256]{};r.render(l,rr,256);assert(r.activeVoices()>0&&r.activeVoices()<=8);r.midi(0xb0,120,0);r.clear();
    // Check that each source contributes, and that the stereo graph is linear.
    assert(compile(fixture(0),p,error));auto together=bounce(p,48000,256);
    auto onlyA=fixture(0),onlyB=fixture(0);onlyA.nodes[1].enabled=false;onlyB.nodes[0].enabled=false;
    Plan pa,pb;assert(compile(onlyA,pa,error)&&compile(onlyB,pb,error));
    auto a=bounce(pa,48000,256),b=bounce(pb,48000,256);
    for(size_t i=0;i<a.size();++i)assert(std::abs(together[i]-a[i]-b[i])<1e-6f);
    // Opt-in soft ceiling after trim. A destination can already contain audio.
    {
        auto hot=fixture(0);
        for(auto& node:hot.nodes){
            node.gain=1;
            if(node.kind==Kind::source){node.source.gain=1;node.source.layers[0].gain=1;}
        }
        auto peak=[&](bool protect){
            hot.protectOutput=protect;
            Plan plan;assert(compile(hot,plan,error));Runtime rt(plan,48000);
            for(int key=48;key<56;++key)rt.midi(0x90,key,127);
            float maximum=0;
            for(int j=0;j<100;++j){
                float l[256],r[256];std::fill_n(l,256,2.f);std::fill_n(r,256,2.f);
                rt.render(l,r,256,4);
                for(int k=0;k<256;++k)maximum=std::max({maximum,std::abs(l[k]-2),std::abs(r[k]-2)});
            }
            return maximum;
        };
        assert(peak(false)>1);
        const auto limited=peak(true);assert(limited>.9f&&limited<1);
    }
    // A prepared continuous snapshot must preserve voices and smooth to silence.
    Runtime live(p,48000);live.midi(0x90,48,100);
    std::vector<float> held(48000),heldR(48000);live.render(held.data(),heldR.data(),48000);
    auto mute=p;mute.definition.nodes[mute.output].gain=0;
    std::fill(held.begin(),held.end(),0);std::fill(heldR.begin(),heldR.end(),0);
    live.render(held.data(),heldR.data(),48000,1,0,&mute);assert(std::abs(held.back())<1e-15f);
    // Reset must restore Obsidian's native smoothing targets, including after a different Motion value.
    for(int preset=0;preset<2;++preset){Plan resetPlan;assert(compile(fixture(preset),resetPlan,error));Runtime resetA(resetPlan,48000),resetB(resetPlan,48000);resetB.midi(0x90,48,100);
      std::vector<float> a(48000),b(48000),ar(48000),br(48000);resetB.render(b.data(),br.data(),48000,1,1);
      resetA.clear();resetB.clear();resetA.midi(0x90,48,100);resetB.midi(0x90,48,100);
      std::fill(b.begin(),b.end(),0);std::fill(br.begin(),br.end(),0);
      resetA.render(a.data(),ar.data(),48000);resetB.render(b.data(),br.data(),48000);assert(a==b&&ar==br);
    }
    // Informational active callback benchmark: Linux container, not Intel MacBook acceptance.
    for(int preset=0;preset<2;++preset){
        assert(compile(fixture(preset),p,error));Runtime active(p,48000);
        active.midi(0x90,48,100);active.midi(0x90,55,85);active.midi(0x90,60,75);
        std::vector<double> times;int misses=0;
        for(int i=0;i<600;++i){float x[256]{},y[256]{};auto begin=std::chrono::steady_clock::now();active.render(x,y,256);
            double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();if(i>100){times.push_back(us);misses+=us>256e6/48000;}}
        std::sort(times.begin(),times.end());double sum=0;for(double t:times)sum+=t;
        printf("Preset %d active 48k/256 mean %.1f us p95 %.1f us p99 %.1f us misses %d\n",preset,sum/times.size(),times[times.size()*95/100],times[times.size()*99/100],misses);
    }
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i){std::fill_n(l,256,0);std::fill_n(rr,256,0);r.render(l,rr,256);}
    printf("Obsidian graph/audio/rate/block determinism passed; idle 1000x256: %.1f ms\n",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
}
