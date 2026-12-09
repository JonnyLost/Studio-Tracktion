// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace studio::fx
{
// Windowed-sinc interpolation, four fractional phases, eight input samples
// of group delay. This is an engineering estimator, not a certified BS.1770 filter.
class Fractional4
{
public:
    void prepare() noexcept {
        for(int p=0;p<4;++p){
            double sum=0;
            for(int k=0;k<17;++k){
                const double x=k-8+p*.25;
                const double sinc=std::abs(x)<1e-12?1.:std::sin(std::numbers::pi*x)/(std::numbers::pi*x);
                const double u=x/8.5;
                const double window=std::abs(u)<1?.42+.5*std::cos(std::numbers::pi*u)+.08*std::cos(2*std::numbers::pi*u):0.;
                weights[p][k]=float(sinc*window);sum+=weights[p][k];
            }
            for(auto& a:weights[p])a/=float(sum);
        }
        reset();
    }
    void reset() noexcept { history={};head=0; }
    void push(float v) noexcept { head=(head+16)%17;history[head]=v; }
    float phase(int p) const noexcept {
        if(p==0)return history[(head+8)%17];
        float sum=0;for(int k=0;k<17;++k)sum+=history[(head+k)%17]*weights[p][k];
        return sum;
    }
    float peak() const noexcept {
        float v=0;for(int p=0;p<4;++p)v=std::max(v,std::abs(phase(p)));return v;
    }
private:
    std::array<std::array<float,17>,4> weights{};
    std::array<float,17> history{};
    int head=0;
};
inline int limiterLatency(double sr) noexcept {return int(std::ceil(std::clamp(sr,8000.,384000.)*.005))+16;}
inline constexpr int saturationLatency=16;
class LookaheadLimiter
{
public:
    void prepare(double sr){
        latency=limiterLatency(sr);delay.assign(std::size_t(latency+1),{});
        peaks.assign(std::size_t(latency+2),{});
        for(auto& p:interp)p.prepare();
        reset();
    }
    void reset() noexcept {
        std::fill(delay.begin(),delay.end(),Frame{});
        first=last=write=0;index=0;gain=1;mode=-1;
        for(auto& p:interp)p.reset();
    }
    struct Result {float dryL=0,dryR=0,wetL=0,wetR=0,reduction=0;};
    Result process(float l,float r,float drive,float ceiling,float release,float autoRelease,bool truePeak) noexcept{
        if(delay.empty())return {l,r,l,r,0};
        const float a=l*drive,b=r*drive;
        const int nextMode=truePeak?1:0;
        if(mode!=nextMode){first=last=0;mode=nextMode;}
        // Keep the detector history warm when sample-peak mode is selected,
        // but do not evaluate fractional phases in that mode.
        interp[0].push(a);interp[1].push(b);
        float peak=std::max(std::abs(a),std::abs(b));
        if(truePeak)peak=std::max({peak,interp[0].peak(),interp[1].peak()});
        while(first!=last&&peaks[first].index+std::uint64_t(latency)<index)first=next(first);
        while(first!=last){
            const auto prev=(last+peaks.size()-1)%peaks.size();
            if(peaks[prev].value>peak)break;
            last=prev;
        }
        peaks[last]={index++,peak};last=next(last);
        delay[write]={l,r,a,b};write=(write+1)%delay.size();
        const auto f=delay[write];
        const float safety=truePeak?.94406088f:1.f; // 0.5 dB engineering margin
        const float maxPeak=std::max({peaks[first].value,std::abs(f.a),std::abs(f.b),1e-12f});
        const float target=std::min(1.f,ceiling*safety/maxPeak);
        // Immediate attack is applied before the delayed event. The held
        // maximum prevents recovery until that event has left the window.
        const float adaptive=autoRelease>.5f?std::sqrt(release):release;
        gain=target<gain?target:target+adaptive*(gain-target);
        const float red=-20.f*std::log10(std::max(1e-12f,gain));
        return {f.l,f.r,f.a*gain,f.b*gain,red};
    }
private:
    struct Frame {float l=0,r=0,a=0,b=0;};
    struct Peak {std::uint64_t index=0;float value=0;};
    std::size_t next(std::size_t i)const noexcept{return (i+1)%peaks.size();}
    int latency=0,mode=-1;std::size_t first=0,last=0,write=0;std::uint64_t index=0;float gain=1;
    std::vector<Frame> delay;std::vector<Peak> peaks;std::array<Fractional4,2> interp;
};
class SaturationResampler
{
public:
    void prepare() noexcept {
        for(int f:{2,4}){
            auto& taps=f==2?taps2:taps4;const int center=8*f;
            double sum=0;
            for(int k=0;k<=2*center;++k){
                const double x=k-center,fc=.43/f;
                const double sinc=std::abs(x)<1e-12?2*fc:std::sin(2*std::numbers::pi*fc*x)/(std::numbers::pi*x);
                const double window=.42-.5*std::cos(2*std::numbers::pi*k/(2*center))+.08*std::cos(4*std::numbers::pi*k/(2*center));
                taps[k]=float(sinc*window);sum+=taps[k];
            }
            for(int k=0;k<=2*center;++k)taps[k]/=float(sum);
        }
        for(auto& f:up)f.prepare();reset();
    }
    void reset() noexcept {dry={};down={};head={};dryPos=0;mode=-1;fade=0;for(auto& f:up)f.reset();}
    struct Result{float dryL,dryR,wetL,wetR;};
    template<class Shape> Result process(float l,float r,int factor,Shape&& shape)noexcept {
        if(factor!=mode){down={};head={};fade=mode<0?1.f:0.f;mode=factor;}
        dry[0][dryPos]=l;dry[1][dryPos]=r;dryPos=(dryPos+1)%dry[0].size();
        const float dl=dry[0][dryPos],dr=dry[1][dryPos];
        const float input[2]{l,r},delayed[2]{dl,dr};
        float wet[2]{};
        for(int c=0;c<2;++c){
            up[c].push(input[c]);
            if(factor==1){wet[c]=shape(delayed[c]);continue;}
            const auto& taps=factor==2?taps2:taps4;
            const int count=16*factor+1;
            for(int p=0;p<factor;++p){
                head[c]=(head[c]+64)%65;
                down[c][head[c]]=shape(up[c].phase(p*(4/factor)));
                if(p==0){
                    float sum=0;
                    for(int k=0;k<count;++k)sum+=down[c][(head[c]+k)%65]*taps[k];
                    wet[c]=sum;
                }
            }
        }
        fade=std::min(1.f,fade+.002f);
        return {dl,dr,dl+(wet[0]-dl)*fade,dr+(wet[1]-dr)*fade};
    }
private:
    std::array<Fractional4,2> up;
    std::array<float,65> taps2{},taps4{};
    std::array<std::array<float,65>,2> down{};
    std::array<std::array<float,saturationLatency+1>,2> dry{};
    std::array<int,2> head{};std::size_t dryPos=0;int mode=-1;float fade=0;
};
}
