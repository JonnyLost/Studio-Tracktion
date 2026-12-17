// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerEngine.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

namespace studio::sampler
{
// Control/import threads only. Weak ownership means unloaded instruments do
// not leave recordings resident. The decoder factory is serialized so two
// simultaneous imports cannot allocate the same sample or overrun the cap.
class SharedSamplePool
{
public:
    struct Key
    {
        std::string path;
        std::int64_t size=0,time=0;
        StreamLayout layout=StreamLayout::standard;
        int preloadFrames=0;
        bool operator<(const Key& other) const
        {return std::tie(path,size,time,layout,preloadFrames)<std::tie(other.path,other.size,other.time,other.layout,other.preloadFrames);}
    };
    enum class Outcome { ready, budgetExceeded, failed };
    struct Snapshot {std::size_t bytes=0,count=0;};
    explicit SharedSamplePool(std::size_t maximum):limit(maximum){}
    template<class Factory>
    Outcome acquire(const Key& key,std::size_t bankBudget,std::size_t estimate,
                    std::shared_ptr<const Sample>& out,Factory&& factory)
    {
        std::lock_guard lock(mutex);
        auto totals=prune();
        if(auto i=entries.find(key);i!=entries.end())
        {
            if(auto sample=i->second.lock())
            {
                if(sample->bytes()>bankBudget)return Outcome::budgetExceeded;
                out=std::move(sample);return Outcome::ready;
            }
        }
        if(estimate>bankBudget||totals.bytes>limit||estimate>limit-totals.bytes)return Outcome::budgetExceeded;
        auto sample=factory();
        if(!sample)return Outcome::failed;
        if(sample->bytes()>bankBudget||totals.bytes>limit||sample->bytes()>limit-totals.bytes)return Outcome::budgetExceeded;
        entries[key]=sample;out=std::move(sample);return Outcome::ready;
    }
    Snapshot snapshot(){std::lock_guard lock(mutex);return prune();}
    // Import/control threads only. Raising the ceiling does not allocate memory.
    // The hard upper bound prevents runaway allocations on large machines.
    void setLimit(std::size_t maximum)
    {
        std::lock_guard lock(mutex);
        // A lowered cap never frees a live recording. It only prevents new
        // allocations until enough existing owners release their samples.
        limit = std::clamp<std::size_t>(maximum, 1ull*1024*1024, 3ull*1024*1024*1024);
    }
    std::size_t capacityBytes()
    {
        std::lock_guard lock(mutex);
        return limit;
    }
private:
    Snapshot prune()
    {
        Snapshot totals;
        for(auto i=entries.begin();i!=entries.end();)
        {
            if(auto sample=i->second.lock())
            {totals.bytes+=sample->bytes();++totals.count;++i;}
            else i=entries.erase(i);
        }
        return totals;
    }
    std::size_t limit;
    std::mutex mutex;
    std::map<Key,std::weak_ptr<const Sample>> entries;
};
// One-eighth of installed physical RAM, with a conservative fallback and
// a bounded ceiling. Returns a limit only; never preallocates memory.
inline constexpr std::size_t sharedSampleBudgetForRamMiB(std::int64_t physicalMiB) noexcept
{
    constexpr std::int64_t minMiB = 768, maxMiB = 3072;
    const auto cappedMiB = physicalMiB > 0
        ? std::clamp<std::int64_t>(physicalMiB / 8, minMiB, maxMiB) : minMiB;
    return static_cast<std::size_t>(cappedMiB) * 1024 * 1024;
}
inline constexpr std::size_t maxSharedSampleBytes=768ull*1024*1024;
inline SharedSamplePool& sharedSamples()
{
    static SharedSamplePool pool(maxSharedSampleBytes);
    return pool;
}
}
