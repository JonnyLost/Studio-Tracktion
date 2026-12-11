// SPDX-License-Identifier: GPL-3.0-or-later
#include "AudioEditor.h"
#include "StudioUI.h"
#include "MusicalRuler.h"
#include <array>

namespace te = tracktion;
using namespace juce;
using namespace tracktion::literals;
using namespace studio::audio;

namespace
{
constexpr int visibleChannels = 8;
constexpr double minCycleSeconds = 0.12;


String timeText (double seconds)
{
    return String (seconds, 6) + " s";
}

bool hasLinearSource (const te::WaveAudioClip& clip)
{
    return ! clip.isLooping() && ! clip.getAutoTempo() && ! clip.getAutoPitch()
        && ! clip.getWarpTime() && ! clip.getIsReversed() && ! clip.isUsingARA()
        && clip.getPitchChange() == 0 && clip.getTransposeSemiTones (false) == 0
        && clip.getClipEffects() == nullptr && std::isfinite (clip.getSpeedRatio())
        && clip.getSpeedRatio() > 0
        && clip.getFadeInBehaviour() != te::AudioClipBase::speedRamp
        && clip.getFadeOutBehaviour() != te::AudioClipBase::speedRamp;
}

double tickSize (double minimum)
{
    const auto unit = std::pow (10.0, std::floor (std::log10 (minimum)));
    for (const auto interval : { 1.0, 2.0, 5.0, 10.0 })
        if (interval * unit >= minimum) return interval * unit;
    return minimum;
}
}

StudioAudioEditor::StudioAudioEditor()
{
    setTitle ("Audio region editor");
    setWantsKeyboardFocus (true);
    for (Component* control : std::initializer_list<Component*> {
             &identity, &metadata, &rangeLabel, &scroll, &zoomOut, &zoomIn, &gainDown, &gainUp,
             &fit, &fitRange, &samples, &audition, &loop, &editMenu, &rulerMode, &channelPage })
        addAndMakeVisible (*control);

    zoomOut.setTooltip ("Zoom out in time");
    zoomIn.setTooltip ("Zoom in around the audio cursor");
    gainDown.setTooltip ("Reduce waveform amplitude display");
    gainUp.setTooltip ("Increase waveform amplitude display");
    samples.setTooltip ("Zoom to individual source samples around the cursor");
    audition.setTooltip ("Play the selected timeline range through the arrangement");
    loop.setTooltip ("Set Studio's cycle markers to the selection (at least 120 ms)");
    rulerMode.setTitle ("Audio Editor ruler");
    rulerMode.addItem ("Time", 1);
    rulerMode.addItem ("Bars & Beats", 2);
    rulerMode.setSelectedId (1, dontSendNotification);
    rulerMode.onChange = [this] { repaint (ruler); };
    channelPage.setTitle ("Waveform channel group");
    channelPage.onChange = [this]
    {
        firstChannel = (jmax (1, channelPage.getSelectedId()) - 1) * visibleChannels;
        invalidateWaveform();
    };
    channelPage.setVisible (false);
    scroll.setTitle ("Audio waveform horizontal position");
    scroll.setAutoHide (false);
    scroll.addListener (this);

    zoomOut.onClick = [this] { zoom (2); };
    zoomIn.onClick = [this] { zoom (0.5); };
    gainDown.onClick = [this] { amplitude = jmax (0.125, amplitude * 0.5); invalidateWaveform(); };
    gainUp.onClick = [this] { amplitude = jmin (32.0, amplitude * 2.0); invalidateWaveform(); };
    fit.onClick = [this] { setView (0, mapping.duration); };
    fitRange.onClick = [this] { if (hasRange()) setView (rangeStart, rangeEnd - rangeStart); };
    samples.onClick = [this]
    {
        if (! mapped || mapping.sampleRate <= 0) return;
        const auto duration = static_cast<double> (jmax (2, waveform.getWidth() / 8))
                              / (mapping.sampleRate * mapping.speed);
        setView (cursor - duration * 0.5, duration);
    };
    audition.onClick = [this] { send (Command::audition); };
    loop.onClick = [this] { send (Command::loop); };
    editMenu.onClick = [this] { showEditMenu(); };
    appearanceChanged();
    updateLabels();
    updateControls();
}

StudioAudioEditor::~StudioAudioEditor()
{
    overviewRequest.clear();
    detailRequest.clear();
    levelRequest.clear();
    scroll.removeListener (this);
}

void StudioAudioEditor::appearanceChanged()
{
    identity.setFont (studio::uiFont (14, Font::bold));
    metadata.setFont (studio::uiFont (12));
    rangeLabel.setFont (studio::uiFont (12));
    resized();
    repaint();
}

int StudioAudioEditor::minimumContentHeight (int width) const
{
    const auto& m = studio::appearance;
    return 3 * m.control (23) + 2 * m.control (22) + m.px (154)
        + studio::toolbarHeight (jmax (1, width - 2 * m.px (8)),
          { { nullptr, 38 }, { nullptr, 38 }, { nullptr, 38 }, { nullptr, 38 },
            { nullptr, 86 }, { nullptr, 78 }, { nullptr, 77 }, { nullptr, 100 },
            { nullptr, 100 }, { nullptr, 73 }, { nullptr, 122 }, { nullptr, 112 } });
}

