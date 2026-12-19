// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerFxRack.h"
#include "SpatialReverb.h"
#include <memory>

namespace studio::sampler
{
// Runtime state is prepared by the control thread and used by one audio
// reader. The rack definition/room plans remain in immutable render banks.
using FxRoomPlans = std::array<std::vector<spatial::RoomPlan>,3>;
inline FxRoomPlans prepareRackRoomPlans(const FxRack& rack)
{
    FxRoomPlans plans;
    for (std::size_t lane=0;lane<rack.size();++lane)
        for (const auto& slot : rack[lane])
        {
            spatial::RoomPlan plan;
            if (slot.kind==FxKind::reverb)
            {
                spatial::Room room;
                room.shape.mix=slot.values[0]*.01f;
                room.shape.width=slot.values[1]*.01f;
                room.shape.size=.5f+slot.values[2]*.01f;
                room.shape.highEq=6.f-.18f*slot.values[3];
                room.treatment=.04f+.45f*slot.values[3]*.01f;
                plan=spatial::makeRoomPlan(room,spatial::RoomMode::effect);
            }
            plans[lane].push_back(plan);
        }
    return plans;
}

inline void balanceStereo(float* l,float* r,int frames,float volume,float pan) noexcept
{
    const float a=volume*(1.f-std::max(0.f,pan));
    const float b=volume*(1.f+std::min(0.f,pan));
    if(a==1 && b==1)return;
    for(int n=0;n<frames;++n){l[n]*=a;r[n]*=b;}
}
inline int fxSlotLatency(FxKind kind,double rate) noexcept
{
    const auto core=fxCoreKind(kind);
    if(core==fx::Kind::limiter)return fx::limiterLatency(rate);
    if(core==fx::Kind::saturation)return fx::saturationLatency;
    return 0;
}

class FxRackRuntime
{
    class Delay
    {
    public:
        void prepare(int samples){data.resize(static_cast<std::size_t>(std::max(0,samples)));}
        void reset() noexcept {position=0;written=0;}
        void process(float* l,float* r,int n) noexcept
        {
            if(data.empty())return;
            for (int i=0;i<n;++i)
            {
                const auto frame=written==data.size()?data[position]:std::array<float,2>{};
                data[position]={l[i],r[i]};
                l[i]=frame[0];r[i]=frame[1];
                if(written<data.size())++written;
                if(++position==data.size())position=0;
            }
        }
    private:
        std::vector<std::array<float,2>> data;
        std::size_t position=0,written=0;
    };
    struct Slot
    {
        std::unique_ptr<fx::Core> core;
        std::unique_ptr<spatial::RoomReverb> room;
        std::array<fx::Biquad,2> filter;
        Delay bypassDelay;
    };
public:
    FxRackRuntime(const FxRack& rack,const FxRoomPlans& rooms,double sr):rate(sr)
    {
        for(std::size_t lane=0;lane<rack.size();++lane)
            for(std::size_t i=0;i<rack[lane].size();++i)
            {
                const auto& settings=rack[lane][i];
                auto& slot=slots[lane].emplace_back();
                if(const auto k=fxCoreKind(settings.kind))
                {
                    slot.core=std::make_unique<fx::Core>(*k);
                    slot.core->prepare(rate,settings.values);
                }
                if(settings.kind==FxKind::reverb)
                {
                    slot.room=std::make_unique<spatial::RoomReverb>();
                    slot.room->preparePlan(rate,rooms[lane][i]);
                }
                const int latency=fxSlotLatency(settings.kind,rate);
                slot.bypassDelay.prepare(latency); latencyByLane[lane]+=latency;
            }
        const auto join=std::max(latencyByLane[0],latencyByLane[1]);
        for(int lane=0;lane<2;++lane) alignment[static_cast<std::size_t>(lane)].prepare(join-latencyByLane[static_cast<std::size_t>(lane)]);
        latency=join+latencyByLane[2];
    }
    void reset()
    {
        for(auto& lane:slots)for(auto& slot:lane)
        {
            if(slot.core)slot.core->reset();
            if(slot.room)slot.room->reset();
            slot.filter={};slot.bypassDelay.reset();
        }
        for(auto& delay:alignment)delay.reset();
    }
    void process(const FxRack& rack,const FxRoomPlans& rooms,std::size_t lane,
                 float* l,float* r,int n,double bpm) noexcept
    {
        for (std::size_t i=0;i<slots[lane].size();++i)
        {
            auto& state=slots[lane][i];
            const auto& slot=rack[lane][i];
            if(slot.bypassed){state.bypassDelay.process(l,r,n);continue;}
            if(state.core)state.core->process(l,r,n,slot.values,bpm);
            else if(state.room)
            {
                state.room->setPlan(rooms[lane][i]);
                state.room->process(l,r,n);
            }
            else if(slot.kind==FxKind::filter)
            {
                static constexpr std::array modes{5,4,7};
                const auto mode=static_cast<std::size_t>(std::clamp(static_cast<int>(slot.values[0]),0,2));
                const auto coefs=fx::Biquad::make(modes[mode],slot.values[1],0,slot.values[2],rate);
                state.filter[0].c=state.filter[1].c=coefs;
                for(int k=0;k<n;++k){l[k]=state.filter[0].tick(l[k]);r[k]=state.filter[1].tick(r[k]);}
            }
        }
        if(lane<2)alignment[lane].process(l,r,n);
    }
    int latencySamples() const noexcept {return latency;}
    static bool compatible(const FxRack& a,const FxRack& b) noexcept
    {
        for(std::size_t lane=0;lane<a.size();++lane)
        {
            if(a[lane].size()!=b[lane].size())return false;
            for(std::size_t i=0;i<a[lane].size();++i)
                if(a[lane][i].kind!=b[lane][i].kind || a[lane][i].bypassed!=b[lane][i].bypassed)return false;
        }
        return true;
    }
private:
    double rate;
    std::array<std::vector<Slot>,3> slots;
    std::array<int,3> latencyByLane {};
    std::array<Delay,2> alignment;
    int latency=0;
};
}
