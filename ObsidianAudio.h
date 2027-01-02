// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "ObsidianEngine.h"
namespace studio::obsidian {
// Z2.2: bounded, self-contained mono PCM16. Native granular DSP consumes mono.
inline constexpr int maxEmbeddedFrames=524288;
inline constexpr int maxAudioDocumentBytes=2*1024*1024;
enum class AudioMethod { granular, wavetable, additive, hybrid };
enum class AudioChannel { mix, left, right };
struct AudioImportOptions {
    AudioMethod method=AudioMethod::granular;
    AudioChannel channel=AudioChannel::mix;
    double startSeconds=0, durationSeconds=0, referenceHz=110; // zero duration = bounded first window
    bool normalise=true, reverse=false, seam=false;
    juce::String credit;
};
struct AudioInfo { double rate=0, seconds=0, maximumSeconds=0; unsigned channels=0; };
juce::Result inspectAudio(const juce::File&, AudioInfo&);
juce::Result makeAudioPreset(const juce::File&,const AudioImportOptions&,juce::var& root);
juce::Result decodeEmbeddedAudio(const juce::var&,int& remainingFrames,std::shared_ptr<SSSharedPCM>&);
}