void StudioAudioEditor::resized()
{
    const auto& m = studio::appearance;
    auto bounds = getLocalBounds().reduced (m.px (8), 0);
    identity.setBounds (bounds.removeFromTop (m.control (23)));
    metadata.setBounds (bounds.removeFromTop (m.control (23)));
    studio::layoutToolbar (bounds,
        { { &zoomOut, 38 }, { &zoomIn, 38 }, { &gainDown, 38 }, { &gainUp, 38 },
          { &fit, 86 }, { &fitRange, 78 }, { &samples, 77 }, { &audition, 100 },
          { &loop, 100 }, { &editMenu, 73 }, { &rulerMode, 122 }, { &channelPage, 112 } });
    ruler = bounds.removeFromTop (m.control (22));
    rangeLabel.setBounds (bounds.removeFromBottom (m.control (23)));
    scroll.setBounds (bounds.removeFromBottom (m.control (22)));
    waveform = bounds;
    invalidateWaveform();
}

void StudioAudioEditor::setClip (te::WaveAudioClip* next)
{
    if (clip.get() == next) return;
    levelRequest.clear();
    levelPending = false;
    clip = next;
    if (next == nullptr) waveformImage = {};
    cursor = anchor = rangeStart = rangeEnd = 0;
    viewStart = viewLength = 0;
    mapping = {};
    dragging = false;
    transportPosition = -1;
    updateSource();
    refresh (canUseTransport);
}

void StudioAudioEditor::updateSource (bool force)
{
    const auto file = clip != nullptr ? clip->getOriginalFile() : File {};
    if (! force && file == source) return;
    source = file;
    overviewRequest.clear();
    detailRequest.clear();
    levelRequest.clear();
    levelPending = false;
    overview = detail = {};
    requestedDetail = {};
    nextDetailRequest = 0;
    firstChannel = 0;
    channelPage.clear (dontSendNotification);
    channelPage.setVisible (false);
    if (clip != nullptr && source != File {})
    {
        if (pool == nullptr) pool = std::make_unique<ThreadPool> (2);
        overviewRequest.start (*pool, source);
    }
}

void StudioAudioEditor::refresh (bool transportReady)
{
    canUseTransport = transportReady;
    const auto oldMapping = mapping;
    const bool wasMapped = mapped;
    const auto oldTempoHash = tempoHash;
    const auto oldStatus = overview.status;
    const auto oldWaveform = overview.envelope;
    const auto oldDetail = detail.envelope;
    const auto oldPosition = transportPosition;

    updateSource();
    overview = overviewRequest.result();
    detail = detailRequest.result();

    if (clip != nullptr)
    {
        const auto position = clip->getPosition();
        mapped = hasLinearSource (*clip);
        tempoHash = rulerMode.getSelectedId() == 2 ? clip->edit.tempoSequence.getInternalSequence().hash() : 0;
        mapping = { position.getStart().inSeconds(), jmax (0.0, position.getLength().inSeconds()),
                    position.getOffset().inSeconds(), clip->getSpeedRatio(), overview.sampleRate };
        transportPosition = clip->edit.getTransport().getPosition().inSeconds() - mapping.timelineStart;
    }
    else
    {
        mapped = false;
        mapping = {};
        transportPosition = -1;
    }

    if (oldMapping.duration != mapping.duration || (viewLength <= 0 && mapping.duration > 0))
    {
        if (viewLength <= 0 || viewLength >= oldMapping.duration)
            setView (0, mapping.duration);
        else
            setView (viewStart, viewLength);
        cursor = jlimit (0.0, mapping.duration, cursor);
        anchor = jlimit (0.0, mapping.duration, anchor);
        rangeStart = jlimit (0.0, mapping.duration, rangeStart);
        rangeEnd = jlimit (0.0, mapping.duration, rangeEnd);
    }

    const auto pages = (overview.channels + visibleChannels - 1) / visibleChannels;
    if (channelPage.getNumItems() != pages)
    {
        channelPage.clear (dontSendNotification);
        for (int page = 0; page < pages; ++page)
            channelPage.addItem ("Ch " + String (page * visibleChannels + 1)
                                 + "-" + String (jmin (overview.channels, (page + 1) * visibleChannels)), page + 1);
        channelPage.setSelectedId (1, dontSendNotification);
        firstChannel = 0;
        channelPage.setVisible (pages > 1);
    }

    updateDetail();
    updateLevelAnalysis();
    updateLabels();
    updateControls();
    if (mapping != oldMapping || mapped != wasMapped || overview.status != oldStatus
        || overview.envelope != oldWaveform || detail.envelope != oldDetail)
        invalidateWaveform();
    else if (transportPosition != oldPosition || tempoHash != oldTempoHash)
        repaint();
}

