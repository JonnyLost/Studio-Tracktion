// SPDX-License-Identifier: GPL-3.0-or-later
#include "SoundFontEngine.h"
#include "SoundFontMemory.h"
#include <cassert>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <chrono>
#include <algorithm>
using namespace studio::soundfont;
int main(int argc,char** argv)
{
    assert(effectiveBudgetMiB(0,8192)==2048);
    assert(effectiveBudgetMiB(512,8192)==512);
    assert(effectiveBudgetMiB(1024,4096)==1024);
    assert(effectiveBudgetMiB(4096,4096)==2048);
    assert(effectiveBudgetMiB(768,8192)==768);
    assert(effectiveBudgetMiB(0,0)==512);
    assert(effectiveBudgetMiB(4096,0)==512);
    bool invalidBudget=false;try{effectiveBudgetMiB(4097,8192);}catch(...){invalidBudget=true;}assert(invalidBudget);
    const std::string directory=argc>1?argv[1]:"soundfont-fixtures";
    for(const auto* ext:{"sf2","sf3"})
    {
        Engine e(directory+"/original."+ext,{}); assert(e.presets().size()==8);assert(e.estimatedSampleBytes()>38000 && e.estimatedSampleBytes()<100000);assert(e.estimatedMemoryBytes()>e.estimatedSampleBytes());
        std::array<float,8192> l{},r{};
        auto energy=[&]{double sum=0;for(auto v:l){assert(std::isfinite(v));sum+=v*v;}return sum;};
        for(const auto& p:e.presets())
        {
            assert(e.select(p.bank,p.program));e.midi(0x90,60,100);e.render(l.data(),r.data(),int(l.size()));assert(energy()>1e-4);
            if(p.program==1 && p.bank==0){double delta=0;for(size_t i=0;i<l.size();++i)delta+=std::pow(l[i]-r[i],2);assert(delta>1e-4);}
            e.panic();e.render(l.data(),r.data(),int(l.size()));assert(energy()<1e-10);
        }
        assert(!e.select(99,99));assert(e.select(0,0));
        e.midi(0xb0,64,127);e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);e.midi(0x80,60,0);e.render(l.data(),r.data(),8192);assert(energy()>1e-4);
        e.midi(0xb0,64,0);for(int i=0;i<16;++i)e.render(l.data(),r.data(),8192);assert(e.voices()==0);
        e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);auto loud=energy();e.midi(0xb0,11,0);e.render(l.data(),r.data(),8192);e.render(l.data(),r.data(),8192);assert(energy()<loud*.01);
        e.panic();e.midi(0xb0,121,0);
        assert(e.select(0,0));e.midi(0x90,20,100);e.render(l.data(),r.data(),8192);assert(energy()<1e-10);
        assert(e.select(0,4));e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);auto full=energy();
        e.midi(0xb0,2,127);e.render(l.data(),r.data(),8192);e.render(l.data(),r.data(),8192);assert(energy()<full*.001);
        e.midi(0xb0,121,0);assert(e.select(0,5));e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);
        e.midi(0x90,62,100);for(int tail=0;tail<8;++tail)e.render(l.data(),r.data(),8192);assert(e.voices()==1);
        assert(e.select(0,3));e.midi(0x90,60,100);for(int attack=0;attack<4;++attack)e.render(l.data(),r.data(),8192);
        e.midi(0x80,60,0);e.render(l.data(),r.data(),8192);assert(energy()>1e-5);
        for(int release=0;release<16;++release)e.render(l.data(),r.data(),8192);assert(e.voices()==0);
        auto crossings=[&]{int c=0;for(size_t i=1;i<l.size();++i)if(l[i-1]<=0 && l[i]>0)++c;return c;};
        assert(e.select(0,0));e.midi(0xb0,121,0);e.midi(0xe0,0,64);e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);e.render(l.data(),r.data(),8192);int center=crossings();
        e.midi(0xe0,127,127);e.render(l.data(),r.data(),8192);e.render(l.data(),r.data(),8192);assert(crossings()>center*1.08);
        e.midi(0xe0,0,64);assert(e.select(0,2));e.midi(0x90,60,40);e.render(l.data(),r.data(),8192);int soft=crossings();
        assert(e.select(0,2));e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);assert(crossings()>soft*1.3);
        e.panic();e.midi(0xe0,127,127);e.midi(0xa0,60,64);e.midi(0xd0,80,0);
        for(int i=0;i<20;++i){assert(e.select(0,i%2));e.midi(0x90,60,100);e.render(l.data(),r.data(),128);}
    }
    {
        Options routed;routed.controllerSources[2]=2;Engine e(directory+"/original.sf2",routed);assert(e.select(0,0));
        std::array<float,8192> l{},r{};e.midi(0x90,60,100);e.render(l.data(),r.data(),8192);
        assert(*std::max_element(l.begin(),l.end())>1e-4f);e.midi(0xb0,2,0);e.render(l.data(),r.data(),8192);e.render(l.data(),r.data(),8192);
        assert(std::all_of(l.begin(),l.end(),[](float v){return std::abs(v)<1e-5f;}));
    }
    // Sparse synthetic RIFF: metadata-only exercise of the 512 MiB regression.
    // Never pass this file to FluidSynth; it contains no playable preset table.
    const auto sparse=std::filesystem::temp_directory_path()/("studio-sf-large-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".sf2");
    {
        constexpr uint32_t pool=700u*1024*1024, sdta=4+8+pool,pdta=4+8+46;
        std::ofstream file(sparse,std::ios::binary);
        const auto word=[&](uint32_t n){for(int i=0;i<4;++i)file.put(char((n>>(8*i))&255));};
        file.write("RIFF",4);word(4+8+sdta+8+pdta);file.write("sfbkLIST",8);word(sdta);file.write("sdtasmpl",8);word(pool);
        file.seekp(pool,std::ios::cur);file.write("LIST",4);word(pdta);file.write("pdtashdr",8);word(46);std::array<char,46> terminal{};file.write(terminal.data(),46);
        file.close();assert(file);
        bool rejected=false;try{inspectMemory(sparse.string(),128,512);}catch(const std::exception& e){rejected=std::string(e.what()).find("512 MiB")!=std::string::npos;}assert(rejected);
        if(physicalMemoryMiB()>=2048){auto accepted=inspectMemory(sparse.string(),128,1024);assert(accepted.samples==pool);}
        std::filesystem::remove(sparse);
    }
    const auto temporary=std::filesystem::temp_directory_path()/std::filesystem::path("studio-sf-cache-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".sf2");
    std::filesystem::copy_file(directory+"/original.sf2",temporary);
    {
        Engine resident(temporary.string(),{});const auto timestamp=std::filesystem::last_write_time(temporary);
        std::ifstream source(temporary,std::ios::binary);std::string bytes{std::istreambuf_iterator<char>(source),std::istreambuf_iterator<char>()};const auto sampleChunk=bytes.find("smpl");assert(sampleChunk!=std::string::npos);source.close();
        std::fstream file(temporary,std::ios::binary|std::ios::in|std::ios::out);file.seekp(std::streamoff(sampleChunk+108));file.put('X');file.close();std::filesystem::last_write_time(temporary,timestamp);
        bool staleRejected=false;try{Engine changed(temporary.string(),{});}catch(...){staleRejected=true;}assert(staleRejected);
    }
    {Engine replacement(temporary.string(),{});assert(replacement.select(0,0));}
    std::filesystem::remove(temporary);
    std::filesystem::copy_file(directory+"/original.sf3",temporary);
    {
        std::ifstream source(temporary,std::ios::binary);std::string bytes{std::istreambuf_iterator<char>(source),std::istreambuf_iterator<char>()};source.close();
        const auto page=bytes.find("OggS");assert(page!=std::string::npos);
        std::fstream file(temporary,std::ios::binary|std::ios::in|std::ios::out);file.seekp(std::streamoff(page+6));
        const std::array<char,8> oversizedFrames{0,0,0,0,0,0,0,1};file.write(oversizedFrames.data(),8);file.close();
        bool budgetRejected=false;try{Engine expanded(temporary.string(),{});}catch(const std::exception& e){budgetRejected=std::string(e.what()).find("budget")!=std::string::npos;}assert(budgetRejected);
    }
    std::filesystem::remove(temporary);
    bool rejected=false;try{Engine bad(directory+"/invalid.sf2",{});}catch(...){rejected=true;}assert(rejected);
    for(double rate:{44100.,48000.,96000.})for(int block:{64,128,256,512,1024})
    {
        Options o;o.rate=rate;o.polyphony=32;Engine e(directory+"/original.sf2",o);assert(e.select(0,0));
        std::array<float,1024> l{},r{};for(unsigned key=36;key<96;++key){e.midi(0x90,key,100);e.render(l.data(),r.data(),block);}
        for(int i=0;i<100;++i)e.render(l.data(),r.data(),block);
        assert(e.voices()>0 && e.voices()<=32);e.panic();
    }
    std::cout<<"SoundFont engine SF2/SF3 tests passed\n";
}
