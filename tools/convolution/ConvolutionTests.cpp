// SPDX-License-Identifier: GPL-3.0-or-later
#include "ConvolutionCore.h"
#include <iostream>
#include <stdexcept>
#include <limits>
#include <chrono>
using namespace studio::acoustics;
static void require(bool ok,const char* what){if(!ok) throw std::runtime_error(what);}
static Impulse impulse(int channels,int n,double rate=48000)
{
    Impulse h;h.rate=rate;h.samples.setSize(channels,n);h.samples.clear();return h;
}
static void close(float a,float b,float tol=2e-4f)
{
    require(std::isfinite(a)&&std::abs(a-b)<tol,"convolution reference mismatch");
}
static void reference(double rate,Layout layout)
{
    const int channels=layout==Layout::dualMono?1:layout==Layout::trueStereo?4:2;
    auto h=impulse(channels,2201,rate);
    for(int c=0;c<channels;++c)
        for(int i:{0,5,511,513,1800,2200})
            h.samples.setSample(c,i,float(c+1)*.025f*(i%2?-1.f:1.f));
    // Explicitly shuffle matrix channels so the test detects hidden order assumptions.
    Mapping map{2,0,3,1};
    Core dsp;
    require(dsp.prepare(h,rate,256,layout,map),"prepare");
    require(dsp.latencySamples()==0 && dsp.tailSamples()==2200,"latency/tail");
    constexpr int N=4096;
    std::vector<float> l(N),r(N),el(N),er(N);
    l[0]=.7f;l[19]=-.2f;r[7]=.4f;r[40]=-.1f;
    for(int i=0;i<N;++i)
        for(int k=0;k<=std::min(i,2200);++k)
        {
            const float x=l[i-k],y=r[i-k];
            auto H=[&](int c){return h.samples.getSample(c,k);};
            if(layout==Layout::trueStereo){el[i]+=x*H(map[0])+y*H(map[2]);er[i]+=x*H(map[1])+y*H(map[3]);}
            else if(layout==Layout::monoToStereo){el[i]+=.5f*(x+y)*H(0);er[i]+=.5f*(x+y)*H(1);}
            else {el[i]+=x*H(0);er[i]+=y*H(channels==1?0:1);}
        }
    int p=0;while(p<N){int n=std::min(N-p,1+(p*17+41)%256);require(dsp.process(l.data()+p,r.data()+p,n),"render");p+=n;}
    for(int i=0;i<N;++i){close(l[i],el[i]);close(r[i],er[i]);}
    dsp.reset();
    std::array<float,128> a{},b{};require(dsp.process(a.data(),b.data(),128),"reset render");
    for(float x:a)close(x,0);for(float x:b)close(x,0);
}
static void controlsAndValidation()
{
    auto h=impulse(1,2);h.samples.setSample(0,0,.5f);
    Core c;
    require(c.prepare(h,48000,256,Layout::dualMono,{},.001f),"predelay prepare");
    std::array<float,256> a{},b{};a[0]=b[0]=1;
    require(c.process(a.data(),b.data(),256),"predelay render");
    close(a[0],0);close(a[48],.5f);close(b[48],.5f);
    require(c.tailSamples()==49,"predelay tail");
    require(!c.process(a.data(),b.data(),257),"oversize reject");
    require(!c.prepare(h,48000,256,Layout::trueStereo),"wrong layout reject");
    auto four=impulse(4,2);
    require(!c.prepare(four,48000,256,Layout::trueStereo),"missing mapping reject");
    require(!c.prepare(four,48000,256,Layout::trueStereo,{0,0,2,3}),"duplicate path reject");
    require(c.prepared()&&c.tailSamples()==49,"failed prepare preserves previous state");
    h.samples.setSample(0,0,std::numeric_limits<float>::quiet_NaN());
    require(!c.prepare(h,48000,256,Layout::dualMono),"NaN reject");
    h.samples.setSample(0,0,.5f);
    require(c.prepare(h,48000,256,Layout::dualMono,{},0,{1,1,1,true}),"bypass prepare");
    a.fill(.2f);b.fill(-.3f);require(c.process(a.data(),b.data(),256),"bypass render");
    for(auto x:a)close(x,.2f);for(auto x:b)close(x,-.3f);
    require(c.prepare(h,48000,256,Layout::dualMono,{},0,{1,1,1,true},Output::wetReturn),"wet bypass prepare");
    a.fill(.2f);b.fill(-.3f);require(c.process(a.data(),b.data(),256),"wet bypass render");
    for(auto x:a)close(x,0);for(auto x:b)close(x,0);
    require(c.prepare(h,48000,256,Layout::dualMono,{},0,{1,1,1,false}),"smoothing prepare");
    c.setControls({0,1,1,false});
    float last=.5f;
    for(int k=0;k<5;++k){a.fill(1);b.fill(1);require(c.process(a.data(),b.data(),256),"smooth render");
        for(auto x:a){require(std::abs(x-last)<.002f,"bounded mix step");last=x;}}
    close(last,1);
    auto pair=impulse(2,8);pair.samples.setSample(0,2,.3f);pair.samples.setSample(1,4,.4f);
    Impulse combined;
    require(assemblePaths({Path{&pair,0},Path{&pair,1},Path{&h,0},Path{&h,0}},combined).wasOk(),"assemble paths");
    require(combined.samples.getNumChannels()==4 && combined.samples.getNumSamples()==8,"matrix assembly shape");
    close(combined.samples.getSample(0,2),.3f);close(combined.samples.getSample(1,4),.4f);
    close(combined.samples.getSample(2,0),.5f);close(combined.samples.getSample(3,7),0);
    auto other=impulse(1,2,44100);
    require(assemblePaths({Path{&pair,0},Path{&pair,1},Path{&other,0},Path{&h,0}},combined).failed(),"mixed-rate reject");
    require(c.prepare(h,44100,256,Layout::dualMono),"rate conversion prepare");
    require(c.tailSamples()>=0,"rate conversion tail");
}
static void wavTests()
{
    // Authored standard 4-channel PCM16 fixture. All channels have different signs/gains.
    juce::MemoryOutputStream m;
    m.write("RIFF",4);m.writeInt(36+16);m.write("WAVEfmt ",8);m.writeInt(16);
    m.writeShort(1);m.writeShort(4);m.writeInt(48000);m.writeInt(384000);m.writeShort(8);m.writeShort(16);
    m.write("data",4);m.writeInt(16);
    for(short x:{short(8192),short(-8192),short(16384),short(-16384),short(0),short(1),short(2),short(3)})m.writeShort(x);
    const auto f=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("studio-ir-test",".wav");
    struct Cleanup{juce::File file;~Cleanup(){file.deleteFile();}} cleanup{f};
    require(f.replaceWithData(m.getData(),m.getDataSize()),"write WAV");
    Impulse h;require(readWave(f,h).wasOk(),"read four-channel WAV");
    require(h.samples.getNumChannels()==4&&h.samples.getNumSamples()==2&&h.rate==48000,"WAV shape");
    close(h.samples.getSample(0,0),.25f);close(h.samples.getSample(1,0),-.25f);
    close(h.samples.getSample(2,0),.5f);close(h.samples.getSample(3,0),-.5f);
    juce::MemoryBlock bad(m.getData(),m.getDataSize());
    std::memcpy(static_cast<char*>(bad.getData())+8,"PWAV",4);
    require(f.replaceWithData(bad.getData(),bad.getSize()),"write bad WAV");
    require(readWave(f,h).failed(),"PWAV reject");
    require(h.samples.getNumChannels()==4,"transactional WAV failure");
    require(f.replaceWithData(m.getData(),m.getDataSize()-1),"write truncated WAV");
    require(readWave(f,h).failed(),"truncated reject");
}
#include "ConvolutionExtendedTests.h"
#include "AcousticLibraryTests.h"
#include "FactorySpacesTests.h"
#include "MeasuredSpacesTests.h"
#include "ImpulseWorkshopTests.h"
int main(int argc,char** argv)
{
    try
    {
        if(argc==2 && std::string_view(argv[1])=="--bench"){benchmark();return 0;}
        wavTests();controlsAndValidation();roomTransitions();workerLoaderAndAccounting();resampling();acousticLibraryTests();factorySpacesTests();measuredSpacesTests();impulseWorkshopTests();
        for(double rate:{44100.,48000.,96000.})
            for(auto layout:{Layout::dualMono,Layout::monoToStereo,Layout::stereo,Layout::trueStereo})
                reference(rate,layout);
        std::cout<<"PASS: WAV validation, control behavior, matrix assembly, twelve mathematical reference renders, background transitions and nine resampling pairs\n";
        return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
