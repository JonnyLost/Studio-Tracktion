// SPDX-License-Identifier: GPL-3.0-or-later
#include "SamplerEngine.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string_view>

using namespace studio::sampler;
using Clock = std::chrono::steady_clock;

namespace
{
constexpr int sampleRate = 48000, blockFrames = 128, blocks = 3300;
constexpr auto period = std::chrono::duration<double> (double (blockFrames) / sampleRate);
using Output = std::array<float, blockFrames>;

struct Fixture
{
    explicit Fixture (StreamLayout l) : layout (l), page (pageFramesFor (l)) {}

    StreamLayout layout;
    int page;
    std::vector<std::shared_ptr<Sample>> samples;
    std::shared_ptr<std::atomic<unsigned>> decoded = std::make_shared<std::atomic<unsigned>> (0);

    std::shared_ptr<Sample> recording (int frames, float gain, int identity)
    {
        // Periodic PCM with a per-recording phase and a slow amplitude
        // envelope keeps synthetic layers distinct without proprietary data.
        const auto makePcm = [gain, identity] (int first, int count, float* left, float* right)
        {
            for (int i = 0; i < count; ++i)
            {
                const int frame = first + i;
                const auto x = ((frame + 13 * identity) % 211) / 211.0f;
                const auto amplitude = gain * (1.f - .7f * std::min (1.f, frame / 384000.f));
                left[i] = amplitude * (1.f - 4.f * std::abs (x - .5f));
                right[i] = .86f * left[i];
            }
        };
        auto sample = std::make_shared<Sample>();
        sample->rate = sampleRate;
        sample->totalFrames = frames;
        sample->left.resize (2 * page);
        sample->right.resize (2 * page);
        makePcm (0, 2 * page, sample->left.data(), sample->right.data());
        sample->stream = std::make_shared<StreamCache> (frames, true,
            [counter = decoded, makePcm] (int first, int count, float* left, float* right)
            {
                counter->fetch_add (1, std::memory_order_relaxed);
                makePcm (first, count, left, right);
                return true;
            }, layout);
        sample->stream->prime (2 * page);
        if (3 * page < frames) sample->stream->prime (3 * page);
        samples.push_back (sample);
        return sample;
    }

    Bank piano (float gainDb)
    {
        Bank bank;
        bank.sampleRevision = 1;
        bank.settings.polyphony = 128;
        bank.settings.pedalMode = PedalMode::piano;
        bank.settings.gainDb = gainDb;
        Group up, down, release;
        up.id = 0; up.trigger = GroupTrigger::controller; up.controller = 64; up.ccHigh = 63;
        down = up; down.id = 1; down.ccLow = 64; down.ccHigh = 127;
        release.id = 2; release.releaseTrigger = true;
        bank.groups = { up, down, release };
        std::vector<std::shared_ptr<Sample>> tails;
        for (int note = 21; note <= 108; ++note)
            for (int velocity = 0; velocity < 9; ++velocity)
            {
                const int identity = (note - 21) * 9 + velocity;
                Zone zone;
                zone.low = zone.high = zone.root = note;
                zone.soft = 2 + (126 * velocity) / 9;
                zone.hard = 1 + (126 * (velocity + 1)) / 9;
                zone.sfz.enabled = true;
                zone.sfz.attack = .002f;
                zone.sfz.release = .12f;
                zone.sfz.sourceNotePolyphony = 3;
                zone.sample = recording (416000 - (note - 21) * 1700, .34f, identity);
                bank.zones.push_back (zone);
                auto pedal = zone;
                pedal.folder = 1;
                if (identity < 192)
                    pedal.sample = recording (438000 - (note - 21) * 1700, .36f, identity + 792);
                bank.zones.push_back (pedal);
                if (note <= 91)
                {
                    auto tail = zone;
                    tail.folder = 2;
                    tail.oneShot = true;
                    tail.sfz.releaseDecay = { 1, 4, 8, .10f, .30f };
                    tail.sfz.release = .35f;
                    if (identity < 159) tails.push_back (recording (92000, .12f, identity + 984));
                    tail.sample = tails[static_cast<std::size_t> (identity) % tails.size()];
                    bank.zones.push_back (tail);
                }
            }
        bank.buildIndex();
        return bank;
    }

    Bank ensemble()
    {
        Bank bank;
        bank.sampleRevision = 1;
        bank.settings.polyphony = 64;
        for (int i = 0; i < 32; ++i)
        {
            Zone zone;
            zone.low = zone.high = zone.root = 40 + i;
            zone.sample = recording (248000, .16f, 2000 + i);
            zone.loop = true;
            zone.loopStart = 44270;
            zone.loopEnd = 92563;
            zone.loopCrossfade = 128;
            bank.zones.push_back (zone);
        }
        bank.buildIndex();
        return bank;
    }

