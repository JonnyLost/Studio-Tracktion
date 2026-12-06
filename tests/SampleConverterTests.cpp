// SPDX-License-Identifier: GPL-3.0-or-later
#include "../tools/sample-converter/Converter.h"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace studio::sampleconverter;
namespace recovery=studio::recovery;
static bool fails(const auto& fn){try{fn();return false;}catch(const std::exception&){return true;}}
static std::string readAll(const fs::path& f){std::ifstream in(f,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static void put(const fs::path& f,const std::string& content){std::ofstream out(f,std::ios::binary);out.write(content.data(),content.size());assert(out);}
int main(){
    TempDirectory tmp(fs::canonical(fs::temp_directory_path()));
    auto source=tmp.path/"Source",dest=tmp.path/"Destination";
    fs::create_directories(source/"Woodwinds");fs::create_directories(dest);
    std::atomic<bool> cancel{false};
    Pcm pcm{16,2,44100,0,44100,false};
    std::string samples;
    for(unsigned i=0;i<pcm.frames;++i){
        auto v=int(12000*std::sin(i*2*3.141592653589793*440/44100));
        for(int ch=0;ch<2;++ch){samples.push_back(char(v&255));samples.push_back(char((v>>8)&255));}
    }
    auto raw=source/"Woodwinds"/"Flute.audio";put(raw,samples);
    std::istringstream in(samples);std::ostringstream out;
    recovery::convert(in,out,samples.size(),pcm,cancel);
    auto wave=source/"Container.audio";put(wave,out.str());
    auto items=inventory(source,dest,cancel);assert(items.size()==2);
    assert(fails([&]{analyze(raw,std::nullopt,cancel);}));
    assert(analyze(raw,pcm,cancel).raw);assert(!analyze(wave,std::nullopt,cancel).raw);
    auto hash=[](const fs::path& p){return std::to_string(std::hash<std::string>{}(readAll(p)));};
    auto a=convertOne(items[0],std::nullopt,hash,cancel);
    auto b=convertOne(items[1],pcm,hash,cancel);
    assert(!a.reused&&!b.reused&&a.outputHash==b.outputHash);
    assert(readAll(dest/"Woodwinds"/"Flute.wav")==out.str());
    assert(readAll(raw)==samples&&readAll(wave)==out.str());
    assert(convertOne(items[1],pcm,hash,cancel).reused);
    put(dest/"Woodwinds"/"Flute.wav","existing user file");
    assert(fails([&]{convertOne(items[1],pcm,hash,cancel);}));
    assert(readAll(dest/"Woodwinds"/"Flute.wav")=="existing user file");
    put(source/"Woodwinds"/"flute.wav",out.str());
    assert(fails([&]{inventory(source,dest,cancel);}));
    fs::remove(source/"Woodwinds"/"flute.wav");
    assert(fails([&]{inventory(source,source,cancel);}));
    fs::create_directory(source/"nested");
    assert(fails([&]{inventory(source,source/"nested",cancel);}));
    auto bad=source/"noise.audio";put(bad,std::string(4096,0));
    assert(fails([&]{analyze(bad,pcm,cancel);}));
    auto linked=dest/"linked.wav";fs::create_symlink(raw,linked);
    assert(fails([&]{convertOne({raw,"linked.audio",linked},pcm,hash,cancel);}));
    cancel.store(true);assert(fails([&]{convertOne(items[0],pcm,hash,cancel);}));
    std::cout<<"NL1: verified WAV copy, raw PCM, byte equality, non-overwrite, collision, symlink and cancellation checks passed.\n";
}
