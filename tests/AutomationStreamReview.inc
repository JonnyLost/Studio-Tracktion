// SPDX-License-Identifier: GPL-3.0-or-later
// Isolate the native stream cost. No plug-ins, device I/O or editor repaint.
static bool measureAutomationStreams (te::Edit& project)
{
    constexpr int channels = 96, lanes = 2 * channels, points = 256, blocks = 4096;
    const auto peakKiB = []
    {
       #if JUCE_MAC || JUCE_LINUX
        struct rusage usage {};
       #if JUCE_MAC
        constexpr long long scale = 1024;
       #else
        constexpr long long scale = 1;
       #endif
        if (getrusage (RUSAGE_SELF, &usage) == 0)
            return static_cast<long long> (usage.ru_maxrss) / scale;
       #endif
        return -1LL;
    };
    const auto before = peakKiB();
    std::vector<std::unique_ptr<te::AutomationIterator>> streams;
    streams.reserve (lanes);
    for (int lane = 0; lane < lanes; ++lane)
    {
        te::AutomationCurve curve (project, te::AutomationCurve::TimeBase::time);
        for (int i = 0; i < points; ++i)
        {
            const auto wave = std::sin (float (i + lane) * 0.16f);
            curve.addPoint (te::TimePosition::fromSeconds (0.1 * i),
                            lane % 2 ? wave : 0.6f + 0.3f * wave,
                            lane % 3 == 0 ? 0.4f : 0.0f, nullptr);
        }
        streams.push_back (std::make_unique<te::AutomationIterator> (project, curve));
    }

    const auto after = peakKiB();
    double sum = 0;
    const auto start = Time::getMillisecondCounterHiRes();
    for (int b = 0; b < blocks; ++b)
    {
        const auto time = te::TimePosition::fromSeconds (b * 256.0 / 48000.0);
        for (auto& stream : streams)
        {
            stream->setPosition (time);
            sum += stream->getCurrentValue();
        }
    }
    const auto elapsed = Time::getMillisecondCounterHiRes() - start;
    std::printf ("Native automation: %d lanes x %d points, %d blocks, %.3f us/block, process peak KiB %lld -> %lld, sum %.2f\n",
                 lanes, points, blocks, elapsed * 1000.0 / blocks, before, after, sum);
    return std::isfinite (sum) && sum > 0;
}
