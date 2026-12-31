// SPDX-License-Identifier: GPL-3.0-or-later
#include "SamplerEngine.h"
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio::sampler
{
namespace
{
float amplitude (float db) { return std::pow (10.0f, db / 20.0f); }
double pitchRatio (double semitones) { return std::exp2 (semitones / 12.0); }

float interpolate (const std::vector<float>& samples, int first, int next, float fraction)
{
    return std::lerp (samples[static_cast<std::size_t> (first)], samples[static_cast<std::size_t> (next)], fraction);
}
}

bool validGroup (const Group& g) noexcept
{
    if(g.noteOverlap< -1||g.noteOverlap>1)return false;
    if(g.extraCcCount<0||g.extraCcCount>maxAdditionalConditions)return false;
    for(int i=0;i<g.extraCcCount;++i){
        const auto& cc=g.extraCc[static_cast<std::size_t>(i)];
        if(cc.controller<0||cc.controller>=120||cc.low<0||cc.high>127||cc.low>cc.high||cc.initial< -1||cc.initial>127)return false;
    }
    if(g.releaseKey&&!g.releaseTrigger)return false;
    if(g.keyHigh!=-1&&(g.trigger!=GroupTrigger::keyswitch||g.keyHigh<g.key||g.keyHigh>127))return false;
    if(g.switchLow!=-1||g.switchHigh!=-1){
        if(g.trigger!=GroupTrigger::keyswitch||g.switchLow<0||g.switchHigh>127||g.switchLow>g.key||g.switchHigh<std::max(g.key,g.keyHigh))return false;
    }
    return g.id >= 0 && g.id < maxGroups && g.key >= 0 && g.key <= 127
        && g.controller >= 0 && g.controller < 120 && g.ccLow >= 0 && g.ccHigh <= 127 && g.ccLow <= g.ccHigh
        && g.channel >= 0 && g.channel <= 16 && static_cast<int> (g.trigger) >= 0 && static_cast<int> (g.trigger) <= 2
        && g.switchDefault >= -2 && g.switchDefault <= 127
        && g.ccInitial >= -1 && g.ccInitial <= 127;
}
float velocityWeight (const Zone& z, int v) noexcept
{
    if (v < z.soft || v > z.hard) return 0;
    if (z.sfz.enabled)
    {
        const auto ramp = [] (int n, int lo, int hi)
        { return hi == lo ? (n >= hi ? 1.0f : 0.0f) : std::clamp (float (n - lo) / (hi - lo), 0.0f, 1.0f); };
        const float in = z.sfz.fadeInHigh > z.sfz.fadeInLow ? ramp (v, z.sfz.fadeInLow, z.sfz.fadeInHigh) : 1.0f;
        const float out = z.sfz.fadeOutHigh > z.sfz.fadeOutLow ? 1.0f - ramp (v, z.sfz.fadeOutLow, z.sfz.fadeOutHigh) : 1.0f;
        const float weight = in * out;
        return z.sfz.powerFade ? std::sqrt (weight) : weight;
    }
    float weight = 1;
    if (z.fadeIn > 0) weight = std::min (weight, float (v - z.soft + 1) / (z.fadeIn + 1));
    if (z.fadeOut > 0) weight = std::min (weight, float (z.hard - v + 1) / (z.fadeOut + 1));
    return weight;
}
static float stackedFadeGain(const ControllerFades& fades, const std::array<unsigned char,128>& cc) noexcept
{
    float gain = 1.f;
    for (const auto& fade : fades)
        if (fade.number >= 0) gain *= fade.gain(cc[static_cast<std::size_t>(fade.number)]);
    return gain;
}

void Bank::buildIndex()
{
    indexed=false;
    for(auto& notes:eventZones)for(auto& list:notes)list.clear();
    if(zones.size()>maxZones)throw std::length_error("Sampler bank exceeds region capacity.");
    std::array<ZoneEvent,maxGroups> events{};
    groupPositions.fill(-1);
    switchChannels.fill(0);
    shareOmniLiveSwitches=true;
    releaseGroupPositions.clear();
    liveLayerGroups.reset();
    crossfadeControllers.reset();
    for(auto& mask:liveLayerControllers)mask.reset();
    hasSoloGroup=false;
    for(std::size_t i=0;i<groups.size();++i)
    {
        const auto& g=groups[i];
        if(!validGroup(g))continue;
        const auto id=static_cast<std::size_t>(g.id);
        events[id]=!g.releaseTrigger?ZoneEvent::attack:g.releaseKey?ZoneEvent::keyRelease:ZoneEvent::release;
        groupPositions[id]=static_cast<int>(i);
        hasSoloGroup|=g.solo;
        if(g.releaseTrigger)releaseGroupPositions.push_back(i);
        if(g.trigger==GroupTrigger::controller&&!g.releaseTrigger&&g.noteOverlap<0)liveLayerGroups.set(id);
        if(g.trigger==GroupTrigger::keyswitch)
        {
            if(g.channel!=0)shareOmniLiveSwitches=false;
            const auto channels=g.channel?std::uint16_t(1u<<(g.channel-1)):std::uint16_t(0xffffu);
            const auto low=g.switchLow<0?g.key:g.switchLow;
            const auto high=g.switchHigh<0?std::max(g.key,g.keyHigh):g.switchHigh;
            for(int note=low;note<=high;++note)switchChannels[static_cast<std::size_t>(note)]|=channels;
        }
    }
    // Keep a whole folder on its original note-on policy if it contains
    // any mapping that cannot safely be independently started/stopped.
    for(const auto& z:zones){
        if(z.folder<0||z.folder>=maxGroups)continue;
        if(!validMapping(z)||!z.sample||z.sample->frameCount()<2||z.oneShot
            ||z.group||z.chokeGroup||z.offBy||z.silentTrigger||z.randomLow!=0||z.randomHigh!=1||z.sfz.sourcePolyphony||z.sfz.sourceNotePolyphony)
            liveLayerGroups.reset(static_cast<std::size_t>(z.folder));
    }
    for(const auto& g:groups){
        if(!validGroup(g)||!liveLayerGroups.test(static_cast<std::size_t>(g.id)))continue;
        const auto id=static_cast<std::size_t>(g.id);
        liveLayerControllers[static_cast<std::size_t>(g.controller)].set(id);
        for(int i=0;i<g.extraCcCount;++i)
            liveLayerControllers[static_cast<std::size_t>(g.extraCc[static_cast<std::size_t>(i)].controller)].set(id);
    }
    for(std::size_t i=0;i<zones.size();++i)
    {
        const auto& z=zones[i];
        if(!validMapping(z)||!z.sample||z.sample->frameCount()<2)continue;
        for (const auto& fade : z.controllerFades)
            if (fade.number >= 0) crossfadeControllers.set(static_cast<std::size_t>(fade.number));
        const auto event=events[static_cast<std::size_t>(z.folder)];
        auto& notes=eventZones[static_cast<std::size_t>(event)];
        for(int note=z.low;note<=z.high;++note)notes[static_cast<std::size_t>(note)].push_back(static_cast<std::uint16_t>(i));
    }
    // Assign an octave of alternate input keys only to unused pitches.
    // Any mapped musical range (even missing media) and any authored
    // keyswitch domain takes precedence. Never change an authored pitch.
    std::bitset<12> musical;
    GroupMask playableGroups;
    for(const auto& z:zones){
        if(z.folder>=0&&z.folder<maxGroups&&z.sample&&validMapping(z))
            playableGroups.set(static_cast<std::size_t>(z.folder));
        for(int note=std::max(0,z.low);note<=std::min(11,z.high);++note)
            musical.set(static_cast<std::size_t>(note));
    }
    for(int ch=0;ch<16;++ch){
        auto& aliases=switchAliases[static_cast<std::size_t>(ch)];
        aliases.fill(-1);
        std::bitset<128> assigned;
        for(const auto& g:groups){
            if(!validGroup(g)||g.trigger!=GroupTrigger::keyswitch||g.releaseTrigger||g.mute
                ||g.extraCcCount||!playableGroups.test(static_cast<std::size_t>(g.id))
                ||(g.channel&&g.channel!=ch+1)||assigned.test(static_cast<std::size_t>(g.key)))continue;
            if(g.key<12){assigned.set(static_cast<std::size_t>(g.key));continue;}
            for(int low=0;low<12;++low){
                if(musical.test(static_cast<std::size_t>(low))||switchChannels[static_cast<std::size_t>(low)]
                    ||aliases[static_cast<std::size_t>(low)]>=0)continue;
                aliases[static_cast<std::size_t>(low)]=g.key;
                assigned.set(static_cast<std::size_t>(g.key));
                break;
            }
        }
    }
    indexed=true;
}
const Group* Engine::groupFor (int id) const noexcept
{
    if (id < 0 || id >= maxGroups) return nullptr;
    const auto index=static_cast<std::size_t>(id);
    if (!bank || !bank->indexed) return groupLookup[index];
    const auto position=bank->groupPositions[index];
    return position<0?nullptr:&bank->groups[static_cast<std::size_t>(position)];
}
bool Engine::audible (int id) const noexcept
{
    const auto* g = groupFor (id);
    return g ? ! g->mute && (! anySolo || g->solo) : ! anySolo;
}
bool Engine::groupMatches (const Group& g, int channel, bool deferPianoPedals, bool noteOverlap) const noexcept
{
    if (g.channel && g.channel != channel + 1) return false;
    if(g.noteOverlap>=0&&g.noteOverlap!=int(noteOverlap))return false;
    const auto& c = channels[static_cast<std::size_t> (channel)];
    const auto gateValue=[&](int controller,int initial){
        const auto i=static_cast<std::size_t>(controller);
        return initial>=0&&!c.received.test(i)?initial:int(c.cc[i]);
    };
    for(int i=0;i<g.extraCcCount;++i){
        const auto& cc=g.extraCc[static_cast<std::size_t>(i)];
        if(deferPianoPedals&&(cc.controller==64||cc.controller==67))continue;
        const auto value=gateValue(cc.controller,cc.initial);
        if(value<cc.low||value>cc.high)return false;
    }
    if (g.trigger == GroupTrigger::keyswitch)
    {
        int key = c.selectedKey;
        if (key < 0 && g.switchDefault != -2) key = g.switchDefault;
        if (key < 0 && g.switchDefault == -2) for (const auto& first : bank->groups)
            if (first.trigger == GroupTrigger::keyswitch && (! first.channel || first.channel == channel + 1)) { key = first.key; break; }
        return key >= g.key && key <= std::max(g.key,g.keyHigh);
    }
    return g.trigger != GroupTrigger::controller
        || (deferPianoPedals && (g.controller==64||g.controller==67))
        || (gateValue(g.controller,g.ccInitial)>=g.ccLow&&gateValue(g.controller,g.ccInitial)<=g.ccHigh);
}

bool Engine::hybridSwitchMatches(int note, int channel) const noexcept
{
    if (note < 0) return true;
    if (!bank || channel < 0 || channel >= 16) return false;
    for (const auto& g : bank->groups)
        if (g.trigger == GroupTrigger::keyswitch && !g.releaseTrigger && audible(g.id)
            && note >= g.key && note <= std::max(g.key, g.keyHigh)
            && groupMatches(g, channel)) return true;
    return false;
}
bool Engine::pianoReleasePedalsMatch (const Group& g, int channel) const noexcept
{
    const auto& c=channels[static_cast<std::size_t>(channel)];
    const auto match=[&](int cc,int low,int high,int initial)
    {
        if(cc!=64&&cc!=67)return true;
        const auto i=static_cast<std::size_t>(cc);
        const auto value=initial>=0&&!c.received.test(i)?initial:int(c.cc[i]);
        return value>=low&&value<=high;
    };
    if(g.trigger==GroupTrigger::controller&&!match(g.controller,g.ccLow,g.ccHigh,g.ccInitial))return false;
    for(int i=0;i<g.extraCcCount;++i){
        const auto& cc=g.extraCc[static_cast<std::size_t>(i)];
        if(!match(cc.controller,cc.low,cc.high,cc.initial))return false;
    }
    return true;
}
GroupMask Engine::matchingLiveLayers (int channel, const GroupMask& candidates) const noexcept
{
    GroupMask matches;
    if(!bank->indexed||candidates.none())return matches;
    for(const auto& g:bank->groups){
        if(!validGroup(g)||g.trigger!=GroupTrigger::controller||g.releaseTrigger)continue;
        const auto id=static_cast<std::size_t>(g.id);
        if(candidates.test(id)&&audible(g.id)&&groupMatches(g,channel))matches.set(id);
    }
    return matches;
}

void Engine::updateLiveLayers (int channel, const GroupMask& before, const GroupMask& after) noexcept
{
    const auto disabled=before&~after;
    const auto enabled=after&~before;
    if(disabled.none()&&enabled.none())return;
    if(disabled.any()){
        for(auto& v:voices){
            if(!v.sample||v.source!=0||v.channel!=channel||v.oneShot||!v.down
                ||v.folder<0||v.folder>=maxGroups||!disabled.test(static_cast<std::size_t>(v.folder)))continue;
            v.down=false;
            release(v);
            // At most a five-millisecond transition; never prolong a release.
            v.shapedReleaseFrames=0;
            v.releaseStep=std::max(v.releaseStep,float(v.level/std::max(1.0,outputRate*.005)));
        }
    }
    if(enabled.none())return;
    // Only real held MIDI notes can introduce new layers. The immutable
    // attack index bounds the search to relevant pitches. Limit new voice
    // starts per CC event to the current voice budget; under saturation
    // later candidates are not queued or silently replayed.
    int budget=settings.polyphony;
    const auto& notes=bank->eventZones[static_cast<std::size_t>(ZoneEvent::attack)];
    for(int note=0;note<128&&budget>0;++note){
        const auto& strike=(*held)[0][static_cast<std::size_t>(channel)][static_cast<std::size_t>(note)];
        if(!strike.velocity||strike.keyReleased)continue;
        for(auto i:notes[static_cast<std::size_t>(note)]){
            const auto& z=bank->zones[i];
            if(!enabled.test(static_cast<std::size_t>(z.folder))
                ||strike.velocity<z.soft||strike.velocity>z.hard)continue;
            trigger(z,0,channel,note,strike.velocity,false,-1,-1,false,false,-1,true);
            if(--budget==0)break;
        }
    }
}

bool Engine::controlNote (int channel, int note, bool on) noexcept
{
    if (bank->indexed)
    {
        const auto consumed=(bank->switchChannels[static_cast<std::size_t>(note)] & (1u<<channel)) != 0;
        if(consumed){
            if(on)channels[static_cast<std::size_t>(channel)].selectedKey=note;
            return true;
        }
        if(note<12){
            const int alias=bank->switchAliases[static_cast<std::size_t>(channel)][static_cast<std::size_t>(note)];
            if(alias>=0){
                if(on)channels[static_cast<std::size_t>(channel)].selectedKey=alias;
                return true;
            }
        }
        return false;
    }
    for (const auto& g : bank->groups)
        if (validGroup(g) && g.trigger == GroupTrigger::keyswitch && note >= (g.switchLow<0?g.key:g.switchLow) && note <= (g.switchHigh<0?std::max(g.key,g.keyHigh):g.switchHigh) && (! g.channel || g.channel == channel + 1))
        {
            if (on) channels[static_cast<std::size_t> (channel)].selectedKey = note;
            return true;
        }
    return false;
}

std::int64_t minimumOffsetStart(const Zone& zone) noexcept
{
    return std::int64_t(zone.start)+std::min(0,zone.offsetDepth)+std::min(0,zone.randomOffsetDepth)+std::min(0,zone.sourceOffsetDepth);
}
std::int64_t maximumOffsetStart(const Zone& zone) noexcept
{
    return std::int64_t(zone.start)+std::max(0,zone.offsetDepth)+std::max(0,zone.randomOffsetDepth)+std::max(0,zone.sourceOffsetDepth);
}
bool validStartRange (const Zone& zone) noexcept
{
    if (zone.offsetController < -1 || (zone.offsetController > 127 && zone.offsetController != 131)
        || (zone.offsetController < 0 && zone.offsetDepth != 0)
        || zone.offsetDefault < 0 || zone.offsetDefault > 127
        || zone.sourceOffsetDefault < 0 || zone.sourceOffsetDefault > 127) return false;
    if (zone.offsetController < 0 && zone.randomOffsetDepth == 0 && zone.sourceOffsetDepth == 0) return true;
    const auto low = minimumOffsetStart(zone);
    const auto high = maximumOffsetStart(zone);
    if (low < 0 || high >= std::numeric_limits<int>::max()
        || (zone.end && high >= zone.end) || (zone.loop && high >= zone.loopEnd)) return false;
    if (! zone.sample) return true;
    return high < zone.sample->frameCount()
        && (! zone.sample->stream || std::uint64_t(high) < zone.sample->left.size());
}

namespace
{
float pianoTailAmplitude (float volume)
{
    return volume < 1.f ? 0.f : amplitude (-15.f * (1.f - volume / 127.f));
}

float shapedLevel (float start, float end, double progress, float shape) noexcept
{
    const auto time = static_cast<float> (std::min (progress, 1.0));
    if (shape < 0) return std::lerp (end, start, std::pow (1.0f - time, 1.0f - shape));
    return std::lerp (start, end, shape > 0 ? std::pow (time, 1.0f + shape) : time);
}
}

// Optional physical continuation must be wholly disjoint from the attack.
static bool validSplit(const Zone& z,int frames) noexcept
{
    if(z.splitStart==0&&z.splitEnd==0)return true;
    return z.loop&&!z.oneShot&&z.start>=0&&z.end>z.start&&z.end<=frames
        &&z.splitStart>=0&&z.splitEnd>z.splitStart&&z.splitEnd<=frames
        &&(z.splitStart>=z.end||z.splitEnd<=z.start)
        &&z.loopStart>=z.splitStart&&z.loopEnd<=z.splitEnd&&std::int64_t(z.loopEnd)-z.loopStart>=2
        &&z.offsetController<0&&z.randomOffsetDepth==0&&z.sourceOffsetDepth==0;
}
bool validMapping (const Zone& z) noexcept
{
    const auto shapeValid = [] (float x) { return std::isfinite (x) && std::abs (x) <= 25.f; };
    if (! std::isfinite (z.sfz.pianoCrossfadeDepth) || z.sfz.pianoCrossfadeDepth < 0
        || z.sfz.pianoCrossfadeDepth > 2 || (! z.sfz.pianoControls && (z.sfz.pianoReleaseSample || z.sfz.pianoCrossfadeDepth != 0))
        || (! z.sfz.enabled && z.sfz.pianoControls)) return false;
    if (! shapeValid (z.sfz.shape.attack) || ! shapeValid (z.sfz.shape.decay)
        || ! shapeValid (z.sfz.shape.release) || (! z.sfz.enabled && z.sfz.shape.active())) return false;
    if(!std::all_of(z.sfz.releaseDecay.begin(),z.sfz.releaseDecay.end(),[](float v){return std::isfinite(v)&&v>=0&&v<=200;}))return false;
    if(z.reverse&&(z.loop||z.splitEnd||z.end<=z.start||z.offsetController>=0||z.randomOffsetDepth||z.sourceOffsetDepth))return false;
    if(z.pingPong&&(!z.loop||z.reverse||z.oneShot||z.splitEnd||z.loopCrossfade!=0))return false;
    return validSplit(z,z.sample?z.sample->frameCount():std::numeric_limits<int>::max()) && validStartRange(z) && z.root >= 0 && z.root <= 127 && z.low >= 0 && z.low <= z.high && z.high <= 127
        && z.soft >= 1 && z.soft <= z.hard && z.hard <= 127 && z.group >= 0 && z.group <= maxSequences
        && ((z.sequenceLength==0&&z.sequencePosition==0)||(z.group>0&&z.sequenceLength>=2&&z.sequenceLength<=100&&z.sequencePosition>=1&&z.sequencePosition<=z.sequenceLength))
        && z.folder >= 0 && z.folder < maxGroups && z.loopCrossfade >= -1 && z.loopCrossfade <= 1000000
        && std::ranges::all_of(z.controllerFades, &ControllerCrossfade::valid)
        && z.fadeIn >= 0 && z.fadeIn <= 127 && z.fadeOut >= 0 && z.fadeOut <= 127
        && std::isfinite(z.randomLow)&&std::isfinite(z.randomHigh)&&z.randomLow>=0&&z.randomHigh<=1&&z.randomLow<=z.randomHigh
        && (!z.silentTrigger||z.chokeGroup>0)
        && z.chokeGroup>=0&&z.offBy>=0&&std::isfinite(z.chokeSeconds)&&z.chokeSeconds>=0&&z.chokeSeconds<=100
        && (! z.sfz.enabled || (validMod(z.sfz.mod) && validTimbre(z.sfz.timbre) && (!z.sfz.timbre.active()||z.sfz.mod.active) && z.sfz.sourcePolyGroup>=0&&z.sfz.sourcePolyphony>=0&&z.sfz.sourcePolyphony<=maxVoices&&z.sfz.sourceNotePolyphony>=0&&z.sfz.sourceNotePolyphony<=maxVoices && (!z.sfz.sourcePolyphony||z.sfz.sourcePolyGroup>0) && z.sfz.bendUpCents>=0&&z.sfz.bendUpCents<=2400&&z.sfz.bendDownCents>=-2400&&z.sfz.bendDownCents<=0 && std::isfinite(z.sfz.sourceGainDb)&&z.sfz.sourceGainDb>=0&&z.sfz.sourceGainDb<=48 && std::isfinite (z.sfz.attack) && z.sfz.attack >= 0 && z.sfz.attack <= 100
            && std::isfinite (z.sfz.decay) && z.sfz.decay >= 0 && z.sfz.decay <= (z.sfz.shape.active() ? 150.f : 100.f)
            && std::isfinite (z.sfz.sustain) && z.sfz.sustain >= 0 && z.sfz.sustain <= 1
            && std::isfinite (z.sfz.release) && z.sfz.release >= 0 && z.sfz.release <= 100
            && (!z.sfz.cc1GainEnabled || (z.sfz.cc1Default>=0 && z.sfz.cc1Default<=127
                && std::all_of(z.sfz.cc1Gain.begin(),z.sfz.cc1Gain.end(),[](float v){return std::isfinite(v)&&v>=0&&v<=16;})))
            && std::isfinite(z.sfz.cc1SmoothMs)&&z.sfz.cc1SmoothMs>=0&&z.sfz.cc1SmoothMs<=10000
            && (!z.sfz.cc21ReleaseEnabled||(z.sfz.cc21Default>=0&&z.sfz.cc21Default<=127
                && std::all_of(z.sfz.cc21ReleaseSeconds.begin(),z.sfz.cc21ReleaseSeconds.end(),[](float v){return std::isfinite(v)&&v>=0&&v<=100;})))
            && std::isfinite(z.sfz.hold) && z.sfz.hold>=0 && z.sfz.hold<=100
            && std::isfinite(z.sfz.lowpassHz) && (z.sfz.lowpassHz==0 || (z.sfz.lowpassHz>=20 && z.sfz.lowpassHz<=20000))
            && std::isfinite (z.sfz.velocityTrack) && z.sfz.velocityTrack >= -100 && z.sfz.velocityTrack <= 100
            && std::isfinite (z.sfz.pan) && z.sfz.pan >= -100 && z.sfz.pan <= 100
            && z.sfz.transpose >= -60 && z.sfz.transpose <= 60 && z.sfz.keyTrack >= 0 && z.sfz.keyTrack <= 200
            && z.sfz.fadeInLow >= 0 && z.sfz.fadeInHigh >= z.sfz.fadeInLow && z.sfz.fadeInHigh <= 127
            && z.sfz.fadeOutLow >= 0 && z.sfz.fadeOutHigh >= z.sfz.fadeOutLow && z.sfz.fadeOutHigh <= 127));
}

bool validLoop (const Zone& z, int frames) noexcept
{
    if(z.splitStart||z.splitEnd)return validSplit(z,frames);
    return z.start>=0 && z.start<z.loopEnd && z.loopStart >= 0 && z.loopEnd >= 2 && z.loopEnd <= (z.end > 0 ? std::min (z.end, frames) : frames) && z.loopStart <= z.loopEnd - 2;
}

void Engine::prepare (double rate) noexcept
{
    outputRate = rate > 0 ? rate : 44100;
    publishedRate.store(outputRate, std::memory_order_relaxed);
    revision = 0;
    eqHz = eqDb = eqQ = 0;
    instrumentEqEnabled = false;
    offsetRng = 0x9e3779b9u; gateRng = 0x85ebca6bu;
    panic();
    publishMeters();
}

void Engine::use (const Bank& next) noexcept
{
    if (next.zones.size() > maxZones) { panic(); bank = nullptr; return; }
    // Changing an opt-in event policy invalidates held release snapshots.
    // Keep MIDI controller state, but clear old voices and held notes.
    const auto special=[](PedalMode mode){return mode==PedalMode::piano||mode==PedalMode::liveLayers;};
    const bool eventPolicyChanged=settings.pedalMode!=next.settings.pedalMode
        &&(special(settings.pedalMode)||special(next.settings.pedalMode));
    if (revision != next.sampleRevision || eventPolicyChanged)
    {
        for (auto& voice : voices) voice = {};
        for (auto& source : *held) for (auto& channel : source) channel.fill ({});
        roundRobin.fill (0);
        revision = next.sampleRevision;
    }
    bank = &next;
    const auto previousWheelDepth = settings.modWheelDepthDb;
    settings = next.settings;
    settings.polyphony=std::clamp(settings.polyphony,1,maxVoices);
    const auto knob = [] (float value, float fallback) { return std::isfinite (value) ? std::clamp (value, 0.f, 127.f) : fallback; };
    settings.pianoReleaseVolume = knob (settings.pianoReleaseVolume, 127.f);
    settings.pianoReleaseDecay = knob (settings.pianoReleaseDecay, 44.f);
    settings.pianoCrossfade = knob (settings.pianoCrossfade, 63.5f);
    settings.pianoDynamicRange = knob (settings.pianoDynamicRange, 63.5f);
    settings.velocityVolumeAmount = std::isfinite(settings.velocityVolumeAmount)
        ? std::clamp(settings.velocityVolumeAmount, 0.f, 100.f) : 100.f;
    settings.modWheelDepthDb = std::isfinite(settings.modWheelDepthDb)
        ? std::clamp(settings.modWheelDepthDb, 0.f, Settings::maxModWheelDepthDb) : 0.f;
    if (settings.modWheelDepthDb > 0.f && settings.modWheelDepthDb != previousWheelDepth)
        for (std::size_t value=0; value<modWheelAmplitude.size(); ++value)
            modWheelAmplitude[value] = amplitude(-settings.modWheelDepthDb * (1.f - float(value)/127.f));
    if (settings.modWheelDepthDb == 0.f && previousWheelDepth != 0.f)
        for (auto& channel : channels) channel.modWheelGain = 1.f;
    anySolo = next.hasSoloGroup;
    // Native CC fades own an assigned wheel at instrument scope, so the
    // legacy vibrato cannot wobble any of the layers in the same blend.
    cc1UsedForFade = next.indexed ? next.crossfadeControllers.test(1)
        : std::ranges::any_of(next.zones, [](const Zone& z) {
            return z.sample && z.sample->frameCount() >= 2 && validMapping(z)
                && std::ranges::any_of(z.controllerFades, [](const ControllerCrossfade& f) { return f.number == 1; });
        });
    if (!next.indexed)
    {
        groupLookup.fill(nullptr);anySolo=false;
        for(const auto& g:next.groups)if(validGroup(g))
        {groupLookup[static_cast<std::size_t>(g.id)]=&g;anySolo|=g.solo;}
    }
    instrumentGain = amplitude (settings.gainDb);
    const auto boundedEq = [](float x, float fallback, float lo, float hi)
    { return std::isfinite(x) ? std::clamp(x, lo, hi) : fallback; };
    const auto f = boundedEq(settings.eqHz, 1000.f, 20.f, 18000.f);
    const auto g = boundedEq(settings.eqDb, 0.f, -18.f, 18.f);
    const auto q = boundedEq(settings.eqQ, 1.f, .2f, 10.f);
    if (f != eqHz || g != eqDb || q != eqQ)
    {
        eqHz = f; eqDb = g; eqQ = q;
        instrumentEqEnabled = g != 0.f;
        const auto c = studio::fx::Biquad::make(g != 0.f ? 1 : 0, f, g, q,
                                               std::clamp(outputRate, 8000., 384000.));
        for (auto& band : instrumentEq)
        {
            band.c = c;
            if (!instrumentEqEnabled) band.z1 = band.z2 = 0.;
        }
    }
    for (auto& voice : voices) if (voice.sample && controlNote (voice.channel, voice.note, false))
    { voice.down = false; release (voice); (*held)[static_cast<std::size_t> (voice.source)][static_cast<std::size_t> (voice.channel)][static_cast<std::size_t> (voice.note)] = {}; }
    for (auto& voice : voices) if (voice.sample && ! voice.muted && ! audible (voice.folder)) { voice.muted = true; release (voice); voice.shapedReleaseFrames = 0; voice.releaseStep = voice.level / 32; }
    // Inactive slots are already empty. Avoid repeatedly zeroing their
    // large modulation/region state on every audio block.
    for (int i = settings.polyphony; i < maxVoices; ++i)
        if (auto& voice = voices[static_cast<std::size_t> (i)]; voice.sample)
            voice = {};
}

void Engine::panic() noexcept
{
    for (auto& source : *held) for (auto& channel : source) channel.fill ({});
    voices.fill ({});
    for (auto& band : instrumentEq) band.z1 = band.z2 = 0.;
    channels.fill ({});
    roundRobin.fill (0);
    vibratoPhase = 0;
    renderedSeconds = 0;
}

float Engine::modulationValue(const ModRoute& r,const Voice& v,const Channel& c) const noexcept
{
    if(r.source==140)return r.depth*float(v.keyDelta);
    int value=r.initial;
    if(r.source==131)value=v.strikeVelocity;
    else if(r.source==129)value=int(std::lround(c.pressure*127));
    else if(r.source==130)value=c.polyPressure[static_cast<std::size_t>(v.note)];
    else if(c.received.test(static_cast<std::size_t>(r.source)))value=c.cc[static_cast<std::size_t>(r.source)];
    const auto result = modCurve (r, value);
    if (r.source == 131 && (r.target == modVolume || r.target == modAmplitude))
    {
        const auto authored = v.sfz.pianoControls && r.target == modVolume
            ? result * std::lerp (.67f, 1.33f, settings.pianoDynamicRange / 127.f) : result;
        return authored * (settings.velocityVolumeAmount * .01f);
    }
    return result;
}

void Engine::release (Voice& voice) noexcept
{
    if (voice.stage == Voice::release) return;
    voice.stage = Voice::release;
    double programmed=voice.sfz.enabled?voice.sfz.release:settings.release;
    if(voice.sfz.enabled&&voice.sfz.cc21ReleaseEnabled){
        const auto& state=channels[static_cast<std::size_t>(voice.channel)];
        const int cc=voice.source==0&&state.releaseReceived?state.cc[21]:voice.sfz.cc21Default;
        programmed=voice.sfz.cc21ReleaseSeconds[static_cast<std::size_t>(cc)];
    }
    if(voice.sfz.enabled&&voice.sfz.mod.active){
        const Channel previewChannel;
        const auto& state=voice.source==0?channels[static_cast<std::size_t>(voice.channel)]:previewChannel;
        programmed+=voice.sfz.mod.base[modRelease];
        for(int i=0;i<voice.sfz.mod.count;++i){const auto& r=voice.sfz.mod.routes[i];if(r.target==modRelease)programmed+=modulationValue(r,voice,state);}
        programmed=std::clamp(programmed,0.,100.);
        for(int i=0;i<modEnvelopes;++i)voice.modEgState[i].keyOff(voice.sfz.mod.egs[i]);
    }
    // A very short source envelope can click on a nonzero waveform.
    // Preserve longer releases and keyboard/percussion behavior.
    if (voice.sfz.pianoControls && ! voice.sfz.pianoReleaseSample)
        programmed = std::max (0., programmed + voice.sfz.pianoCrossfadeDepth * (settings.pianoCrossfade / 63.5f - 1.f));
    const double duration=voice.orchestral?std::max(.005,programmed):programmed;
    const double frames = std::max (1.0, duration * outputRate);
    voice.releaseStep = static_cast<float> (voice.level / frames);
    if (voice.sfz.enabled && voice.sfz.shape.release != 0)
    {
        voice.shapedReleaseFrames = frames;
        voice.envelopeFrame = 0;
        voice.releaseStart = voice.level;
    }
    if(voice.sfz.enabled&&voice.sfz.sustainLoop&&voice.loop){
        // Turning off a blended sustain loop can abruptly replace the
        // blended waveform with the unblended recording. Bridge that
        // discontinuity, then continue the original physical tail.
        if(voice.orchestral&&!voice.splitEnd&&voice.blend>0&&voice.position>=voice.loopEnd-voice.blend){
            voice.exitL=voice.lastOutputL;voice.exitR=voice.lastOutputR;
            voice.exitTotal=voice.exitFrames=std::max(1,int(outputRate*.003));
        }
        voice.loop=false;
    }
}

void Engine::trigger (const Zone& zone, int source, int channel, int note, int velocity, bool releasing, int firstOverride, int endOverride, bool direct, bool legato, float inheritedReleaseGain, bool liveLayerStart, double releaseAge) noexcept
{
    if (! zone.sample || !validSplit(zone,zone.sample->frameCount()) || !validStartRange(zone) || zone.sample->frameCount() < 2 || zone.start < 0 || zone.start >= zone.sample->frameCount()
        || zone.end < 0 || (zone.end && (zone.end <= zone.start || zone.end > zone.sample->frameCount()))) return;
    if (zone.sfz.pianoReleaseSample && settings.pianoReleaseVolume < 1.f) return;
    // The choke prepass already released matching voices. A silent event
    // must not allocate a voice or consume a source voice quota.
    if(zone.silentTrigger&&!direct)return;
    // Source-group limits are independent of the native articulation folders,
    // sequence IDs and choke IDs. Apply a bounded short fade to the oldest
    // matching live voice, leaving unrelated channels/groups and natural
    // note-off tails alone. Release-trigger cohorts have their own quota
    // so triggering a recorded tail does not silence its incoming attack.
    // These policies approximate vendor voice stealing; the global pool
    // remains a hard ceiling and can still steal a tail when exhausted.
    if(zone.sfz.enabled&&!direct&&(zone.sfz.sourcePolyphony||zone.sfz.sourceNotePolyphony)){
        const auto enforce=[&](int limit,bool sameNote){
            if(!limit)return;
            for(int pass=0;pass<settings.polyphony;++pass){
                int count=0;Voice* oldest=nullptr;
                for(int i=0;i<settings.polyphony;++i){
                    auto& v=voices[static_cast<std::size_t>(i)];
                    if(!v.sample||v.stage==Voice::release||v.source!=source||v.channel!=channel
                        ||v.sourceReleaseTrigger!=releasing||!v.sfz.enabled||v.sfz.sourcePolyGroup!=zone.sfz.sourcePolyGroup
                        ||(sameNote&&v.note!=note))continue;
                    ++count;if(!oldest||v.age<oldest->age)oldest=&v;
                }
                if(count<limit||!oldest)break;
                oldest->down=false;release(*oldest);
                oldest->shapedReleaseFrames=0;
                oldest->releaseStep=std::max(oldest->releaseStep,float(oldest->level/std::max(1.0,outputRate*.005)));
            }
        };
        enforce(zone.sfz.sourceNotePolyphony,true);
        enforce(zone.sfz.sourcePolyphony,false);
    }
    Voice* voice = nullptr;
    for (int i = 0; i < settings.polyphony; ++i)
    {
        auto& candidate = voices[static_cast<std::size_t> (i)];
        if (candidate.sample == nullptr)
        {
            voice = &candidate;
            break;
        }
        if (voice == nullptr || (candidate.stage == Voice::release && voice->stage != Voice::release)
            || ((candidate.stage == Voice::release) == (voice->stage == Voice::release) && candidate.age < voice->age))
            voice = &candidate;
    }

    if (voice->sample != nullptr) stolenVoices.fetch_add (1, std::memory_order_relaxed);
    *voice = {};
    voice->sample = zone.sample.get();
    const int frames = zone.sample->frameCount();
    int startFrame = zone.start;
    if (! direct && zone.offsetController >= 0)
    {
        const auto& state = channels[static_cast<std::size_t>(channel)];
        const auto cc = static_cast<std::size_t>(zone.offsetController);
        const int value = zone.offsetController==131 ? velocity : (source == 0 && state.received.test(cc) ? state.cc[cc] : zone.offsetDefault);
        startFrame += static_cast<int>(std::int64_t(zone.offsetDepth) * value / 127);
    }
    if (!direct && zone.randomOffsetDepth != 0)
    {
        // Bounded, allocation-free per-voice random draw; a repeatable seed
        // keeps a fresh render reproducible. Never index the MIDI CC array.
        offsetRng ^= offsetRng << 13; offsetRng ^= offsetRng >> 17; offsetRng ^= offsetRng << 5;
        startFrame += static_cast<int>(std::int64_t(zone.randomOffsetDepth) * offsetRng / 4294967295LL);
    }
    if (!direct && zone.sourceOffsetDepth != 0)
    {
        const int value=settings.sourceOffsetOverride<0?zone.sourceOffsetDefault:std::clamp(settings.sourceOffsetOverride,0,127);
        startFrame += static_cast<int>(std::int64_t(zone.sourceOffsetDepth)*value/127);
    }
    voice->position = startFrame;
    voice->end = zone.end > 0 ? std::clamp (zone.end, zone.start + 1, frames) : frames;
    voice->reverse=zone.reverse;voice->reverseStart=zone.start;voice->pingPong=zone.pingPong;voice->pingBackward=false;
    voice->splitStart=zone.splitStart;voice->splitEnd=zone.splitEnd;
    voice->channel = channel;
    voice->note = note;
    voice->source = source;
    voice->down = ! releasing;
    voice->age = ++age;
    voice->sfz = zone.sfz;
    voice->sourceReleaseTrigger=releasing;
    voice->orchestral=source==0&&zone.sfz.enabled&&settings.pedalMode==PedalMode::legato;
    if(const auto* g=groupFor(zone.folder)){
        voice->authoredLegato=voice->orchestral&&g->trigger==GroupTrigger::controller&&g->controller==64&&(g->ccHigh<=64||g->ccLow>=65);
        for(int i=0;i<g->extraCcCount;++i){const auto& cc=g->extraCc[i];if(voice->orchestral&&cc.controller==64&&(cc.high<=64||cc.low>=65))voice->authoredLegato=true;}
    }
    voice->strikeVelocity=velocity;
    voice->keyDelta=source==0&&!releasing&&!direct?channels[static_cast<std::size_t>(channel)].keyDelta:0;
    if(zone.sfz.enabled&&zone.sfz.mod.active){
        const Channel previewChannel;
        const auto& state=source==0?channels[static_cast<std::size_t>(channel)]:previewChannel;
        const auto& p=zone.sfz.mod;
        voice->modValues=p.base;
        for(int i=0;i<p.count;++i){const auto& r=p.routes[i];const float value=modulationValue(r,*voice,state);voice->modCurrent[i]=value;voice->modValues[r.target]+=value;}
        voice->sfz.attack=std::clamp(voice->sfz.attack+voice->modValues[modAttack],0.f,100.f);
        voice->sfz.decay=std::clamp(voice->sfz.decay+voice->modValues[modDecay],0.f,voice->sfz.shape.active()?150.f:100.f);
        voice->sfz.sustain=std::clamp(voice->sfz.sustain+voice->modValues[modSustain]*.01f,0.f,1.f);
        for(int i=0;i<modLfos;++i)voice->modLfoState[i].reset(p.lfos[i],std::uint32_t(voice->age*2654435761u+unsigned(i)+1));
        for(int i=0;i<modEnvelopes;++i)voice->modEgState[i].reset(std::clamp(voice->modValues[egParam(i,4)],-1.f,1.f));
    }
    if (voice->sfz.pianoReleaseSample)
    {
        voice->sfz.attack = std::max (0.f, voice->sfz.attack
            + voice->sfz.pianoCrossfadeDepth * (settings.pianoCrossfade / 63.5f - 1.f));
        if (settings.pianoDecayAvailable)
        {
            const auto control = static_cast<std::size_t> (settings.pianoReleaseDecay);
            const auto next = std::min (control + 1, std::size_t { 127 });
            const auto duration = std::lerp (settings.pianoDecayTimes[control], settings.pianoDecayTimes[next],
                                             settings.pianoReleaseDecay - static_cast<float> (control));
            voice->sfz.decay = std::clamp (voice->sfz.decay + duration - settings.pianoDecayTimes[44], 0.f, 100.f);
        }
        voice->pianoTailGain = pianoTailAmplitude (settings.pianoReleaseVolume);
    }
    if(zone.sfz.enabled&&zone.sfz.cc1GainEnabled){
        const auto& state=channels[static_cast<std::size_t>(channel)];
        const auto cc=source==0&&state.modulationReceived?state.cc[1]:zone.sfz.cc1Default;
        voice->controllerGain=zone.sfz.cc1Gain[static_cast<std::size_t>(cc)];
    }
    if (!direct && std::ranges::any_of(zone.controllerFades, [](const auto& fade) { return fade.number >= 0; }))
    {
        voice->controllerFades = zone.controllerFades;
        voice->controllerFadesActive = true;
        voice->controllerFadeGain = stackedFadeGain(voice->controllerFades, channels[static_cast<std::size_t>(channel)].cc);
    }
    voice->holdFrames=zone.sfz.enabled?zone.sfz.hold*outputRate:0;
    float velocityGain = static_cast<float> (velocity) / 127;
    if (zone.sfz.enabled)
    {
        const float track = zone.sfz.velocityTrack / 100.0f;
        const float scaled = track < 0 ? 1.0f - velocityGain : velocityGain;
        velocityGain = 1.0f - std::abs (track) + std::abs (track) * scaled * scaled;
    }
    // Only the strike gain changes. Velocity range/fade weights stay independent.
    if (settings.velocityVolumeAmount != 100.f)
        velocityGain = std::lerp(1.f, velocityGain, settings.velocityVolumeAmount * .01f);
    voice->velocityGain = amplitude (zone.gainDb + (zone.sfz.enabled?zone.sfz.sourceGainDb:0.f)) * velocityGain * (direct ? 1.0f : velocityWeight (zone, velocity));
    // SFZ rt_decayN: cumulative dB attenuation for elapsed time since
    // this note's attack, not the last note played on the channel.
    // Evaluate only at release trigger; no per-sample work or allocation.
    if(releasing&&zone.sfz.enabled){
        const auto& d=zone.sfz.releaseDecay;
        const auto t=std::max(0.,releaseAge);
        const auto first=std::min(t,double(d[3]));
        const auto second=std::min(std::max(0.,t-first),double(d[4]));
        const auto third=std::max(0.,t-first-second);
        const auto db=std::clamp(first*d[0]+second*d[1]+third*d[2],0.,120.);
        if(db>0)voice->velocityGain*=amplitude(-float(db));
    }
    // A source-authored release CC1 curve always wins. For an unmapped
    // orchestral release sample only, inherit an unambiguous sounding-note
    // CC1 gain at note-off; preserve the recorded tail's own velocity/gain.
    if(releasing&&voice->orchestral){
        if(!voice->sfz.cc1GainEnabled&&inheritedReleaseGain>=0)
            voice->velocityGain*=inheritedReleaseGain;
        voice->sfz.attack=std::max(.003f,voice->sfz.attack);
    }
    voice->folder = zone.folder;
    voice->chokeGroup=zone.chokeGroup;voice->offBy=zone.offBy;voice->chokeSeconds=zone.chokeSeconds;
    const auto trackedNote = (note - zone.root) * (zone.sfz.enabled ? zone.sfz.keyTrack * 0.01 : 1.0);
    voice->baseStep = zone.sample->rate / outputRate * pitchRatio (trackedNote + zone.cents * 0.01 + (zone.sfz.enabled ? zone.sfz.transpose : 0));
    voice->oneShot = zone.oneShot || releasing;
    voice->loop = ! releasing && ! zone.oneShot && zone.loop && validLoop (zone, zone.sample->frameCount());
    voice->loopStart = zone.loopStart;
    voice->loopEnd = zone.loopEnd;
    voice->blend = std::min (zone.loopCrossfade < 0 ? 64 : zone.loopCrossfade, (zone.loopEnd - zone.loopStart) / 4);
    // Manual legato is an attack approximation, not a sustain latch or
    // monophonic choke. Limit the offset to the actual playable range and
    // avoid skipping across a loop boundary; retain a short anti-click ramp.
    if(legato && !zone.splitEnd && zone.offsetController < 0 && !zone.sourceOffsetDepth && !voice->authoredLegato && !releasing && !voice->oneShot && voice->sfz.enabled){
        auto limit=voice->loop?std::min(voice->end,voice->loopEnd):voice->end;
        if(zone.randomOffsetDepth && zone.sample->stream)
            limit=std::min(limit,static_cast<int>(zone.sample->left.size()));
        const auto available=std::max(0,limit-static_cast<int>(voice->position)-2);
        const auto skip=std::min(available/4,int(std::clamp(zone.sample->rate*.020,0.0,15360.0)));
        voice->position+=skip;
        // Do not accelerate a longer original envelope, or delete the
        // original hold stage. Only the recording offset and anti-click
        // attack floor differ; there is no additional legato gain stage.
        voice->sfz.attack=std::max(.005f,voice->sfz.attack);
    }
    if (firstOverride >= 0 && endOverride > firstOverride && endOverride <= frames)
    { voice->position = firstOverride; voice->reverseStart=firstOverride; voice->end = endOverride; voice->loop = false; voice->oneShot = true; voice->splitStart=voice->splitEnd=0; }
    if(liveLayerStart){
        // Existing output transition ramp fades the newly opened layer
        // in from silence without changing its programmed envelope.
        voice->exitL=voice->exitR=0;
        voice->exitTotal=voice->exitFrames=std::max(1,int(outputRate*.005));
    }
    if (source != 0) voice->previewFrames = static_cast<int> (outputRate * 0.045);
}

void Engine::start (int source, int channel, int note, int velocity) noexcept
{
    if (controlNote (channel, note, true)) return;
    if(source==0){
        auto& c=channels[static_cast<std::size_t>(channel)];
        c.keyDelta=c.lastMusicalNote<0?0:note-c.lastMusicalNote;
        c.lastMusicalNote=note;
        c.polyPressure[static_cast<std::size_t>(note)]=0;
    }
    // Legacy retrigger behavior remains unchanged. In opt-in piano mode,
    // released strikes can continue under the damper pedal. A duplicate
    // note-on without an intervening note-off is still a replacement.
    const bool pianoSustain=source==0&&settings.pedalMode==PedalMode::piano
        &&channels[static_cast<std::size_t>(channel)].pedal;
    for (auto& voice : voices)
        if (voice.sample && voice.source == source && voice.channel == channel && voice.note == note && ! voice.oneShot)
        {
            if(pianoSustain&&!voice.down)
            {
                // Earlier strikes of a vibrating string do not continue
                // indefinitely at full independent amplitude. Native
                // approximation: halve their remaining amplitude per
                // restrike, smoothing over 5 ms. Very quiet old strikes
                // retire instead of filling the entire voice pool.
                if(voice.stage!=Voice::release){
                    voice.pianoTarget*=.5f;
                    if(voice.pianoTarget<.03125f)voice.pianoTarget=0;
                    voice.pianoStep=(voice.pianoGain-voice.pianoTarget)
                        /float(std::max(1.0,outputRate*.005));
                }
                continue;
            }
            voice.down = false;
            release (voice);
        }

    const auto& notes=(*held)[static_cast<std::size_t>(source)][static_cast<std::size_t>(channel)];
    bool noteOverlap=false;
    for(int n=0;n<128;++n)if(n!=note&&notes[static_cast<std::size_t>(n)].velocity&&!notes[static_cast<std::size_t>(n)].keyReleased){noteOverlap=true;break;}
    auto& strike = (*held)[static_cast<std::size_t> (source)][static_cast<std::size_t> (channel)][static_cast<std::size_t> (note)];
    strike = {}; strike.velocity = static_cast<unsigned char> (velocity); strike.started=renderedSeconds;
    const auto enableRelease=[&](const Group& g)
    {
        // Latch non-pedal articulation conditions at strike time. In native
        // piano mode only CC64 and CC67 are evaluated at the release event.
        if (groupMatches(g,channel,source==0&&settings.pedalMode==PedalMode::piano,noteOverlap)
            && audible(g.id)) strike.mask.set(static_cast<std::size_t>(g.id));
    };
    if (bank->indexed)
        for (auto i:bank->releaseGroupPositions) enableRelease(bank->groups[i]);
    else
        for (const auto& g:bank->groups) if (validGroup(g)&&g.releaseTrigger) enableRelease(g);
    const bool legato=source==0&&settings.pedalMode==PedalMode::legato&&channels[static_cast<std::size_t>(channel)].pedal;
    playZones (source, channel, note, velocity, false, strike.mask, legato,-1,false,0,noteOverlap);
}

void Engine::playZones (int source, int channel, int note, int velocity, bool releasing, const GroupMask& mask, bool legato, float inheritedReleaseGain, bool keyOnly, double releaseAge, bool noteOverlap) noexcept
{
    std::array<unsigned, maxSequences + 1> count {}, index {};
    // Cache the articulation decision for each folder during this one event.
    GroupMask checked, enabled;
    // One draw shared by all visits, including the choke prepass.
    gateRng ^= gateRng << 13; gateRng ^= gateRng >> 17; gateRng ^= gateRng << 5;
    const double draw=double(gateRng)/4294967296.0;
    const auto matches = [&](const Zone& z)
    {
        if(draw<z.randomLow||draw>=z.randomHigh)return false;
        if (velocity < z.soft || velocity > z.hard) return false;
        const auto* g = groupFor(z.folder);
        if (g)
        {
            const auto id = static_cast<std::size_t>(g->id);
            if (!checked.test(id))
            {
                checked.set(id);
                enabled.set(id, audible(z.folder)
                    && (releasing ? (mask.test(id)
                        && (source!=0||settings.pedalMode!=PedalMode::piano||pianoReleasePedalsMatch(*g,channel)))
                        : groupMatches(*g, channel,false,noteOverlap)));
            }
            return enabled.test(id);
        }
        return !releasing && audible(z.folder);
    };
    const auto event = releasing ? (keyOnly ? ZoneEvent::keyRelease : ZoneEvent::release) : ZoneEvent::attack;
    const auto visit = [&](const auto& action)
    {
        if (bank->indexed)
        {
            const auto& notes = bank->eventZones[static_cast<std::size_t>(event)];
            for (auto i : notes[static_cast<std::size_t>(note)])
                if (const auto& z = bank->zones[i]; matches(z)) action(z);
        }
        else
        {
            // Direct engine callers may pass a small mutable bank without an index.
            for (const auto& z : bank->zones)
            {
                const auto* g = groupFor(z.folder);
                if (z.sample && z.sample->frameCount() >= 2 && validMapping(z)
                    && note >= z.low && note <= z.high && (g && g->releaseTrigger) == releasing
                    && (!releasing || (g && g->releaseKey == keyOnly)) && matches(z)) action(z);
            }
        }
    };
    bool hasChoke = false;
    visit([&](const Zone& z)
    {
        if (z.group) ++count[static_cast<std::size_t>(z.group)];
        hasChoke |= z.chokeGroup > 0;
    });
    const auto selected = [&](const Zone& z)
    {
        const auto group = static_cast<std::size_t>(z.group);
        return group == 0 || (z.sequenceLength > 0
            ? unsigned(z.sequencePosition - 1) == roundRobin[group] % unsigned(z.sequenceLength)
            : index[group]++ == roundRobin[group] % count[group]);
    };
    // Choke pre-existing voices before triggering any selected layer.
    if (hasChoke) visit([&](const Zone& z)
    {
        if (!selected(z) || z.chokeGroup <= 0) return;
        const auto id = z.chokeGroup;
        for(auto& v:voices){
            if(!v.sample||v.source!=source||v.channel!=channel||v.offBy!=id)continue;
            v.down=false;
            const bool alreadyReleasing=v.stage==Voice::release;
            const float previousStep=v.releaseStep;
            release(v);
            const float chokeStep=float(v.level/std::max(1.0,double(v.chokeSeconds)*outputRate));
            // A timed choke overrides the ordinary note-off envelope.
            // Never prolong an existing release or restart its fade.
            v.shapedReleaseFrames=0;
            v.releaseStep=alreadyReleasing?std::max(previousStep,chokeStep):chokeStep;
        }
    });
    index.fill(0);
    visit([&](const Zone& z)
    {
        if (selected(z))
            trigger(z,source,channel,note,velocity,releasing,-1,-1,false,legato,inheritedReleaseGain,false,releaseAge);
    });

    for (std::size_t group = 1; group < roundRobin.size(); ++group)
        if (count[group] != 0)
            ++roundRobin[group];
}

void Engine::releaseSamples (int source, int channel, int note, bool keyOnly) noexcept
{
    auto& strike = (*held)[static_cast<std::size_t> (source)][static_cast<std::size_t> (channel)][static_cast<std::size_t> (note)];
    if (! strike.velocity || (keyOnly && strike.keyReleased)) return;
    const auto velocity = strike.velocity; const auto mask = strike.mask;
    const double releaseAge=std::max(0.,renderedSeconds-strike.started);
    if(keyOnly)strike.keyReleased=true;else strike = {};
    float inherited=-1;
    if(source==0&&settings.pedalMode==PedalMode::legato){
        bool ambiguous=false;
        for(const auto& v:voices){
            if(!v.sample||v.source!=source||v.channel!=channel||v.note!=note||v.oneShot||v.stage==Voice::release)continue;
            if(!v.sfz.cc1GainEnabled){ambiguous=true;break;}
            if(inherited<0)inherited=v.controllerGain;
            else if(std::abs(inherited-v.controllerGain)>1e-5f){ambiguous=true;break;}
        }
        if(ambiguous)inherited=-1;
    }
    playZones (source, channel, note, velocity, true, mask, false, inherited, keyOnly, releaseAge);
}
void Engine::stop (int source, int channel, int note) noexcept
{
    if (controlNote (channel, note, false)) return;
    auto& strike = (*held)[static_cast<std::size_t> (source)][static_cast<std::size_t> (channel)][static_cast<std::size_t> (note)];
    const bool sustain=source==0
        &&(settings.pedalMode==PedalMode::sustain||settings.pedalMode==PedalMode::piano)
        &&channels[static_cast<std::size_t>(channel)].pedal;
    releaseSamples (source, channel, note, true);
    if (sustain) strike.pending = strike.velocity!=0;
    else releaseSamples (source, channel, note);
    for (auto& voice : voices)
        if (voice.sample && voice.source == source && voice.channel == channel && voice.note == note && ! voice.oneShot)
        {
            voice.down = false;
            if (voice.previewFrames <= 0 && !sustain)
                release (voice);
        }
}

void Engine::preview (int source, int channel, int note, int velocity, int zone, int first, int end) noexcept
{
    if (! bank || source < 0 || source > 3 || channel < 0 || channel > 15 || note > 127 || velocity < 0 || velocity > 127) return;
    if (note < 0)
    {
        for (auto& channelHeld : (*held)[static_cast<std::size_t> (source)]) channelHeld.fill ({});
        for (auto& voice : voices)
            if (voice.source == source)
                voice = {};
        return;
    }
    if (velocity == 0)
    {
        stop (source, channel, note);
        return;
    }
    if (zone < 0)
        start (source, channel, note, velocity);
    else if (static_cast<std::size_t> (zone) < bank->zones.size())
    {
        const auto& selected = bank->zones[static_cast<std::size_t> (zone)];
        if (selected.sample && audible (selected.folder))
            trigger (selected, source, channel, note, velocity, false, first, end, true);
    }
}

void Engine::midi (int status, int data1, int data2, bool sharedLive) noexcept
{
    if (! bank || data1 < 0 || data1 > 127 || data2 < 0 || data2 > 127) return;
    const int channel = status & 15;
    auto& state = channels[static_cast<std::size_t> (channel)];
    switch (status & 0xf0)
    {
        case 0x80: stop (0, channel, data1); break;
        case 0x90:
            if(data2!=0){
                // Only explicitly live input on an entirely omni-switch
                // bank shares the latch. Musical notes, explicit channel
                // maps, and all sequenced MIDI retain independent channels.
                if(sharedLive&&bank->indexed&&bank->shareOmniLiveSwitches
                    &&controlNote(channel,data1,true)){
                    const int key=state.selectedKey;
                    for(auto& c:channels)c.selectedKey=key;
                }else start(0,channel,data1,data2);
            }else stop(0,channel,data1);
            break;
        case 0xa0: state.polyPressure[static_cast<std::size_t>(data1)]=static_cast<unsigned char>(data2); break;
        case 0xd0: state.pressure = static_cast<float> (data1) / 127.0f; break;
        case 0xe0: state.bend = (static_cast<float> (data1 | (data2 << 7)) - 8192) / 8192; break;
        case 0xb0:
        {
            // Explicit instrument mapping owns a controller that would otherwise
            // change channel volume, pedal, or channel mode. Transport panic is separate.
            if ((data1 == 7 || data1 == 11 || data1 == 64 || data1 >= 120)
                && (bank->indexed ? bank->crossfadeControllers.test(static_cast<std::size_t>(data1))
                    : std::ranges::any_of(bank->zones, [data1](const Zone& z) {
                        return std::ranges::any_of(z.controllerFades, [data1](const auto& fade) { return fade.number == data1; });
                    })))
            {
                state.cc[static_cast<std::size_t>(data1)] = static_cast<unsigned char>(data2);
                state.received.set(static_cast<std::size_t>(data1));
                break;
            }
            GroupMask liveCandidates, previousLayers;
            if(settings.pedalMode==PedalMode::liveLayers&&bank->indexed){
                if(data1==121)liveCandidates=bank->liveLayerGroups;
                else if(data1<120&&(!state.received.test(static_cast<std::size_t>(data1))||state.cc[static_cast<std::size_t>(data1)]!=data2))
                    liveCandidates=bank->liveLayerControllers[static_cast<std::size_t>(data1)];
                if(liveCandidates.any())previousLayers=matchingLiveLayers(channel,liveCandidates);
            }
            state.cc[static_cast<std::size_t> (data1)] = static_cast<unsigned char> (data2);
            state.received.set(static_cast<std::size_t>(data1));
            if (data1 == 1)
            {
                state.modulation = static_cast<float>(data2) / 127.0f;
                state.modulationReceived = true;
                // An idle channel should start its next note at the requested level.
                if (settings.modWheelDepthDb > 0.f && std::ranges::none_of(voices,
                    [channel](const Voice& v) { return v.sample && v.source == 0 && v.channel == channel; }))
                    state.modWheelGain = modWheelAmplitude[static_cast<std::size_t>(data2)];
            }
            if(data1==21)state.releaseReceived=true;
            if (data1 == 7) state.volume = static_cast<float> (data2) / 127.0f;
            if (data1 == 11) state.expression = static_cast<float> (data2) / 127.0f;
            if (data1 == 64) state.pedal = data2 >= 64;
            if (data1 == 121)
            {
                const auto wheelGain = state.modWheelGain;
                state = {};
                state.modWheelGain = wheelGain; // Slew back to unity after reset.
            }
            if ((data1 == 64 || data1 == 121) && ! state.pedal)
                for (int n = 0; n < 128; ++n) if ((*held)[0][static_cast<std::size_t> (channel)][static_cast<std::size_t> (n)].pending) releaseSamples (0, channel, n);
            if (data1 == 120 || data1 == 123) (*held)[0][static_cast<std::size_t> (channel)].fill ({});
            if (data1 == 64 || data1 >= 120)
                for (auto& voice : voices)
                {
                    if (! voice.sample || voice.channel != channel || voice.source != 0) continue;
                    if (data1 == 120) voice = {};
                    if (data1 == 123)
                    {
                        voice.oneShot = false;
                        voice.down = false;
                        release (voice);
                    }
                    if ((data1 == 64 || data1 == 121) && ! state.pedal && ! voice.down && ! voice.oneShot)
                    {
                        // A currently held key keeps its damper lifted even
                        // when the sustain pedal rises. Older strikes on that
                        // pitch decay until the held key is released.
                        const auto& strike=(*held)[0][static_cast<std::size_t>(channel)][static_cast<std::size_t>(voice.note)];
                        if(settings.pedalMode!=PedalMode::piano||!strike.velocity||strike.keyReleased)
                            release (voice);
                    }
                }
            if(liveCandidates.any())updateLiveLayers(channel,previousLayers,matchingLiveLayers(channel,liveCandidates));
            break;
        }
        default: break;
    }
}

void Engine::render (float* left, float* right, int frames, bool offline) noexcept
{
    if (!instrumentEqEnabled)
    {
        renderDry(left, right, frames, offline);
        return;
    }
    // Process only the sampler's own mix, not audio already in the host buffer.
    // Fixed scratch storage avoids allocation in the audio callback.
    constexpr int chunk = 256;
    std::array<float, chunk> dryL, dryR;
    for (int offset = 0; offset < frames;)
    {
        const int n = std::min(chunk, frames - offset);
        std::fill_n(dryL.data(), n, 0.f);
        if (right) std::fill_n(dryR.data(), n, 0.f);
        renderDry(dryL.data(), right ? dryR.data() : nullptr, n, offline);
        for (int i = 0; i < n; ++i)
        {
            left[offset + i] += instrumentEq[0].tick(dryL[static_cast<std::size_t>(i)]);
            if (right) right[offset + i] += instrumentEq[1].tick(dryR[static_cast<std::size_t>(i)]);
        }
        offset += n;
    }
}

void Engine::renderDry (float* left, float* right, int frames, bool offline) noexcept
{
    const auto attackStep = static_cast<float> (1 / std::max (1.0, settings.attack * outputRate));
    const auto decayStep = static_cast<float> ((1 - settings.sustain) / std::max (1.0, settings.decay * outputRate));
    const auto phaseStep = 2 * std::numbers::pi * 5 / outputRate;
    const auto basePhase = vibratoPhase;
    const float crossfadeSlew = static_cast<float>(1 - std::exp(-1.0 / (.005 * outputRate)));
    // Budget distinct sounding pitches during pedal-down legato. Do not
    // count multiple sample layers for the same pitch as separate notes.
    // Use the outgoing envelope level so fading notes gradually relinquish
    // their share. This is conservative gain compensation, not a limiter.
    std::array<float,16> overlapTarget{},overlapStart{};
    overlapTarget.fill(1.f);
    // Ordinary sustain and disabled pedal modes have no legato weights.
    // Retain the return-to-unity ramp, but skip building and summing the
    // 2,048-note table unless this bank actually uses legato compensation.
    if(settings.pedalMode==PedalMode::legato){
        std::array<std::array<float,128>,16> noteWeights{};
        for(const auto& v:voices){
            if(!v.sample||v.source!=0||!v.orchestral||v.authoredLegato||v.muted||!channels[static_cast<std::size_t>(v.channel)].pedal)continue;
            auto& weight=noteWeights[static_cast<std::size_t>(v.channel)][static_cast<std::size_t>(v.note)];
            const float estimate=(v.stage==Voice::release||v.oneShot)?v.level:1.f;
            weight=std::max(weight,estimate);
        }
        for(std::size_t ch=0;ch<channels.size();++ch){
            float total=0;
            for(float weight:noteWeights[ch])total+=weight;
            overlapTarget[ch]=1.f/std::max(1.f,total);
        }
    }
    const float overlapStep=1.f/float(std::max(1.0,.005*outputRate));
    for(std::size_t ch=0;ch<channels.size();++ch)
        overlapStart[ch]=channels[ch].overlapGain;
    const auto overlapAt=[&](std::size_t ch,int frame){
        const float start=overlapStart[ch],target=overlapTarget[ch];
        const float movement=overlapStep*float(frame+1);
        return start+std::clamp(target-start,-movement,movement);
    };
    const bool wheelVolumeEnabled = settings.modWheelDepthDb > 0.f;
    const float wheelStep = 1.f/float(std::max(1.0,.008*outputRate));
    std::array<float,16> wheelTarget {};
    if (wheelVolumeEnabled)
        for (std::size_t ch=0; ch<channels.size(); ++ch)
            wheelTarget[ch] = channels[ch].modulationReceived ? modWheelAmplitude[channels[ch].cc[1]] : 1.f;
    const auto wheelGainAt = [&](std::size_t ch,int frame) noexcept {
        const float start=channels[ch].modWheelGain;
        const float movement=wheelStep*float(frame+1);
        return start+std::clamp(wheelTarget[ch]-start,-movement,movement);
    };
    const Channel previewChannel;
    for (int voiceIndex=0;voiceIndex<settings.polyphony;++voiceIndex)
    {
        auto& v=voices[static_cast<std::size_t>(voiceIndex)];
        if (v.sample == nullptr) continue;
        const auto& channel = v.source == 0 ? channels[static_cast<std::size_t> (v.channel)] : previewChannel;
        const double bendRange=v.sfz.enabled&&v.sfz.sourceBend?(channel.bend>=0?v.sfz.bendUpCents:-v.sfz.bendDownCents)*.01:settings.bendRange;
        const double step = v.baseStep * pitchRatio (settings.semitones + channel.bend * bendRange);
        const float wheelVibrato = (cc1UsedForFade || wheelVolumeEnabled) ? 0.f : channel.modulation;
        const float vibrato = v.sfz.enabled ? 0.0f : 0.5f * std::max (wheelVibrato, channel.pressure);
        const float sustainLevel = v.sfz.enabled ? v.sfz.sustain : settings.sustain;
        const auto authoredAttackFrames = std::max (1.0, v.sfz.attack * outputRate);
        const auto voiceAttack = v.sfz.enabled ? static_cast<float> (1 / authoredAttackFrames) : attackStep;
        const auto voiceDecay = v.sfz.enabled ? static_cast<float> ((1 - sustainLevel) / std::max (1.0, v.sfz.decay * outputRate)) : decayStep;
        const float filterAlpha=v.sfz.enabled&&!v.sfz.timbre.lowpass&&v.sfz.lowpassHz>0
            ? float(1-std::exp(-2*std::numbers::pi*std::min(double(v.sfz.lowpassHz),outputRate*.45)/outputRate)):1.f;
        const float panL = v.sfz.enabled&&!v.sfz.timbre.panWidth ? 1.0f - std::max (0.0f, v.sfz.pan / 100.0f) : 1.0f;
        const float panR = v.sfz.enabled&&!v.sfz.timbre.panWidth ? 1.0f + std::min (0.0f, v.sfz.pan / 100.0f) : 1.0f;
        const bool wheelVoice = wheelVolumeEnabled && v.source == 0;
        const float gain = v.velocityGain * instrumentGain * channel.volume * channel.expression;
        const float tailGain = v.sfz.pianoReleaseSample ? pianoTailAmplitude (settings.pianoReleaseVolume) : 1.f;
        const bool authoredFade = v.controllerFadesActive;
        const float fadeTarget = authoredFade
            ? stackedFadeGain(v.controllerFades, channels[static_cast<std::size_t>(v.channel)].cc) : 1.f;
        const bool dynamicGain=v.sfz.enabled&&v.sfz.cc1GainEnabled;
        const int controller=channel.modulationReceived?channel.cc[1]:v.sfz.cc1Default;
        const float targetGain=dynamicGain?v.sfz.cc1Gain[static_cast<std::size_t>(controller)]:1.0f;
        const float gainSlew=dynamicGain&&v.sfz.cc1SmoothMs>0?float(1-std::exp(-1.0/(v.sfz.cc1SmoothMs*.001*outputRate))):1.f;
        const auto& mod=v.sfz.mod;
        const bool modulated=v.sfz.enabled&&mod.active;
        std::array<float,modRoutes> modTarget{},modSlew{};
        if(modulated)for(int m=0;m<mod.count;++m){
            const auto& r=mod.routes[m];
            if(!continuousMod(r.target))continue; // event-latched envelope settings
            modTarget[m]=modulationValue(r,v,channel);
            modSlew[m]=r.smoothMs>0?float(1-std::exp(-1.0/(r.smoothMs*.001*outputRate))):1.f;
        }
        int length = v.end;
        const int blend = v.blend;
        auto phase = basePhase;
        auto* stream = v.sample->stream.get();
        StreamCache::Cursor mainCursor, nextCursor, loopCursor, loopNextCursor;
        bool missed = false;
        if (stream && ! offline && v.position < length)
        {
            const auto position = v.reverse ? v.end-1-(static_cast<int>(v.position)-v.reverseStart) : static_cast<int> (v.position);
            const int pageFrames = stream->framesPerPage();
            const double estimatedStep = step * (modulated ? pitchRatio (std::clamp (v.modValues[modPitch], -9600.f, 9600.f) * .01) : 1.0);
            const double leadFrames = std::max (2.0 * frames, stream->readAheadMs() * .001 * outputRate) * estimatedStep;
            const auto requestAhead = [&] (int frame, std::int64_t distance)
            {
                if (distance <= leadFrames)
                    stream->requestFrame (frame, static_cast<unsigned> (
                        std::clamp (1000.0 * distance / (estimatedStep * outputRate), 1.0, 4095.0)));
            };
            stream->requestFrame (position);
            if(v.reverse || (v.pingPong&&v.loop))
            {
                const int lower=v.reverse?v.reverseStart:v.loopStart;
                auto page=std::int64_t(position)/pageFrames*pageFrames-1;
                for(int j=0;j<2&&page>=lower;++j,page-=pageFrames)
                    requestAhead(static_cast<int>(page),position-page);
            }
            if(!v.reverse)
            {
            // Request only pages this voice can reach within the read
            // horizon. Eagerly fetching two pages for every distinct
            // cursor can evict pages still needed by overlapping notes.
            const auto nextPage = (std::int64_t (position) / pageFrames + 1) * pageFrames;
            const int sequentialEnd = v.loop&&!v.splitEnd ? v.loopEnd : v.end;
            for (auto page = nextPage; page < sequentialEnd && page < nextPage + 2 * pageFrames; page += pageFrames)
                requestAhead (static_cast<int> (page), static_cast<int> (page - position));
            if(v.splitEnd)
            {
                const int distance=std::max(0,v.end-position);
                requestAhead(v.splitStart,distance);
                const auto tailPage=(std::int64_t(v.splitStart)/pageFrames+1)*pageFrames;
                if(tailPage<v.splitEnd)requestAhead(int(tailPage),distance+tailPage-v.splitStart);
            }
            else if (v.loop)
            {
                const int distance = std::max (0, v.loopEnd - blend - position);
                const int head = v.loopStart + std::max (0, position - (v.loopEnd - blend));
                requestAhead (head, distance);
                const auto headPage = (std::int64_t (head) / pageFrames + 1) * pageFrames;
                if (headPage < v.loopEnd)
                    requestAhead (static_cast<int> (headPage), distance + headPage - head);
            }
            }
        }

        for (int i = 0; i < frames; ++i, phase += phaseStep)
        {
            if (v.previewFrames > 0 && --v.previewFrames == 0 && ! v.down && ! v.oneShot)
                release (v);

            switch (v.stage)
            {
                case Voice::attack:
                {
                    const bool shaped = v.sfz.shape.attack != 0;
                    if (shaped)
                        v.level = shapedLevel (0, 1, ++v.envelopeFrame / authoredAttackFrames, v.sfz.shape.attack);
                    else
                        v.level = std::min (1.0f, v.level + voiceAttack);
                    if (shaped ? v.envelopeFrame >= authoredAttackFrames : v.level >= 1)
                    {
                        v.stage = v.holdFrames > 0 ? Voice::hold : Voice::decay;
                        v.envelopeFrame = 0;
                    }
                    break;
                }
                case Voice::hold:
                    if (--v.holdFrames <= 0) v.stage = Voice::decay;
                    break;
                case Voice::decay:
                {
                    const auto duration = std::max (1.0, v.sfz.decay * outputRate);
                    const bool shaped = v.sfz.shape.decay != 0 && sustainLevel < 1;
                    if (shaped)
                        v.level = shapedLevel (1, sustainLevel, ++v.envelopeFrame / duration, v.sfz.shape.decay);
                    else
                        v.level = std::max (sustainLevel, v.level - voiceDecay);
                    if (shaped ? v.envelopeFrame >= duration : v.level <= sustainLevel) v.stage = Voice::sustain;
                    break;
                }
                case Voice::sustain: v.level = sustainLevel; break;
                case Voice::release:
                    if (v.shapedReleaseFrames > 0)
                        v.level = shapedLevel (v.releaseStart, 0, ++v.envelopeFrame / v.shapedReleaseFrames, v.sfz.shape.release);
                    else
                        v.level = std::max (0.0f, v.level - v.releaseStep);
                    break;
            }

            if(v.pianoGain>v.pianoTarget)
                v.pianoGain=std::max(v.pianoTarget,v.pianoGain-v.pianoStep);
            if (v.position >= length || (v.stage == Voice::release && v.level <= 0)
                || v.pianoGain<=0 || (v.sfz.shape.active() && v.stage == Voice::sustain
                    && v.level == 0 && filterAlpha >= 1.f && ! v.sfz.timbre.active()))
            {
                v = {};
                break;
            }

            const int first = static_cast<int> (v.position);
            const int next = v.splitEnd && first+1==length ? v.splitStart
                : v.loop && !v.pingPong && !v.splitEnd && first + 1 == v.loopEnd && blend == 0 ? v.loopStart : std::min (first + 1, length - 1);
            const auto fraction = static_cast<float> (v.position - first);
            const auto physical=[&](int frame){return v.reverse?v.end-1-(frame-v.reverseStart):frame;};
            const auto input = [&] (const std::vector<float>& samples)
            {
                const float x = interpolate (samples, physical(first), physical(next), fraction);
                if (! v.loop || v.splitEnd || blend <= 0 || first < v.loopEnd - blend) return x;
                const int head = v.loopStart + first - (v.loopEnd - blend);
                const auto y = interpolate (samples, head, head + 1, fraction);
                return std::lerp (x, y, (static_cast<float> (first - (v.loopEnd - blend)) + fraction) / static_cast<float> (blend));
            };
            double advance = vibrato == 0 ? step : step * pitchRatio (vibrato * std::sin (phase));
            float modGain=1;
            std::array<float,3> eqLfo{};
            if(modulated){
                // Rebuild continuous sums from base each sample, avoiding cumulative floating-point drift.
                for(int j=modPitch;j<modEgBase;++j)v.modValues[j]=mod.base[j];
                if(v.sfz.timbre.active())for(int j=modTimbreBase;j<modParamCount;++j)v.modValues[j]=mod.base[j];
                for(int m=0;m<mod.count;++m){
                    const auto& r=mod.routes[m];if(!continuousMod(r.target))continue;
                    auto& value=v.modCurrent[m];value+=(modTarget[m]-value)*modSlew[m];
                    v.modValues[r.target]+=value;
                }
                float pitch=v.modValues[modPitch],db=v.modValues[modVolume],amp=std::clamp(1.f+v.modValues[modAmplitude]*.01f,0.f,4.f);
                for(int j=0;j<modLfos;++j)if(mod.lfos[j].enabled){
                    const float wave=v.modLfoState[j].tick(mod.lfos[j],v.modValues[lfoParam(j,0)],outputRate);
                    pitch+=wave*v.modValues[lfoParam(j,1)];db+=wave*v.modValues[lfoParam(j,2)];
                    if(v.sfz.timbre.active())for(int band=0;band<3;++band)eqLfo[band]+=wave*v.modValues[eqLfoParam(j,band)];
                }
                for(int j=0;j<modEnvelopes;++j)if(mod.egs[j].count){
                    const float level=v.modEgState[j].tick(mod.egs[j],v.modValues,j,outputRate);
                    pitch+=level*v.modValues[egParam(j,8)];
                    amp*=std::clamp(1.f+level*v.modValues[egParam(j,9)]*.01f,0.f,4.f);
                }
                advance*=pitchRatio(std::clamp(pitch,-9600.f,9600.f)*.01);
                modGain=amp*amplitude(std::clamp(db,-60.f,24.f));
            }
            const auto endFade = v.loop || v.splitEnd ? 1.0 : std::min (1.0, (length - v.position) / (32 * advance));
            if(dynamicGain)v.controllerGain+=gainSlew*(targetGain-v.controllerGain);
            if (authoredFade) v.controllerFadeGain += crossfadeSlew * (fadeTarget - v.controllerFadeGain);
            if (v.pianoTailGain != tailGain)
                v.pianoTailGain += std::clamp (tailGain - v.pianoTailGain, -overlapStep, overlapStep);
            const auto wheelGain = wheelVoice ? wheelGainAt(static_cast<std::size_t>(v.channel),i) : 1.f;
            const auto level = v.level * gain * wheelGain * v.controllerGain * v.controllerFadeGain * modGain * v.pianoGain * v.pianoTailGain * static_cast<float> (endFade);
            float l = 0, r = 0;
            if (! stream)
            {
                l = input (v.sample->left) * level;
                r = v.sample->right.empty() ? l : input (v.sample->right) * level;
            }
            else
            {
                auto pair = [&] (int a, int b, StreamCache::Cursor& c1, StreamCache::Cursor& c2,
                                 float& outL, float& outR)
                {
                    float al = 0, ar = 0, bl = 0, br = 0;
                    // A zero interpolation fraction does not need the
                    // next page, including at a loop or preload boundary.
                    if (! v.sample->readPair (a, fraction == 0 ? a : b, c1, c2, al, ar, bl, br, offline)) return false;
                    outL = std::lerp (al, bl, fraction);
                    outR = std::lerp (ar, br, fraction);
                    return true;
                };
                float x = 0, y = 0;
                bool ready = pair (physical(first), physical(next), mainCursor, nextCursor, x, y);
                if (v.loop && !v.splitEnd && blend > 0 && first >= v.loopEnd - blend)
                {
                    const int head = v.loopStart + first - (v.loopEnd - blend);
                    float hl = 0, hr = 0;
                    const bool headReady = pair (head, head + 1, loopCursor, loopNextCursor, hl, hr);
                    ready = ready && headReady;
                    const auto mix = (static_cast<float> (first - (v.loopEnd - blend)) + fraction) / static_cast<float> (blend);
                    x = std::lerp (x, hl, mix);
                    y = std::lerp (y, hr, mix);
                }
                if (ready)
                {
                    v.lastLeft = x; v.lastRight = y;
                    v.streamGain = std::min (1.0f, v.streamGain + 1.0f / 32);
                }
                else
                {
                    missed = true;
                    v.streamGain = std::max (0.0f, v.streamGain - 1.0f / 32);
                }
                l = v.lastLeft * level * v.streamGain;
                r = v.lastRight * level * v.streamGain;
            }
            if(filterAlpha<1.f){v.filterL+=filterAlpha*(l-v.filterL);v.filterR+=filterAlpha*(r-v.filterR);l=v.filterL;r=v.filterR;}
            if(v.sfz.enabled&&v.sfz.timbre.active())v.timbreState.process(v.sfz.timbre,v.modValues,eqLfo,outputRate,l,r);
            l *= panL; r *= panR;
            if(v.orchestral&&!v.authoredLegato){
                const auto compensation=overlapAt(static_cast<std::size_t>(v.channel),i);
                l*=compensation;r*=compensation;
            }
            if(v.exitFrames>0){
                const float t=1.f-float(v.exitFrames)/float(v.exitTotal);
                l=std::lerp(v.exitL,l,t);r=std::lerp(v.exitR,r,t);
                --v.exitFrames;
            }
            v.lastOutputL=l;v.lastOutputR=r;
            left[i] += right != nullptr ? l : (l + r) * 0.5f;
            if (right != nullptr) right[i] += r;

            if(v.pingPong&&v.loop&&(v.pingBackward||v.position+advance>=v.loopEnd-1))
            {
                const double span=double(v.loopEnd-1-v.loopStart), period=2*span;
                const double offset=v.position-v.loopStart;
                const double phase=std::fmod((v.pingBackward?period-offset:offset)+advance,period);
                v.pingBackward=phase>=span;
                v.position=v.loopStart+(v.pingBackward?period-phase:phase);
            }
            else v.position += advance;
            if(v.splitEnd && v.position>=v.end)
            {
                v.position=v.splitStart+(v.position-v.end);
                length=v.end=v.splitEnd;
                v.splitStart=v.splitEnd=0;
            }
            if (v.loop && !v.splitEnd && v.position >= v.loopEnd)
            {
                const auto firstFrame = v.loopStart + blend;
                v.position = firstFrame + std::fmod (v.position - v.loopEnd, v.loopEnd - firstFrame);
            }
        }
        if (stream && missed)
        {
            stream->recordMiss (offline);
            if (! offline) liveMisses.fetch_add (1, std::memory_order_relaxed);
        }
    }
    if(frames>0)for(std::size_t ch=0;ch<channels.size();++ch)
    {
        channels[ch].overlapGain=overlapAt(ch,frames-1);
        if(wheelVolumeEnabled) channels[ch].modWheelGain=wheelGainAt(ch,frames-1);
    }
    vibratoPhase = std::fmod (basePhase + frames * phaseStep, 2 * std::numbers::pi);
    if(frames>0)renderedSeconds+=frames/outputRate;
}

void Engine::publishMeters() noexcept
{
    for (size_t cc = 0; cc < 128; ++cc) controllerMeters[cc].store(channels[0].cc[cc], std::memory_order_relaxed);
    std::array<std::uint64_t, 2> keys {};
    unsigned count = 0;
    for (const auto& v : voices)
        if (v.sample != nullptr)
        {
            ++count;
            if (v.down) keys[static_cast<std::size_t> (v.note / 64)] |= std::uint64_t { 1 } << (v.note % 64);
        }

    for (std::size_t i = 0; i < notes.size(); ++i) notes[i].store (keys[i], std::memory_order_relaxed);
    for (std::size_t i = 0; i < channels.size(); ++i) keyMeters[i].store (channels[i].selectedKey, std::memory_order_relaxed);
    active.store (count, std::memory_order_relaxed);
    if (resetPeak.exchange (false, std::memory_order_relaxed) || count > peak.load (std::memory_order_relaxed))
        peak.store (count, std::memory_order_relaxed);
    bank = nullptr;
}

bool Engine::noteActive (int note) const noexcept
{
    if(note<0||note>127)return false;
    return (notes[static_cast<std::size_t> (note / 64)].load (std::memory_order_relaxed)
        & (std::uint64_t { 1 } << (note % 64))) != 0;
}
}
