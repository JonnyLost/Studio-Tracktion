// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include <cmath>

namespace studio::automation
{

enum class MixerTarget { volume, pan };

// Resolve on demand; never retain a parameter across project/track replacement.
// Native curve values are slider position for volume, not decibels.
inline tracktion::AutomatableParameter* resolve (tracktion::AudioTrack& track, MixerTarget target)
{
    if (auto* plugin = track.getVolumePlugin())
        return target == MixerTarget::volume ? plugin->volParam.get() : plugin->panParam.get();
    return nullptr;
}

// Message-thread editing only. Tracktion owns playback, smoothing and serialization.
inline bool putPoint (tracktion::AudioTrack& track, MixerTarget target, double seconds,
                      float normalised, float shape = 0.0f)
{
    if (! std::isfinite (seconds) || seconds < 0.0 || ! std::isfinite (normalised)
        || normalised < 0.0f || normalised > 1.0f || ! std::isfinite (shape)
        || shape < -1.0f || shape > 1.0f || track.isFrozen (tracktion::Track::anyFreeze)
        || track.edit.getTransport().isRecording())
        return false;
    auto* param = resolve (track, target);
    if (param == nullptr) return false;
    auto& curve = param->getCurve();
    auto& undo = track.edit.getUndoManager();
    undo.beginNewTransaction ("Edit mixer automation");
    const auto time = tracktion::TimePosition::fromSeconds (seconds);
    const auto value = param->valueRange.convertFrom0to1 (normalised);
    for (int i = 0; i < curve.getNumPoints(); ++i)
        if (std::abs (curve.getPointTime (i).inSeconds() - seconds) < 1.0e-9)
        {
            curve.setPointValue (i, value, &undo);
            curve.setCurveValue (i, shape, &undo);
            return true;
        }
    curve.addPoint (time, value, shape, &undo);
    return true;
}
}
