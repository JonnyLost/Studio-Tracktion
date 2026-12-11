// SPDX-License-Identifier: GPL-3.0-or-later
#include "AudioEditorWaveform.h"

namespace studio::audio
{
namespace
{
struct SourceStamp
{
    juce::File file;
    juce::Time modified = file.getLastModificationTime();
    juce::int64 bytes = file.getSize();
    bool operator== (const SourceStamp&) const = default;
};

struct CachedOverview
{
    SourceStamp source;
    WaveformResult waveform;
};

class OverviewCache
{
public:
    WaveformResult find (const SourceStamp& source)
    {
        const std::scoped_lock lock (mutex);
        for (auto it = entries.begin(); it != entries.end(); ++it)
        {
            if (it->source == source)
            {
                auto waveform = it->waveform;
                std::rotate (entries.begin(), it, it + 1);
                return waveform;
            }
        }
        return {};
    }

    void add (const SourceStamp& source, const WaveformResult& waveform)
    {
        const std::scoped_lock lock (mutex);
        std::erase_if (entries, [&] (const CachedOverview& entry) { return entry.source.file == source.file; });
        entries.insert (entries.begin(), { source, waveform });
        if (entries.size() > 2) entries.pop_back();
    }

private:
    std::mutex mutex;
    std::vector<CachedOverview> entries;
};

OverviewCache& overviewCache()
{
    static OverviewCache cache;
    return cache;
}
}

void WaveformRequest::clear()
{
    if (state != nullptr) state->cancelled.store (true, std::memory_order_relaxed);
    state.reset();
}

void WaveformRequest::start (juce::ThreadPool& pool, juce::File file, FrameRange requested, Purpose purpose,
                             std::optional<SourceIdentity> expectedSource)
{
    clear();
    state = std::make_shared<State>();
    pool.addJob ([job = state, file = std::move (file), requested, purpose, expectedSource]
    {
        job->decode (file, requested, purpose, expectedSource);
    });
}

WaveformResult WaveformRequest::result() const
{
    if (state == nullptr) return {};
    const std::scoped_lock lock (state->mutex);
    return state->result;
}

void WaveformRequest::State::publish (WaveformResult next)
{
    if (cancelled.load (std::memory_order_relaxed)) return;
    const std::scoped_lock lock (mutex);
    result = std::move (next);
}

void WaveformRequest::State::decode (const juce::File& file, FrameRange requested, Purpose purpose,
                                    std::optional<SourceIdentity> expectedSource)
{
    if (cancelled.load (std::memory_order_relaxed)) return;

    using Status = WaveformResult::Status;
    WaveformResult next;
    if (! file.existsAsFile())
    {
        next.status = Status::missing;
        publish (next);
        return;
    }

    const SourceStamp source { file };
    next.sourceIdentity = { source.bytes, source.modified.toMilliseconds() };
    if (expectedSource && *expectedSource != next.sourceIdentity)
    {
        next.status = Status::unreadable;
        publish (next);
        return;
    }
    const bool entireFile = requested.length() <= 0;
    const bool measureLevels = purpose == Purpose::levels;
    if (entireFile && ! measureLevels)
    {
        if (auto cached = overviewCache().find (source); cached.envelope != nullptr)
        {
            publish (std::move (cached));
            return;
        }
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || ! std::isfinite (reader->sampleRate)
        || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
    {
        next.status = Status::unreadable;
        publish (next);
        return;
    }

    next.sampleRate = reader->sampleRate;
    next.frames = reader->lengthInSamples;
    next.bits = static_cast<int> (reader->bitsPerSample);
    next.format = reader->getFormatName();
    if (reader->numChannels == 0 || reader->numChannels > 64)
    {
        next.status = Status::unsupported;
        publish (next);
        return;
    }
    next.channels = static_cast<int> (reader->numChannels);
    publish (next);

    const auto range = ! entireFile
        ? FrameRange { std::clamp (requested.start, Frame {}, next.frames),
                       std::clamp (requested.end, Frame {}, next.frames) }
        : FrameRange { 0, next.frames };
    if (range.length() <= 0)
    {
        next.status = Status::unreadable;
        publish (next);
        return;
    }
    auto envelope = measureLevels ? nullptr : std::make_shared<Envelope> (range, next.channels);
    auto levels = measureLevels ? std::make_shared<LevelAnalysis> (next.channels) : nullptr;
    constexpr int blockSize = 4096;
    juce::AudioBuffer<float> block (next.channels, blockSize);
    for (auto frame = range.start; frame < range.end;)
    {
        if (cancelled.load (std::memory_order_relaxed)) return;
        const auto count = static_cast<int> (std::min<Frame> (blockSize, range.end - frame));
        if (! reader->read (block.getArrayOfWritePointers(), next.channels, frame, count))
        {
            next.status = Status::unreadable;
            publish (next);
            return;
        }
        if (envelope != nullptr) envelope->append (frame, count, block.getArrayOfReadPointers());
        if (levels != nullptr) levels->append (count, block.getArrayOfReadPointers());
        frame += count;
        const auto percent = static_cast<int> (100.0 * double (frame - range.start) / double (range.length()));
        if (percent >= next.percent + 5 && percent < 100)
        {
            next.percent = percent;
            publish (next);
        }
    }
    if (cancelled.load (std::memory_order_relaxed)) return;
    if (source != SourceStamp { file })
    {
        next.status = Status::unreadable;
        publish (next);
        return;
    }
    next.percent = 100;
    next.status = Status::ready;
    next.envelope = std::move (envelope);
    next.levels = std::move (levels);
    next.analysedRange = range;
    if (entireFile && ! measureLevels) overviewCache().add (source, next);
    publish (std::move (next));
}
}