    void drain()
    {
        for (const auto& sample : samples)
            if (sample->stream->pending()) sample->stream->service();
    }

};

template<class Cache>
constexpr bool workerTelemetry = requires (const Cache& cache) { cache.peakReadyMs(); };

template<class Cache>
std::uint64_t extraBytes (const Cache& cache)
{
    if constexpr (requires { cache.extraBytes(); }) return cache.extraBytes();
    return 0;
}

struct Counters
{
    std::uint64_t misses = 0, errors = 0, drops = 0, evictions = 0;
    unsigned queueMs = 0, readyMs = 0;

    template<class Cache>
    void add (const Cache& cache)
    {
        misses += cache.misses();
        errors += cache.errors();
        drops += cache.requestDrops();
        if constexpr (workerTelemetry<Cache>)
        {
            evictions += cache.evictions();
            queueMs = std::max (queueMs, cache.peakQueueMs());
            readyMs = std::max (readyMs, cache.peakReadyMs());
        }
    }
};

Counters counters (const Fixture& fixture)
{
    Counters total;
    for (const auto& sample : fixture.samples) total.add (*sample->stream);
    return total;
}

template<class EngineType>
unsigned steals (const EngineType& engine)
{
    if constexpr (requires { engine.voiceSteals(); }) return static_cast<unsigned> (engine.voiceSteals());
    return 0;
}

void midiPiano (Engine& engine, int block, int part)
{
    const int root = 45 + 4 * part;
    const auto note = [&] (int key, int velocity) { engine.midi (0x90, key, velocity); };
    const auto pedal = [&] (int value) { engine.midi (0xb0, 64, value); };
    if (block == 0) note (root + 12, 118);
    if (block == 205) note (root + 12, 0);
    if (block == 224) pedal (127);
    if (block >= 240 && block < 1440)
    {
        const int at = block - 240;
        if (at % 24 == 0) note (root + 12, 109 + (at / 24) % 6);
        if (at % 24 == 11) note (root + 12, 0);
    }
    if (block == 1450) { note (root + 16, 127); pedal (0); }
    if (block == 1490) note (root + 16, 0);
    if (block == 1500) pedal (127);
    constexpr std::array<int, 8> intervals { 0, 7, 12, 16, 19, 24, 28, 31 };
    if (block == 1508 || block == 1820)
        for (int i : intervals) note (root + i, 125);
    if (block == 1590 || block == 2010)
        for (int i : intervals) note (root + i, 0);
    if (block >= 1620 && block < 1800 && block % 8 == 0)
        note (root + intervals[(block / 8) % 8], 90 + (block / 8) % 32);
    if (block >= 1624 && block < 1804 && block % 8 == 4)
        note (root + intervals[((block - 4) / 8) % 8], 0);
    if (block == 2090) pedal (0);
    if (block > 2140 && block < 3000 && block % 18 == 0)
        note (root + intervals[(block / 18) % 8], 110);
    if (block > 2149 && block < 3009 && block % 18 == 9)
        note (root + intervals[((block - 9) / 18) % 8], 0);
}

struct Playback
{
    const Bank& bank;
    int part;
    bool piano;
    Engine engine;
};

void run (Fixture& fixture, const Bank& piano, const Bank& orchestra, int pianos, int players,
          bool paced, bool warmed)
{
    std::vector<std::unique_ptr<Playback>> parts;
    for (int i = 0; i < pianos + players; ++i)
    {
        const bool grand = i < pianos;
        auto part = std::make_unique<Playback> (grand ? piano : orchestra, grand ? i : i - pianos, grand);
        part->engine.prepare (sampleRate);
        parts.push_back (std::move (part));
    }
    const auto before = counters (fixture);
    const auto priorDecodes = fixture.decoded->load();
    std::vector<double> callbackUs, serviceUs;
    callbackUs.reserve (blocks);
    serviceUs.reserve (blocks);
    unsigned peakVoices = 0, deadlines = 0;
    std::uint64_t peakExtra = 0;
    float peakInstrument = 0, peakSum = 0;
    std::array<float, 5> sectionPeaks {};
    const auto start = Clock::now();
    for (int b = 0; b < blocks; ++b)
    {
        if (paced) std::this_thread::sleep_until (start + period * b);
        const auto begin = Clock::now();
        Output sum {}, rightSum {};
        unsigned active = 0;
        for (auto& part : parts)
        {
            auto& engine = part->engine;
            engine.use (part->bank);
            if (part->piano) midiPiano (engine, b, part->part);
            else
            {
                const auto phase = (b + part->part * 9) % 374;
                const int base = 40 + part->part;
                if (phase == 18)
                    for (int n = 0; n < 4; ++n) engine.midi (0x90, base + 6 * n, 104);
                if (phase == 251)
                    for (int n = 0; n < 4; ++n) engine.midi (0x80, base + 6 * n, 0);
            }
            Output left {}, right {};
            engine.render (left.data(), right.data(), blockFrames);
            engine.publishMeters();
            active += engine.activeVoices();
            for (int f = 0; f < blockFrames; ++f)
            {
                peakInstrument = std::max ({ peakInstrument, std::abs (left[f]), std::abs (right[f]) });
                sum[f] += left[f]; rightSum[f] += right[f];
            }
        }
        const auto end = Clock::now();
        callbackUs.push_back (std::chrono::duration<double, std::micro> (end - begin).count());
        if (end - begin > period) ++deadlines;
        peakVoices = std::max (peakVoices, active);
        const auto section = b < 224 ? 0 : b < 1450 ? 1 : b < 1500 ? 2 : b < 2090 ? 3 : 4;
        for (int f = 0; f < blockFrames; ++f)
        {
            const auto value = std::max (std::abs (sum[f]), std::abs (rightSum[f]));
            peakSum = std::max (peakSum, value);
            sectionPeaks[section] = std::max (sectionPeaks[section], value);
        }
        if (b % 16 == 0)
        {
            std::uint64_t extra = 0;
            for (const auto& sample : fixture.samples) extra += extraBytes (*sample->stream);
            peakExtra = std::max (peakExtra, extra);
        }
        if (! paced)
        {
            const auto serviceStart = Clock::now();
            fixture.drain();
            serviceUs.push_back (std::chrono::duration<double, std::micro> (Clock::now() - serviceStart).count());
        }
    }
    if (paced) std::this_thread::sleep_for (std::chrono::milliseconds (60));
    const auto after = counters (fixture);
    const auto p99 = [] (auto& values)
    {
        if (values.empty()) return -1.0;
        std::sort (values.begin(), values.end());
        return values[values.size() * 99 / 100];
    };
    std::uint64_t resident = 0, cache = 0, logical = 0;
    for (const auto& sample : fixture.samples)
    {
        resident += sample->residentBytes();
        cache += sample->cacheBytes();
        logical += std::uint64_t (sample->frameCount()) * 2 * sizeof (float);
    }
    unsigned voiceSteals = 0;
    for (const auto& part : parts) voiceSteals += steals (part->engine);
    const auto workerField = [] (auto value)
    {
        return workerTelemetry<StreamCache> ? std::to_string (value) : std::string ("NA");
    };
    std::cout << (fixture.layout == StreamLayout::compact ? "compact" : "standard") << '\t'
        << pianos << '\t' << players << '\t' << (warmed ? "warm" : "cold") << '\t' << (paced ? "paced" : "stepped") << '\t'
        << piano.settings.gainDb << '\t' << after.misses - before.misses << '\t' << after.errors - before.errors << '\t'
        << after.drops - before.drops << '\t' << fixture.decoded->load() - priorDecodes << '\t'
        << workerField (after.evictions - before.evictions) << '\t' << workerField (after.queueMs) << '\t'
        << workerField (after.readyMs) << '\t' << peakVoices << '\t' << workerField (voiceSteals) << '\t' << std::fixed << std::setprecision (2)
        << p99 (callbackUs) << '\t' << callbackUs.back() << '\t' << deadlines << '\t' << p99 (serviceUs) << '\t'
        << resident << '\t' << cache << '\t' << peakExtra << '\t' << logical << '\t'
        << std::setprecision (5) << peakInstrument << '\t' << peakSum;
    for (float value : sectionPeaks) std::cout << '\t' << value;
    std::cout << std::endl;
}
}