void StudioAudioEditor::updateLabels()
{
    identity.setText (clip != nullptr ? clip->getName() : "Select an audio region in the arrangement",
                      dontSendNotification);
    String description;
    if (clip != nullptr)
    {
        using Status = WaveformResult::Status;
        description = source != File {} ? source.getFileName() : "No source file";
        if (overview.sampleRate > 0)
            description += "  |  " + String (overview.sampleRate, 0) + " Hz  |  "
                        + String (overview.bits) + "-bit " + overview.format
                        + "  |  " + String (overview.channels) + " ch  |  Region " + timeText (mapping.duration)
                        + "  |  Offset " + timeText (mapping.offset);
        description += "  |  Gain " + String (clip->getGainDB(), 1) + " dB";
        if (source == File {} || overview.status == Status::missing)
            description += "  |  Missing media. Use the project's audio relink command.";
        else if (overview.status == Status::unreadable)
            description += "  |  Audio file could not be read.";
        else if (overview.status == Status::unsupported)
            description += "  |  Waveform channel count unsupported.";
        else if (overview.status == Status::loading)
            description += "  |  Building waveform..."
                + (overview.percent > 0 ? " " + String (overview.percent) + "%" : String {});
        if (! mapped && overview.sampleRate > 0)
            description += "  |  Source preview (transformed region).";
    }
    metadata.setText (description, dontSendNotification);
    metadata.setTooltip (source.getFullPathName() + (description.isNotEmpty() ? "\n" + description : ""));
    const auto start = hasRange() ? rangeStart : cursor;
    const auto end = hasRange() ? rangeEnd : cursor;
    String info;
    if (clip != nullptr)
    {
        info = hasRange() ? "Start " + timeText (mapping.timelineStart + start)
                          + "  |  End " + timeText (mapping.timelineStart + end)
                          + "  |  Duration " + timeText (end - start)
                          : "Cursor " + timeText (mapping.timelineStart + start);
        if (mapped && mapping.sampleRate > 0)
        {
            if (hasRange())
                info += "  |  " + String ((int64) std::llround (mapping.frameAt (end) - mapping.frameAt (start))) + " frames";
            else
                info += "  |  Source frame " + String ((int64) std::llround (mapping.frameAt (start)));
        }
    }
    if (levelPending)
        info += "  |  Analysing source samples: " + String (levelRequest.result().percent) + "%";
    if (snap == Snap::zeroCrossing)
        info += "  |  Zero-cross snap: Ch " + String (firstChannel + 1)
            + " in sample detail; sample snap elsewhere (Alt: samples)";
    rangeLabel.setText (info, dontSendNotification);
    rangeLabel.setTooltip (info);
}

void StudioAudioEditor::updateControls()
{
    const bool hasAudio = clip != nullptr && mapping.duration > 0;
    const bool canPlayRange = hasAudio && overview.sampleRate > 0 && hasRange() && canUseTransport;
    for (auto* button : { &zoomIn, &zoomOut, &gainDown, &gainUp, &fit })
        button->setEnabled (hasAudio);
    fitRange.setEnabled (hasAudio && hasRange());
    samples.setEnabled (hasAudio && mapped && mapping.sampleRate > 0);
    audition.setEnabled (canPlayRange && ! clip->edit.getTransport().isPlaying());
    loop.setEnabled (canPlayRange && rangeEnd - rangeStart >= minCycleSeconds);
    editMenu.setEnabled (hasAudio && canUseTransport);
    rulerMode.setEnabled (hasAudio);
}

void StudioAudioEditor::startLevelAnalysis()
{
    if (clip == nullptr || ! mapped || overview.status != WaveformResult::Status::ready
        || mapping.sampleRate <= 0 || pool == nullptr) return;
    const auto start = hasRange() ? rangeStart : 0.0;
    const auto end = hasRange() ? rangeEnd : mapping.duration;
    // Source-sample half-open boundaries, shared by all channels. Never infer
    // region/output loudness from source levels, clip gain, fades or routing.
    const FrameRange frames {
        static_cast<Frame> (std::clamp (std::round (mapping.frameAt (start)), 0.0, double (overview.frames))),
        static_cast<Frame> (std::clamp (std::round (mapping.frameAt (end)), 0.0, double (overview.frames))) };
    if (frames.length() <= 0) return;
    levelMapping = mapping;
    levelRangeStart = rangeStart;
    levelRangeEnd = rangeEnd;
    levelPending = true;
    levelRequest.start (*pool, source, frames, WaveformRequest::Purpose::levels, overview.sourceIdentity);
    updateLabels();
}

void StudioAudioEditor::updateLevelAnalysis()
{
    if (! levelPending) return;
    if (clip == nullptr || ! mapped || mapping != levelMapping
        || rangeStart != levelRangeStart || rangeEnd != levelRangeEnd)
    {
        levelRequest.clear();
        levelPending = false;
        return;
    }
    const auto result = levelRequest.result();
    if (result.status == WaveformResult::Status::loading) return;
    levelPending = false;
    levelRequest.clear();
    if (result.status != WaveformResult::Status::ready || result.levels == nullptr)
    {
        AlertWindow::showMessageBoxAsync (AlertWindow::WarningIcon, "Source sample analysis",
            "The source range could not be read or changed during analysis. Reload the waveform and try again.", "OK", this);
        return;
    }
    const auto db = [] (double value)
    {
        return std::isfinite (value) ? String (value, 2) : String ("-inf");
    };
    String report = source.getFileName() + "\nSource frames ["
        + String ((int64) result.analysedRange.start) + ", " + String ((int64) result.analysedRange.end)
        + ") at " + String (result.sampleRate, 0) + " Hz\n";
    const auto lastChannel = jmin (result.channels, firstChannel + visibleChannels);
    report += "Showing channels " + String (firstChannel + 1) + "-" + String (lastChannel)
        + " of " + String (result.channels) + ". All channels were measured independently.\n";
    for (int channel = firstChannel; channel < lastChannel; ++channel)
    {
        const auto& levels = result.levels->channels[(std::size_t) channel];
        report += "\nCh " + String (channel + 1) + ": ";
        if (levels.nonFinite > 0)
            report += "Invalid source samples: " + String ((int64) levels.nonFinite) + "; measurement unavailable.";
        else
        {
            const auto peakDB = ChannelLevels::decibels (levels.peak);
            report += "Sample peak " + db (peakDB) + " dBFS; RMS "
                + db (ChannelLevels::decibels (levels.rms())) + " dBFS; "
                + (levels.peak == 0 ? String ("unbounded sample headroom (silence)")
                                   : String (-peakDB, 2) + " dB sample headroom")
                + "; at/above full scale: " + String ((int64) levels.fullScaleSamples);
        }
    }
    report += "\n\nSource samples before clip gain, fades, effects and mixing. RMS is unweighted"
              " (full-scale sine = -3.01 dBFS). This does not measure true peak, LUFS or downstream clipping."
              " Full-scale samples indicate possible source clipping; they do not prove clipping.";
    AlertWindow::showMessageBoxAsync (AlertWindow::InfoIcon, "Source sample analysis", report, "OK", this);
}

