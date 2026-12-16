// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace studio::sampler
{
// Fixed source-frame sizes: no allocation, disk access, waiting or mutex
// acquisition in the real-time cursor. A shared worker services all streams.
inline constexpr int streamPageFrames = 16384;
inline constexpr int streamPreloadFrames = 2 * streamPageFrames;
inline constexpr int residentSampleFrames = 131072;
inline constexpr int streamCachePages = 6;
inline constexpr int streamRequestSlots = 32;
enum class StreamLayout { standard, compact };
constexpr int pageFramesFor(StreamLayout layout) noexcept
{ return layout == StreamLayout::compact ? 4096 : streamPageFrames; }
constexpr int cachePagesFor(StreamLayout layout) noexcept
{ return layout == StreamLayout::compact ? 4 : streamCachePages; }

class StreamCache
{
    static_assert (std::atomic<int>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free
                   && std::atomic<bool>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);
    static constexpr int maxExtraPages = 4;
    static constexpr unsigned retireAfterMs = 1000;
    static constexpr unsigned protectRecentMs = 140;
    static constexpr unsigned deadlineGraceMs = 16;
    static constexpr unsigned normalLeadMs = 45;
    static constexpr unsigned maximumLeadMs = 100;

    struct Slot
    {
        std::atomic<int> readers { 0 }; // -1 = exclusive background writer
        std::atomic<int> page { -1 };
        std::atomic<unsigned> used { 0 }, lastUseMs { 0 }, wantedUntilMs { 0 };
        std::vector<float> left, right;
    };
public:
    using Decoder = std::function<bool(int, int, float*, float*)>;
    static constexpr std::size_t sharedHeadroomBytes = 16u * 1024u * 1024u;
    static void setMemoryPressure (bool pressure) noexcept
    {
        reserveSuspended.store (pressure, std::memory_order_relaxed);
    }
    StreamCache (int length, bool stereo, Decoder decoder, StreamLayout layout = StreamLayout::standard, int immutableFrames=0)
        : frames (length), pageFrames (pageFramesFor(layout)), pageShift (layout==StreamLayout::compact?12:14), preloadFrames (std::max(2 * pageFrames,immutableFrames)),
          slotCount (pageCount(length,layout)), twoChannels (stereo), compact (layout == StreamLayout::compact),
          decode (std::move (decoder))
    {
        for (int i=0;i<slotCount;++i)
        {
            auto& slot=slots[static_cast<std::size_t>(i)];
            slot.left.resize (pageFrames);
            if (stereo) slot.right.resize (pageFrames);
        }
        for (auto& request : requests) request.store (0, std::memory_order_relaxed);
        for (auto& eviction : recentEvictions) eviction.store (-1, std::memory_order_relaxed);
    }

    ~StreamCache()
    {
        const int extra = extraSlots.load (std::memory_order_relaxed);
        for (int i = slotCount; i < slotCount + extra; ++i)
        {
            auto& slot = slots[static_cast<std::size_t> (i)];
            std::vector<float>().swap (slot.left);
            std::vector<float>().swap (slot.right);
        }
        reservedBytes.fetch_sub (extra * bytesPerPage(), std::memory_order_relaxed);
    }

    static constexpr int pageCount(int length, StreamLayout layout = StreamLayout::standard) noexcept
    {
        return std::clamp((length - 1) / pageFramesFor(layout) - 1, 1, cachePagesFor(layout));
    }
    static constexpr std::size_t capacityBytes(bool stereo, int length = 2147483647,
                                                StreamLayout layout = StreamLayout::standard) noexcept
    {
        return std::size_t(pageCount(length,layout)) * pageFramesFor(layout) * (stereo ? 2 : 1) * sizeof(float);
    }
    std::size_t bytes() const noexcept { return std::size_t(slotCount)*pageFrames*(twoChannels?2:1)*sizeof(float); }
    std::size_t extraBytes() const noexcept { return extraSlots.load (std::memory_order_relaxed) * bytesPerPage(); }
    int framesPerPage() const noexcept { return pageFrames; }
    unsigned readAheadMs() const noexcept
    {
        return compact ? recentLeadMs.load (std::memory_order_relaxed) : normalLeadMs;
    }
    unsigned misses() const noexcept { return missedBlocks.load (std::memory_order_relaxed); }
    unsigned errors() const noexcept { return readErrors.load (std::memory_order_relaxed); }
    unsigned offlineErrors() const noexcept { return failedOffline.load (std::memory_order_relaxed); }
    unsigned requestDrops() const noexcept { return droppedRequests.load (std::memory_order_relaxed); }
    unsigned evictions() const noexcept { return evictedPages.load (std::memory_order_relaxed); }
    unsigned pinDeferrals() const noexcept { return deferredPages.load (std::memory_order_relaxed); }
    unsigned peakQueueMs() const noexcept { return longestQueue.load (std::memory_order_relaxed); }
    unsigned peakReadyMs() const noexcept { return longestReady.load (std::memory_order_relaxed); }
    struct MissBreakdown { unsigned pending, evicted, unrequested, contention, protectedEvictions; };
    MissBreakdown missBreakdown() const noexcept
    {
        return { pendingMisses.load (std::memory_order_relaxed), evictionMisses.load (std::memory_order_relaxed),
                 unscheduledMisses.load (std::memory_order_relaxed), busyMisses.load (std::memory_order_relaxed),
                 protectedEvictions.load (std::memory_order_relaxed) };
    }
    void recordMiss (bool offline) noexcept
    {
        missedBlocks.fetch_add (1, std::memory_order_relaxed);
        if (offline) failedOffline.fetch_add (1, std::memory_order_relaxed);
    }

    // Pin a decoded slot only while a render cursor is using it. The worker
    // can never write float storage while a reader owns a pin.
    class Cursor
    {
    public:
        Cursor() = default;
        Cursor (const Cursor&) = delete;
        Cursor& operator= (const Cursor&) = delete;
        ~Cursor() { release(); }
        bool read (StreamCache& cache, int frame, float& l, float& r, bool offline) noexcept
        {
            if (frame < cache.preloadFrames || frame >= cache.frames) return false;
            const int page = frame >> cache.pageShift;
            const bool retry = failedOwner == &cache && failedPage == page;
            if (retry && (offline || retryCountdown == 0 || --retryCountdown != 0)) return false;
            if (slot == nullptr || owner != &cache || currentPage != page)
            {
                release();
                bool busy = false;
                slot = cache.pin (page, &busy);
                if (slot == nullptr)
                {
                    if (offline)
                    {
                        // Offline rendering is not a real-time callback. It
                        // may synchronously wait for the decoder, but live
                        // playback must always return immediately.
                        cache.fill (page);
                        slot = cache.pin (page);
                    }
                    else
                    {
                        if (! retry) cache.observeMiss (page, busy);
                        cache.requestPage (page);
                    }
                    if (slot == nullptr)
                    {
                        failedOwner = &cache;
                        failedPage = page;
                        retryCountdown = retry || offline ? 0 : 32;
                        return false;
                    }
                }
                if (retry)
                {
                    failedOwner = nullptr;
                    failedPage = -1;
                }
                owner = &cache;
                currentPage = page;
            }
            const auto index = static_cast<std::size_t> (frame & (cache.pageFrames - 1));
            l = slot->left[index];
            r = cache.twoChannels ? slot->right[index] : l;
            return true;
        }

        // Adjacent interpolation frames normally occupy one page. Keep a
        // single reader pin for that case; use the second cursor only for
        // page/loop boundaries. Both cursors belong to this render block.
        bool readPair (StreamCache& cache, int first, int next, Cursor& other,
                       float& al, float& ar, float& bl, float& br, bool offline) noexcept
        {
            if (first >= cache.preloadFrames && first < cache.frames
                && next >= cache.preloadFrames && next < cache.frames
                && (first >> cache.pageShift) == (next >> cache.pageShift))
            {
                const bool ready = read (cache, first, al, ar, offline);
                // Keep the secondary pin until the primary has attempted
                // to acquire the page, then free any stale boundary pin.
                other.release();
                if (! ready) return false;
                const auto index = static_cast<std::size_t> (next & (cache.pageFrames - 1));
                bl = slot->left[index];
                br = cache.twoChannels ? slot->right[index] : bl;
                return true;
            }
            const bool firstOK = read (cache, first, al, ar, offline);
            const bool nextOK = other.read (cache, next, bl, br, offline);
            return firstOK && nextOK;
        }
    private:
        void release() noexcept
        {
            if (slot != nullptr) slot->readers.fetch_sub (1, std::memory_order_release);
            slot = nullptr; owner = nullptr; currentPage = -1;
        }
        Slot* slot = nullptr;
        StreamCache* owner = nullptr;
        StreamCache* failedOwner = nullptr;
        int currentPage = -1, failedPage = -1, retryCountdown = 0;
    };

    // Zero lead is a demand read. Positive lead is the estimated time before
    // playback reaches the page, supplied by the streaming voice.
    void requestFrame (int frame, unsigned leadMs = 0) noexcept
    {
        if (frame >= preloadFrames && frame < frames) requestPage (frame >> pageShift, leadMs);
    }

    // Called on import/edit threads, never live render.
    bool prime (int frame)
    {
        return frame >= 0 && frame < frames
            && (frame < preloadFrames || fill (frame >> pageShift));
    }

    bool pending() const noexcept { return pendingWork.load (std::memory_order_acquire); }

    // The worker uses one request per recording per pass. Offline tests and
    // tools may drain up to one queue's worth of requests explicitly.
    void service()
    {
        for (int i = 0; i < streamRequestSlots && serviceOne (false); ++i) {}
    }

    bool serviceOne (bool demandOnly)
    {
        if (demandOnly ? ! pending() : ! pendingWork.exchange (false, std::memory_order_acq_rel))
            return false;
        auto found = requests.end();
        std::uint64_t selected = 0;
        for (auto it = requests.begin(); it != requests.end(); ++it)
        {
            const auto entry = it->load (std::memory_order_acquire);
            if (entry == 0 || (demandOnly && lead (entry) != 0)) continue;
            const auto earlier = [](unsigned x, unsigned y) { return std::int32_t (x - y) < 0; };
            if (selected == 0 || (lead (entry) == 0 && lead (selected) != 0)
                || ((lead (entry) == 0) == (lead (selected) == 0)
                    && earlier (deadline (entry), deadline (selected))))
            {
                found = it;
                selected = entry;
            }
        }
        if (found == requests.end()) return false;
        pendingWork.store (true, std::memory_order_release);
        const auto queuedAt = submitted (selected);
        const auto began = nowMs();
        trackPeak (longestQueue, began - queuedAt);
        // Keep this entry visible until decoding completes, so repeated
        // producers can coalesce even while I/O is in flight.
        if (fill (requestedPage (selected), selected))
        {
            const auto ready = nowMs();
            const auto elapsed = ready - queuedAt;
            trackPeak (longestReady, elapsed);
            if (compact && elapsed > 30)
            {
                const auto lead = std::clamp (elapsed, 30u, maximumLeadMs) + deadlineGraceMs;
                const auto previous = recentLeadMs.load (std::memory_order_relaxed);
                recentLeadMs.store (std::max (previous, std::min (lead, maximumLeadMs)), std::memory_order_relaxed);
                leadExpires.store (ready + 2000, std::memory_order_relaxed);
            }
        }
        found->compare_exchange_strong (selected, 0, std::memory_order_acq_rel);
        return true;
    }

    // Only the shared worker calls this, periodically. A slot remains
    // address-stable for the callback even when its PCM is returned.
    void trimIdle (unsigned now)
    {
        if (extraSlots.load (std::memory_order_relaxed) == 0
            || std::int32_t (now - lastActivity.load (std::memory_order_relaxed)) < static_cast<int> (retireAfterMs)) return;
        std::lock_guard lock (decodeMutex);
        while (const auto extra = extraSlots.load (std::memory_order_relaxed))
        {
            auto& slot = slots[static_cast<std::size_t> (slotCount + extra - 1)];
            int free = 0;
            if (! slot.readers.compare_exchange_strong (free, -1, std::memory_order_acq_rel)) break;
            if (std::int32_t (now - lastActivity.load (std::memory_order_relaxed)) < static_cast<int> (retireAfterMs))
            {
                slot.readers.store (0, std::memory_order_release);
                break;
            }
            rememberEviction (slot.page.exchange (-1, std::memory_order_release));
            slot.wantedUntilMs.store (0, std::memory_order_relaxed);
            std::vector<float>().swap (slot.left);
            std::vector<float>().swap (slot.right);
            extraSlots.store (extra - 1, std::memory_order_relaxed);
            reservedBytes.fetch_sub (bytesPerPage(), std::memory_order_relaxed);
            slot.readers.store (0, std::memory_order_release);
        }
    }

private:
    friend class StreamWorker;
    std::size_t bytesPerPage() const noexcept
    {
        return std::size_t (pageFrames) * (twoChannels ? 2 : 1) * sizeof (float);
    }
    Slot* addExtraSlot() noexcept
    {
        const int count = extraSlots.load (std::memory_order_relaxed);
        if (! compact || count >= maxExtraPages || reserveSuspended.load (std::memory_order_relaxed))
            return nullptr;
        auto allocated = reservedBytes.load (std::memory_order_relaxed);
        const auto bytes = bytesPerPage();
        // All audio-thread ownership is through the ordinary slot pins.
        // Allocation and the process-wide reservation happen on the worker.
        do
        {
            if (allocated > sharedHeadroomBytes - bytes) return nullptr;
        }
        while (! reservedBytes.compare_exchange_weak (allocated, allocated + bytes, std::memory_order_relaxed));
        auto& slot = slots[static_cast<std::size_t> (slotCount + count)];
        int free = 0;
        if (! slot.readers.compare_exchange_strong (free, -1, std::memory_order_acq_rel))
        {
            reservedBytes.fetch_sub (bytes, std::memory_order_relaxed);
            return nullptr;
        }
        try
        {
            std::vector<float> left (static_cast<std::size_t> (pageFrames));
            std::vector<float> right (twoChannels ? static_cast<std::size_t> (pageFrames) : 0);
            slot.left.swap (left);
            slot.right.swap (right);
        }
        catch (...)
        {
            slot.readers.store (0, std::memory_order_release);
            reservedBytes.fetch_sub (bytes, std::memory_order_relaxed);
            return nullptr;
        }
        extraSlots.store (count + 1, std::memory_order_relaxed);
        return &slot;
    }
    // A frame index is a signed int and even the smallest page is 4096
    // frames. Twenty bits hold page+1, twelve hold lead time in ms.
    static constexpr std::uint64_t pageMask = (1u << 20) - 1;
    static unsigned nowMs() noexcept
    {
        using namespace std::chrono;
        return static_cast<unsigned> (duration_cast<milliseconds> (steady_clock::now().time_since_epoch()).count());
    }
    static unsigned submitted (std::uint64_t entry) noexcept { return static_cast<unsigned> (entry >> 32); }
    static unsigned lead (std::uint64_t entry) noexcept { return (entry >> 20) & 4095; }
    static unsigned deadline (std::uint64_t entry) noexcept { return submitted (entry) + lead (entry); }
    static int requestedPage (std::uint64_t entry) noexcept { return static_cast<int> (entry & pageMask) - 1; }
    static void trackPeak (std::atomic<unsigned>& peak, unsigned value) noexcept
    {
        // Only the single service consumer writes these meters.
        if (value > peak.load (std::memory_order_relaxed)) peak.store (value, std::memory_order_relaxed);
    }
    bool validPage (int p) const noexcept
    {
        return p >= (preloadFrames >> pageShift) && p <= ((frames - 1) >> pageShift);
    }
    static bool deadlineActive (unsigned deadlineMs, unsigned now) noexcept
    {
        return deadlineMs != 0 && std::int32_t (deadlineMs - now) > 0;
    }
    static void protect (Slot& slot, unsigned now, unsigned until) noexcept
    {
        auto previous = slot.wantedUntilMs.load (std::memory_order_relaxed);
        if (! deadlineActive (previous, now) || std::int32_t (until - previous) > 0)
            slot.wantedUntilMs.compare_exchange_strong (previous, until, std::memory_order_relaxed);
    }
    void rememberEviction (int page) noexcept
    {
        if (page < 0) return;
        evictedPages.fetch_add (1, std::memory_order_relaxed);
        recentEvictions[static_cast<std::size_t> (page) % recentEvictions.size()].store (page, std::memory_order_relaxed);
    }
    void observeMiss (int page, bool busy) noexcept
    {
        if (busy) { busyMisses.fetch_add (1, std::memory_order_relaxed); return; }
        for (const auto& request : requests)
            if (requestedPage (request.load (std::memory_order_relaxed)) == page)
            {
                pendingMisses.fetch_add (1, std::memory_order_relaxed);
                return;
            }
        if (recentEvictions[static_cast<std::size_t> (page) % recentEvictions.size()].load (std::memory_order_relaxed) == page)
            evictionMisses.fetch_add (1, std::memory_order_relaxed);
        else
            unscheduledMisses.fetch_add (1, std::memory_order_relaxed);
    }
    Slot* pin (int page, bool* busy = nullptr) noexcept
    {
        const int count = slotCount + extraSlots.load (std::memory_order_relaxed);
        for (int i = 0; i < count; ++i)
        {
            auto& slot = slots[static_cast<std::size_t> (i)];
            if (slot.page.load (std::memory_order_acquire) != page) continue;
            int n = slot.readers.load (std::memory_order_relaxed);
            // Bounded, nonblocking attempt. Recheck the tag after pinning.
            if (n < 0 || (! slot.readers.compare_exchange_strong (n, n + 1, std::memory_order_acquire)
                && (n < 0 || ! slot.readers.compare_exchange_strong (n, n + 1, std::memory_order_acquire))))
            {
                if (busy != nullptr) *busy = true;
                continue;
            }
            if (slot.page.load (std::memory_order_acquire) == page)
            {
                slot.used.store (clock.fetch_add (1, std::memory_order_relaxed), std::memory_order_relaxed);
                if (compact)
                {
                    const auto now = nowMs();
                    slot.lastUseMs.store (now, std::memory_order_relaxed);
                    protect (slot, now, now + deadlineGraceMs);
                    lastActivity.store (now, std::memory_order_relaxed);
                }
                return &slot;
            }
            slot.readers.fetch_sub (1, std::memory_order_release);
        }
        return nullptr;
    }
    void requestPage (int page, unsigned leadMs = 0) noexcept
    {
        if (! validPage (page)) return;
        const int count = slotCount + extraSlots.load (std::memory_order_relaxed);
        for (int i = 0; i < count; ++i)
        {
            auto& slot = slots[static_cast<std::size_t> (i)];
            if (slot.page.load (std::memory_order_acquire) != page) continue;
            if (compact && leadMs > 0)
            {
                const auto now = nowMs();
                protect (slot, now, now + std::min (leadMs, 4095u) + deadlineGraceMs);
            }
            return;
        }

        const auto start = static_cast<std::size_t> (page) % requests.size();
        // Probe past holes before inserting: completing an earlier request
        // must not make a still-pending page invisible to coalescing.
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            std::atomic<std::uint64_t>* free = nullptr;
            for (std::size_t i = 0; i < requests.size(); ++i)
            {
                auto& request = requests[(start + i) % requests.size()];
                auto entry = request.load (std::memory_order_relaxed);
                if (entry == 0 && free == nullptr) free = &request;
                if (requestedPage (entry) != page) continue;
                // Promote prefetches that have become demand reads. Retain
                // their original queue timestamp for latency measurement.
                if (leadMs == 0 && lead (entry) != 0)
                    request.compare_exchange_strong (entry, entry & ~(std::uint64_t { 4095 } << 20),
                                                     std::memory_order_acq_rel);
                return;
            }
            if (free == nullptr) break;
            auto empty = std::uint64_t { 0 };
            const auto entry = (std::uint64_t (nowMs()) << 32)
                | (std::uint64_t (std::min (leadMs, 4095u)) << 20) | std::uint64_t (page + 1);
            if (free->compare_exchange_strong (empty, entry, std::memory_order_acq_rel))
            {
                if (compact) lastActivity.store (submitted (entry), std::memory_order_relaxed);
                pendingWork.store (true, std::memory_order_release);
                return;
            }
        }
        droppedRequests.fetch_add (1, std::memory_order_relaxed);
    }
    bool fill (int page, std::uint64_t request = 0) noexcept
    {
        if (! validPage (page)) return false;
        // Multiple offline readers or edit threads may request a page; only
        // the decoder side ever takes this mutex.
        std::lock_guard lock (decodeMutex);
        // Only the decoder can change a page tag, and decodeMutex is held.
        // A concurrent reader need not be pinned just to confirm residency.
        for (auto& slot : slots)
            if (slot.page.load (std::memory_order_acquire) == page)
            {
                slot.used.store (clock.fetch_add (1, std::memory_order_relaxed), std::memory_order_relaxed);
                return true;
            }
        Slot* chosen = nullptr;
        const bool liveCompact = request != 0 && compact;
        const auto now = liveCompact ? nowMs() : 0u;
        const int countSlots = slotCount + extraSlots.load (std::memory_order_relaxed);
        for (int attempt = 0; attempt < countSlots; ++attempt)
        {
            chosen = nullptr;
            unsigned oldest = 0;
            bool chosenProtected = false;
            for (int i = 0; i < countSlots; ++i)
            {
                auto& slot = slots[static_cast<std::size_t> (i)];
                if (slot.readers.load (std::memory_order_acquire) != 0) continue;
                if (slot.page.load (std::memory_order_relaxed) < 0) { chosen = &slot; chosenProtected = false; break; }
                const bool protectedPage = liveCompact && deadlineActive (slot.wantedUntilMs.load (std::memory_order_relaxed), now);
                const unsigned used = slot.used.load (std::memory_order_relaxed);
                if (chosen == nullptr || (chosenProtected && ! protectedPage)
                    || (chosenProtected == protectedPage && std::int32_t (used - oldest) < 0))
                {
                    chosen = &slot;
                    oldest = used;
                    chosenProtected = protectedPage;
                }
            }
            if (liveCompact && (chosen == nullptr || chosenProtected
                || (chosen->page.load (std::memory_order_relaxed) >= 0
                    && std::int32_t (now - chosen->lastUseMs.load (std::memory_order_relaxed)) < static_cast<int> (protectRecentMs))))
            {
                if (auto* extra = addExtraSlot()) { chosen = extra; break; }
            }
            if (chosen == nullptr) break;
            int free = 0;
            if (chosen->readers.compare_exchange_strong (free, -1, std::memory_order_acq_rel))
            {
                if (chosenProtected) protectedEvictions.fetch_add (1, std::memory_order_relaxed);
                break;
            }
            chosen = nullptr;
        }
        if (chosen == nullptr)
        {
            deferredPages.fetch_add (1, std::memory_order_relaxed);
            return false;
        }
        rememberEviction (chosen->page.exchange (-1, std::memory_order_release));
        chosen->wantedUntilMs.store (0, std::memory_order_relaxed);
        const int first = page * pageFrames;
        const int count = std::min (pageFrames, frames - first);
        bool ok = false;
        try { ok = decode (first, count, chosen->left.data(), twoChannels ? chosen->right.data() : nullptr); }
        catch (...) { ok = false; }
        if (ok)
        {
            chosen->used.store (clock.fetch_add (1, std::memory_order_relaxed), std::memory_order_relaxed);
            const auto ready = liveCompact ? nowMs() : 0u;
            chosen->lastUseMs.store (ready, std::memory_order_relaxed);
            if (liveCompact)
            {
                const auto due = deadline (request);
                protect (*chosen, ready, (deadlineActive (due, ready) ? due : ready) + deadlineGraceMs);
            }
        }
        else readErrors.fetch_add (1, std::memory_order_relaxed);
        // A visible page tag must already be pinnable. Publish it after
        // releasing the decoder's exclusive pin.
        chosen->readers.store (0, std::memory_order_release);
        if (ok) chosen->page.store (page, std::memory_order_release);
        return ok;
    }

    const int frames, pageFrames, pageShift, preloadFrames, slotCount;
    const bool twoChannels, compact;
    Decoder decode;
    std::array<Slot, std::max (streamCachePages, cachePagesFor (StreamLayout::compact) + maxExtraPages)> slots;
    inline static std::atomic<std::size_t> reservedBytes { 0 };
    inline static std::atomic<bool> reserveSuspended { false };
    inline static std::atomic<unsigned> recentLeadMs { normalLeadMs }, leadExpires { 0 };
    std::atomic<int> extraSlots { 0 };
    std::atomic<unsigned> lastActivity { 0 };
    std::array<std::atomic<std::uint64_t>, streamRequestSlots> requests;
    std::atomic<unsigned> clock { 1 }, missedBlocks { 0 }, readErrors { 0 }, failedOffline { 0 };
    std::atomic<unsigned> droppedRequests { 0 }, evictedPages { 0 }, deferredPages { 0 };
    std::atomic<unsigned> longestQueue { 0 }, longestReady { 0 };
    std::array<std::atomic<int>, 16> recentEvictions;
    std::atomic<unsigned> pendingMisses { 0 }, evictionMisses { 0 }, unscheduledMisses { 0 },
        busyMisses { 0 }, protectedEvictions { 0 };
    std::atomic<bool> pendingWork { false };
    std::mutex decodeMutex;
};

