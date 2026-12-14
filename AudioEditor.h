// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <functional>
#include "AudioEditorWaveform.h"

class StudioAudioEditor final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    enum class Command
    {
        seek, audition, loop, split, splitRange, trimRange, deleteRange, copyRange, cutRange, pasteRange,
        slipEarlier, slipLater, slipEarlier10ms, slipLater10ms,
        fadeLinear, fadeConvex, fadeConcave, fadeSCurve,
        fadeInLinear, fadeInConvex, fadeInConcave, fadeInSCurve,
        fadeOutLinear, fadeOutConvex, fadeOutConcave, fadeOutSCurve,
        gainUp, gainDown, gainReset, fadeInRange, fadeOutRange, edgeFades, clearFades, undo, redo, relink
    };

    StudioAudioEditor();
    ~StudioAudioEditor() override;

    void setClip (tracktion::WaveAudioClip*);
    void refresh (bool transportReady);
    void appearanceChanged();
    int minimumContentHeight (int width) const;
    std::function<void (Command, tracktion::EditItemID, tracktion::TimeRange)> onCommand;

private:
    using Mapping = studio::audio::SourceMapping;
    using FrameRange = studio::audio::FrameRange;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;

    void invalidateWaveform();
    void showEditMenu();
    void send (Command);
    void setView (double start, double length);
    void zoom (double ratio);
    void updateSource (bool force = false);
    void updateDetail();
    void updateLabels();
    void updateControls();
    void startLevelAnalysis();
    void updateLevelAnalysis();
    bool hasRange() const { return rangeEnd > rangeStart; }
    void paintRuler (juce::Graphics&) const;
    void paintWaveform (juce::Graphics&) const;
    double timeAtX (float x) const;
    double snapPointer (const juce::MouseEvent&) const;
    enum class Snap { samples, musical, milliseconds, zeroCrossing };
    Snap snap = Snap::samples;
    float xAtTime (double time) const;
    double viewStart = 0, viewLength = 0;
    double amplitude = 1, cursor = 0, anchor = 0, rangeStart = 0, rangeEnd = 0;
    double transportPosition = -1;
    bool dragging = false, canUseTransport = false, mapped = false;
    int firstChannel = 0;
    Mapping mapping;
    tracktion::WaveAudioClip::Ptr clip;
    juce::File source;
    juce::Rectangle<int> ruler, waveform;
    juce::Image waveformImage;
    bool waveformDirty = true;
    std::size_t tempoHash = 0;
    juce::ScrollBar scroll { false };
    juce::Label identity, metadata, rangeLabel;
    juce::TextButton zoomOut { "H-" }, zoomIn { "H+" }, gainDown { "V-" }, gainUp { "V+" },
                     fit { "Fit Region" }, fitRange { "Fit Range" }, samples { "Samples" },
                     audition { "Play Range" }, loop { "Cycle Range" }, editMenu { "Edit..." };
    juce::ComboBox rulerMode, channelPage;
    std::unique_ptr<juce::ThreadPool> pool;
    studio::audio::WaveformRequest overviewRequest, detailRequest, levelRequest;
    studio::audio::WaveformResult overview, detail;
    FrameRange requestedDetail;
    double nextDetailRequest = 0;
    bool levelPending = false;
    Mapping levelMapping;
    double levelRangeStart = 0, levelRangeEnd = 0;
};
