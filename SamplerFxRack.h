// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioFxCore.h"
#include <optional>
#include <string_view>
#include <string>
#include <cctype>

namespace studio::sampler
{
enum class FxKind
{
    equalizer, compressor, gate, deesser, delay, modulation,
    saturation, stereo, limiter, multiband, filter, reverb
};
inline constexpr std::array fxKinds {
    FxKind::equalizer, FxKind::compressor, FxKind::gate, FxKind::deesser,
    FxKind::filter, FxKind::delay, FxKind::reverb, FxKind::modulation,
    FxKind::saturation, FxKind::stereo, FxKind::limiter, FxKind::multiband
};
inline constexpr std::size_t maxFxSlotsPerLane = 6;
inline constexpr std::array<const char*,3> fxLaneNames { "Samples", "Obsidian", "Instrument Output" };

struct FxSlot
{
    FxKind kind = FxKind::equalizer;
    bool bypassed = false;
    fx::Values values{};
    std::string instanceId; // Identity is independent of order and algorithm.
    bool operator==(const FxSlot&) const = default;
};
using FxRack = std::array<std::vector<FxSlot>,3>;

inline std::optional<fx::Kind> fxCoreKind(FxKind kind) noexcept
{
    const int i = static_cast<int>(kind);
    if (i>=0 && i<=static_cast<int>(FxKind::multiband)) return static_cast<fx::Kind>(i);
    return {};
}
inline const char* fxSlotName(FxKind kind)
{
    if (auto native=fxCoreKind(kind)) return fx::name(*native);
    if (kind==FxKind::filter) return "Resonant Filter";
    if (kind==FxKind::reverb) return "Studio Reverb";
    return "Unavailable effect";
}
inline const char* fxSlotId(FxKind kind)
{
    if (auto native=fxCoreKind(kind)) return fx::id(*native);
    if (kind==FxKind::filter) return "studioSamplerFilterV1";
    if (kind==FxKind::reverb) return "studioSamplerReverbV1";
    return "";
}
inline std::optional<FxKind> fxKindForId(std::string_view id)
{
    for (auto k : fxKinds) if (id==fxSlotId(k)) return k;
    return {};
}
inline std::vector<fx::Parameter> fxSlotParameters(FxKind kind)
{
    if (auto native=fxCoreKind(kind)) return fx::parameters(*native);
    if (kind==FxKind::filter) return {
        {"type","Filter type (0 low-pass / 1 high-pass / 2 band-pass)",0,2,0,1},
        {"cutoff","Cutoff (Hz)",20,20000,4000,1}, {"q","Resonance (Q)",.2f,12,.707f,.001f}};
    if (kind==FxKind::reverb) return {
        {"mix","Wet mix (%)",0,100,22,1}, {"width","Width (%)",0,100,100,1},
        {"room","Room size (%)",0,100,50,1}, {"damping","Damping (%)",0,100,50,1}};
    return {};
}
inline FxSlot makeFxSlot(FxKind kind)
{
    FxSlot slot; slot.kind = kind;
    const auto spec=fxSlotParameters(kind);
    for (std::size_t i=0;i<spec.size();++i) slot.values[i]=spec[i].initial;
    return slot;
}
inline std::size_t fxRackSize(const FxRack& rack) noexcept
{
    std::size_t n=0;
    for (const auto& lane : rack) n+=lane.size();
    return n;
}
inline bool validFxIdentity(std::string_view id)
{
    return !id.empty() && id.size()<=48 && std::all_of(id.begin(),id.end(),
        [](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-';});
}
inline std::string fxIdentity(const FxSlot& slot, std::size_t lane, std::size_t index)
{
    return slot.instanceId.empty() ? "legacy-"+std::to_string(lane)+"-"+std::to_string(index) : slot.instanceId;
}
inline void assignFxIdentities(FxRack& rack)
{
    for (std::size_t lane=0; lane<rack.size(); ++lane)
        for (std::size_t i=0; i<rack[lane].size(); ++i)
            rack[lane][i].instanceId=fxIdentity(rack[lane][i],lane,i);
}
template<class Rack>
auto findFxSlot(Rack& rack,std::string_view id) -> decltype(&rack[0][0])
{
    if (id.empty()) return nullptr;
    for (std::size_t lane=0; lane<rack.size(); ++lane)
        for (std::size_t i=0; i<rack[lane].size(); ++i)
            if (fxIdentity(rack[lane][i],lane,i)==id) return &rack[lane][i];
    return nullptr;
}
inline std::optional<std::size_t> fxParameterIndex(FxKind kind,std::string_view id)
{
    if (id=="bypass") return {};
    const auto spec=fxSlotParameters(kind);
    for (std::size_t i=0;i<spec.size();++i)
        if (id==spec[i].id) return i;
    return {};
}
inline bool validFxRack(const FxRack& rack)
{
    std::vector<std::string> ids;
    for (std::size_t lane=0; lane<rack.size(); ++lane)
    {
        if (rack[lane].size()>maxFxSlotsPerLane) return false;
        for (std::size_t i=0; i<rack[lane].size(); ++i)
        {
            const auto& slot=rack[lane][i];
            auto id=fxIdentity(slot,lane,i);
            if (!validFxIdentity(id) || std::find(ids.begin(),ids.end(),id)!=ids.end()) return false;
            ids.push_back(std::move(id));
            const auto spec=fxSlotParameters(slot.kind);
            if (spec.empty() || spec.size()>slot.values.size()) return false;
            for (std::size_t i=0;i<spec.size();++i)
                if (!std::isfinite(slot.values[i]) || slot.values[i]<spec[i].low || slot.values[i]>spec[i].high)
                    return false;
            if (fxCoreKind(slot.kind) && slot.values[2]!=0) return false; // Slot owns bypass.
            for (std::size_t i=spec.size();i<slot.values.size();++i)
                if (slot.values[i]!=0) return false;
        }
    }
    return true;
}
}
