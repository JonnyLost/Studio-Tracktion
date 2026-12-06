// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerModulation.h"
namespace studio::sampler {
struct TimbreSpec {
    std::array<bool,3> eqEnabled{},eqCents{};
    int lowpass=0; // 0 legacy/bypass, 1 one pole, 4 two cascaded biquads
    bool panWidth=false, saturation=false;
    bool active() const noexcept{return lowpass||panWidth||saturation||eqEnabled[0]||eqEnabled[1]||eqEnabled[2];}
};
inline bool validTimbre(const TimbreSpec& t){return t.lowpass==0||t.lowpass==1||t.lowpass==4;}
// TPT state-variable filter; positive bounded g,k keep the topology stable
// during frequency sweeps. Shared coefficients, independent L/R histories.
struct TimbreFilter {
    float g=0,k=1,a1=1,a2=0,a3=0,m1=0;
    std::array<float,2> ic1{},ic2{};
    void set(float hz,float damping,float mix,double rate) noexcept{
        g=float(std::tan(std::numbers::pi*std::clamp(double(hz),10.,rate*.45)/rate));
        k=std::clamp(damping,.03f,12.f);a1=1/(1+g*(g+k));a2=g*a1;a3=g*a2;m1=mix;
    }
    float process(float x,int ch,bool low) noexcept{
        const float v3=x-ic2[ch],v1=a1*ic1[ch]+a2*v3,v2=ic2[ch]+a2*ic1[ch]+a3*v3;
        ic1[ch]=2*v1-ic1[ch];ic2[ch]=2*v2-ic2[ch];
        if(std::abs(ic1[ch])<1e-25f)ic1[ch]=0;
        if(std::abs(ic2[ch])<1e-25f)ic2[ch]=0;
        return low?v2:x+m1*v1;
    }
};
struct TimbreState {
    std::array<TimbreFilter,3> eq{};
    std::array<TimbreFilter,2> lp{};
    std::array<float,2> pole{};
    std::array<float,3> eqMix{};
    std::array<float,3> prevFreq{},prevBw{},prevGain{};
    float alpha=1,prevCut=0,prevRes=-1,pan=0,width=1,drive=0;
    int phase=0;
    bool ready=false;
    // Coefficients updated on a voice-local 16-frame grid, not host block
    // boundaries. At each update use a short perceptual dezipper in addition
    // to authored CC smoothing. No heap allocation, no locks.
    void process(const TimbreSpec& t,const std::array<float,modParamCount>& values,
                 const std::array<float,3>& eqLfo,double rate,float& l,float& r) noexcept{
        if(!t.active())return;
        if(phase==0||!ready){
            const float slew=ready?float(-std::expm1(-16/(rate*.003))):1.f;
            const auto move=[&](float& old,float target){old+=slew*(target-old);};
            for(int i=0;i<3;++i)if(t.eqEnabled[i]){
                const float base=values[eqParam(i,0)],offset=values[eqOffsetParam(i)]+eqLfo[i],freq=t.eqCents[i]?base*std::exp2(std::clamp(offset,-14400.f,14400.f)/1200):base+offset;
                move(prevFreq[i],std::clamp(freq,10.f,float(rate*.45)));
                move(prevBw[i],std::clamp(values[eqParam(i,1)],.01f,6.f));
                move(prevGain[i],std::clamp(values[eqParam(i,2)],-60.f,24.f));
                const float a=std::pow(10.f,prevGain[i]/40);
                const float q=std::clamp(1.f/(2*std::sinh(.34657359f*prevBw[i])),.08f,30.f);
                const float damping=1/(q*a);
                eq[i].set(prevFreq[i],damping,std::clamp(damping,.03f,12.f)*(a*a-1),rate);
            }
            if(t.lowpass){
                // Base cutoff is Hz; modulation value supplied in cents.
                const float hz=std::clamp(values[modCutoff]*std::exp2(std::clamp(values[modCutoffCents],-14400.f,14400.f)/1200),10.f,float(rate*.45));
                move(prevCut,hz);
                alpha=float(-std::expm1(-2*std::numbers::pi*prevCut/rate));
                if(t.lowpass==4){move(prevRes,std::clamp(values[modFilterResonance],0.f,12.f));lp[0].set(prevCut,1.847759f,0,rate);lp[1].set(prevCut,.765367f*std::pow(10.f,-prevRes/20),0,rate);}
            }
            if(t.panWidth){move(pan,std::clamp(values[modPan],-100.f,100.f)*.01f);move(width,std::clamp(values[modWidth],0.f,200.f)*.01f);}
            if(t.saturation)move(drive,std::clamp(values[modDrive],0.f,1.f));
            ready=true;
        }
        phase=(phase+1)&15;
        if(t.lowpass==1){pole[0]+=alpha*(l-pole[0]);pole[1]+=alpha*(r-pole[1]);l=pole[0];r=pole[1];}
        else if(t.lowpass==4){for(auto& f:lp){l=f.process(l,0,true);r=f.process(r,1,true);}}
        for(int i=0;i<3;++i)if(t.eqEnabled[i]){l=eq[i].process(l,0,false);r=eq[i].process(r,1,false);}
        // Explicit opt-in native soft saturation. Dry at CC16 zero; preserve
        // polarity and avoid a fixed output boost. Not the vendor's algorithm.
        if(t.saturation&&drive>0){
            const float amount=1+5*drive;
            const auto shape=[&](float x){return std::lerp(x,std::tanh(x*amount)/amount,drive);};
            l=shape(l);r=shape(r);
        }
        if(t.panWidth){const float mid=.5f*(l+r),side=.5f*(l-r)*width;l=(mid+side)*(1-std::max(0.f,pan));r=(mid-side)*(1+std::min(0.f,pan));}
    }
};
}