void StudioAudioEditor::setView (double start, double length)
{
    const auto minimum = mapping.sampleRate > 0 && mapped
        ? 2.0 / (mapping.speed * mapping.sampleRate) : 0.001;
    viewLength = jlimit (jmin (minimum, mapping.duration), mapping.duration, length);
    viewStart = jlimit (0.0, jmax (0.0, mapping.duration - viewLength), start);
    scroll.setRangeLimits (0.0, jmax (mapping.duration, 0.001), dontSendNotification);
    scroll.setCurrentRange (viewStart, jmax (viewLength, 0.000000001), dontSendNotification);
    scroll.setSingleStepSize (viewLength * 0.08);
    nextDetailRequest = Time::getMillisecondCounterHiRes() + 90.0;
    invalidateWaveform();
}

void StudioAudioEditor::zoom (double ratio)
{
    if (viewLength <= 0) return;
    const auto centre = cursor >= viewStart && cursor <= viewStart + viewLength
        ? cursor : viewStart + viewLength * 0.5;
    const auto length = jmin (mapping.duration, viewLength * ratio);
    const auto fraction = (centre - viewStart) / viewLength;
    setView (centre - fraction * length, length);
}

void StudioAudioEditor::updateDetail()
{
    if (! mapped || mapping.sampleRate <= 0 || waveform.isEmpty() || viewLength <= 0
        || Time::getMillisecondCounterHiRes() < nextDetailRequest)
        return;

    const auto begin = jlimit (0.0, double (overview.frames), mapping.frameAt (viewStart));
    const auto end = jlimit (begin, double (overview.frames), mapping.frameAt (viewStart + viewLength));
    const FrameRange visible { (Frame) std::floor (begin), (Frame) std::ceil (end) };
    const auto visibleFrames = visible.length();
    const auto pixelStride = jmax (1.0, (end - begin) / waveform.getWidth());
    if (visibleFrames <= 0 || visibleFrames > WaveformRequest::maxDetailFrames
        || (overview.envelope != nullptr && overview.envelope->stride <= pixelStride))
    {
        if (requestedDetail.length() > 0)
        {
            detailRequest.clear();
            detail = {};
            requestedDetail = {};
        }
        return;
    }

    const auto pad = jmin (visibleFrames / 4, (WaveformRequest::maxDetailFrames - visibleFrames) / 2);
    // Use the smallest tile that covers the viewport at this magnification.
    // Panning within the padding reuses the decoded waveform.
    if (requestedDetail.length() > 0 && requestedDetail.start <= visible.start
        && requestedDetail.end >= visible.end && requestedDetail.length() <= jmax (maxBins, visibleFrames * 2))
        return;

    requestedDetail = { jmax<Frame> (0, visible.start - pad), jmin (overview.frames, visible.end + pad) };
    detailRequest.start (*pool, source, requestedDetail);
}

void StudioAudioEditor::scrollBarMoved (ScrollBar*, double position)
{
    setView (position, viewLength);
}

double StudioAudioEditor::timeAtX (float x) const
{
    return viewStart + jlimit (0.0, 1.0, (double (x) - waveform.getX())
                                      / jmax (1, waveform.getWidth())) * viewLength;
}

double StudioAudioEditor::snapPointer (const MouseEvent& event) const
{
    auto time = timeAtX (event.position.x);
    if (time == 0 || time == mapping.duration) return time;
    if (! event.mods.isAltDown())
    {
        const auto absolute = mapping.timelineStart + time;
        if (snap == Snap::musical)
        {
            const auto& edit = clip->edit;
            time = studio::snapMusicalTime (edit.tempoSequence, te::TimePosition::fromSeconds (absolute),
                                            studio::regionSnapStep (edit)).inSeconds() - mapping.timelineStart;
        }
        else if (snap == Snap::milliseconds)
            time = std::round (absolute * 100.0) / 100.0 - mapping.timelineStart;
        else if (snap == Snap::zeroCrossing && mapped && mapping.sampleRate > 0
                 && detail.status == WaveformResult::Status::ready && detail.envelope != nullptr)
        {
            const auto frame = static_cast<Frame> (std::llround (mapping.frameAt (time)));
            // At most 5 ms on each side, bounded by the clip and cached tile.
            const auto radius = static_cast<Frame> (jlimit (1.0, 4096.0, std::round (mapping.sampleRate * 0.005)));
            const FrameRange search {
                jmax (frame - radius, static_cast<Frame> (std::ceil (mapping.frameAt (0)))),
                jmin (frame + radius + 1, static_cast<Frame> (std::floor (mapping.frameAt (mapping.duration)))) };
            if (const auto crossing = nearestZeroCrossing (*detail.envelope, firstChannel, frame, search))
                time = mapping.timeAt (double (*crossing));
        }
    }
    return mapped ? mapping.snap (time) : jlimit (0.0, mapping.duration, time);
}

