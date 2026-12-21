// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include <cmath>
#include <optional>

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

// Scoped to one project. A replacement mixer must never inherit a stale gesture.
struct MixerBinding
{
    tracktion::EditItemID trackID, pluginID;
    MixerTarget target;
    juce::String parameterID;

    static std::optional<MixerBinding> capture (tracktion::AudioTrack& track, MixerTarget target)
    {
        if (auto* parameter = resolve (track, target))
            return MixerBinding { track.itemID, track.getVolumePlugin()->itemID, target, parameter->paramID };
        return {};
    }

    tracktion::AutomatableParameter* lookup (tracktion::Edit& edit) const
    {
        if (auto* track = dynamic_cast<tracktion::AudioTrack*> (tracktion::findTrackForID (edit, trackID)))
            if (auto* plugin = track->getVolumePlugin(); plugin && plugin->itemID == pluginID)
                if (auto* parameter = resolve (*track, target); parameter && parameter->paramID == parameterID)
                    return parameter;
        return nullptr;
    }
};

inline bool canEdit (tracktion::AudioTrack& track)
{
    return ! track.isFrozen (tracktion::Track::anyFreeze) && ! track.edit.getTransport().isRecording()
        && ! track.edit.getAutomationRecordManager().isRecordingAutomation();
}

// Session only. Never restore a destructive arm from a document. The native
// manager still owns punch-in/out, glide, simplification, looping and undo.
inline void disarm (tracktion::Edit& edit)
{
    auto& manager = edit.getAutomationRecordManager();
    manager.punchOut (false);
    manager.setWritingAutomation (false);
    manager.studioRecordingMode = [] (const auto&) { return tracktion::AutomationMode::read; };
}

inline bool arm (tracktion::AudioTrack& track, MixerTarget target, tracktion::AutomationMode mode)
{
    auto& edit = track.edit;
    if (mode == tracktion::AutomationMode::read) { disarm (edit); return true; }
    auto binding = MixerBinding::capture (track, target);
    if (! binding || edit.getTransport().isPlaying() || ! canEdit (track)) return false;

    disarm (edit);
    auto& manager = edit.getAutomationRecordManager();
    manager.studioRecordingMode = [id = *binding, mode] (const tracktion::AutomatableParameter& p)
    {
        auto* plugin = p.getPlugin();
        if (plugin && plugin->itemID == id.pluginID && p.paramID == id.parameterID)
            if (auto* owner = dynamic_cast<tracktion::AudioTrack*> (plugin->getOwnerTrack()))
                if (owner->itemID == id.trackID && ! owner->isFrozen (tracktion::Track::anyFreeze)
                    && owner->getVolumePlugin() == plugin)
                    return mode;
        return tracktion::AutomationMode::read;
    };
    manager.setReadingAutomation (true);
    manager.setWritingAutomation (true);
    return true;
}

inline bool validPoint (double seconds, float normalised)
{
    return std::isfinite (seconds) && seconds >= 0.0 && std::isfinite (normalised)
        && normalised >= 0.0f && normalised <= 1.0f;
}

inline constexpr double pointTolerance = 1.0e-9;

// Message-thread editing only. Tracktion owns playback, smoothing and serialization.
inline bool putPoint (tracktion::AudioTrack& track, MixerTarget target, double seconds,
                      float normalised, float shape = 0.0f, bool begin = true)
{
    if (! validPoint (seconds, normalised) || ! std::isfinite (shape)
        || shape < -1.0f || shape > 1.0f || ! canEdit (track))
        return false;
    auto* param = resolve (track, target);
    if (param == nullptr) return false;
    auto& curve = param->getCurve();
    auto& undo = track.edit.getUndoManager();
    if (begin) undo.beginNewTransaction ("Edit mixer automation");
    const auto time = tracktion::TimePosition::fromSeconds (seconds);
    const auto value = param->valueRange.convertFrom0to1 (normalised);
    for (int i = 0; i < curve.getNumPoints(); ++i)
        if (std::abs (curve.getPointTime (i).inSeconds() - seconds) < pointTolerance)
        {
            curve.setPointValue (i, value, &undo);
            curve.setCurveValue (i, shape, &undo);
            return true;
        }
    curve.addPoint (time, value, shape, &undo);
    return true;
}

// Reject crossings instead of erasing intervening automation or stacking points.
inline bool movePoint (tracktion::AudioTrack& track, MixerTarget target, int index,
                       double seconds, float normalised, bool begin = true)
{
    auto* param = resolve (track, target);
    if (! param || ! canEdit (track) || ! validPoint (seconds, normalised)) return false;
    auto& curve = param->getCurve();
    if (! juce::isPositiveAndBelow (index, curve.getNumPoints())
        || (index > 0 && seconds - curve.getPointTime (index - 1).inSeconds() < pointTolerance)
        || (index + 1 < curve.getNumPoints()
            && curve.getPointTime (index + 1).inSeconds() - seconds < pointTolerance))
        return false;
    auto& undo = track.edit.getUndoManager();
    if (begin) undo.beginNewTransaction ("Move mixer automation point");
    curve.movePoint (*param, index, tracktion::TimePosition::fromSeconds (seconds),
                     param->valueRange.convertFrom0to1 (normalised), false, &undo);
    return true;
}

inline bool deletePoint (tracktion::AudioTrack& track, MixerTarget target, int index)
{
    auto* param = resolve (track, target);
    if (! param || ! canEdit (track) || ! juce::isPositiveAndBelow (index, param->getCurve().getNumPoints()))
        return false;
    auto& undo = track.edit.getUndoManager();
    undo.beginNewTransaction ("Delete mixer automation point");
    param->getCurve().removePoint (index, &undo);
    return true;
}
}
