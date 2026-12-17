// SPDX-License-Identifier: GPL-3.0-or-later
// P1.2: deterministic shared-sample memory accounting and orchestral load/unload.
#include "../SamplerSharedPool.h"
#include <cassert>
#include <cstdint>
#include <memory>
#include <vector>

using namespace studio::sampler;
namespace {
constexpr std::size_t MiB = 1024ull * 1024;
std::shared_ptr<const Sample> synthetic(std::size_t bytes)
{
    auto s=std::make_shared<Sample>();
    s->rate=48000;
    s->totalFrames=static_cast<int>(bytes / sizeof(float));
    s->left.resize(bytes / sizeof(float), 0.0f);
    assert(s->bytes()==bytes);
    return s;
}
SharedSamplePool::Key key(int i)
{
    SharedSamplePool::Key k;
    k.path="orchestral-synthetic-"+std::to_string(i)+".wav";
    k.size=4*MiB;
    k.time=1234;
    return k;
}
void orchestra()
{
    SharedSamplePool pool(64*MiB);
    std::vector<std::shared_ptr<const Sample>> instruments;
    instruments.reserve(20);
    int created=0;
    // Sixteen modest instruments fit; the previous fixed capacity rejects #17.
    for(int i=0;i<16;++i) {
        std::shared_ptr<const Sample> s;
        assert(pool.acquire(key(i),maxBankBytes,4*MiB,s,[&]{++created; return synthetic(4*MiB);})
            ==SharedSamplePool::Outcome::ready);
        instruments.push_back(std::move(s));
    }
    assert(pool.snapshot().bytes==64*MiB);
    {
        std::shared_ptr<const Sample> s;
        assert(pool.acquire(key(16),maxBankBytes,4*MiB,s,[&]{++created;return synthetic(4*MiB);})
            ==SharedSamplePool::Outcome::budgetExceeded);
        assert(!s);
    }
    assert(created==16); // no eager allocation on a rejected request
    pool.setLimit(128*MiB); // raising a ceiling never allocates memory
    assert(pool.capacityBytes()==128*MiB);
    assert(pool.snapshot().bytes==64*MiB);
    for(int i=16;i<20;++i) {
        std::shared_ptr<const Sample> s;
        assert(pool.acquire(key(i),maxBankBytes,4*MiB,s,[&]{++created; return synthetic(4*MiB);})
            ==SharedSamplePool::Outcome::ready);
        instruments.push_back(std::move(s));
    }
    assert(pool.snapshot().bytes==80*MiB);
    assert(pool.snapshot().count==20);
    // Identical source across instruments is shared; it never gets decoded twice.
    {
        std::shared_ptr<const Sample> shared;
        assert(pool.acquire(key(3),maxBankBytes,4*MiB,shared,[&]{++created;return synthetic(4*MiB);})
            ==SharedSamplePool::Outcome::ready);
        assert(shared.get()==instruments[3].get());
        assert(created==20);
        assert(pool.snapshot().bytes==80*MiB);
    }
    // A particular bank's remaining budget still applies on reuse.
    {
        std::shared_ptr<const Sample> bad;
        assert(pool.acquire(key(3),2*MiB,4*MiB,bad,[&]{++created;return synthetic(4*MiB);})
            ==SharedSamplePool::Outcome::budgetExceeded);
        assert(!bad);
    }
    instruments.clear();
    assert(pool.snapshot().bytes==0);
    assert(pool.snapshot().count==0);
    std::shared_ptr<const Sample> reloaded;
    assert(pool.acquire(key(0),maxBankBytes,4*MiB,reloaded,[&]{++created;return synthetic(4*MiB);})
        ==SharedSamplePool::Outcome::ready);
    assert(created==21);
    assert(pool.snapshot().bytes==4*MiB);
}
}
int main()
{
    static_assert(maxBankBytes>=512*MiB);
    static_assert(sharedSampleBudgetForRamMiB(0)==768*MiB);
    static_assert(sharedSampleBudgetForRamMiB(4096)==768*MiB);
    static_assert(sharedSampleBudgetForRamMiB(16384)==2048*MiB);
    static_assert(sharedSampleBudgetForRamMiB(32768)==3072*MiB);
    orchestra();
}
