// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ConvolutionCore.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <chrono>

namespace studio::acoustics
{
// Wet-only processor for a shared room. One request at a time: while the old
// tail drains, a new request returns busy rather than allocating more engines.
// Lifecycle and request/error methods are non-render-thread only. One render
// thread, stopped before destruction. Device changes require a new instance.
class RoomTransition
{
public:
    enum class Phase { idle, loading, ready, fading, draining, failed };
    struct Settings
    {
        Layout layout = Layout::stereo;
        Mapping mapping {-1,-1,-1,-1};
        float preSeconds = 0;
    };
private:
    struct Job
    {
        juce::File file;
        Impulse impulse;
        Settings settings;
        bool fromFile = false;
    };
    const double rate;
    const int maximum, fadeLength;
    std::atomic<Phase> phase {Phase::idle};
    std::atomic<Core*> published {nullptr}, retired {nullptr};
    static_assert(std::atomic<Core*>::is_always_lock_free);
    static_assert(std::atomic<Phase>::is_always_lock_free);
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<Job> job;
    bool stopping = false;
    juce::String error;
    std::thread worker;
    // Render-owned pointers; destruction/reclamation is never done by render.
    Core* current = nullptr;
    Core* old = nullptr;
    int fadePosition = 0, drainRemaining = 0;
    juce::AudioBuffer<float> previous;

    static int checkBlock(double rate, int block)
    {
        if (!validRate(rate) || block < 1 || block > maxBlockSize)
            throw std::invalid_argument("invalid convolution device configuration");
        return block;
    }
    void run()
    {
        for (;;)
        {
            if (auto* done = retired.exchange(nullptr, std::memory_order_acq_rel))
            {
                delete done;
                phase.store(Phase::idle, std::memory_order_release);
            }
            std::unique_ptr<Job> next;
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock, std::chrono::milliseconds(2), [&] { return stopping || bool(job); });
                if (stopping) return;
                next = std::move(job);
            }
            if (!next) continue;
            juce::String failure;
            std::unique_ptr<Core> prepared;
            try
            {
                if (next->fromFile)
                {
                    auto result = readWave(next->file, next->impulse);
                    if (result.failed()) failure = result.getErrorMessage();
                }
                if (failure.isEmpty())
                {
                    prepared = std::make_unique<Core>();
                    auto s = next->settings;
                    if (!prepared->prepare(next->impulse, rate, maximum, s.layout,
                                           s.mapping, s.preSeconds, {}, Output::wetReturn))
                        failure = "Cannot prepare impulse or channel mapping";
                }
            }
            catch (const std::exception& e) { failure = e.what(); }
            catch (...) { failure = "Unknown impulse preparation failure"; }
            if (failure.isNotEmpty())
            {
                { std::lock_guard lock(mutex); error = failure; }
                phase.store(Phase::failed, std::memory_order_release);
            }
            else
            {
                // Publish a complete matrix, not independently updated paths.
                published.store(prepared.release(), std::memory_order_release);
                phase.store(Phase::ready, std::memory_order_release);
            }
        }
    }
    bool submit(std::unique_ptr<Job> next)
    {
        std::lock_guard lock(mutex);
        const auto p = phase.load(std::memory_order_acquire);
        if (stopping || (p != Phase::idle && p != Phase::failed)) return false;
        error.clear();
        phase.store(Phase::loading, std::memory_order_release);
        job = std::move(next);
        wake.notify_one();
        return true;
    }
public:
    explicit RoomTransition(double deviceRate, int block)
        : rate(deviceRate), maximum(checkBlock(deviceRate,block)),
          fadeLength(std::max(1,int(std::llround(deviceRate*.05)))),
          previous(2,maximum)
    {
        worker = std::thread([this] { run(); });
    }
    ~RoomTransition()
    {
        // Caller has stopped the render thread. Worker owns pending jobs and
        // may finish preparation before joining; no deletion races with audio.
        { std::lock_guard lock(mutex); stopping = true; }
        wake.notify_one();
        worker.join();
        delete published.exchange(nullptr);
        delete retired.exchange(nullptr);
        delete current;
        delete old;
    }
    RoomTransition(const RoomTransition&) = delete;
    RoomTransition& operator=(const RoomTransition&) = delete;
    bool requestFile(const juce::File& file, Settings settings)
    {
        auto next = std::make_unique<Job>();
        next->file = file; next->fromFile = true; next->settings = settings;
        return submit(std::move(next));
    }
    bool requestImpulse(Impulse impulse, Settings settings)
    {
        auto next = std::make_unique<Job>();
        next->impulse = std::move(impulse); next->settings = settings;
        return submit(std::move(next));
    }
    Phase status() const noexcept { return phase.load(std::memory_order_acquire); }
    juce::String lastError()
    {
        std::lock_guard lock(mutex);
        return error;
    }

    // Wet return only. Fade the excitation, not the already audible tail:
    // prior history continues unattenuated until the last old input has
    // traversed the full IR and pre-delay. At most two render engines.
    // No wrapper allocation, destruction, mutex, file IO or wait in process.
    bool process(float* left,float* right,int n) noexcept
    {
        if (!left || !right || left==right || n<0 || n>maximum) return false;
        if (!n) return true;
        if (status()==Phase::ready)
        {
            auto* next = published.exchange(nullptr,std::memory_order_acq_rel);
            if (next)
            {
                old=current; current=next; fadePosition=0;
                drainRemaining=old?old->tailSamples():0;
                phase.store(Phase::fading,std::memory_order_release);
            }
        }
        if (!current)
        {
            std::fill_n(left,n,0.f); std::fill_n(right,n,0.f);
            return true;
        }
        int offset=0;
        while (offset<n)
        {
            const bool fading=fadePosition<fadeLength;
            if (!fading && !old)
                return current->process(left+offset,right+offset,n-offset);
            int count=n-offset;
            if (fading) count=std::min(count,fadeLength-fadePosition);
            else count=std::min(count,drainRemaining);
            auto* l=left+offset;auto* r=right+offset;
            auto* a=previous.getWritePointer(0); auto* b=previous.getWritePointer(1);
            for(int i=0;i<count;++i)
            {
                const float x=std::isfinite(l[i])?l[i]:0.f;
                const float y=std::isfinite(r[i])?r[i]:0.f;
                const float t=fading?float(fadePosition+i+1)/float(fadeLength):1.f;
                l[i]=x*t;r[i]=y*t;a[i]=x*(1.f-t);b[i]=y*(1.f-t);
            }
            current->process(l,r,count);
            if(old)
            {
                old->process(a,b,count);
                for(int i=0;i<count;++i){l[i]+=a[i];r[i]+=b[i];}
            }
            offset+=count;
            if(fading)
            {
                fadePosition+=count;
                if(fadePosition==fadeLength)
                    phase.store(old?Phase::draining:Phase::idle,std::memory_order_release);
            }
            else drainRemaining-=count;
            if(old && fadePosition==fadeLength && drainRemaining==0)
            {
                auto* done=old;old=nullptr;
                retired.store(done,std::memory_order_release);
            }
        }
        return true;
    }
};
}
