// SPDX-License-Identifier: GPL-3.0-or-later
#include "SoundFontEngine.h"
#include "SoundFontMemory.h"
#include <fluidsynth.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <array>
#include <mutex>
#include <unordered_map>
#include <sys/stat.h>
#include <atomic>
namespace studio::soundfont
{
namespace
{
std::atomic<std::uint64_t> nextToken{1};
struct CacheIdentity { uint64_t fingerprint; unsigned users; };
std::mutex cacheMutex;
std::unordered_map<std::string,CacheIdentity> cacheIdentities;
std::string acquireCache(const std::string& path)
{
    struct stat metadata{};if(stat(path.c_str(),&metadata)!=0)throw std::runtime_error("Cannot inspect SoundFont identity");
    const auto canonical=std::filesystem::canonical(path).string()+"#"+std::to_string(metadata.st_mtime);
    if(std::filesystem::file_size(path)>1024ull*1024*1024)throw std::runtime_error("SoundFont exceeds 1 GiB file limit");
    std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("Cannot read SoundFont");
    uint64_t hash=14695981039346656037ull;std::array<char,65536> buffer;
    while(input){input.read(buffer.data(),buffer.size());for(std::streamsize i=0;i<input.gcount();++i){hash^=static_cast<unsigned char>(buffer[size_t(i)]);hash*=1099511628211ull;}}
    if(!input.eof())throw std::runtime_error("Failed reading SoundFont identity");
    const std::lock_guard lock(cacheMutex);
    if(auto found=cacheIdentities.find(canonical);found!=cacheIdentities.end())
    {
        if(found->second.fingerprint!=hash)throw std::runtime_error("SoundFont changed while resident sample data is in use. Unload all instances of this file before opening its replacement.");
        ++found->second.users;
    }
    else cacheIdentities.emplace(canonical,CacheIdentity{hash,1});
    return canonical;
}
void releaseCache(const std::string& path)
{
    if(path.empty())return;
    const std::lock_guard lock(cacheMutex);auto found=cacheIdentities.find(path);
    if(found!=cacheIdentities.end() && --found->second.users==0)cacheIdentities.erase(found);
}
}
Engine::Engine (const std::string& path, Options o) : options (o)
{
    if (!std::isfinite(o.rate) || o.rate < 8000 || o.rate > 192000 || o.polyphony < 1 || o.polyphony > 1024
        || !std::isfinite(o.gain) || o.gain < 0 || o.gain > 2 || o.bendRange < 0 || o.bendRange > 96
        || !std::isfinite(o.attackOffset) || std::abs(o.attackOffset)>12000 || !std::isfinite(o.releaseOffset) || std::abs(o.releaseOffset)>12000 || !std::isfinite(o.filterOffset) || std::abs(o.filterOffset)>12000
        || (o.interpolation != 0 && o.interpolation != 1 && o.interpolation != 4 && o.interpolation != 7))
        throw std::runtime_error("Invalid SoundFont engine settings");
    for(auto source:o.controllerSources)if(source<0 || source>119)throw std::runtime_error("Invalid MIDI controller assignment");
    token=nextToken.fetch_add(1,std::memory_order_relaxed);
    settings = new_fluid_settings();
    if (!settings) throw std::runtime_error("FluidSynth settings allocation failed");
    try
    {
        cachePath=acquireCache(path);
        const auto memory=inspectMemory(path,o.polyphony,o.memoryBudgetMiB);sampleBudget=memory.samples;memoryBudget=memory.budget;
        fluid_settings_setnum(settings,"synth.sample-rate",o.rate);
        fluid_settings_setnum(settings,"synth.gain",o.gain);
        fluid_settings_setint(settings,"synth.polyphony",o.polyphony);
        fluid_settings_setint(settings,"synth.reverb.active",o.reverb);
        fluid_settings_setint(settings,"synth.chorus.active",o.chorus);
        fluid_settings_setint(settings,"synth.threadsafe-api",0);
        fluid_settings_setint(settings,"synth.cpu-cores",1);
        fluid_settings_setint(settings,"synth.dynamic-sample-loading",0);
        synth = new_fluid_synth(settings);
        if (!synth) throw std::runtime_error("FluidSynth initialization failed");
        font = fluid_synth_sfload(synth,path.c_str(),0);
        if (font < 0) throw std::runtime_error("SoundFont could not be loaded; current instrument retained");
        auto* sf = fluid_synth_get_sfont_by_id(synth,font);
        if (!sf) throw std::runtime_error("SoundFont lookup failed");
        fluid_sfont_iteration_start(sf);
        while (auto* p = fluid_sfont_iteration_next(sf))
        {
            if (catalog.size() >= 16384) throw std::runtime_error("SoundFont preset limit exceeded");
            catalog.push_back({fluid_preset_get_banknum(p),fluid_preset_get_num(p),fluid_preset_get_name(p)});
        }
        if (catalog.empty()) throw std::runtime_error("SoundFont contains no presets");
        std::sort(catalog.begin(),catalog.end(),[](const auto& a,const auto& b) { return a.bank != b.bank ? a.bank < b.bank : a.program < b.program; });
        for(size_t i=1;i<catalog.size();++i)if(catalog[i-1].bank==catalog[i].bank && catalog[i-1].program==catalog[i].program)
            throw std::runtime_error("Ambiguous duplicate SoundFont bank/program");
        fluid_synth_set_interp_method(synth,-1,o.interpolation);
        fluid_synth_pitch_wheel_sens(synth,0,o.bendRange);
        fluid_synth_set_gen(synth,0,GEN_VOLENVATTACK,o.attackOffset);
        fluid_synth_set_gen(synth,0,GEN_VOLENVRELEASE,o.releaseOffset);
        fluid_synth_set_gen(synth,0,GEN_FILTERFC,o.filterOffset);
    }
    catch (...) { if (synth) delete_fluid_synth(synth); delete_fluid_settings(settings);releaseCache(cachePath); throw; }
}
Engine::~Engine() { delete_fluid_synth(synth); delete_fluid_settings(settings);releaseCache(cachePath); }
bool Engine::select (int bank,int program) noexcept
{
    const auto found=std::lower_bound(catalog.begin(),catalog.end(),std::pair{bank,program},[](const auto& p,const auto& key){return std::pair{p.bank,p.program}<key;});
    if(found==catalog.end() || found->bank!=bank || found->program!=program)return false;
    panic();
    fluid_synth_set_channel_type(synth,0,bank==128 ? CHANNEL_TYPE_DRUM : CHANNEL_TYPE_MELODIC);
    if(fluid_synth_program_select(synth,0,font,bank,program)!=FLUID_OK)return false;
    activeBank=bank;activeProgram=program;bankMSB=bank/128;bankLSB=bank%128;return true;
}
void Engine::panic() noexcept { fluid_synth_all_sounds_off(synth,0); fluid_synth_cc(synth,0,64,0); fluid_synth_cc(synth,0,66,0); }
void Engine::controller(unsigned cc,unsigned value) noexcept {if(cc<120 && value<128)fluid_synth_cc(synth,0,int(cc),int(value));}
void Engine::midi (unsigned status,unsigned a,unsigned b) noexcept
{
    if (a>127 || b>127) return;
    switch (status & 0xf0)
    {
        case 0x80: fluid_synth_noteoff(synth,0,int(a)); break;
        case 0x90: if (b) fluid_synth_noteon(synth,0,int(a),int(b)); else fluid_synth_noteoff(synth,0,int(a)); break;
        case 0xa0: fluid_synth_key_pressure(synth,0,int(a),int(b)); break;
        case 0xb0:
            if (a==0) bankMSB=int(b);
            else if (a==32) bankLSB=int(b);
            else fluid_synth_cc(synth,0,int(a),int(b));
            // Additional routes retain the bank's original controller traffic.
            {constexpr std::array<unsigned,6> targets{7,10,11,1,91,93};
             for(size_t i=0;i<targets.size();++i)if(options.controllerSources[i]>0 && unsigned(options.controllerSources[i])==a && targets[i]!=a)controller(targets[i],b);}
            break;
        case 0xc0: select(bankMSB*128+bankLSB,int(a)); break;
        case 0xd0: fluid_synth_channel_pressure(synth,0,int(a)); break;
        case 0xe0: fluid_synth_pitch_bend(synth,0,int(a|(b<<7))); break;
        default: break;
    }
}
void Engine::render(float* l,float* r,int n) noexcept { if (n>0) fluid_synth_write_float(synth,n,l,0,1,r,0,1); }
int Engine::voices() const noexcept { return fluid_synth_get_active_voice_count(synth); }
}
