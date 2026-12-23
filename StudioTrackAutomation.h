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

// One project's identifiers only. Never substitute by display name, ordinal
// or another instance of the same effect when an insert goes away.
struct ParameterBinding
{
    tracktion::EditItemID trackID, pluginID;
    std::optional<MixerTarget> mixer;
    juce::String parameterID, pluginType;

    static std::optional<ParameterBinding> capture (tracktion::AudioTrack& track, MixerTarget target)
    {
        if (auto* parameter = resolve (track, target))
            return ParameterBinding { track.itemID, track.getVolumePlugin()->itemID, target, parameter->paramID, {} };
        return {};
    }

    static bool supported (tracktion::Plugin& plugin)
    {
        if (dynamic_cast<tracktion::ExternalPlugin*> (&plugin) || plugin.isMissing()) return false;
        const auto type = plugin.getPluginType();
        return type.startsWith ("studioFx") || type == "studioNativeSynth" || type == "studioObsidian"
            || type == "studioNativeSampler" || type == tracktion::AuxSendPlugin::xmlTypeName;
    }

    static std::optional<ParameterBinding> capture (tracktion::AudioTrack& track, tracktion::AutomatableParameter& p)
    {
        auto* plugin = p.getPlugin();
        if (! plugin || ! track.pluginList.contains (plugin) || ! supported (*plugin)
            || p.paramID.isEmpty() || p.valueRange.end <= p.valueRange.start) return {};
        ParameterBinding result { track.itemID, plugin->itemID, {}, p.paramID, plugin->getPluginType() };
        if (result.onTrack (track) != &p) return {};
        return result;
    }

    tracktion::AutomatableParameter* onTrack (tracktion::AudioTrack& track) const
    {
        if (track.itemID != trackID) return nullptr;
        if (mixer)
        {
            if (auto* plugin = track.getVolumePlugin(); plugin && plugin->itemID == pluginID)
                if (auto* p = resolve (track, *mixer); p && p->paramID == parameterID) return p;
            return nullptr;
        }
        for (auto* plugin : track.pluginList)
            if (plugin && plugin->itemID == pluginID && plugin->getPluginType() == pluginType && supported (*plugin))
            {
                tracktion::AutomatableParameter* match = nullptr;
                for (auto* p : plugin->getAutomatableParameters())
                    if (p->paramID == parameterID)
                    {
                        if (match) return nullptr;
                        match = p;
                    }
                return match;
            }
        return nullptr;
    }

    tracktion::AutomatableParameter* lookup (tracktion::Edit& edit) const
    {
        if (auto* track = dynamic_cast<tracktion::AudioTrack*> (tracktion::findTrackForID (edit, trackID)))
            return onTrack (*track);
        return nullptr;
    }
};

inline tracktion::AutomatableParameter* resolve (tracktion::AudioTrack& track, const ParameterBinding& target)
{
    return target.onTrack (track);
}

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

inline bool arm (tracktion::AudioTrack& track, const std::optional<ParameterBinding>& binding, tracktion::AutomationMode mode)
{
    auto& edit = track.edit;
    if (mode == tracktion::AutomationMode::read) { disarm (edit); return true; }
    if (! binding || ! binding->onTrack (track) || edit.getTransport().isPlaying() || ! canEdit (track)) return false;

    disarm (edit);
    auto& manager = edit.getAutomationRecordManager();
    manager.studioRecordingMode = [id = *binding, mode] (const tracktion::AutomatableParameter& p)
    {
        auto* plugin = p.getPlugin();
        if (plugin && plugin->itemID == id.pluginID && p.paramID == id.parameterID)
            if (auto* owner = dynamic_cast<tracktion::AudioTrack*> (plugin->getOwnerTrack()))
                if (owner->itemID == id.trackID && ! owner->isFrozen (tracktion::Track::anyFreeze)
                    && id.onTrack (*owner) == &p)
                    return mode;
        return tracktion::AutomationMode::read;
    };
    manager.setReadingAutomation (true);
    manager.setWritingAutomation (true);
    return true;
}

