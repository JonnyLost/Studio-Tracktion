// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSampler.h"
#include "InstrumentPerformanceSequence.h"
#include <map>
#include <set>
namespace studio::noteart
{
using namespace juce;
namespace te=tracktion;
inline bool generated(const ValueTree& s){return s.hasProperty("studioNoteSwitch");}
inline String label(const ValueTree& s){return s["studioNoteArticulationName"].toString();}
inline bool assigned(const ValueTree& s){return s.hasProperty("studioNoteArticulationId");}
inline sampler::Plugin* nativeSampler(te::MidiClip& clip)
{
    auto* track=clip.getAudioTrack();if(!track)return {};
    sampler::Plugin* result=nullptr;
    for(auto* p:track->pluginList)
        if(p->isSynth()){
            auto* native=dynamic_cast<sampler::Plugin*>(p);
            if(result||!native)return {};
            result=native;
        }
    return result;
}
inline std::vector<ArticulationMapping> mappings(te::MidiClip& clip)
{
    if(auto* native=nativeSampler(clip))return native->noteArticulations(clip.getMidiChannel().getChannelNumber());
    return {};
}
inline void assign(ValueTree state,const ArticulationMapping* a,UndoManager* undo)
{
    if(!a){
        for(const auto* key:{"studioNoteArticulationId","studioNoteArticulationName","studioNoteArticulationPitch","studioNoteArticulationValue","studioNoteArticulationChannel"})
            state.removeProperty(key,undo);
        return;
    }
    state.setProperty("studioNoteArticulationId",a->id,undo);
    state.setProperty("studioNoteArticulationName",a->name,undo);
    state.setProperty("studioNoteArticulationPitch",a->number,undo);
    state.setProperty("studioNoteArticulationValue",a->value,undo);
    state.setProperty("studioNoteArticulationChannel",a->channel,undo);
}
inline const ArticulationMapping* resolve(const ValueTree& s,const std::vector<ArticulationMapping>& available)
{
    for(const auto& a:available)
        if(s["studioNoteArticulationId"].toString()==a.id&&label(s)==a.name
            &&int(s.getProperty("studioNoteArticulationPitch",-1))==a.number
            &&int(s.getProperty("studioNoteArticulationValue",-1))==a.value
            &&int(s.getProperty("studioNoteArticulationChannel",-1))==a.channel)return &a;
    return nullptr;
}
struct Pulse{double beat=0,length=0;ArticulationMapping mapping;};
inline Result rebuild(te::MidiClip& clip,UndoManager* undo)
{
    auto& seq=clip.getSequence();
    bool has=false;
    for(auto* n:seq.getNotes())if(generated(n->state)||assigned(n->state)){has=true;break;}
    if(!has)return Result::ok();
    if(!designer::supportedPerformanceClip(clip))
        return Result::fail("Note articulations require a linear, unmuted MIDI clip without takes, MPE, groove or clip quantisation.");
    const auto available=mappings(clip);
    const double begin=clip.getContentBeatAtTime(clip.getPosition().getStart()).inBeats();
    const double end=clip.getContentBeatAtTime(clip.getPosition().getEnd()).inBeats();
    std::set<int> switchPitches;
    if(auto* native=nativeSampler(clip))
        for(int pitch=0;pitch<128;++pitch)
            if(native->authoredSwitchForInput(clip.getMidiChannel().getChannelNumber(),pitch)>=0)
                switchPitches.insert(pitch);
    for(const auto& a:available)switchPitches.insert(a.number);
    std::map<double,std::optional<ArticulationMapping>> onsets;
    std::vector<te::MidiNote*> manualSwitches;
    Array<ValueTree> old;
    for(auto* n:seq.getNotes()){
        if(generated(n->state)){old.add(n->state);continue;}
        const double beat=n->getStartBeat().inBeats();
        if(!std::isfinite(beat))return Result::fail("Invalid note start.");
        if(assigned(n->state)){
            const auto* a=resolve(n->state,available);
            if(!a||switchPitches.count(n->getNoteNumber()))
                return Result::fail("A note articulation no longer matches the loaded instrument or is on a keyswitch pitch.");
            if(beat<begin||beat>=end)return Result::fail("An assigned note is outside this clip.");
            auto& item=onsets[beat];
            if(item&&item->number!=a->number)return Result::fail("Different articulations at the same onset need separate MIDI channels or tracks.");
            item=*a;
        }else if(switchPitches.count(n->getNoteNumber()))manualSwitches.push_back(n);
        else if(!designer::isNamedEvent(n->state)&&beat>=begin&&beat<end)onsets.try_emplace(beat,std::nullopt);
    }
    std::vector<Pulse> plan;
    double previous=begin;
    for(const auto& [beat,a]:onsets){
        if(a){
            const double lead=std::min(1.0/64.0,(beat-previous)*.5);
            if(lead<1.0/480.0)
                return Result::fail("Leave a small MIDI lead-in before the first assigned note and between articulation changes.");
            const double at=beat-lead,length=lead*.5;
            for(auto* n:manualSwitches){
                const auto t=n->getStartBeat().inBeats(),stop=n->getEndBeat().inBeats();
                if((t>=at&&t<=beat)||(n->getNoteNumber()==a->number&&stop>at&&t<at+length))
                    return Result::fail("An existing MIDI keyswitch conflicts with this assigned note. Move it out of the lead-in.");
            }
            plan.push_back({at,length,*a});
        }
        previous=beat;
    }
    for(auto state:old)if(auto* note=seq.getNoteFor(state))seq.removeNote(*note,undo);
    for(const auto& p:plan){
        auto* n=seq.addNote(p.mapping.number,te::BeatPosition::fromBeats(p.beat),
            te::BeatDuration::fromBeats(p.length),p.mapping.value,0,undo);
        if(!n)return Result::fail("Could not create note articulation MIDI event.");
        n->state.setProperty("studioNoteSwitch",true,undo);
        assign(n->state,&p.mapping,undo);
    }
    return Result::ok();
}
}