int main (int argc, char** argv)
{
    if (argc != 6) return 2;
    const auto mode = std::string_view (argv[1]);
    const int pianos = std::atoi (argv[2]), players = std::atoi (argv[3]), passes = std::atoi (argv[4]);
    if (pianos < 1 || pianos > 3 || players < 0 || players > 8 || passes < 1 || passes > 2) return 2;
    const auto layout = mode == "standard" ? StreamLayout::standard : StreamLayout::compact;
    const bool paced = mode == "paced" || mode == "standard";
    Fixture fixture (layout);
    const auto piano = fixture.piano (std::strtof (argv[5], nullptr));
    if (piano.zones.size() != 2223 || fixture.samples.size() != 1143) return 3;
    const auto orchestra = players == 0 ? Bank {} : fixture.ensemble();
    if (paced)
        for (const auto& sample : fixture.samples) StreamWorker::instance().add (sample->stream);
    std::cout << "layout\tpianos\tensemble_parts\tcache_state\tworker\tgain_db\tmisses\terrors\tdrops\tdecodes\tevictions"
                 "\tqueue_peak_ms_lifetime\tready_peak_ms_lifetime\tpeak_voices\tsteals"
                 "\tcallback_p99_us\tcallback_max_us\tdeadlines\tservice_p99_us\tpreload_bytes\tcache_bytes\tpeak_extra_cache_bytes\tlogical_bytes"
                 "\tinstrument_peak\tsum_peak\tsingle_peak\trestrike_peak\tpedal_lift_peak\tdense_peak\tarpeggio_peak\n";
    for (int pass = 0; pass < passes; ++pass)
        run (fixture, piano, orchestra, pianos, players, paced, pass > 0);
}
