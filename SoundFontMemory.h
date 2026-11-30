// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <string>
#include <stdexcept>
#include <algorithm>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <unistd.h>
#endif
namespace studio::soundfont
{
// Non-RT metadata inspection only. Never decodes or extracts audio. The Ogg
// granule bound is conservative; FluidSynth remains the playback parser.
constexpr std::uint64_t MiB=1024ull*1024;
inline std::uint64_t physicalMemoryMiB()
{
#if defined(__APPLE__)
    std::uint64_t bytes=0;std::size_t size=sizeof(bytes);
    if(sysctlbyname("hw.memsize",&bytes,&size,nullptr,0)==0)return bytes/MiB;
#elif defined(__linux__)
    const auto pages=sysconf(_SC_PHYS_PAGES),pageSize=sysconf(_SC_PAGESIZE);
    if(pages>0 && pageSize>0)return std::uint64_t(pages)*std::uint64_t(pageSize)/MiB;
#endif
    return 0;
}
// Policy is a per-bank conservative ceiling, NOT a measurement of free RAM.
inline std::uint64_t effectiveBudgetMiB(int requested,std::uint64_t physical)
{
    if(requested<0 || (requested!=0 && requested<128) || requested>4096)
        throw std::runtime_error("Invalid SoundFont memory budget");
    const auto ceiling=physical?std::max<std::uint64_t>(128,std::min<std::uint64_t>(4096,physical/2)):512;
    const auto automatic=physical?std::max<std::uint64_t>(128,std::min<std::uint64_t>(2048,physical/4)):512;
    return std::min<std::uint64_t>(requested?std::uint64_t(requested):automatic,ceiling);
}
struct MemoryEstimate { std::uint64_t samples=0, budget=0; };
inline MemoryEstimate inspectMemory(const std::string& path,int voices,int requestedMiB=0)
{
    using U=std::uint64_t;
    const U budgetMiB=effectiveBudgetMiB(requestedMiB,physicalMemoryMiB());
    const U sampleLimit=budgetMiB*MiB;
    const auto budgetError=[&](const char* what){return std::runtime_error(std::string(what)+" exceeds "+std::to_string(budgetMiB)+" MiB. Increase Memory budget if system RAM allows, then Retry.");};
    const U length=std::filesystem::file_size(path);
    std::ifstream input(path,std::ios::binary);
    const auto read=[&](U offset,void* buffer,std::size_t count)
    {
        if(offset>length || count>length-offset)throw std::runtime_error("Truncated SoundFont metadata");
        input.clear();input.seekg(std::streamoff(offset));
        if(!input.read(static_cast<char*>(buffer),std::streamsize(count)))throw std::runtime_error("Cannot read SoundFont metadata");
    };
    const auto number=[](const unsigned char* b,int n){U value=0;for(int i=n;--i>=0;)value=(value<<8)|b[i];return value;};
    const auto tag=[](const unsigned char* b,const char* s){return std::equal(b,b+4,s);};
    std::array<unsigned char,12> root{};read(0,root.data(),root.size());
    if(!tag(root.data(),"RIFF") || !tag(root.data()+8,"sfbk"))throw std::runtime_error("Not a SoundFont RIFF bank");
    const U end=number(root.data()+4,4)+8;
    if(end!=length)throw std::runtime_error("SoundFont file size mismatch");
    U smpl=0,smplBytes=0,lowBytes=0,shdr=0,shdrBytes=0;
    bool sdtaSeen=false,pdtaSeen=false,lowSeen=false;
    const auto scan=[&](U begin,U finish,const char* listType)
    {
        for(U pos=begin;pos<finish;)
        {
            std::array<unsigned char,8> header{};read(pos,header.data(),8);
            const U bytes=number(header.data()+4,4),data=pos+8;
            if(data>finish || bytes>finish-data)throw std::runtime_error("Invalid SoundFont chunk bounds");
            if(std::string(listType)=="sdta")
            {
                if(tag(header.data(),"smpl")){if(smpl)throw std::runtime_error("Duplicate SoundFont sample pool");smpl=data;smplBytes=bytes;}
                if(tag(header.data(),"sm24")){if(lowSeen)throw std::runtime_error("Duplicate SoundFont low-byte pool");lowSeen=true;lowBytes=bytes;}
            }
            if(std::string(listType)=="pdta" && tag(header.data(),"shdr")){if(shdr)throw std::runtime_error("Duplicate SoundFont sample table");shdr=data;shdrBytes=bytes;}
            pos=data+bytes+(bytes&1);
            if(pos>finish)throw std::runtime_error("Invalid SoundFont padding");
        }
    };
    for(U pos=12;pos<end;)
    {
        std::array<unsigned char,12> h{};read(pos,h.data(),8);
        const U bytes=number(h.data()+4,4),data=pos+8;
        if(data>end || bytes>end-data)throw std::runtime_error("Invalid SoundFont list bounds");
        if(tag(h.data(),"LIST"))
        {
            if(bytes<4)throw std::runtime_error("Invalid SoundFont list");
            read(data,h.data()+8,4);
            if(tag(h.data()+8,"sdta")){if(sdtaSeen)throw std::runtime_error("Duplicate SoundFont sample list");sdtaSeen=true;scan(data+4,data+bytes,"sdta");}
            if(tag(h.data()+8,"pdta")){if(pdtaSeen)throw std::runtime_error("Duplicate SoundFont preset list");pdtaSeen=true;scan(data+4,data+bytes,"pdta");}
        }
        pos=data+bytes+(bytes&1);
        if(pos>end)throw std::runtime_error("Invalid SoundFont list padding");
    }
    if(!smpl || !shdr || shdrBytes<46 || shdrBytes%46 || shdrBytes>46ull*65536)
        throw std::runtime_error("Invalid SoundFont sample table");
    U compressed=0;
    for(U offset=0;offset+46<shdrBytes;offset+=46)
    {
        std::array<unsigned char,46> h{};read(shdr+offset,h.data(),h.size());
        const U type=number(h.data()+44,2);
        if(!(type&16))continue;
        const U begin=number(h.data()+20,4),finish=number(h.data()+24,4);
        if(finish<=begin || finish>smplBytes)throw std::runtime_error("Invalid SF3 sample bounds");
        U frames=0,serial=0;bool firstPage=true,ended=false;
        for(U pos=begin;pos<finish;)
        {
            std::array<unsigned char,27> page{};
            if(finish-pos<27)throw std::runtime_error("Truncated SF3 Ogg page");
            read(smpl+pos,page.data(),page.size());
            if(!tag(page.data(),"OggS") || page[4]!=0)throw std::runtime_error("Invalid SF3 Ogg page");
            const U stream=number(page.data()+14,4);
            if(!firstPage && (stream!=serial || (page[5]&2)))throw std::runtime_error("Chained SF3 Ogg streams are unsupported by the memory budget inspector");
            serial=stream;firstPage=false;ended=(page[5]&4)!=0;
            const U granule=number(page.data()+6,8);
            if(granule!=~U(0))frames=std::max(frames,granule);
            if(frames>sampleLimit/2)throw budgetError("SF3 decoded sample budget");
            std::array<unsigned char,255> lacing{};const U segments=page[26];
            if(segments>finish-pos-27)throw std::runtime_error("Truncated SF3 lacing table");
            read(smpl+pos+27,lacing.data(),std::size_t(segments));
            U payload=0;for(U i=0;i<segments;++i)payload+=lacing[std::size_t(i)];
            const U step=27+segments+payload;
            if(step>finish-pos)throw std::runtime_error("Truncated SF3 Ogg payload");
            pos+=step;
        }
        if(!ended)throw std::runtime_error("SF3 Ogg sample has no end page");
        if(!frames)throw std::runtime_error("SF3 decoded sample length unavailable");
        compressed+=frames*2;
        if(compressed>sampleLimit)throw budgetError("SF3 decoded bank budget");
    }
    // Charging the complete stored pool as well is intentionally conservative
    // for mixed PCM/Vorbis banks and caches shared between instrument instances.
    const U samples=smplBytes+lowBytes+compressed;
    if(samples>sampleLimit)throw budgetError("SoundFont resident sample budget");
    return {samples,length+compressed+U(voices)*32768+1024*1024};
}
}