float StudioAudioEditor::xAtTime (double time) const
{
    return waveform.getX() + float ((time - viewStart) * waveform.getWidth() / viewLength);
}

void StudioAudioEditor::invalidateWaveform()
{
    waveformDirty = true;
    repaint();
}

void StudioAudioEditor::paint (Graphics& g)
{
    using namespace studio::colours;
    g.fillAll (panel);
    g.setColour (well);
    g.fillRect (waveform);
    g.setColour (control);
    g.fillRect (ruler);
    if (clip == nullptr || viewLength <= 0 || waveform.isEmpty()) return;

    paintRuler (g);
    if (waveformDirty)
    {
        const auto scale = Component::getApproximateScaleFactorForComponent (this);
        const auto width = jmax (1, int (std::ceil (waveform.getWidth() * scale)));
        const auto height = jmax (1, int (std::ceil (waveform.getHeight() * scale)));
        // Avoid a large backing store at extreme interface scales.
        waveformImage = width <= 4096 && height <= 2048 ? Image (Image::ARGB, width, height, true) : Image {};
        if (waveformImage.isValid())
        {
            Graphics buffer (waveformImage);
            buffer.addTransform (AffineTransform::translation (float (-waveform.getX()), float (-waveform.getY()))
                                     .scaled (float (width) / waveform.getWidth(), float (height) / waveform.getHeight()));
            paintWaveform (buffer);
        }
        waveformDirty = false;
    }
    if (waveformImage.isValid())
        g.drawImage (waveformImage, waveform.toFloat());
    else
        paintWaveform (g);
    const Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (waveform.getUnion (ruler));
    if (hasRange())
    {
        const auto left = jmax ((float) waveform.getX(), xAtTime (rangeStart));
        const auto right = jmin ((float) waveform.getRight(), xAtTime (rangeEnd));
        if (right > left)
        {
            g.setColour (selected.withAlpha (0.29f));
            g.fillRect (left, (float) waveform.getY(), right - left, (float) waveform.getHeight());
        }
    }
    const auto drawCursor = [&] (double point, Colour colour)
    {
        if (point >= viewStart && point <= viewStart + viewLength)
        {
            const auto x = jmin (waveform.getRight() - 1, roundToInt (xAtTime (point)));
            g.setColour (colour);
            g.drawVerticalLine (x, (float) ruler.getY(), (float) waveform.getBottom());
        }
    };
    drawCursor (cursor, focus);
    drawCursor (transportPosition, playhead);
}

void StudioAudioEditor::paintRuler (Graphics& g) const
{
    using namespace studio::colours;
    const Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler);
    g.setFont (studio::uiFont (11));
    const auto width = studio::appearance.span (114);
    const auto count = jmax (1, ruler.getWidth() / width);
    const auto start = mapping.timelineStart + viewStart;
    const auto end = start + viewLength;
    const auto tick = [&] (double time, const String& label)
    {
        const auto x = roundToInt (xAtTime (time - mapping.timelineStart));
        g.setColour (divider);
        g.drawVerticalLine (x, float (ruler.getCentreY()), float (ruler.getBottom()));
        g.setColour (text);
        g.drawText (label, x + 3, ruler.getY(), width - 4, ruler.getHeight(), Justification::centredLeft, true);
    };

    if (rulerMode.getSelectedId() == 2)
    {
        const auto& tempo = clip->edit.tempoSequence;
        const auto first = tempo.toBeats (te::TimePosition::fromSeconds (start)).inBeats();
        const auto last = tempo.toBeats (te::TimePosition::fromSeconds (end)).inBeats();
        const auto step = tickSize (jmax (0.00001, (last - first) / count));
        for (auto beat = std::ceil (first / step) * step; beat <= last; beat += step)
        {
            const auto position = tempo.toTime (te::BeatPosition::fromBeats (beat));
            const auto location = tempo.toBarsAndBeats (position);
            const auto label = String (location.bars + 1) + "|" + String (location.getWholeBeats() + 1)
                + (step < 1.0 ? " +" + String (location.beats.inBeats() - location.getWholeBeats(), 4) : "");
            tick (position.inSeconds(), label);
        }
    }
    else
    {
        const auto step = tickSize (jmax (0.000000001, viewLength / count));
        const auto decimals = jlimit (0, 9, (int) std::ceil (-std::log10 (step)));
        for (auto time = std::ceil (start / step) * step; time <= end; time += step)
            tick (time, String (time, decimals) + " s");
    }
}