inline bool arm (tracktion::AudioTrack& track, MixerTarget target, tracktion::AutomationMode mode)
{
    return arm (track, ParameterBinding::capture (track, target), mode);
}

inline bool validPoint (double seconds, float normalised)
{
    return std::isfinite (seconds) && seconds >= 0.0 && std::isfinite (normalised)
        && normalised >= 0.0f && normalised <= 1.0f;
}

inline constexpr double pointTolerance = 1.0e-9;

inline int firstAtOrAfter (const tracktion::AutomationCurve& curve, double seconds)
{
    int first = 0, last = curve.getNumPoints();
    while (first < last)
    {
        const int mid = first + (last - first) / 2;
        if (curve.getPointTime (mid).inSeconds() < seconds) first = mid + 1;
        else last = mid;
    }
    return first;
}

inline int pointAt (const tracktion::AutomationCurve& curve, double seconds)
{
    const int index = firstAtOrAfter (curve, seconds - pointTolerance);
    return index < curve.getNumPoints() && std::abs (curve.getPointTime (index).inSeconds() - seconds) <= pointTolerance
        ? index : -1;
}

// Message-thread editing only. Tracktion owns playback, smoothing and serialization.
template<typename Target>
inline bool putPoint (tracktion::AudioTrack& track, const Target& target, double seconds,
                      float normalised, float shape = 0.0f, bool begin = true)
{
    if (! validPoint (seconds, normalised) || ! std::isfinite (shape)
        || shape < -1.0f || shape > 1.0f || ! canEdit (track))
        return false;
    auto* param = resolve (track, target);
    if (param == nullptr) return false;
    auto& curve = param->getCurve();
    auto& undo = track.edit.getUndoManager();
    if (begin) undo.beginNewTransaction ("Edit automation");
    const auto time = tracktion::TimePosition::fromSeconds (seconds);
    const auto value = param->snapToState (param->valueRange.snapToLegalValue (param->valueRange.convertFrom0to1 (normalised)));
    if (param->isDiscrete()) shape = 1.0f;
    if (const int i = pointAt (curve, seconds); i >= 0)
    {
        curve.setPointValue (i, value, &undo);
        curve.setCurveValue (i, shape, &undo);
        return true;
    }
    curve.addPoint (time, value, shape, &undo);
    return true;
}

// Reject crossings instead of erasing intervening automation or stacking points.
template<typename Target>
inline bool movePoint (tracktion::AudioTrack& track, const Target& target, int index,
                       double seconds, float normalised, bool begin = true)
{
    auto* param = resolve (track, target);
    if (! param || ! canEdit (track) || ! validPoint (seconds, normalised)) return false;
    auto& curve = param->getCurve();
    if (! juce::isPositiveAndBelow (index, curve.getNumPoints())
        || (index > 0 && seconds - curve.getPointTime (index - 1).inSeconds() <= pointTolerance)
        || (index + 1 < curve.getNumPoints()
            && curve.getPointTime (index + 1).inSeconds() - seconds <= pointTolerance))
        return false;
    auto& undo = track.edit.getUndoManager();
    if (begin) undo.beginNewTransaction ("Move automation point");
    curve.movePoint (*param, index, tracktion::TimePosition::fromSeconds (seconds),
                     param->valueRange.snapToLegalValue (param->valueRange.convertFrom0to1 (normalised)), false, &undo);
    return true;
}

template<typename Target>
inline bool deletePoint (tracktion::AudioTrack& track, const Target& target, int index)
{
    auto* param = resolve (track, target);
    if (! param || ! canEdit (track) || ! juce::isPositiveAndBelow (index, param->getCurve().getNumPoints()))
        return false;
    auto& undo = track.edit.getUndoManager();
    undo.beginNewTransaction ("Delete automation point");
    param->getCurve().removePoint (index, &undo);
    return true;
}
}
