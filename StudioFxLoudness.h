// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace studio::fx
{
// Stereo/mono K-weighted engineering loudness meter. 100 ms energy blocks,
// overlapping 400 ms integrated windows, 3 s short-term, and histogram gating.
// The histogram uses 0.1 LU bins; formal BS.1770 / R128 conformance tests remain required.
class Loudness
{
    struct Filter {
        double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        double tick(double x)noexcept{
            const double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;
            if(!std::isfinite(y)||!std::isfinite(z1)||!std::isfinite(z2)){z1=z2=0;return 0;}
            if(std::abs(z1)<1e-24)z1=0;if(std::abs(z2)<1e-24)z2=0;
            return y;
        }
    };
    static constexpr int bins=1601;
    static constexpr double invalid=-120.;
    struct Hist{
        std::array<std::uint64_t,bins> count{};
        std::array<double,bins> sum{};
        static double level(int i)noexcept{return -100.+.1*i;}
        static int index(double x)noexcept{return std::clamp(int(std::lround((std::clamp(x,-100.,60.)+100.)*10.)),0,bins-1);}
        void add(double energy)noexcept{
            const double lu=toLU(energy);if(lu< -70.)return;
            const int i=index(lu);++count[i];sum[i]+=energy;
        }
        double mean(double min)const noexcept{
            double energy=0;std::uint64_t n=0;
            for(int i=0;i<bins;++i)if(level(i)+.05>=min){energy+=sum[i];n+=count[i];}
            return n?energy/double(n):0.;
        }
        double range(double min)const noexcept{
            std::uint64_t n=0;
            for(int i=0;i<bins;++i)if(level(i)+.05>=min)n+=count[i];
            if(n<2)return invalid;
            const auto lo=std::uint64_t(std::ceil(n*.10)),hi=std::uint64_t(std::ceil(n*.95));
            std::uint64_t cumulative=0;double a=invalid,b=invalid;
            for(int i=0;i<bins;++i)if(level(i)+.05>=min){
                cumulative+=count[i];
                if(a==invalid&&cumulative>=lo)a=level(i);
                if(cumulative>=hi){b=level(i);break;}
            }
            return a==invalid||b==invalid?invalid:std::max(0.,b-a);
        }
    };
public:
    struct Reading {float momentary=-120,shortTerm=-120,integrated=-120,range=-120;};
    static double toLU(double energy)noexcept{return energy>1e-15?-.691+10.*std::log10(energy):invalid;}
    void prepare(double rate)noexcept{
        const double sr=std::clamp(rate,8000.,384000.);
        samplesPerBlock=std::max(1,int(std::lround(sr*.1)));
        const double k=std::tan(std::numbers::pi*1681.974450955533/sr),q=.7071752369554196;
        const double vh=std::pow(10.,3.999843853973347/20.),vb=std::pow(vh,.4996667741545416);
        const double den=1+k/q+k*k;
        Filter shelf{(vh+vb*k/q+k*k)/den,2*(k*k-vh)/den,(vh-vb*k/q+k*k)/den,2*(k*k-1)/den,(1-k/q+k*k)/den};
        const double hp=std::tan(std::numbers::pi*38.13547087602444/sr),hq=.5003270373238773;
        const double hden=1+hp/hq+hp*hp;
        Filter highpass{1,-2,1,2*(hp*hp-1)/hden,(1-hp/hq+hp*hp)/hden};
        for(auto& ch:filters){ch[0]=shelf;ch[1]=highpass;}
        reset();
    }
    void reset()noexcept{
        for(auto& ch:filters)for(auto& f:ch)f.z1=f.z2=0;
        history={};pos=0;blocks=0;samples=0;acc=0;integrated={};shortTerms={};last={};
    }
    void push(float l,float r,bool stereo)noexcept{
        const double a=filters[0][1].tick(filters[0][0].tick(l));
        const double b=filters[1][1].tick(filters[1][0].tick(stereo?r:0));
        acc+=a*a+(stereo?b*b:0.);
        if(++samples<samplesPerBlock)return;
        history[pos]=acc/samples;samples=0;acc=0;pos=(pos+1)%history.size();++blocks;
        if(blocks>=4){
            const auto e=meanLast(4);last.momentary=float(toLU(e));integrated.add(e);
            const auto absMean=integrated.mean(-70.);
            last.integrated=float(toLU(integrated.mean(std::max(-70.,toLU(absMean)-10.))));
        }
        if(blocks>=30){
            const auto e=meanLast(30);last.shortTerm=float(toLU(e));
            if((blocks-30)%10==0){
                shortTerms.add(e);const auto absMean=shortTerms.mean(-70.);
                last.range=float(shortTerms.range(std::max(-70.,toLU(absMean)-20.)));
            }
        }
    }
    Reading reading()const noexcept{return last;}
private:
    double meanLast(int n)const noexcept{
        double s=0;for(int i=0;i<n;++i)s+=history[(pos+history.size()-1-i)%history.size()];
        return s/n;
    }
    std::array<std::array<Filter,2>,2> filters{};
    std::array<double,30> history{};std::size_t pos=0;
    std::uint64_t blocks=0;int samples=0,samplesPerBlock=4800;double acc=0;
    Hist integrated,shortTerms;Reading last;
};
}