void StudioAudioEditor::paintWaveform (Graphics& g) const
{
    using namespace studio::colours;
    const Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (waveform);
    const auto shown = jmin (visibleChannels, overview.channels - firstChannel);
    if (shown <= 0 || (overview.envelope == nullptr && detail.envelope == nullptr))
        return;

    const auto localFrame = [this] (double time)
    {
        return mapped ? mapping.frameAt (time) : time * double (overview.frames) / mapping.duration;
    };
    const auto startFrame = localFrame (viewStart);
    const auto endFrame = localFrame (viewStart + viewLength);
    const auto framesPerPixel = (endFrame - startFrame) / waveform.getWidth();
    for (int index = 0; index < shown; ++index)
    {
        const auto ch = firstChannel + index;
        const auto top = waveform.getY() + waveform.getHeight() * index / shown;
        const auto bottom = waveform.getY() + waveform.getHeight() * (index + 1) / shown;
        const auto middle = (top + bottom) * 0.5f;
        const auto halfHeight = jmax (0.0f, (bottom - top) * 0.5f - 1.0f);
        const auto yFor = [&] (float sample)
        {
            return middle - float (jlimit (-1.0, 1.0, sample * amplitude)) * halfHeight;
        };
        g.setColour (grid);
        g.drawHorizontalLine ((int) middle, (float) waveform.getX(), (float) waveform.getRight());
        g.setColour (audioClip);
        const auto* fine = detail.envelope != nullptr ? detail.envelope.get() : overview.envelope.get();
        if (fine != nullptr && fine->stride == 1 && mapped && framesPerPixel < 0.75
            && fine->frames.start <= std::ceil (startFrame) && fine->frames.end >= std::floor (endFrame))
        {
            Path path;
            const auto first = jmax (fine->frames.start, (Frame) std::floor (startFrame));
            const auto last = jmin (fine->frames.end - 1, (Frame) std::ceil (endFrame));
            for (auto frame = first; frame <= last; ++frame)
            {
                const auto x = xAtTime (mapping.timeAt (double (frame)));
                const auto y = yFor (fine->query (ch, { frame, frame + 1 }).high);
                if (frame == first) path.startNewSubPath (x, y);
                else path.lineTo (x, y);
                if (framesPerPixel < 0.3)
                    g.fillEllipse (x - 1.5f, y - 1.5f, 3.0f, 3.0f);
            }
            g.strokePath (path, PathStrokeType (1.0f));
        }
        else
        {
            for (int x = waveform.getX(); x < waveform.getRight(); ++x)
            {
                const auto a = startFrame + (x - waveform.getX()) * framesPerPixel;
                const auto b = a + framesPerPixel;
                const FrameRange frames { (Frame) std::floor (a), (Frame) std::ceil (b) };
                const auto* envelope = fine != nullptr && frames.start >= fine->frames.start && frames.end <= fine->frames.end
                    ? fine : overview.envelope.get();
                if (envelope == nullptr) continue;
                const auto peak = envelope->query (ch, frames);
                if (peak.low <= peak.high)
                {
                    const auto y = yFor (peak.high);
                    g.drawVerticalLine (x, y, jmax (y + 1.0f, yFor (peak.low)));
                }
            }
        }

        if (overview.channels > 1)
        {
            g.setColour (secondary);
            g.setFont (studio::uiFont (10));
            g.drawText (String (ch + 1), waveform.getX() + 4, top, 30, bottom - top, Justification::topLeft);
        }
    }
}

void StudioAudioEditor::mouseDown (const MouseEvent& event)
{
    if (clip == nullptr || viewLength <= 0 || ! event.mods.isLeftButtonDown()
        || ! waveform.getUnion (ruler).contains (event.getPosition()))
        return;
    grabKeyboardFocus();
    const auto point = snapPointer (event);
    if (! event.mods.isShiftDown()) anchor = point;
    dragging = true;
    cursor = point;
    rangeStart = jmin (anchor, point);
    rangeEnd = jmax (anchor, point);
    updateLabels();
    updateControls();
    repaint();
}

void StudioAudioEditor::mouseDrag (const MouseEvent& event)
{
    if (! dragging) return;
    cursor = snapPointer (event);
    rangeStart = jmin (anchor, cursor);
    rangeEnd = jmax (anchor, cursor);
    updateLabels();
    updateControls();
    repaint();
}

void StudioAudioEditor::mouseUp (const MouseEvent&)
{
    if (! dragging) return;
    dragging = false;
    send (Command::seek);
}

void StudioAudioEditor::mouseWheelMove (const MouseEvent& event, const MouseWheelDetails& wheel)
{
    if (std::abs (wheel.deltaX) > 0.0001f)
        setView (viewStart - wheel.deltaX * viewLength * 0.3, viewLength);
    else
        Component::mouseWheelMove (event, wheel);
}

bool StudioAudioEditor::keyPressed (const KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto code = key.getKeyCode();
    if (clip == nullptr) return false;
    if (mods.isCommandDown() && ! mods.isAltDown() && ! mods.isShiftDown())
    {
        if (! canUseTransport || clip->edit.getTransport().isPlaying()) return false;
        const auto character = CharacterFunctions::toLowerCase (key.getTextCharacter());
        if (mapped && overview.sampleRate > 0 && hasRange() && character == 'c') { send (Command::copyRange); return true; }
        if (mapped && overview.sampleRate > 0 && hasRange() && character == 'x') { send (Command::cutRange); return true; }
        if (character == 'v') { send (Command::pasteRange); return true; }
        return false;
    }
    if (mods.isAltDown() || mods.isCtrlDown()) return false;
    if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey)
    {
        // StudioView handles whole-region deletion when the arrangement has focus.
        if (mapped && overview.sampleRate > 0) send (Command::deleteRange);
        return true;
    }
    if (code == KeyPress::escapeKey && hasRange())
    {
        anchor = rangeStart = rangeEnd = cursor;
        updateLabels();
        updateControls();
        repaint();
        return true;
    }
    if (code != KeyPress::leftKey && code != KeyPress::rightKey) return false;
    const auto step = mapped && mapping.sampleRate > 0
        ? 1.0 / (mapping.sampleRate * mapping.speed) : 0.001;
    if (key.getModifiers().isShiftDown() && ! hasRange()) anchor = cursor;
    const auto point = jlimit (0.0, mapping.duration, cursor + (key.getKeyCode() == KeyPress::leftKey ? -step : step));
    cursor = mapped ? mapping.snap (point) : point;
    if (! key.getModifiers().isShiftDown()) anchor = cursor;
    rangeStart = jmin (anchor, cursor);
    rangeEnd = jmax (anchor, cursor);
    if (cursor < viewStart || cursor > viewStart + viewLength)
        setView (cursor - viewLength * 0.5, viewLength);
    updateLabels();
    updateControls();
    send (Command::seek);
    repaint();
    return true;
}

