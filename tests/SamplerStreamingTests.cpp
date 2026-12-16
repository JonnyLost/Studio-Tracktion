// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numbers>

using namespace studio::sampler;
namespace
{
constexpr int length = 12 * streamPageFrames + 371;
float signal (int frame, int channel)
{
    return static_cast<float> (0.42 * std::sin (frame * 0.019 + channel * 0.4)
        + 0.16 * std::sin (frame * 0.027 + channel * 0.7));
}

std::shared_ptr<Sample> makeSample (bool streamed, bool stereo, std::atomic<unsigned>& decodes, StreamLayout layout = StreamLayout::standard)
{
    auto sample = std::make_shared<Sample>();
    sample->rate = 48000;
    sample->totalFrames = length;
    const int page=pageFramesFor(layout);
    const int frames = streamed ? 2*page : length;
    sample->left.resize (frames);
    if (stereo) sample->right.resize (frames);
    for (int i = 0; i < frames; ++i)
    {
        sample->left[i] = signal (i, 0);
        if (stereo) sample->right[i] = signal (i, 1);
    }
    if (streamed)
    {
        sample->stream = std::make_shared<StreamCache> (length, stereo,
            [&decodes] (int first, int count, float* l, float* r)
            {
                ++decodes;
                for (int n = 0; n < count; ++n)
                {
                    l[n] = signal (first + n, 0);
                    if (r) r[n] = signal (first + n, 1);
                }
                return true;
            },layout);
        assert (sample->stream->prime (2*page));
        assert (sample->stream->prime (3*page));
    }
    return sample;
}
Bank bankFor (const std::shared_ptr<Sample>& sample, bool loop, int start)
{
    Bank b;
    b.sampleRevision = 1;
    b.settings.attack = 0.001f;
    b.settings.release = 0.15f;
    Zone z;
    z.sample = sample;
    z.root = 60;
    z.start = start;
    z.loop = loop;
    z.loopStart = 3 * streamPageFrames + 777;
    z.loopEnd = 8 * streamPageFrames + 311;
    z.loopCrossfade = 97;
    b.zones.push_back (z);
    b.buildIndex();
    return b;
}
void compare (bool stereo, bool loop, bool offline, int start, int note, StreamLayout layout = StreamLayout::standard)
{
    std::atomic<unsigned> decodes { 0 };
    auto resident = makeSample (false, stereo, decodes);
    auto streamed = makeSample (true, stereo, decodes, layout);
    assert (streamed->bytes() < resident->bytes());
    assert (streamed->frameCount() == resident->frameCount());
    const auto preload=2*pageFramesFor(layout);
    assert (streamed->left.size() == static_cast<std::size_t>(preload));
    auto a = bankFor (resident, loop, start), b = bankFor (streamed, loop, start);
    if (start >= preload) assert (streamed->stream->prime (start));
    if (loop) assert (streamed->stream->prime (b.zones[0].loopStart));
    Engine reference, actual;
    reference.prepare (48000); actual.prepare (48000);
    constexpr int block = 256;
    std::array<float, block> al {}, ar {}, bl {}, br {};
    for (int n = 0; n < 1600; ++n)
    {
        reference.use (a); actual.use (b);
        if (n == 0)
        {
            reference.midi (0x90, note, 110);
            actual.midi (0x90, note, 110);
        }
        if (n == 950)
        {
            reference.midi (0x80, note, 0);
            actual.midi (0x80, note, 0);
        }
        al.fill (0); ar.fill (0); bl.fill (0); br.fill (0);
        reference.render (al.data(), ar.data(), block);
        const auto before = decodes.load();
        actual.render (bl.data(), br.data(), block, offline);
        if (! offline) assert (decodes.load() == before); // live render never decodes
        reference.publishMeters(); actual.publishMeters();
        for (int i = 0; i < block; ++i)
        {
            assert (std::abs (al[i] - bl[i]) < 2e-6f);
            assert (std::abs (ar[i] - br[i]) < 2e-6f);
        }
        // Deterministic simulation of a disk worker keeping up between blocks.
        streamed->stream->service();
    }
    assert (streamed->stream->misses() == 0);
    assert (streamed->stream->offlineErrors() == 0);
}

void workerDiskTest()
{
    const auto file = std::filesystem::temp_directory_path() /
        ("studio-stream-" + std::to_string (std::chrono::steady_clock::now().time_since_epoch().count()) + ".raw");
    struct Cleanup
    {
        std::filesystem::path file;
        ~Cleanup() { std::error_code error; std::filesystem::remove (file, error); }
    } cleanup { file };
    {
        std::ofstream out (file, std::ios::binary);
        assert (out);
        for (int i = 0; i < length; ++i)
        {
            const float pair[] { signal (i, 0), signal (i, 1) };
            out.write (reinterpret_cast<const char*> (pair), sizeof (pair));
        }
        assert (out);
    }
    auto background = std::make_shared<std::atomic<bool>> (false);
    const auto caller = std::this_thread::get_id();
    auto cache = std::make_shared<StreamCache> (length, true,
        [file, caller, background] (int first, int count, float* left, float* right)
        {
            background->store (std::this_thread::get_id() != caller);
            std::ifstream in (file, std::ios::binary);
            in.seekg (static_cast<std::streamoff> (first) * 2 * sizeof (float));
            for (int n = 0; n < count; ++n)
            {
                float pair[2] {};
                if (! in.read (reinterpret_cast<char*> (pair), sizeof (pair))) return false;
                left[n] = pair[0]; right[n] = pair[1];
            }
            return true;
        });
    const int frame = 5 * streamPageFrames + 37;
    {
        StreamCache::Cursor cursor;
        float l = 0, r = 0;
        assert (! cursor.read (*cache, frame, l, r, false));
        assert (! background->load());
    }
    StreamWorker::instance().add (cache);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (3);
    bool ready = false;
    while (! ready && std::chrono::steady_clock::now() < deadline)
    {
        StreamCache::Cursor cursor;
        float l = 0, r = 0;
        ready = cursor.read (*cache, frame, l, r, false);
        if (ready)
        {
            assert (l == signal (frame, 0) && r == signal (frame, 1));
            break;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    assert (ready && background->load());
    // Hold a reader pin while other pages are filled/evicted. Its storage
    // must never be overwritten while the cursor is reading it.
    {
        StreamCache::Cursor pinned;
        float l = 0, r = 0;
        assert (pinned.read (*cache, frame, l, r, false));
        for (int page = 2; page < 12; ++page)
        {
            if (page == 5) continue;
            cache->requestFrame (page * streamPageFrames);
            std::this_thread::sleep_for (std::chrono::milliseconds (8));
            assert (pinned.read (*cache, frame, l, r, false));
            assert (l == signal (frame, 0) && r == signal (frame, 1));
        }
    }
    // End-of-file page has fewer frames than the normal page size.
    {
        StreamCache::Cursor cursor;
        float l = 0, r = 0;
        assert (cursor.read (*cache, length - 1, l, r, true));
        assert (l == signal (length - 1, 0) && r == signal (length - 1, 1));
    }
    // Drop the worker registration by releasing the owning cache after all
    // requested work is complete. No source audio was ever loaded in full.
    cache.reset();
}

void requestQueueTest()
{
    const int page = pageFramesFor (StreamLayout::compact);
    std::vector<int> decoded;
    StreamCache cache (80 * page, false,
        [&](int first, int count, float* l, float*)
        {
            decoded.push_back (first / page);
            std::fill_n (l, count, float(first / page));
            return true;
        }, StreamLayout::compact);

    // Both pages map to the same original request slot. Neither may be lost.
    cache.requestFrame (2 * page);
    cache.requestFrame (34 * page);
    cache.requestFrame (2 * page);
    assert (decoded.empty() && cache.pending() && cache.requestDrops() == 0);
    cache.service();
    assert (decoded.size() == 2);
    assert (std::find(decoded.begin(), decoded.end(), 2) != decoded.end());
    assert (std::find(decoded.begin(), decoded.end(), 34) != decoded.end());

    // Saturation must not overwrite previously accepted requests or decode
    // on the producer. A dropped request can be retried after service.
    decoded.clear();
    for (int n = 40; n < 40 + streamRequestSlots; ++n) cache.requestFrame(n * page);
    cache.requestFrame ((40 + streamRequestSlots) * page);
    assert (decoded.empty() && cache.requestDrops() == 1);
    cache.service();
    assert (decoded.size() == streamRequestSlots);
    for (int n = 40; n < 40 + streamRequestSlots; ++n)
        assert (std::find(decoded.begin(), decoded.end(), n) != decoded.end());
    cache.requestFrame ((40 + streamRequestSlots) * page);
    cache.service();
    assert (decoded.back() == 40 + streamRequestSlots);
}

// A recording can be shared by multiple mapped notes and channels. Each
// cursor below starts on a different cached page, far from its next boundary.
// Filling every speculative page evicts some of those current pages.
void overlappingCursorsTest()
{
    const int page = pageFramesFor (StreamLayout::compact);
    std::atomic<unsigned> decodes { 0 };
    auto sample = makeSample (true, true, decodes, StreamLayout::compact);
    Bank bank;
    bank.sampleRevision = 1;
    bank.settings.polyphony = 8;
    for (int i = 0; i < 3; ++i)
    {
        Zone zone;
        zone.sample = sample;
        zone.low = zone.high = zone.root = 60 + i;
        zone.start = (2 + 3 * i) * page;
        assert (sample->stream->prime (zone.start));
        bank.zones.push_back (zone);
    }
    bank.buildIndex();
    Engine engine;
    engine.prepare (48000);
    for (int block = 0; block < 8; ++block)
    {
        std::array<float, 128> output {};
        engine.use (bank);
        if (block == 0)
            for (int note = 60; note < 63; ++note) engine.midi (0x90, note, 100);
        engine.render (output.data(), nullptr, static_cast<int> (output.size()));
        engine.publishMeters();
        sample->stream->service();
    }
    assert (engine.activeVoices() == 3);
    assert (sample->stream->misses() == 0);
}

void demandPriorityTest()
{
    constexpr auto page = streamPageFrames;
    std::vector<int> decoded;
    StreamCache cache (12 * page, false,
        [&] (int start, int count, float* left, float*)
        {
            decoded.push_back (start / page);
            std::fill_n (left, count, 0.f);
            return true;
        });
    cache.requestFrame (4 * page, 40);
    cache.requestFrame (3 * page, 20);
    cache.requestFrame (5 * page, 30);
    cache.requestFrame (5 * page); // Promote a queued request.
    assert (cache.serviceOne (true));
    assert (decoded.size() == 1 && decoded.front() == 5);
    assert (! cache.serviceOne (true));
    cache.service();
    assert (decoded == std::vector<int> ({ 5, 3, 4 }));
}

void adaptiveHeadroomTest()
{
    const int page = pageFramesFor (StreamLayout::compact);
    const auto decoder = [] (int first, int count, float* l, float*)
    {
        std::fill_n (l, count, static_cast<float> (first));
        return true;
    };
    StreamCache cache (20 * page, false, decoder, StreamLayout::compact);
    for (int p = 2; p < 10; ++p) cache.requestFrame (p * page);
    cache.service();
    assert (cache.extraBytes() == 4u * page * sizeof (float));
    for (int p = 2; p < 10; ++p)
    {
        StreamCache::Cursor cursor;
        float l = 0, r = 0;
        assert (cursor.read (cache, p * page, l, r, false));
        assert (l == static_cast<float> (p * page));
    }

    // An idle trim must keep any extra slot an audio cursor is still
    // using, and return the headroom after that pin has been released.
    const auto now = static_cast<unsigned> (std::chrono::duration_cast<std::chrono::milliseconds> (
        std::chrono::steady_clock::now().time_since_epoch()).count());
    {
        StreamCache::Cursor pin;
        float l = 0, r = 0;
        assert (pin.read (cache, 9 * page, l, r, false));
        cache.trimIdle (now + 2000);
        assert (cache.extraBytes() != 0);
        assert (pin.read (cache, 9 * page, l, r, false) && l == static_cast<float> (9 * page));
    }
    cache.trimIdle (now + 2000);
    assert (cache.extraBytes() == 0);

    StreamCache::setMemoryPressure (true);
    StreamCache constrained (20 * page, false, decoder, StreamLayout::compact);
    for (int p = 2; p < 10; ++p) constrained.requestFrame (p * page);
    constrained.service();
    StreamCache::setMemoryPressure (false);
    assert (constrained.extraBytes() == 0);
}

void deadlineProtectionAndRetryTest()
{
    const int page = pageFramesFor (StreamLayout::compact);
    StreamCache cache (20 * page, false, [] (int first, int count, float* l, float*)
    {
        std::fill_n (l, count, float (first));
        return true;
    }, StreamLayout::compact);
    for (int p = 2; p <= 5; ++p) assert (cache.prime (p * page));
    cache.requestFrame (2 * page, 100);
    cache.requestFrame (6 * page);
    StreamCache::setMemoryPressure (true);
    cache.service();
    StreamCache::setMemoryPressure (false);
    float l = 0, r = 0;
    StreamCache::Cursor protectedPage;
    assert (protectedPage.read (cache, 2 * page, l, r, false) && l == 2 * page);
    StreamCache::Cursor retry;
    assert (! retry.read (cache, 3 * page, l, r, false));
    assert (cache.missBreakdown().evicted == 1);
    cache.service();
    for (int i = 0; i < 31; ++i) assert (! retry.read (cache, 3 * page, l, r, false));
    assert (retry.read (cache, 3 * page, l, r, false) && l == 3 * page);
    assert (cache.missBreakdown().evicted == 1);
}

void pairedReadTest()
{
    for (const auto layout : {StreamLayout::standard, StreamLayout::compact})
    {
        const auto page = pageFramesFor(layout);
        std::atomic<unsigned> decodes {0};
        auto s = makeSample (true, true, decodes, layout);
        assert (s->stream->prime (4 * page));
        assert (s->stream->prime (5 * page));
        StreamCache::Cursor primary, secondary, third, fourth;
        float al=0, ar=0, bl=0, br=0;
        const auto pair = [&](int a, int b)
        {
            const auto before = decodes.load();
            assert (s->readPair(a,b,primary,secondary,al,ar,bl,br,false));
            assert (al==signal(a,0) && ar==signal(a,1));
            assert (bl==signal(b,0) && br==signal(b,1));
            assert (decodes.load()==before);
        };
        pair(2*page-1,2*page); // preload boundary
        pair(2*page,2*page+1);
        pair(3*page-1,3*page); // page boundary
        pair(3*page,3*page+1);
        pair(3*page+2,2*page); // non-adjacent loop boundary
        pair(3*page+3,3*page+4); // secondary must release old pin
        assert (third.read(*s->stream,4*page,al,ar,false));
        assert (fourth.read(*s->stream,5*page,al,ar,false));
        assert (s->stream->prime(6*page)); // compact cache still has an evictable slot
    }
}

void failureTest()
{
    auto sample = std::make_shared<Sample>();
    sample->rate = 48000;
    sample->totalFrames = length;
    sample->left.resize (streamPreloadFrames, 0.3f);
    std::atomic<unsigned> calls { 0 };
    sample->stream = std::make_shared<StreamCache> (length, false,
        [&] (int, int, float*, float*) { ++calls; return false; });
    const auto bank = bankFor (sample, false, 4 * streamPageFrames);
    Engine engine;
    engine.prepare (48000);
    engine.use (bank);
    engine.midi (0x90, 60, 100);
    std::array<float, 256> samples {};
    engine.render (samples.data(), nullptr, static_cast<int> (samples.size()));
    engine.publishMeters();
    assert (calls.load() == 0);
    assert (sample->stream->misses() == 1);
    assert (sample->stream->offlineErrors() == 0);
    for (auto x : samples) assert (x == 0.0f);
    sample->stream->service();
    assert (calls.load() > 0 && sample->stream->errors() > 0);
    engine.use (bank);
    engine.render (samples.data(), nullptr, static_cast<int> (samples.size()), true);
    engine.publishMeters();
    assert (sample->stream->offlineErrors() == 1);
}
}

int main()
{
    compare (true, false, false, 0, 60);
    compare (false, true, false, 0, 64);
    compare (true, true, true, 6 * streamPageFrames + 177, 67);
    compare (true, false, false, 0, 60, StreamLayout::compact);
    compare (true, true, true, 6 * streamPageFrames + 177, 67, StreamLayout::compact);
    // A combined signed physical and random route must validate the full
    // range, not just the default start. Prefix validation is fail-closed.
    {
        std::atomic<unsigned> decodes{0};
        auto sample=makeSample(true,false,decodes);
        Zone z;z.sample=sample;z.start=1000;z.offsetController=119;z.offsetDepth=12000;z.randomOffsetDepth=8000;
        assert(minimumOffsetStart(z)==1000&&maximumOffsetStart(z)==21000&&validStartRange(z));
        z.randomOffsetDepth=50000;assert(!validStartRange(z));
        z.randomOffsetDepth=-1001;assert(!validStartRange(z));
        z.randomOffsetDepth=-1000;assert(validStartRange(z));
        z.offsetController=135;assert(!validStartRange(z));
        z.offsetController=119;z.offsetDepth=0;z.randomOffsetDepth=10000;
        z.loop=true;z.loopEnd=11000;assert(!validStartRange(z));
    }
    workerDiskTest();
    requestQueueTest();
    overlappingCursorsTest();
    demandPriorityTest();
    adaptiveHeadroomTest();
    deadlineProtectionAndRetryTest();
    pairedReadTest();
    failureTest();
    std::puts ("Sampler disk streaming: resident equivalence, loops, offline, disk worker, pin safety and failure handling passed.");
}
