// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioFxCore.h"
#include <iostream>
#include <cstdlib>
#include <limits>
using namespace studio::fx;
void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
int main(){
    constexpr double sr=48000;
    constexpr int n=48000;
    std::vector<float> l(n),r(n);
    auto fill=[&](float a,float b){std::fill(l.begin(),l.end(),a);std::fill(r.begin(),r.end(),b);};
    auto run=[&](Kind k,Values v){Core c(k);c.prepare(sr,v);return c.process(l.data(),r.data(),n,v);};
    check(std::abs(noteMs(9,120)-375.f)<.001f,"dotted eighth at 120 bpm");
    check(std::abs(compressionDb(-6,-18,3,0)+8)<.001f,"compressor hard knee curve");
    check(std::abs(compressionDb(-18,-18,3,6)+.5f)<.001f,"soft knee midpoint");
    {auto v=defaults(Kind::compressor);fill(.8f,.4f);auto m=run(Kind::compressor,v);check(l.back()<.35f&&std::abs(l.back()/r.back()-2)<.001f&&m.reduction>4,"linked compressor");}
    {auto v=defaults(Kind::gate);fill(.0001f,.0001f);run(Kind::gate,v);check(std::abs(l.back())<.00001f,"gate closes");}
    {auto v=defaults(Kind::limiter);v[3]=12;fill(.8f,-.8f);auto m=run(Kind::limiter,v);check(m.output<=dbGain(-1)+1e-6f,"sample peak ceiling");}
    {auto v=defaults(Kind::stereo);v[9]=1;fill(.75f,-.25f);run(Kind::stereo,v);check(std::abs(l.back()-.25f)<1e-6f&&std::abs(r.back()-.25f)<1e-6f,"mono fold");}
    {auto v=defaults(Kind::delay);v[0]=100;v[3]=v[4]=10;v[5]=0;fill(0,0);l[0]=1;run(Kind::delay,v);check(std::abs(l[480]-1)<1e-5f&&std::abs(l[479])<1e-5f,"delay timing");}
    {auto v=defaults(Kind::multiband);v[6]=v[9]=v[12]=1;for(int i=0;i<n;++i)l[i]=r[i]=std::sin(float(i)*.17f);auto copy=l;run(Kind::multiband,v);for(int i=0;i<n;++i)check(std::abs(l[i]-copy[i])<2e-6f,"crossover reconstruction");}
    {auto v=defaults(Kind::equalizer);v[3]=1000;v[4]=6;v[5]=1;for(int i=0;i<n;++i)l[i]=r[i]=.1f*std::sin(float(2*std::numbers::pi*1000*i/sr));run(Kind::equalizer,v);float peak=0;for(int i=n/2;i<n;++i)peak=std::max(peak,std::abs(l[i]));check(std::abs(peak-.1f*dbGain(6))<.002f,"EQ bell response");}
    {auto v=defaults(Kind::equalizer);v[3]=1000;v[6]=7;for(int i=0;i<n;++i)l[i]=r[i]=.1f*std::sin(float(2*std::numbers::pi*1000*i/sr));run(Kind::equalizer,v);float peak=0;for(int i=n/2;i<n;++i)peak=std::max(peak,std::abs(l[i]));check(std::abs(peak-.1f)<.002f,"band-pass center response");}
    {auto v=defaults(Kind::delay);v[0]=100;v[5]=0;v[9]=1;v[10]=v[11]=3;fill(0,0);l[0]=1;Core c(Kind::delay);c.prepare(sr,v);c.process(l.data(),r.data(),n,v,120);check(std::abs(l[12000]-1)<1e-5f&&std::abs(l[11999])<1e-5f,"tempo eighth-note delay");}
    {auto v=defaults(Kind::stereo);fill(.5f,-.5f);auto m=run(Kind::stereo,v);check(m.correlation<-.999f,"phase correlation");}
    {auto v=defaults(Kind::equalizer);v[3]=1000;v[20]=12;v[21]=-30;for(int i=0;i<n;++i)l[i]=r[i]=.5f*std::sin(float(2*std::numbers::pi*1000*i/sr));auto m=run(Kind::equalizer,v);float peak=0;for(int i=n/2;i<n;++i)peak=std::max(peak,std::abs(l[i]));check(peak<.4f&&m.reduction>3,"dynamic EQ attenuation");}
    {auto v=defaults(Kind::multiband);v[6]=v[9]=v[12]=1;v[23]=1;fill(.3f,.3f);run(Kind::multiband,v);check(std::abs(l.back()-.3f)<.001f,"low-band solo DC");}
    {auto v=defaults(Kind::multiband);v[24]=v[25]=v[26]=1;fill(.8f,-.6f);run(Kind::multiband,v);check(std::abs(l.back()-.8f)<1e-6f&&std::abs(r.back()+.6f)<1e-6f,"multiband bypass reconstruction");}
    // A quarter-rate tone has peaks between samples when phase shifted.
    {Fractional4 f;f.prepare();float peak=0;for(int i=0;i<512;++i){f.push(float(std::sin(std::numbers::pi*.5*i+std::numbers::pi*.25)));if(i>64)peak=std::max(peak,f.peak());}check(peak>.96f&&peak<1.04f,"intersample peak interpolation");}
    {auto v=defaults(Kind::limiter);v[6]=1;v[4]=-1;for(int i=0;i<n;++i)l[i]=r[i]=1.4f*float(std::sin(std::numbers::pi*.5*i+std::numbers::pi*.25));auto m=run(Kind::limiter,v);check(m.truePeak<=dbGain(-1)+.015f,"true-peak estimate ceiling on quarter-rate tone");}
    for(double rate:{44100.,48000.,96000.}){
        for(int kind:{int(Kind::limiter),int(Kind::saturation)}){
            auto k=static_cast<Kind>(kind);auto v=defaults(k);v[2]=1;fill(0,0);l[0]=.5f;
            Core c(k);c.prepare(rate,v);c.process(l.data(),r.data(),4096,v);
            const int delay=k==Kind::limiter?limiterLatency(rate):saturationLatency;
            check(std::abs(l[delay]-.5f)<1e-6f&&l[delay-1]==0&&l[delay+1]==0,"latency-aligned internal bypass impulse");
        }
    }
    {auto v=defaults(Kind::saturation);v[0]=100;v[3]=20;v[4]=2;v[5]=20000;v[6]=0;
        auto alias=[&](int quality){v[7]=float(quality);for(int i=0;i<n;++i)l[i]=r[i]=.7f*float(std::sin(2*std::numbers::pi*10000*i/sr));run(Kind::saturation,v);
            double re=0,im=0;for(int i=n/2;i<n;++i){double p=2*std::numbers::pi*18000*i/sr;re+=l[i]*std::cos(p);im+=l[i]*std::sin(p);}return std::hypot(re,im);};
        const double eco=alias(0),high=alias(2);check(high<eco*.5,"4x saturation reduces folded third harmonic");
    }
    for(double rate:{44100.,48000.,96000.}){
        Loudness stereo,mono;stereo.prepare(rate);mono.prepare(rate);
        const double amp=dbGain(-18);
        for(int i=0;i<int(rate*5);++i){
            const float signal=float(amp*std::sin(2*std::numbers::pi*1000*i/rate));
            stereo.push(signal,signal,true);mono.push(signal,0,false);
        }
        auto a=stereo.reading(),b=mono.reading();
        check(std::abs(a.integrated+18.f)<.35f&&std::abs(a.shortTerm+18.f)<.35f,"stereo loudness 1 kHz reference");
        check(std::abs((a.integrated-b.integrated)-3.0103f)<.05f,"mono/stereo channel energy");
        check(a.range>=0&&a.range<.25f,"steady tone loudness range");
        for(int i=0;i<int(rate*4);++i)stereo.push(0,0,true);
        check(std::abs(stereo.reading().integrated-a.integrated)<.6f,"integrated relative gating");
        stereo.reset();check(stereo.reading().integrated<=-119,"analysis reset");
    }
    {auto v=defaults(Kind::analysis);for(int i=0;i<n;++i){l[i]=.1f*std::sin(i*.11f);r[i]=-.2f*std::sin(i*.12f);}auto copy=l;run(Kind::analysis,v);check(l==copy,"analysis transparent pass-through");}
    {auto v=defaults(Kind::modulation);v[0]=100;v[3]=6;v[4]=5;fill(.1f,.1f);run(Kind::modulation,v);float variation=0;for(int i=n/2;i<n;++i)variation=std::max(variation,std::abs(l[i]-r[i]));check(variation>.001f,"rotary stereo amplitude motion");}
    {auto v=defaults(Kind::compressor);v[3]=-24;v[4]=8;v[7]=0;std::vector<float> key(n,.8f);
        fill(.05f,.05f);Core c(Kind::compressor);c.prepare(sr,v);auto m=c.process(l.data(),r.data(),n,v,120,key.data(),key.data());
        check(l.back()<.02f&&m.reduction>8,"external compressor detector");
        fill(.05f,.05f);std::fill(key.begin(),key.end(),0.f);c.prepare(sr,v);c.process(l.data(),r.data(),n,v,120,key.data(),key.data());
        check(std::abs(l.back()-.05f)<1e-5f,"silent external detector no compression");}
    {auto v=defaults(Kind::gate);std::vector<float> key(n,.5f);fill(.001f,.001f);Core c(Kind::gate);c.prepare(sr,v);c.process(l.data(),r.data(),n,v,120,key.data(),key.data());check(l.back()>.0009f,"external gate key");}
    {auto v=defaults(Kind::compressor);v[3]=-24;v[4]=8;v[7]=0;v[15]=0;fill(.8f,.01f);run(Kind::compressor,v);check(l.back()<.2f&&std::abs(r.back()-.01f)<1e-5f,"independent stereo compression");}
    {auto v=defaults(Kind::equalizer);v[3]=1000;v[6]=4;v[31]=2;for(int i=0;i<n;++i)l[i]=r[i]=float(.5*std::sin(2*std::numbers::pi*100*i/sr));run(Kind::equalizer,v);double power=0;for(int i=n/2;i<n;++i)power+=double(l[i])*l[i];const double amplitude=std::sqrt(2*power/(n/2));const double expected=.5*std::pow(.1,6);check(std::abs(amplitude-expected)<expected*.08,"cascaded high-pass slope");}
    {auto v=defaults(Kind::delay);v[0]=100;v[3]=v[4]=10;v[5]=80;fill(0,0);l[0]=.5f;Core c(Kind::delay);c.prepare(sr,v);c.process(l.data(),r.data(),512,v);v[15]=1;c.process(l.data()+512,r.data()+512,n-512,v);for(auto x:l)check(std::isfinite(x)&&std::abs(x)<=4.01f,"bounded delay freeze");}
    {auto v=defaults(Kind::stereo);v[10]=1;fill(.3f,-.2f);run(Kind::stereo,v);check(std::abs(r.back()-.3f)<1e-6f,"left monitor");}
    for(int kind=0;kind<=int(Kind::analysis);++kind){
        auto k=static_cast<Kind>(kind);auto v=defaults(k);
        for(double rate:{44100.,48000.,96000.}){
            Core c(k);c.prepare(rate,v);
            for(int size:{1,17,256,511}){
                for(int i=0;i<size;++i){l[i]=.5f*std::sin(i*.3f);r[i]=-.25f*std::sin(i*.7f);}
                auto m=c.process(l.data(),r.data(),size,v);
                check(std::isfinite(m.output)&&std::isfinite(m.rms),"finite stereo metering");
                for(int i=0;i<size;++i)check(std::isfinite(l[i])&&std::isfinite(r[i]),"finite stereo audio");
                c.process(l.data(),nullptr,size,v);
                for(int i=0;i<size;++i)check(std::isfinite(l[i]),"finite mono audio");
            }
            c.reset();c.release();
        }
    }
    std::cout<<"FX1 core reference checks passed\n";
}