void StudioAudioEditor::showEditMenu()
{
    if (clip == nullptr) return;
    PopupMenu menu;
    const auto id = clip->itemID;
    auto* edit = &clip->edit;
    const auto add = [&] (const String& label, bool enabled, Command command)
    {
        const SafePointer<StudioAudioEditor> safe (this);
        menu.addItem (label, enabled, false, [safe, id, edit, command]
        {
            if (safe != nullptr && safe->clip != nullptr && &safe->clip->edit == edit && safe->clip->itemID == id)
                safe->send (command);
        });
    };
    const auto* track = clip->getClipTrack();
    const bool editable = mapped && overview.sampleRate > 0 && canUseTransport
        && ! clip->isGrouped() && ! clip->isLinked() && track != nullptr
        && ! track->isFrozen (te::Track::anyFreeze) && ! edit->getTransport().isPlaying();
    const auto canSplit = [this] (double time) { return time >= 0.001 && mapping.duration - time >= 0.001; };
    const bool rangeInside = hasRange() && (rangeStart > 0 || rangeEnd < mapping.duration);
    const bool splitRange = rangeInside && rangeEnd - rangeStart >= 0.001
        && (rangeStart == 0 || canSplit (rangeStart)) && (rangeEnd == mapping.duration || canSplit (rangeEnd));
    add ("Split at audio cursor", editable && canSplit (cursor), Command::split);
    add ("Split at range boundaries", editable && splitRange, Command::splitRange);
    add ("Trim to range", editable && rangeInside, Command::trimRange);
    add ("Delete range", editable && rangeInside
         && (rangeStart == 0 || rangeEnd == mapping.duration || splitRange), Command::deleteRange);

    // Copy a source-aligned range into the shared arrangement clipboard.
    // Restrict this first version to unfaded regions: slicing an existing
    // fade needs an explicit envelope-preservation policy.
    const bool plainSource = editable && clip->getNumTakes (true) == 0
        && clip->getFadeIn() == 0_td && clip->getFadeOut() == 0_td && ! clip->getAutoCrossfade();
    const bool plainRange = plainSource && hasRange() && rangeEnd - rangeStart >= 0.001;
    add ("Copy audio range", plainRange, Command::copyRange);
    add ("Cut audio range", plainRange && (!rangeInside || rangeStart == 0 || rangeEnd == mapping.duration || splitRange), Command::cutRange);
    add ("Paste audio range at playhead (new region)", editable, Command::pasteRange);
    PopupMenu slipMenu;
    const auto slip = [&] (const char* label, bool enabled, Command command)
    {
        const SafePointer<StudioAudioEditor> safe (this);
        slipMenu.addItem (label, enabled, false, [safe, id, edit, command]
        {
            if (safe != nullptr && safe->clip != nullptr && &safe->clip->edit == edit && safe->clip->itemID == id)
                safe->send (command);
        });
    };
    slip ("Earlier source - 1 sample", plainSource, Command::slipEarlier);
    slip ("Later source + 1 sample", plainSource, Command::slipLater);
    slip ("Earlier source - 10 ms", plainSource, Command::slipEarlier10ms);
    slip ("Later source + 10 ms", plainSource, Command::slipLater10ms);
    menu.addSubMenu ("Slip source (keep region position)", slipMenu, plainSource);
    menu.addSeparator();
    add ("Clip gain +3 dB", editable && clip->getGainDB() < 24.0f, Command::gainUp);
    add ("Clip gain -3 dB", editable && clip->getGainDB() > -100.0f, Command::gainDown);
    add ("Reset clip gain (0 dB)", editable && clip->getGainDB() != 0.0f, Command::gainReset);
    const bool manualFades = editable && ! clip->getAutoCrossfade()
        && clip->getFadeInBehaviour() == te::AudioClipBase::gainFade
        && clip->getFadeOutBehaviour() == te::AudioClipBase::gainFade;
    add ("Fade in across selected leading range", manualFades && hasRange() && rangeStart == 0, Command::fadeInRange);
    add ("Fade out across selected trailing range", manualFades && hasRange() && rangeEnd == mapping.duration, Command::fadeOutRange);
    add ("Apply short edge fades", manualFades, Command::edgeFades);
    add ("Clear manual fades", manualFades, Command::clearFades);
    PopupMenu curves;
    for (const auto& [label, command] : std::initializer_list<std::pair<const char*, Command>> {
         { "Linear", Command::fadeLinear }, { "Convex", Command::fadeConvex },
         { "Concave", Command::fadeConcave }, { "S-curve", Command::fadeSCurve } })
    {
        const SafePointer<StudioAudioEditor> safe (this);
        curves.addItem (label, manualFades, false, [safe, id, edit, command]
        {
            if (safe != nullptr && safe->clip != nullptr && &safe->clip->edit == edit && safe->clip->itemID == id)
                safe->send (command);
        });
    }
    menu.addSubMenu ("Fade curve (both edges)", curves, manualFades);
    for (bool fadeIn : { true, false })
    {
        PopupMenu edgeCurves;
        const auto current = fadeIn ? clip->getFadeInType() : clip->getFadeOutType();
        const std::array<const char*, 4> labels { "Linear", "Convex", "Concave", "S-curve" };
        const std::array<Command, 4> commands = fadeIn
            ? std::array { Command::fadeInLinear, Command::fadeInConvex, Command::fadeInConcave, Command::fadeInSCurve }
            : std::array { Command::fadeOutLinear, Command::fadeOutConvex, Command::fadeOutConcave, Command::fadeOutSCurve };
        const std::array<te::AudioFadeCurve::Type, 4> types {
            te::AudioFadeCurve::linear, te::AudioFadeCurve::convex, te::AudioFadeCurve::concave, te::AudioFadeCurve::sCurve };
        for (std::size_t curve = 0; curve < labels.size(); ++curve)
        {
            const SafePointer<StudioAudioEditor> safe (this);
            edgeCurves.addItem (labels[curve], manualFades, current == types[curve],
                [safe, id, edit, command = commands[curve]]
                {
                    if (safe != nullptr && safe->clip != nullptr && &safe->clip->edit == edit && safe->clip->itemID == id)
                        safe->send (command);
                });
        }
        menu.addSubMenu (fadeIn ? "Fade-in curve" : "Fade-out curve", edgeCurves, manualFades);
    }
    menu.addSeparator();

    const SafePointer<StudioAudioEditor> analysisSafe (this);
    menu.addItem (hasRange() ? "Analyse selected source samples (peak/RMS)..."
                            : "Analyse region source samples (peak/RMS)...",
        mapped && overview.status == WaveformResult::Status::ready && ! levelPending, false,
        [analysisSafe, id, edit]
        {
            if (analysisSafe != nullptr && analysisSafe->clip != nullptr
                && &analysisSafe->clip->edit == edit && analysisSafe->clip->itemID == id)
                analysisSafe->startLevelAnalysis();
        });
    menu.addItem ("Cancel source analysis", levelPending, false, [analysisSafe]
    {
        if (analysisSafe == nullptr) return;
        analysisSafe->levelRequest.clear();
        analysisSafe->levelPending = false;
        analysisSafe->updateLabels();
    });
    menu.addSeparator();

    PopupMenu snapMenu;
    for (const auto& [label, mode] : std::initializer_list<std::pair<const char*, Snap>> {
         { "Samples", Snap::samples }, { "Arrangement grid", Snap::musical }, { "10 milliseconds", Snap::milliseconds },
         { "Zero crossings in sample detail (first visible channel)", Snap::zeroCrossing } })
    {
        const SafePointer<StudioAudioEditor> safe (this);
        snapMenu.addItem (label, true, mode == snap, [safe, mode]
        {
            if (safe == nullptr) return;
            safe->snap = mode;
            safe->updateLabels();
        });
    }
    menu.addSubMenu ("Snap", snapMenu);
    if (source == File {} || overview.status == WaveformResult::Status::missing)
        add ("Relink missing arrangement audio...", canUseTransport && ! edit->getTransport().isPlaying(), Command::relink);
    if (source != File {})
    {
        const SafePointer<StudioAudioEditor> safe (this);
        menu.addItem ("Reload waveform", [safe, id, edit]
        {
            if (safe != nullptr && safe->clip != nullptr && &safe->clip->edit == edit && safe->clip->itemID == id)
                safe->updateSource (true);
        });
    }
    auto& undo = clip->edit.getUndoManager();
    menu.addSeparator();
    const bool canUseHistory = canUseTransport && ! edit->getTransport().isPlaying();
    add ("Undo", canUseHistory && undo.canUndo(), Command::undo);
    add ("Redo", canUseHistory && undo.canRedo(), Command::redo);
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&editMenu));
}

void StudioAudioEditor::send (Command command)
{
    if (! onCommand || clip == nullptr || ! canUseTransport) return;
    const auto bounds = clip->getPosition().time;
    const auto timeline = [&] (double time)
    {
        if (time <= 0) return bounds.getStart();
        if (time >= mapping.duration) return bounds.getEnd();
        return te::TimePosition::fromSeconds (mapping.timelineStart + time);
    };
    const auto point = timeline (hasRange() && command == Command::seek ? rangeStart : cursor);
    const bool useRange = command == Command::audition || command == Command::loop
        || command == Command::splitRange || command == Command::trimRange || command == Command::deleteRange
        || command == Command::copyRange || command == Command::cutRange
        || command == Command::fadeInRange || command == Command::fadeOutRange;
    if (useRange && ! hasRange()) return;
    onCommand (command, clip->itemID,
               useRange ? te::TimeRange (timeline (rangeStart), timeline (rangeEnd)) : te::TimeRange (point, point));
}