class StreamWorker
{
public:
    static StreamWorker& instance()
    {
        static StreamWorker service;
        return service;
    }
    void add (const std::shared_ptr<StreamCache>& cache)
    {
        std::lock_guard lock (mutex);
        streams.emplace_back (cache);
        wake.notify_one();
    }
    ~StreamWorker()
    {
        { std::lock_guard lock (mutex); stopping = true; }
        wake.notify_one();
        thread.join();
    }
private:
    StreamWorker() : thread ([this] { run(); }) {}
    void run()
    {
        std::vector<std::shared_ptr<StreamCache>> work, idle;
        auto lastTrim = StreamCache::nowMs();
        std::unique_lock lock (mutex);
        while (! stopping)
        {
            const auto now = StreamCache::nowMs();
            if (! StreamCache::deadlineActive (StreamCache::leadExpires.load (std::memory_order_relaxed), now))
                StreamCache::recentLeadMs.store (StreamCache::normalLeadMs, std::memory_order_relaxed);
            const bool trim = now - lastTrim >= 250;
            if (trim) lastTrim = now;
            streams.erase (std::remove_if (streams.begin(), streams.end(),
                [&] (auto& weak)
                {
                    if (auto cache = weak.lock())
                    {
                        if (trim && cache->extraBytes() > 0) idle.push_back (cache);
                        if (cache->pending()) work.push_back (std::move (cache));
                        return false;
                    }
                    return true;
                }), streams.end());
            lock.unlock();
            // Give every active recording a demand pass before serving
            // read-ahead, and rescan without a sleep while work is flowing.
            bool serviced = false;
            for (auto& cache : work) serviced |= cache->serviceOne (true);
            if (! serviced)
                for (auto& cache : work) serviced |= cache->serviceOne (false);
            for (auto& cache : idle) cache->trimIdle (now);
            idle.clear();
            work.clear();
            lock.lock();
            if (! serviced)
                wake.wait_for (lock, std::chrono::milliseconds (streams.empty() ? 40 : 2));
        }
    }
    std::mutex mutex;
    std::condition_variable wake;
    std::vector<std::weak_ptr<StreamCache>> streams;
    bool stopping = false;
    std::thread thread;
};
}
