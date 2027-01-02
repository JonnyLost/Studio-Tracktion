// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioSampler.h"
#include "AlchemyA1.h"
#include "StudioObsidian.h"
#include <set>
#include "StudioLibraryLocation.h"
#include "SamplerMapping.h"
#include "SamplerSharedPool.h"
#include "StudioSfz.h"
#include "WorldReview.h"
#include "StudioSfzModulation.h"
#include "StudioSoundBank.h"
#include "StudioExs.h"
#include "ComposerFiles.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace studio::sampler
{
using namespace juce;
namespace te = tracktion;
namespace
{
const Identifier presetState { "studioSamplerState" };
constexpr auto documentTag = "STUDIO_SAMPLER";
constexpr int version = 36;
constexpr int previousZoneCapacity = 2048;
constexpr int previousGroupCapacity = 128;

bool writeBoundedPreset(const XmlElement& xml, const File& file)
{
    return xml.writeTo(file) && file.getSize() <= presetByteLimit(xml);
}

std::unique_ptr<XmlElement> parsePresetXml(const String& text)
{
    const auto size = text.getNumBytesAsUTF8();
    if (size > maxPresetBytes || text.containsIgnoreCase("<!DOCTYPE")) return {};
    auto xml = XmlDocument::parse(text);
    if (xml && size > presetByteLimit(*xml)) return {};
    return xml;
}

float bounded (const XmlElement& xml, const char* key, float fallback, float min, float max)
{
    const auto value = xml.getDoubleAttribute (key, fallback);
    return std::isfinite (value) ? static_cast<float> (jlimit<double> (min, max, value)) : fallback;
}

XmlElement encode (const Instrument& model, const File& base, bool project)
{
    XmlElement xml (documentTag);
    const bool cc1=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.cc1GainEnabled;});
    const bool expression=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){const auto& f=e.mapping.sfz;return f.cc21ReleaseEnabled||f.cc1SmoothMs!=5.f;});
    const bool extended=model.zones.size()>1024||model.groups.size()>16||std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.folder>=16||e.mapping.group>16||e.mapping.chokeGroup>0||e.mapping.offBy>0;})||std::any_of(model.groups.begin(),model.groups.end(),[](const auto& g){const auto& p=g.playback;return g.id>=16||p.keyHigh!=-1||p.switchLow!=-1||p.switchHigh!=-1||p.releaseKey||p.extraCcCount>0;});
    const bool modulation=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.mod.active;});
    const bool timbre=model.sourceStageHint.has_value()||std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.timbre.active()||hasTimbreMod(e.mapping.sfz.mod);});
    const bool nl41=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){const auto& z=e.mapping;return z.sfz.sourceBend||z.sfz.sourceGainDb!=0||z.sequenceLength>0||(z.loop&&z.loopStart<z.start);});
    const bool nl42=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){const auto& f=e.mapping.sfz;return f.sourcePolyGroup||f.sourcePolyphony||f.sourceNotePolyphony;});
    const bool nl73=model.zones.size()>previousZoneCapacity
        || std::any_of(model.groups.begin(),model.groups.end(),[](const auto& g){return g.id>=previousGroupCapacity;})
        || std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){
            return e.mapping.offsetController>=0||e.folder>=previousGroupCapacity;
        });
    const bool randomOffsets=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.randomOffsetDepth!=0;});
    const bool sourceOffsets=model.settings.sourceOffsetOverride>=0||std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sourceOffsetDepth!=0;});
    const bool expandedSequences=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.group>previousSequenceCapacity;});
    const bool releaseDecay=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.releaseDecay!=std::array<float,5>{};});
    const bool gateInitials=std::any_of(model.groups.begin(),model.groups.end(),[](const auto& group){
        const auto& g=group.playback;
        if(g.ccInitial>=0)return true;
        for(int i=0;i<g.extraCcCount;++i)if(g.extraCc[static_cast<std::size_t>(i)].initial>=0)return true;
        return false;
    });
    const bool expandedModulation=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.mod.active&&expandedMod(e.mapping.sfz.mod);});
    const bool randomGates=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.randomLow!=0||e.mapping.randomHigh!=1;});
    const bool silentTriggers=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.silentTrigger;});
    const bool overlapGates=std::any_of(model.groups.begin(),model.groups.end(),[](const auto& g){return g.playback.noteOverlap>=0;});
    const bool worldExpanded=model.zones.size()>8192||std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.offsetController==131;});
    const bool pianoSettings = model.settings.pianoDecayAvailable || model.settings.pianoReleaseVolume != 127.f
        || model.settings.pianoReleaseDecay != 44.f || model.settings.pianoCrossfade != 63.5f
        || model.settings.pianoDynamicRange != 63.5f;
    const bool envelopeShape = pianoSettings || std::any_of (model.zones.begin(), model.zones.end(),
        [] (const auto& e) { return e.mapping.sfz.shape.active() || e.mapping.sfz.pianoControls; });
    const bool controllerFades = std::ranges::any_of(model.zones, [](const auto& e) { return e.mapping.controllerFades.front().number >= 0; });
    const bool stackedFades = std::ranges::any_of(model.zones, [](const auto& e) {
        const auto& fades = e.mapping.controllerFades;
        return std::any_of(fades.begin() + 1, fades.end(), [](const auto& fade) { return fade.number >= 0; });
    });
    const bool instrumentEq = model.settings.eqHz != 1000.f || model.settings.eqDb != 0.f || model.settings.eqQ != 1.f;
    const bool hasLayerMix = model.mix != LayerMix{};
    const auto hasControlAppearance=std::any_of(model.design.controls.begin(),model.design.controls.end(),
        [](const auto& c){return c.hasAppearance();});
    const bool hasEffectControls=std::ranges::any_of(model.design.controls,
        [](const auto& c){return c.binding==DesignBinding::Effect;});
    const bool hasTypography=model.design.hasTypography();
    const bool hasSurfaceLayouts=model.design.hasSurfaceLayouts();
    const bool splitSegments=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.splitEnd!=0;});
    xml.setAttribute ("version", splitSegments?36:(expandedModulation||randomGates||silentTriggers||overlapGates||worldExpanded)?35:hasSurfaceLayouts?34:hasTypography?33:hasEffectControls?32:model.settings.modWheelDepthDb>0.f?31:hasControlAppearance?30:!model.design.empty()?29:fxRackSize(model.fxRack)>0?28:hasLayerMix?27:model.hybrid.factoryId.isNotEmpty()?26:model.settings.velocityVolumeAmount!=100.f?25:instrumentEq?24:stackedFades?23:controllerFades?22:(gateInitials||envelopeShape)?21:releaseDecay?20:(expandedSequences||model.compactStreaming)?19:sourceOffsets?18:randomOffsets?17:model.settings.pedalMode==PedalMode::liveLayers?16:model.settings.pedalMode==PedalMode::piano?15:nl73?14:nl42?13:nl41?12:timbre?11:modulation?10:extended?9:expression?8:model.settings.pedalMode!=PedalMode::sustain?7:cc1?6:std::any_of(model.zones.begin(),model.zones.end(),[](const auto& e){return e.mapping.sfz.hold!=0||e.mapping.sfz.lowpassHz!=0;})?5:4);
    if (hasLayerMix)
    {
        xml.setAttribute("mixSamplesLevelDb", model.mix.samplesLevelDb);
        xml.setAttribute("mixSamplesPan", model.mix.samplesPan);
        xml.setAttribute("mixSynthPan", model.mix.synthPan);
        xml.setAttribute("mixMasterPan", model.mix.masterPan);
    }
    if (model.hybrid.factoryId.isNotEmpty())
    {
        xml.setAttribute("hybridFactory", model.hybrid.factoryId);
        xml.setAttribute("hybridLevel", model.hybrid.levelDb);
        xml.setAttribute("hybridLow", model.hybrid.low);
        xml.setAttribute("hybridHigh", model.hybrid.high);
        xml.setAttribute("hybridCC", model.hybrid.cc);
        xml.setAttribute("hybridSwitch", model.hybrid.keyswitch);
    }
    if (!model.design.empty())
    {
        auto& design = *xml.createNewChildElement("DESIGN");
        if (model.design.wallpaper.getSize() != 0) design.setAttribute("wallpaperPng", model.design.wallpaper.toBase64Encoding());
        if(model.design.dockWallpaper)
            design.setAttribute("dockWallpaperPng",model.design.dockWallpaper->getSize()?model.design.dockWallpaper->toBase64Encoding():String{});
        if(model.design.transportWallpaper)
            design.setAttribute("transportWallpaperPng",model.design.transportWallpaper->getSize()?model.design.transportWallpaper->toBase64Encoding():String{});
        const auto writeTitle=[&design](const String& prefix,const DesignTitle& t)
        {
            if(t==DesignTitle{}) return;
            design.setAttribute(prefix+"Text",t.text);
            design.setAttribute(prefix+"Font",t.font);
            design.setAttribute(prefix+"Size",t.size);
            design.setAttribute(prefix+"Ink",designTextColourString(t.colour));
            design.setAttribute(prefix+"Visible",t.visible?1:0);
            design.setAttribute(prefix+"X",t.bounds.getX()); design.setAttribute(prefix+"Y",t.bounds.getY());
            design.setAttribute(prefix+"W",t.bounds.getWidth()); design.setAttribute(prefix+"H",t.bounds.getHeight());
            design.setAttribute(prefix+"Align",t.alignment);
        };
        writeTitle("title",model.design.title);
        writeTitle("dockTitle",model.design.dockTitle);
        writeTitle("transportTitle",model.design.transportTitle);
        for (const auto& c : model.design.controls)
        {
            auto& n = *design.createNewChildElement("CONTROL");
            n.setAttribute("id", c.id); n.setAttribute("label", c.label);
            n.setAttribute("type", static_cast<int>(c.type)); n.setAttribute("binding", static_cast<int>(c.binding));
            n.setAttribute("number", c.number);
            if (c.binding==DesignBinding::Effect)
            {
                n.setAttribute("fxInstance",c.effect.instance);
                n.setAttribute("fxParameter",c.effect.parameter);
            }
            n.setAttribute("x", c.bounds.getX()); n.setAttribute("y", c.bounds.getY());
            n.setAttribute("w", c.bounds.getWidth()); n.setAttribute("h", c.bounds.getHeight());
            n.setAttribute("full", c.showFull ? 1 : 0);
            n.setAttribute("dock", c.showDock ? 1 : 0);
            n.setAttribute("transport", c.showTransport ? 1 : 0);
            const auto writeSurface=[&n](const char* key,const std::optional<Rectangle<int>>& b)
            {
                if (b) n.setAttribute(key,String(b->getX())+","+String(b->getY())+","+String(b->getWidth())+","+String(b->getHeight()));
            };
            writeSurface("dockBounds",c.dockBounds);
            writeSurface("transportBounds",c.transportBounds);
            if(c.typography!=ControlTypography{})
            {
                n.setAttribute("labelVisible",c.typography.showLabel?1:0);
                n.setAttribute("valueVisible",c.typography.showValue?1:0);
                n.setAttribute("labelInk",designTextColourString(c.typography.labelColour));
                n.setAttribute("valueInk",designTextColourString(c.typography.valueColour));
            }
            if(c.hasAppearance())
            {
                n.setAttribute("skin", static_cast<int>(c.skin));
                n.setAttribute("colour", c.colour);
                n.setAttribute("vertical", c.vertical ? 1 : 0);
            }
        }
    }
    if (fxRackSize(model.fxRack)>0)
    {
        StringArray slots;
        for (std::size_t lane=0; lane<model.fxRack.size(); ++lane)
            for (std::size_t index=0; index<model.fxRack[lane].size(); ++index)
            {
                const auto& slot=model.fxRack[lane][index];
                StringArray fields { String(static_cast<int>(lane)), fxSlotId(slot.kind), slot.bypassed?"1":"0" };
                const auto spec=fxSlotParameters(slot.kind);
                for (std::size_t i=0;i<spec.size();++i)
                    fields.add(String(static_cast<double>(slot.values[i]),9));
                if (xml.getIntAttribute("version")>=32) fields.add(String(fxIdentity(slot,lane,index)));
                slots.add(fields.joinIntoString(":"));
            }
        xml.setAttribute("fxRack",slots.joinIntoString(";"));
    }
    xml.setAttribute ("name", model.name);
    xml.setAttribute ("preset", model.preset);
    xml.setAttribute ("dirty", model.dirty);
    if(model.compactStreaming)xml.setAttribute("compactStreaming",true);
    if (model.sourceLibrary.isNotEmpty()) xml.setAttribute ("sourceLibrary", model.sourceLibrary);
    if (model.sourceInstrument.isNotEmpty()) xml.setAttribute ("sourceInstrument", model.sourceInstrument);
    if(model.sourceStageHint){xml.setAttribute("sourceStageX",(*model.sourceStageHint)[0]);xml.setAttribute("sourceStageDepth",(*model.sourceStageHint)[1]);}
    const auto& s = model.settings;
    xml.setAttribute ("attack", s.attack);
    xml.setAttribute ("decay", s.decay);
    xml.setAttribute ("sustain", s.sustain);
    xml.setAttribute ("release", s.release);
    xml.setAttribute ("gain", s.gainDb);
    if (s.modWheelDepthDb > 0.f)
        xml.setAttribute ("modWheelDepthDb", s.modWheelDepthDb);
    if (s.velocityVolumeAmount != 100.f)
        xml.setAttribute ("velocityVolumeAmount", s.velocityVolumeAmount);
    if (instrumentEq)
    {
        xml.setAttribute("instrumentEqHz", s.eqHz);
        xml.setAttribute("instrumentEqDb", s.eqDb);
        xml.setAttribute("instrumentEqQ", s.eqQ);
    }
    xml.setAttribute ("tune", s.semitones);
    xml.setAttribute ("bend", s.bendRange);
    xml.setAttribute ("voices", s.polyphony);
    if(s.sourceOffsetOverride>=0)xml.setAttribute("sourceOffsetOverride",s.sourceOffsetOverride);
    if (s.pianoReleaseVolume != 127.f) xml.setAttribute ("pianoReleaseVolume", s.pianoReleaseVolume);
    if (s.pianoReleaseDecay != 44.f) xml.setAttribute ("pianoReleaseDecay", s.pianoReleaseDecay);
    if (s.pianoDecayAvailable)
    {
        StringArray seconds;
        for (const auto v : s.pianoDecayTimes) seconds.add (String (v, 6));
        xml.setAttribute ("pianoDecayTimes", seconds.joinIntoString (","));
    }
    if (s.pianoCrossfade != 63.5f) xml.setAttribute ("pianoCrossfade", s.pianoCrossfade);
    if (s.pianoDynamicRange != 63.5f) xml.setAttribute ("pianoDynamicRange", s.pianoDynamicRange);
    if(s.pedalMode!=PedalMode::sustain)xml.setAttribute("pedalMode",static_cast<int>(s.pedalMode));
    for (const auto& group : model.groups)
    {
        auto* child = xml.createNewChildElement ("GROUP");
        if(group.playback.noteOverlap>=0)child->setAttribute("noteOverlap",group.playback.noteOverlap);
        child->setAttribute ("id", group.id);
        child->setAttribute ("name", group.name);
        const auto& g = group.playback;
        child->setAttribute ("trigger", static_cast<int> (g.trigger)); child->setAttribute ("key", g.key);
        child->setAttribute ("cc", g.controller); child->setAttribute ("ccLow", g.ccLow); child->setAttribute ("ccHigh", g.ccHigh);
        if(g.ccInitial>=0)child->setAttribute("ccInitial",g.ccInitial);
        child->setAttribute ("channel", g.channel); child->setAttribute ("mute", g.mute); child->setAttribute ("solo", g.solo);
        child->setAttribute ("releaseTrigger", g.releaseTrigger);
        child->setAttribute ("switchDefault", g.switchDefault);
        if(g.keyHigh!=-1)child->setAttribute("keyHigh",g.keyHigh);
        if(g.switchLow!=-1)child->setAttribute("switchLow",g.switchLow);
        if(g.switchHigh!=-1)child->setAttribute("switchHigh",g.switchHigh);
        if(g.releaseKey)child->setAttribute("releaseKey",true);
        if(g.extraCcCount>0){
            StringArray conditions;
            for(int i=0;i<g.extraCcCount;++i){const auto& cc=g.extraCc[static_cast<std::size_t>(i)];conditions.add(String(cc.controller)+":"+String(cc.low)+":"+String(cc.high)+(cc.initial>=0?":"+String(cc.initial):String()));}
            child->setAttribute("extraCC",conditions.joinIntoString(","));
        }
    }
    for (const auto& entry : model.zones)
    {
        auto& node = *xml.createNewChildElement ("ZONE");
        if (entry.alchemyPath.isNotEmpty())
            node.setAttribute ("alchemyRecording", entry.alchemyPath);
        else if (base != File() && entry.file.isAChildOf (base))
        {
            node.setAttribute ("relative", entry.file.getRelativePathFrom (base));
            if (project) node.setAttribute ("file", entry.file.getFullPathName());
        }
        else
            node.setAttribute ("file", entry.file.getFullPathName());

        if (entry.soundFont)
        {
            node.setAttribute ("sfOffset", String (entry.soundFont->offset));
            node.setAttribute ("sfFrames", entry.soundFont->frames);
            node.setAttribute ("sfRate", entry.soundFont->rate);
        }
        const auto& z = entry.mapping;
        node.setAttribute ("folder", entry.folder);
        if(z.offsetController>=0)
        {
            node.setAttribute("offsetController",z.offsetController);
            node.setAttribute("offsetDepth",z.offsetDepth);
            node.setAttribute("offsetDefault",z.offsetDefault);
        }
        if(z.randomOffsetDepth!=0)node.setAttribute("randomOffsetDepth",z.randomOffsetDepth);
        if(z.sourceOffsetDepth!=0){node.setAttribute("sourceOffsetDepth",z.sourceOffsetDepth);node.setAttribute("sourceOffsetDefault",z.sourceOffsetDefault);}
        node.setAttribute ("start", z.start);
        node.setAttribute ("end", z.end);
        node.setAttribute ("root", z.root);
        node.setAttribute ("low", z.low);
        node.setAttribute ("high", z.high);
        node.setAttribute ("soft", z.soft);
        node.setAttribute ("hard", z.hard);
        node.setAttribute ("gain", z.gainDb);
        node.setAttribute ("cents", z.cents);
        node.setAttribute ("oneShot", z.oneShot);
        node.setAttribute ("loop", z.loop);
        node.setAttribute ("loopStart", z.loopStart);
        node.setAttribute ("loopEnd", z.loopEnd);
        if(z.splitEnd){node.setAttribute("splitStart",z.splitStart);node.setAttribute("splitEnd",z.splitEnd);}
        node.setAttribute ("group", z.group);
        if(z.sequenceLength){node.setAttribute("sequenceLength",z.sequenceLength);node.setAttribute("sequencePosition",z.sequencePosition);}
        if(z.chokeGroup||z.offBy){
            node.setAttribute("chokeGroup",z.chokeGroup);node.setAttribute("offBy",z.offBy);node.setAttribute("chokeSeconds",z.chokeSeconds);
        }
        if(z.silentTrigger)node.setAttribute("silentTrigger",1);
        if(z.randomLow!=0||z.randomHigh!=1){node.setAttribute("randomLow",z.randomLow);node.setAttribute("randomHigh",z.randomHigh);}
        node.setAttribute ("loopCrossfade", z.loopCrossfade);
        if(z.reverse)node.setAttribute("reverse",true);
        if(z.pingPong)node.setAttribute("pingPong",true);
        node.setAttribute ("fadeIn", z.fadeIn); node.setAttribute ("fadeOut", z.fadeOut);
        for (std::size_t i = 0; i < z.controllerFades.size(); ++i)
        {
            const auto& fade = z.controllerFades[i];
            if (fade.number < 0) continue;
            const auto suffix = i == 0 ? String() : String(static_cast<int>(i + 1));
            node.setAttribute("crossfadeCC" + suffix, fade.number);
            node.setAttribute("crossfadeLow" + suffix, fade.low);
            node.setAttribute("crossfadeHigh" + suffix, fade.high);
            node.setAttribute("crossfadeFalling" + suffix, fade.falling ? 1 : 0);
        }
        if (z.sfz.enabled)
        {
            const auto& f = z.sfz;
            node.setAttribute ("sfz", true);
            if (f.pianoControls)
            {
                node.setAttribute ("sfzPianoControls", true);
                node.setAttribute ("sfzPianoRelease", f.pianoReleaseSample);
                node.setAttribute ("sfzPianoCrossfadeDepth", f.pianoCrossfadeDepth);
            }
            if (f.shape.active())
            {
                node.setAttribute ("sfzAttackShape", f.shape.attack);
                node.setAttribute ("sfzDecayShape", f.shape.decay);
                node.setAttribute ("sfzReleaseShape", f.shape.release);
            }
            if(f.releaseDecay!=std::array<float,5>{})
                for(int i=0;i<5;++i)node.setAttribute("rtDecay"+String(i),double(f.releaseDecay[static_cast<std::size_t>(i)]));
            if(f.sourcePolyGroup||f.sourcePolyphony||f.sourceNotePolyphony){
                node.setAttribute("sourcePolyGroup",f.sourcePolyGroup);
                node.setAttribute("sourcePolyphony",f.sourcePolyphony);
                node.setAttribute("sourceNotePolyphony",f.sourceNotePolyphony);
            }
            if(f.sourceBend){node.setAttribute("sourceBendUp",f.bendUpCents);node.setAttribute("sourceBendDown",f.bendDownCents);}
            if(f.sourceGainDb!=0)node.setAttribute("sourceGainDb",f.sourceGainDb);
            if(f.mod.active)node.setAttribute("modProgram",String(encodeMod(f.mod)));
            if(f.timbre.active()){
                int flags=0;
                for(int i=0;i<3;++i){if(f.timbre.eqEnabled[i])flags|=1<<i;if(f.timbre.eqCents[i])flags|=1<<(i+3);}
                if(f.timbre.panWidth)flags|=64;if(f.timbre.saturation)flags|=128;
                node.setAttribute("timbreFlags",flags);node.setAttribute("timbreLowpass",f.timbre.lowpass);
            }
            node.setAttribute ("sfzAttack", f.attack); node.setAttribute ("sfzDecay", f.decay);
            node.setAttribute ("sfzSustain", f.sustain); node.setAttribute ("sfzRelease", f.release);
            if(f.hold!=0)node.setAttribute("sfzHold",f.hold);
            if(f.lowpassHz!=0)node.setAttribute("sfzLowpass",f.lowpassHz);
            if(f.cc1GainEnabled){
                StringArray gain;
                for(auto v:f.cc1Gain)gain.add(String(v,8));
                node.setAttribute("sfzCC1Default",f.cc1Default);
                node.setAttribute("sfzCC1Gain",gain.joinIntoString(","));
            }
            if(f.cc1SmoothMs!=5.f)node.setAttribute("sfzCC1SmoothMs",f.cc1SmoothMs);
            if(f.cc21ReleaseEnabled){
                StringArray times;
                for(auto v:f.cc21ReleaseSeconds)times.add(String(v,8));
                node.setAttribute("sfzCC21Default",f.cc21Default);
                node.setAttribute("sfzCC21Release",times.joinIntoString(","));
            }
            node.setAttribute ("sfzSustainLoop", f.sustainLoop); node.setAttribute ("sfzPowerFade", f.powerFade);
            node.setAttribute ("sfzVelocityTrack", f.velocityTrack); node.setAttribute ("sfzPan", f.pan);
            node.setAttribute ("sfzTranspose", f.transpose); node.setAttribute ("sfzKeyTrack", f.keyTrack);
            node.setAttribute ("sfzFadeInLow", f.fadeInLow); node.setAttribute ("sfzFadeInHigh", f.fadeInHigh);
            node.setAttribute ("sfzFadeOutLow", f.fadeOutLow); node.setAttribute ("sfzFadeOutHigh", f.fadeOutHigh);
        }
    }
    return xml;
}

Result decode (const XmlElement* xml, const File& base, Instrument& model, const File* registrationCatalog = nullptr)
{
    if (xml == nullptr || ! xml->hasTagName (documentTag) || (xml->getIntAttribute ("version") < 1 || xml->getIntAttribute ("version") > version)
        || xml->getNumChildElements() > maxZones + maxGroups + 1)
        return Result::fail ("Unsupported or invalid Studio Sampler instrument.");

    model.name = xml->getStringAttribute ("name", "Studio Sampler").substring (0, 120);
    if (model.name.trim().isEmpty()) model.name = "Studio Sampler";
    model.preset = xml->getStringAttribute ("preset").substring (0, 120);
    model.dirty = xml->getBoolAttribute ("dirty");
    model.sourceLibrary = xml->getStringAttribute ("sourceLibrary");
    model.sourceInstrument = xml->getStringAttribute ("sourceInstrument");
    std::optional<File> registration;
    std::optional<alchemy::Library> alchemyLibrary;
    if(xml->hasAttribute("sourceStageX")||xml->hasAttribute("sourceStageDepth")){
        const auto x=sfz::number(xml->getStringAttribute("sourceStageX").toStdString());
        const auto depth=sfz::number(xml->getStringAttribute("sourceStageDepth").toStdString());
        if(xml->getIntAttribute("version")<11||!x||!depth||*x< -1||*x>1||*depth<0||*depth>1)return Result::fail("Invalid source Stage position.");
        model.sourceStageHint=std::array<float,2>{float(*x),float(*depth)};
    }
    if (xml->hasAttribute("mixSamplesLevelDb") || xml->hasAttribute("mixSamplesPan")
        || xml->hasAttribute("mixSynthPan") || xml->hasAttribute("mixMasterPan"))
    {
        const auto readMix = [&](const char* attr, double lo, double hi) -> std::optional<double>
        {
            const auto value = sfz::number(xml->getStringAttribute(attr).toStdString());
            if (!value || !std::isfinite(*value) || *value<lo || *value>hi) return {};
            return value;
        };
        const auto level=readMix("mixSamplesLevelDb", -60, 12), samples=readMix("mixSamplesPan", -1, 1),
                   synth=readMix("mixSynthPan", -1, 1), master=readMix("mixMasterPan", -1, 1);
        if (xml->getIntAttribute("version") < 27 || !level || !samples || !synth || !master)
            return Result::fail("Invalid sampler layer mix settings.");
        model.mix = { float(*level), float(*samples), float(*synth), float(*master) };
    }
    if (xml->hasAttribute("hybridFactory"))
    {
        auto& h = model.hybrid;
        h.factoryId = xml->getStringAttribute("hybridFactory");
        const auto readHybrid = [&](const char* field, double min, double max, bool integer) -> std::optional<double>
        {
            const auto n = sfz::number(xml->getStringAttribute(field).toStdString());
            if (!n || !std::isfinite(*n) || *n < min || *n > max || (integer && std::floor(*n) != *n)) return {};
            return *n;
        };
        const auto level=readHybrid("hybridLevel",-60,0,false), low=readHybrid("hybridLow",0,127,true),
                   high=readHybrid("hybridHigh",0,127,true), cc=readHybrid("hybridCC",-1,127,true),
                   key=readHybrid("hybridSwitch",-1,127,true);
        if (xml->getIntAttribute("version") < 26 || obsidian::factoryPresetIndex(h.factoryId)<0
            || !level || !low || !high || !cc || !key || *low>*high)
            return Result::fail("Invalid or unavailable Obsidian synth layer.");
        h.levelDb=float(*level); h.low=int(*low); h.high=int(*high); h.cc=int(*cc); h.keyswitch=int(*key);
    }
    else if (xml->getIntAttribute("version") == 26)
    {
        // Departmental schema 26 described expanded World regions/velocity offsets,
        // while U2.8 schema 26 described a hybrid. Recognize only actual native evidence.
        int zones=0; bool native=false;
        for (auto* child : xml->getChildIterator())
            if (child->hasTagName("ZONE"))
            {
                ++zones;
                native = native || child->getIntAttribute("offsetController", -1)==131;
            }
        if (!native && zones<=8192)
            return Result::fail("Hybrid preset is missing its Obsidian sound.");
    }
    if (xml->hasAttribute("fxRack"))
    {
        const auto raw=xml->getStringAttribute("fxRack");
        if (xml->getIntAttribute("version")<28 || raw.isEmpty() || raw.length()>20000)
            return Result::fail("Invalid sampler effects rack.");
        FxRack rack;
        const auto slots=StringArray::fromTokens(raw,";",{});
        if (slots.size()>static_cast<int>(rack.size()*maxFxSlotsPerLane))
            return Result::fail("Too many sampler effects.");
        for (const auto& row : slots)
        {
            const auto fields=StringArray::fromTokens(row,":",{});
            if (fields.size()<3) return Result::fail("Invalid sampler effect slot.");
            const auto lane=sfz::integer(fields[0].toStdString());
            const auto kind=fxKindForId(fields[1].toStdString());
            if (!lane || *lane<0 || *lane>=static_cast<int>(rack.size()) || !kind
                || (fields[2]!="0" && fields[2]!="1"))
                return Result::fail("Unknown sampler effect or lane.");
            auto& chain=rack[static_cast<std::size_t>(*lane)];
            if (chain.size()>=maxFxSlotsPerLane) return Result::fail("Too many effects in this sampler lane.");
            auto slot=makeFxSlot(*kind);
            slot.bypassed=fields[2]=="1";
            const auto spec=fxSlotParameters(*kind);
            const bool hasIds=xml->getIntAttribute("version")>=32;
            if (fields.size()!=3+static_cast<int>(spec.size())+(hasIds?1:0))
                return Result::fail("Invalid sampler effect parameter count.");
            for (std::size_t i=0;i<spec.size();++i)
            {
                const auto value=sfz::number(fields[static_cast<int>(i)+3].toStdString());
                if (!value || !std::isfinite(*value) || *value<spec[i].low-1e-6 || *value>spec[i].high+1e-6)
                    return Result::fail("Invalid sampler effect parameter.");
                slot.values[i]=jlimit(spec[i].low,spec[i].high,static_cast<float>(*value));
            }
            if (hasIds)
            {
                slot.instanceId=fields[fields.size()-1].toStdString();
                if (!validFxIdentity(slot.instanceId)) return Result::fail("Invalid sampler effect identity.");
            }
            chain.push_back(slot);
        }
        if (!validFxRack(rack)) return Result::fail("Invalid sampler effects rack settings.");
        model.fxRack=std::move(rack);
    }
    else if (xml->getIntAttribute("version")==28)
        return Result::fail("Missing sampler effects rack.");
    model.design = {};
    int designNodes = 0;
    const auto designVersion=xml->getIntAttribute("version");
    for (auto* node : xml->getChildIterator())
    {
        if (!node->hasTagName("DESIGN")) continue;
        if (++designNodes != 1 || designVersion < 29
            || node->getNumChildElements() > InstrumentDesign::maxControls)
            return Result::fail("Invalid instrument design section.");
        const auto readWallpaper=[&](const char* key,MemoryBlock& output,bool allowEmpty)
        {
            const auto data = node->getStringAttribute(key);
            if (allowEmpty && data.isEmpty()) { output.reset(); return true; }
            const auto advertised = sfz::integer(data.upToFirstOccurrenceOf(".", false, false).toStdString());
            return data.containsChar('.') && advertised && *advertised > 0
                && *advertised <= int(InstrumentDesign::maxWallpaperBytes)
                && data.length() == data.indexOfChar('.') + 1 + (*advertised * 8 + 5) / 6
                && output.fromBase64Encoding(data)
                && output.getSize() == static_cast<std::size_t>(*advertised);
        };
        if (node->hasAttribute("wallpaperPng") && !readWallpaper("wallpaperPng",model.design.wallpaper,false))
            return Result::fail("Invalid instrument wallpaper.");
        if (node->hasAttribute("dockWallpaperPng"))
        {
            if(designVersion<34 || !readWallpaper("dockWallpaperPng",model.design.dockWallpaper.emplace(),true))
                return Result::fail("Invalid dock wallpaper.");
        }
        if (node->hasAttribute("transportWallpaperPng"))
        {
            if(designVersion<34 || !readWallpaper("transportWallpaperPng",model.design.transportWallpaper.emplace(),true))
                return Result::fail("Invalid transport wallpaper.");
        }
        const auto readTitle=[&](const String& prefix,DesignTitle& t,int minVersion)
        {
            const auto has=[&](const char* key){return node->hasAttribute(prefix+key);};
            const auto get=[&](const char* key){return node->getStringAttribute(prefix+key);};
            const bool hasTitle=has("Text")||has("Font")||has("Size")||has("Ink")||has("Visible")
                ||has("X")||has("Y")||has("W")||has("H")||has("Align");
            if(!hasTitle) return true;
            const auto integer=[&](const char* key){return sfz::integer(get(key).toStdString());};
            const auto size=integer("Size"), visible=integer("Visible"), x=integer("X"),
                y=integer("Y"),w=integer("W"), h=integer("H"), align=integer("Align");
            if(designVersion<minVersion || !has("Text") || !has("Font")
                || !has("Ink") || !size || !visible || (*visible!=0 && *visible!=1)
                || !x || !y || !w || !h || !align || !parseDesignTextColour(get("Ink"),t.colour))
                return false;
            t.text=get("Text"); t.font=get("Font");
            t.size=*size; t.visible=*visible!=0; t.bounds={*x,*y,*w,*h}; t.alignment=*align;
            return true;
        };
        if(!readTitle("title",model.design.title,33) || !readTitle("dockTitle",model.design.dockTitle,34)
            || !readTitle("transportTitle",model.design.transportTitle,34))
            return Result::fail("Invalid instrument title appearance.");
        for (auto* element : node->getChildIterator())
        {
            if (!element->hasTagName("CONTROL") || element->getNumChildElements() != 0)
                return Result::fail("Invalid instrument design control.");
            const auto read = [&](const char* key) { return sfz::integer(element->getStringAttribute(key).toStdString()); };
            const auto type=read("type"), binding=read("binding"), number=read("number"),
                       x=read("x"), y=read("y"), w=read("w"), h=read("h"),
                       full=read("full"), dock=read("dock"), transport=read("transport");
            const auto flag=[](const auto& v){ return v && (*v == 0 || *v == 1); };
            if (!type || *type<0 || *type>2 || !binding || *binding<0 || *binding>(designVersion>=32?2:1) || !number
                || !x || !y || !w || !h || !flag(full) || !flag(dock) || !flag(transport))
                return Result::fail("Invalid instrument control properties.");
            const bool hasAppearance=element->hasAttribute("skin") || element->hasAttribute("colour") || element->hasAttribute("vertical");
            auto skin=std::optional<int>{0}, colour=std::optional<int>{0}, vertical=std::optional<int>{0};
            if(hasAppearance)
            {
                skin=read("skin"); colour=read("colour"); vertical=read("vertical");
                if(designVersion<30 || !skin || *skin<0 || *skin>=designSkinCount || !colour || !flag(vertical))
                    return Result::fail("Invalid instrument control appearance.");
            }
            ControlTypography typography;
            if(element->hasAttribute("labelVisible") || element->hasAttribute("valueVisible")
                || element->hasAttribute("labelInk") || element->hasAttribute("valueInk"))
            {
                const auto labelVisible=read("labelVisible"), valueVisible=read("valueVisible");
                if(designVersion<33 || !flag(labelVisible) || !flag(valueVisible)
                    || !element->hasAttribute("labelInk") || !element->hasAttribute("valueInk")
                    || !parseDesignTextColour(element->getStringAttribute("labelInk"),typography.labelColour)
                    || !parseDesignTextColour(element->getStringAttribute("valueInk"),typography.valueColour))
                    return Result::fail("Invalid instrument control typography.");
                typography.showLabel=*labelVisible!=0; typography.showValue=*valueVisible!=0;
            }
            model.design.controls.push_back({
                element->getStringAttribute("id"), element->getStringAttribute("label"),
                static_cast<DesignControlType>(*type), {*x,*y,*w,*h},
                static_cast<DesignBinding>(*binding), *number, *full!=0, *dock!=0, *transport!=0,
                static_cast<DesignSkin>(*skin), *colour, *vertical!=0,
                {element->getStringAttribute("fxInstance"),element->getStringAttribute("fxParameter")}, typography
            });
            auto& c=model.design.controls.back();
            const auto parseBounds=[&](const char* key,std::optional<Rectangle<int>>& target)
            {
                if(!element->hasAttribute(key)) return true;
                if(designVersion<34) return false;
                const auto values=StringArray::fromTokens(element->getStringAttribute(key),",",{});
                if(values.size()!=4) return false;
                const auto bx=sfz::integer(values[0].toStdString()),by=sfz::integer(values[1].toStdString()),
                           bw=sfz::integer(values[2].toStdString()),bh=sfz::integer(values[3].toStdString());
                if(!bx||!by||!bw||!bh) return false;
                target=Rectangle<int>{*bx,*by,*bw,*bh};
                return true;
            };
            if(!parseBounds("dockBounds",c.dockBounds) || !parseBounds("transportBounds",c.transportBounds))
                return Result::fail("Invalid instrument surface geometry.");
        }
        if (auto valid=validateInstrumentDesign(model.design); valid.failed()) return valid;
    }
    if ((designVersion == 29 || designVersion == 30) && (designNodes != 1 || model.design.empty()))
        return Result::fail("Missing instrument design.");
    if (designVersion==34 && !model.design.hasSurfaceLayouts())
        return Result::fail("Missing instrument surface layout.");
    if (designVersion==32 && !std::ranges::any_of(model.design.controls,
            [](const auto& c){return c.binding==DesignBinding::Effect;}))
        return Result::fail("Missing sampler effect controls.");
    if(designVersion==33 && !model.design.hasTypography())
        return Result::fail("Missing sampler typography.");
    auto& s = model.settings;
    s.attack = bounded (*xml, "attack", s.attack, 0, 10);
    s.decay = bounded (*xml, "decay", s.decay, 0, 10);
    s.sustain = bounded (*xml, "sustain", s.sustain, 0, 1);
    s.release = bounded (*xml, "release", s.release, 0, 15);
    s.gainDb = bounded (*xml, "gain", s.gainDb, -60, 12);
    if (designVersion == 31 || xml->hasAttribute("modWheelDepthDb"))
    {
        const auto depth = sfz::number(xml->getStringAttribute("modWheelDepthDb").toStdString());
        if (designVersion < 31 || !depth || !std::isfinite(*depth) || *depth <= 0 || *depth > Settings::maxModWheelDepthDb)
            return Result::fail("Invalid mod-wheel volume depth.");
        s.modWheelDepthDb = static_cast<float>(*depth);
    }
    if (xml->hasAttribute("velocityVolumeAmount"))
    {
        const auto amount = sfz::number(xml->getStringAttribute("velocityVolumeAmount").toStdString());
        if (xml->getIntAttribute("version") < 25 || !amount || !std::isfinite(*amount) || *amount < 0 || *amount > 100)
            return Result::fail("Invalid velocity to volume amount.");
        s.velocityVolumeAmount = static_cast<float>(*amount);
    }
    if (xml->hasAttribute("instrumentEqHz") || xml->hasAttribute("instrumentEqDb") || xml->hasAttribute("instrumentEqQ"))
    {
        const auto readEq = [&](const char* key, float& target, double lo, double hi)
        {
            const auto n = sfz::number(xml->getStringAttribute(key).toStdString());
            if (!n || !std::isfinite(*n) || *n < lo || *n > hi) return false;
            target = static_cast<float>(*n);
            return true;
        };
        if (xml->getIntAttribute("version") < 24
            || !readEq("instrumentEqHz", s.eqHz, 20, 18000)
            || !readEq("instrumentEqDb", s.eqDb, -18, 18)
            || !readEq("instrumentEqQ", s.eqQ, .2, 10))
            return Result::fail("Invalid instrument EQ settings.");
    }
    s.semitones = bounded (*xml, "tune", s.semitones, -24, 24);
    s.bendRange = bounded (*xml, "bend", s.bendRange, 0, 24);
    s.polyphony = jlimit (1, maxVoices, xml->getIntAttribute ("voices", s.polyphony));
    if(xml->hasAttribute("sourceOffsetOverride")){
        const auto value=sfz::integer(xml->getStringAttribute("sourceOffsetOverride").toStdString());
        if(xml->getIntAttribute("version")<18||!value||*value<0||*value>127)return Result::fail("Invalid instrument Offset control.");
        s.sourceOffsetOverride=*value;
    }
    if(xml->hasAttribute("pedalMode")){
        auto mode=sfz::integer(xml->getStringAttribute("pedalMode").toStdString());
        if(xml->getIntAttribute("version")<7||!mode||*mode<0||*mode>4
            ||(*mode==3&&xml->getIntAttribute("version")<15)
            ||(*mode==4&&xml->getIntAttribute("version")<16))
            return Result::fail("Invalid native sampler pedal mode.");
        s.pedalMode=static_cast<PedalMode>(*mode);
    }
    if(xml->hasAttribute("compactStreaming")){
        if(xml->getIntAttribute("version")<19)return Result::fail("Compact streaming preference requires schema 19.");
        model.compactStreaming=xml->getBoolAttribute("compactStreaming");
    }
    const auto readKnob = [&] (const char* name, float& knob)
    {
        if (! xml->hasAttribute (name)) return true;
        const auto value = sfz::number (xml->getStringAttribute (name).toStdString());
        if (xml->getIntAttribute ("version") < 21 || ! value || *value < 0 || *value > 127) return false;
        knob = static_cast<float> (*value);
        return true;
    };
    if (! readKnob ("pianoReleaseVolume", s.pianoReleaseVolume) || ! readKnob ("pianoReleaseDecay", s.pianoReleaseDecay)
        || ! readKnob ("pianoCrossfade", s.pianoCrossfade) || ! readKnob ("pianoDynamicRange", s.pianoDynamicRange))
        return Result::fail ("Invalid native piano controls.");
    if (xml->hasAttribute ("pianoDecayTimes"))
    {
        const auto seconds = StringArray::fromTokens (xml->getStringAttribute ("pianoDecayTimes"), ",", {});
        if (xml->getIntAttribute ("version") < 21 || seconds.size() != 128)
            return Result::fail ("Invalid piano release decay curve.");
        for (int i = 0; i < seconds.size(); ++i)
        {
            const auto v = sfz::number (seconds[i].toStdString());
            if (! v || *v < .01 || *v > 100) return Result::fail ("Invalid piano release decay point.");
            s.pianoDecayTimes[static_cast<std::size_t> (i)] = static_cast<float> (*v);
        }
        s.pianoDecayAvailable = true;
    }
    const int groupCapacity=xml->getIntAttribute("version")>=14?maxGroups:previousGroupCapacity;
    if (xml->getChildByName ("GROUP")) model.groups.clear();
    for (auto* child : xml->getChildIterator())
    {
        if (child->hasTagName ("DESIGN")) continue;
        if (child->hasTagName ("GROUP"))
        {
            const int id = child->getIntAttribute ("id", -1);
            if (id < 0 || id >= groupCapacity) return Result::fail ("Invalid instrument group.");
            auto found = std::find_if (model.groups.begin(), model.groups.end(), [id] (auto& g) { return g.id == id; });
            if (found != model.groups.end()) return Result::fail ("Duplicate instrument group.");
            else
            {
                InstrumentGroup g { id, child->getStringAttribute ("name").substring (0, 120) };
                auto& p = g.playback; p.id = id;
                p.trigger = static_cast<GroupTrigger> (child->getIntAttribute ("trigger"));
                if(child->hasAttribute("noteOverlap")){
                    const auto gate=sfz::integer(child->getStringAttribute("noteOverlap").toStdString());
                    if(xml->getIntAttribute("version")<25||!gate||*gate<0||*gate>1)return Result::fail("Invalid native note-overlap gate.");
                    p.noteOverlap=*gate;
                }
                p.key = child->getIntAttribute ("key", 24); p.controller = child->getIntAttribute ("cc", 20);
                p.ccLow = child->getIntAttribute ("ccLow", 0); p.ccHigh = child->getIntAttribute ("ccHigh", 127);
                if(child->hasAttribute("ccInitial")){
                    const auto value=sfz::integer(child->getStringAttribute("ccInitial").toStdString());
                    if(xml->getIntAttribute("version")<21||!value||*value<0||*value>127)return Result::fail("Invalid authored gate default.");
                    p.ccInitial=*value;
                }
                p.channel = child->getIntAttribute ("channel"); p.mute = child->getBoolAttribute ("mute"); p.solo = child->getBoolAttribute ("solo");
                p.releaseTrigger = child->getBoolAttribute ("releaseTrigger");
                p.switchDefault = child->getIntAttribute ("switchDefault", -2);
                if(child->hasAttribute("keyHigh")||child->hasAttribute("switchLow")||child->hasAttribute("switchHigh")||child->hasAttribute("releaseKey")||child->hasAttribute("extraCC")){
                    if(xml->getIntAttribute("version")<9)return Result::fail("Extended conditions require native sampler version 9.");
                    p.keyHigh=child->getIntAttribute("keyHigh",-1);p.switchLow=child->getIntAttribute("switchLow",-1);p.switchHigh=child->getIntAttribute("switchHigh",-1);
                    p.releaseKey=child->getBoolAttribute("releaseKey");
                    if(child->hasAttribute("extraCC")){
                        StringArray entries;entries.addTokens(child->getStringAttribute("extraCC"),",","");
                        if(entries.isEmpty()||entries.size()>maxAdditionalConditions)return Result::fail("Invalid extended controller conditions.");
                        for(const auto& entry:entries){
                            StringArray parts;parts.addTokens(entry,":","");
                            if(parts.size()!=3&&(parts.size()!=4||xml->getIntAttribute("version")<21))return Result::fail("Invalid extended controller condition.");
                            const auto cc=sfz::integer(parts[0].toStdString()),lo=sfz::integer(parts[1].toStdString()),hi=sfz::integer(parts[2].toStdString());
                            const auto initial=parts.size()==4?sfz::integer(parts[3].toStdString()):std::optional<int>(-1);
                            if(!cc||!lo||!hi||!initial||(parts.size()==4&&(*initial<0||*initial>127)))return Result::fail("Invalid extended controller condition.");
                            p.extraCc[static_cast<std::size_t>(p.extraCcCount++)]={*cc,*lo,*hi,*initial};
                        }
                    }
                }
                if (! validGroup (p)) return Result::fail ("Invalid group trigger configuration.");
                model.groups.push_back (std::move (g));
            }
            continue;
        }
        if (model.zones.size() >= (xml->getIntAttribute("version")>=26 ? maxZones : xml->getIntAttribute("version")>=14 ? 8192 : previousZoneCapacity))
            return Result::fail ("Too many sample zones for this preset schema.");
        if (! child->hasTagName ("ZONE")) return Result::fail ("Invalid sample zone.");
        SampleZone entry;
        if (child->hasAttribute("alchemyRecording"))
        {
            entry.alchemyPath=child->getStringAttribute("alchemyRecording");
            if (entry.alchemyPath.isEmpty() || alchemy::relativeRecording(entry.alchemyPath)!=entry.alchemyPath
                || child->hasAttribute("sfOffset") || child->hasAttribute("file") || child->hasAttribute("relative"))
                return Result::fail("Invalid Alchemy library reference.");
            if (!alchemyLibrary) alchemyLibrary=alchemy::Library::read();
            entry.problem=alchemyLibrary->resolve(entry.alchemyPath,entry.file).getErrorMessage();
        }
        else
        {
            const auto absolute = child->getStringAttribute ("file");
            const auto relative = child->getStringAttribute ("relative");
            if (File::isAbsolutePath (absolute)) entry.file = File (absolute);
            if (base != File() && relative.isNotEmpty() && ! File::isAbsolutePath (relative))
            {
                const auto candidate = base.getChildFile (relative);
                if (candidate.isAChildOf (base) && (entry.file == File() || (! entry.file.existsAsFile() && candidate.existsAsFile())))
                    entry.file = candidate;
            }
            if (registrationCatalog && !entry.file.existsAsFile() && library::isPoolRecording(entry.file))
            {
                if (!registration) registration = library::registeredInstrumentRoot(model.sourceLibrary, model.sourceInstrument, *registrationCatalog);
                if (const auto relocated = library::relocatedRecording(*registration, entry.file); relocated != File())
                    entry.file = relocated;
            }
            if (entry.file == File()) return Result::fail ("Invalid sample reference.");
        }
        if (child->hasAttribute ("sfOffset"))
        {
            const auto offset = child->getStringAttribute ("sfOffset");
            SoundFontSample source { offset.getLargeIntValue(), child->getIntAttribute ("sfFrames"),
                                     child->getIntAttribute ("sfRate") };
            if (xml->getIntAttribute ("version") < 4 || ! entry.file.hasFileExtension ("sf2")
                || ! offset.containsOnly ("0123456789") || source.offset < 12
                || source.frames < 2 || source.frames > static_cast<int> (maxSampleBytes / sizeof (float))
                || source.rate < 1000 || source.rate > 768000)
                return Result::fail ("Invalid embedded SoundFont sample reference.");
            entry.soundFont = source;
        }
        entry.folder = child->getIntAttribute ("folder");
        auto& z = entry.mapping;
        z.start = child->getIntAttribute ("start");
        z.end = child->getIntAttribute ("end");
        if (entry.folder < 0 || entry.folder >= groupCapacity || z.start < 0 || z.end < 0 || (z.end && z.end <= z.start))
            return Result::fail ("Invalid sample boundaries or group.");
        z.root = child->getIntAttribute ("root", z.root);
        z.low = child->getIntAttribute ("low", z.low);
        z.high = child->getIntAttribute ("high", z.high);
        z.soft = child->getIntAttribute ("soft", z.soft);
        z.hard = child->getIntAttribute ("hard", z.hard);
        z.gainDb = bounded (*child, "gain", z.gainDb, -60, 12);
        z.cents = bounded (*child, "cents", z.cents, -100, 100);
        z.oneShot = child->getBoolAttribute ("oneShot");
        z.loop = child->getBoolAttribute ("loop");
        z.reverse=child->getBoolAttribute("reverse");z.pingPong=child->getBoolAttribute("pingPong");
        z.loopStart = child->getIntAttribute ("loopStart");
        z.loopEnd = child->getIntAttribute ("loopEnd");
        if(child->hasAttribute("splitStart")||child->hasAttribute("splitEnd"))
        {
            const auto a=sfz::integer(child->getStringAttribute("splitStart").toStdString());
            const auto b=sfz::integer(child->getStringAttribute("splitEnd").toStdString());
            if(xml->getIntAttribute("version")<36||!a||!b||*a<0||*b<=*a)
                return Result::fail("Invalid split recording continuation.");
            z.splitStart=*a;z.splitEnd=*b;
        }
        z.group = child->getIntAttribute ("group");
        if(z.group>(xml->getIntAttribute("version")>=19?maxSequences:previousSequenceCapacity))return Result::fail("Round-robin group exceeds preset schema capacity.");
        if(child->hasAttribute("sequenceLength")||child->hasAttribute("sequencePosition")){
            const auto length=sfz::integer(child->getStringAttribute("sequenceLength").toStdString());
            const auto position=sfz::integer(child->getStringAttribute("sequencePosition").toStdString());
            if(xml->getIntAttribute("version")<12||!length||!position||*length<2||*length>100||*position<1||*position>*length||z.group<1)return Result::fail("Invalid explicit sequence position.");
            z.sequenceLength=*length;z.sequencePosition=*position;
        }
        if(z.loop&&z.loopStart<z.start&&xml->getIntAttribute("version")<12)return Result::fail("Playback inside loop requires native sampler version 12.");
        if(child->hasAttribute("chokeGroup")||child->hasAttribute("offBy")||child->hasAttribute("chokeSeconds")){
            if(xml->getIntAttribute("version")<9)return Result::fail("Choke mapping requires native sampler version 9.");
            const auto group=sfz::integer(child->getStringAttribute("chokeGroup","0").toStdString());
            const auto off=sfz::integer(child->getStringAttribute("offBy","0").toStdString());
            const auto duration=sfz::number(child->getStringAttribute("chokeSeconds","0.01").toStdString());
            if(!group||!off||!duration||*group<0||*off<0||*duration<0||*duration>100)return Result::fail("Invalid timed choke mapping.");
            z.chokeGroup=*group;z.offBy=*off;z.chokeSeconds=float(*duration);
        }
        if(child->hasAttribute("silentTrigger")){
            if(xml->getIntAttribute("version")<24||child->getStringAttribute("silentTrigger")!="1"||z.chokeGroup<=0)
                return Result::fail("Invalid native silent choke trigger.");
            z.silentTrigger=true;
        }
        if(child->hasAttribute("randomLow")||child->hasAttribute("randomHigh")){
            const auto lo=sfz::number(child->getStringAttribute("randomLow").toStdString()),hi=sfz::number(child->getStringAttribute("randomHigh").toStdString());
            if(xml->getIntAttribute("version")<23||!lo||!hi||*lo<0||*hi>1||*lo>*hi)return Result::fail("Invalid native random gate.");
            z.randomLow=*lo;z.randomHigh=*hi;
        }
        z.loopCrossfade = child->getIntAttribute ("loopCrossfade", -1);
        z.fadeIn = child->getIntAttribute ("fadeIn"); z.fadeOut = child->getIntAttribute ("fadeOut");
        for (std::size_t i = 0; i < z.controllerFades.size(); ++i)
        {
            const auto suffix = i == 0 ? String() : String(static_cast<int>(i + 1));
            const auto ccKey = "crossfadeCC" + suffix, lowKey = "crossfadeLow" + suffix;
            const auto highKey = "crossfadeHigh" + suffix, fallingKey = "crossfadeFalling" + suffix;
            if (!child->hasAttribute(ccKey) && !child->hasAttribute(lowKey)
                && !child->hasAttribute(highKey) && !child->hasAttribute(fallingKey)) continue;
            const auto get = [&] (const String& key) { return sfz::integer(child->getStringAttribute(key).toStdString()); };
            const auto cc = get(ccKey), low = get(lowKey), high = get(highKey), falling = get(fallingKey);
            if (xml->getIntAttribute("version") < (i == 0 ? 22 : 23) || !cc || !low || !high || !falling
                || *cc < 0 || *cc > 127 || *low < 0 || *low >= *high || *high > 127 || (*falling != 0 && *falling != 1))
                return Result::fail("Invalid sampler controller crossfade at slot " + String(static_cast<int>(i + 1)) + ".");
            z.controllerFades[i] = { *cc, *low, *high, *falling != 0 };
        }
        if (child->getBoolAttribute ("sfz"))
        {
            auto& f = z.sfz; f.enabled = true;
            bool hasRt=false;
            for(int i=0;i<5;++i)hasRt|=child->hasAttribute("rtDecay"+String(i));
            if(hasRt){
                if(xml->getIntAttribute("version")<20)return Result::fail("Release decay requires schema 20.");
                for(int i=0;i<5;++i){
                    const auto v=sfz::number(child->getStringAttribute("rtDecay"+String(i)).toStdString());
                    if(!v||*v<0||*v>200)return Result::fail("Invalid native release decay.");
                    f.releaseDecay[static_cast<std::size_t>(i)]=float(*v);
                }
            }
            if(child->hasAttribute("sourcePolyGroup")||child->hasAttribute("sourcePolyphony")||child->hasAttribute("sourceNotePolyphony")){
                const auto group=sfz::integer(child->getStringAttribute("sourcePolyGroup").toStdString());
                const auto count=sfz::integer(child->getStringAttribute("sourcePolyphony").toStdString());
                const auto notes=sfz::integer(child->getStringAttribute("sourceNotePolyphony").toStdString());
                if(xml->getIntAttribute("version")<13||!group||!count||!notes||*group<0||*count<0||*count>maxVoices||*notes<0||*notes>maxVoices||(*count&&!*group))
                    return Result::fail("Invalid source polyphony scope.");
                f.sourcePolyGroup=*group;f.sourcePolyphony=*count;f.sourceNotePolyphony=*notes;
            }
            if(child->hasAttribute("sourceBendUp")||child->hasAttribute("sourceBendDown")){
                const auto up=sfz::integer(child->getStringAttribute("sourceBendUp").toStdString()),down=sfz::integer(child->getStringAttribute("sourceBendDown").toStdString());
                if(xml->getIntAttribute("version")<12||!up||!down||*up<0||*up>2400||*down>0||*down< -2400)return Result::fail("Invalid source pitch bend.");
                f.sourceBend=true;f.bendUpCents=*up;f.bendDownCents=*down;
            }
            if(child->hasAttribute("sourceGainDb")){
                const auto gain=sfz::number(child->getStringAttribute("sourceGainDb").toStdString());
                if(xml->getIntAttribute("version")<12||!gain||*gain<0||*gain>48)return Result::fail("Invalid source gain.");
                f.sourceGainDb=float(*gain);
            }
            if(child->hasAttribute("modProgram")){
                if(xml->getIntAttribute("version")<10||!decodeMod(child->getStringAttribute("modProgram").toStdString(),f.mod))return Result::fail("Invalid native modulation program.");
            }
            if(child->hasAttribute("timbreFlags")||child->hasAttribute("timbreLowpass")){
                const auto flags=sfz::integer(child->getStringAttribute("timbreFlags").toStdString());
                const auto lowpass=sfz::integer(child->getStringAttribute("timbreLowpass").toStdString());
                if(xml->getIntAttribute("version")<11||!flags||*flags<0||*flags>255||!lowpass)return Result::fail("Invalid native timbre configuration.");
                for(int i=0;i<3;++i){f.timbre.eqEnabled[i]=(*flags&(1<<i))!=0;f.timbre.eqCents[i]=(*flags&(1<<(i+3)))!=0;}
                f.timbre.panWidth=(*flags&64)!=0;f.timbre.saturation=(*flags&128)!=0;f.timbre.lowpass=*lowpass;
                if(!validTimbre(f.timbre)||!f.mod.active)return Result::fail("Invalid native timbre program.");
            }
            if(xml->getIntAttribute("version")<22&&expandedMod(f.mod))return Result::fail("Expanded modulation requires schema 22.");
            if(xml->getIntAttribute("version")<11&&hasTimbreMod(f.mod))return Result::fail("Timbre modulation requires schema 11.");
            if (child->hasAttribute ("sfzPianoControls") || child->hasAttribute ("sfzPianoRelease")
                || child->hasAttribute ("sfzPianoCrossfadeDepth"))
            {
                const auto depth = sfz::number (child->getStringAttribute ("sfzPianoCrossfadeDepth").toStdString());
                if (xml->getIntAttribute ("version") < 21 || ! child->getBoolAttribute ("sfzPianoControls")
                    || ! depth || *depth < 0 || *depth > 2) return Result::fail ("Invalid reviewed piano control mapping.");
                f.pianoControls = true;
                f.pianoReleaseSample = child->getBoolAttribute ("sfzPianoRelease");
                f.pianoCrossfadeDepth = static_cast<float> (*depth);
            }
            const auto readShape = [&] (const char* name, float& shape)
            {
                if (! child->hasAttribute (name)) return true;
                const auto value = sfz::number (child->getStringAttribute (name).toStdString());
                if (xml->getIntAttribute ("version") < 21 || ! value || std::abs (*value) > 25) return false;
                shape = static_cast<float> (*value);
                return true;
            };
            if (! readShape ("sfzAttackShape", f.shape.attack) || ! readShape ("sfzDecayShape", f.shape.decay)
                || ! readShape ("sfzReleaseShape", f.shape.release)) return Result::fail ("Invalid native envelope shape.");
            f.attack = bounded (*child, "sfzAttack", 0, 0, 100);
            f.decay = bounded (*child, "sfzDecay", 0, 0, f.shape.active() ? 150.f : 100.f);
            f.sustain = bounded (*child, "sfzSustain", 1, 0, 1);
            f.release = bounded (*child, "sfzRelease", 0.001f, 0, 100);
            f.hold=bounded(*child,"sfzHold",0,0,100);
            f.lowpassHz=bounded(*child,"sfzLowpass",0,0,20000);
            if(child->hasAttribute("sfzCC1SmoothMs")||child->hasAttribute("sfzCC21Release")){
                if(xml->getIntAttribute("version")<8)return Result::fail("Source controller timing requires schema 8.");
                if(child->hasAttribute("sfzCC1SmoothMs")){
                    const auto smooth=sfz::number(child->getStringAttribute("sfzCC1SmoothMs").toStdString());
                    if(!smooth||*smooth<0||*smooth>10000)return Result::fail("Invalid CC1 smoothing.");
                    f.cc1SmoothMs=float(*smooth);
                }
                if(child->hasAttribute("sfzCC21Release")){
                    const auto raw=child->getStringAttribute("sfzCC21Release");
                    if(raw.length()>4096)return Result::fail("Oversized CC21 release table.");
                    const auto fields=StringArray::fromTokens(raw,",","");
                    const auto initial=sfz::integer(child->getStringAttribute("sfzCC21Default").toStdString());
                    if(fields.size()!=128||!initial||*initial<0||*initial>127)return Result::fail("Invalid CC21 release table/default.");
                    f.cc21ReleaseEnabled=true;f.cc21Default=*initial;
                    for(int i=0;i<128;++i){
                        const auto t=sfz::number(fields[i].toStdString());
                        if(!t||*t<0||*t>100)return Result::fail("Invalid CC21 release time.");
                        f.cc21ReleaseSeconds[static_cast<std::size_t>(i)]=float(*t);
                    }
                }
            }
            if(child->hasAttribute("sfzCC1Gain")){
                if(xml->getIntAttribute("version")<6)return Result::fail("CC1 gain requires Studio Sampler schema 6.");
                const auto raw=child->getStringAttribute("sfzCC1Gain");
                if(raw.length()>4096)return Result::fail("Oversized CC1 gain table.");
                const auto fields=StringArray::fromTokens(raw,",","");
                const auto initial=sfz::integer(child->getStringAttribute("sfzCC1Default").toStdString());
                if(fields.size()!=128||!initial||*initial<0||*initial>127)return Result::fail("Invalid CC1 gain table or default.");
                f.cc1GainEnabled=true;f.cc1Default=*initial;
                for(int i=0;i<128;++i){
                    const auto gain=sfz::number(fields[i].toStdString());
                    if(!gain||*gain<0||*gain>16)return Result::fail("Invalid CC1 gain value.");
                    f.cc1Gain[static_cast<std::size_t>(i)]=static_cast<float>(*gain);
                }
            }
            f.sustainLoop = child->getBoolAttribute ("sfzSustainLoop");
            f.powerFade = child->getBoolAttribute ("sfzPowerFade", true);
            f.velocityTrack = bounded (*child, "sfzVelocityTrack", 100, -100, 100);
            f.pan = bounded (*child, "sfzPan", 0, -100, 100);
            f.transpose = child->getIntAttribute ("sfzTranspose");
            f.keyTrack = child->getIntAttribute ("sfzKeyTrack", 100);
            f.fadeInLow = child->getIntAttribute ("sfzFadeInLow");
            f.fadeInHigh = child->getIntAttribute ("sfzFadeInHigh");
            f.fadeOutLow = child->getIntAttribute ("sfzFadeOutLow", 127);
            f.fadeOutHigh = child->getIntAttribute ("sfzFadeOutHigh", 127);
        }
        if(child->hasAttribute("offsetController")||child->hasAttribute("offsetDepth")||child->hasAttribute("offsetDefault"))
        {
            const auto cc=sfz::integer(child->getStringAttribute("offsetController").toStdString());
            const auto depth=sfz::integer(child->getStringAttribute("offsetDepth").toStdString());
            const auto initial=sfz::integer(child->getStringAttribute("offsetDefault").toStdString());
            if(xml->getIntAttribute("version")<14||!cc||*cc<0||(*cc>127&&(*cc!=131||xml->getIntAttribute("version")<26))||!depth||!initial||*initial<0||*initial>127)
                return Result::fail("Invalid trigger-time sample offset.");
            z.offsetController=*cc;z.offsetDepth=*depth;z.offsetDefault=*initial;
        }
        if(child->hasAttribute("randomOffsetDepth"))
        {
            const auto depth=sfz::integer(child->getStringAttribute("randomOffsetDepth").toStdString());
            if(xml->getIntAttribute("version")<17||!depth)return Result::fail("Invalid random sample offset.");
            z.randomOffsetDepth=*depth;
        }
        if(child->hasAttribute("sourceOffsetDepth")||child->hasAttribute("sourceOffsetDefault")){
            const auto depth=sfz::integer(child->getStringAttribute("sourceOffsetDepth").toStdString());
            const auto initial=sfz::integer(child->getStringAttribute("sourceOffsetDefault").toStdString());
            if(xml->getIntAttribute("version")<18||!depth||!initial||*initial<0||*initial>127)return Result::fail("Invalid source Offset route.");
            z.sourceOffsetDepth=*depth;z.sourceOffsetDefault=*initial;
        }
        if (! validMapping (z) || z.loopStart < 0 || z.loopEnd < z.loopStart
            || (z.loop && ! validLoop (z, std::numeric_limits<int>::max())))
            return Result::fail ("A sample zone has an invalid key, velocity or loop range.");
        model.zones.push_back (std::move (entry));
    }
    struct ExplicitSequence { int length=0; bool legacy=false; std::set<int> positions; };
    std::map<int,ExplicitSequence> explicitSequences;
    for(const auto& e:model.zones){
        const auto& z=e.mapping;
        if(!z.group)continue;
        auto& seq=explicitSequences[z.group];
        if(z.sequenceLength==0)seq.legacy=true;
        else{
            if(seq.length&&seq.length!=z.sequenceLength)return Result::fail("Inconsistent explicit sequence length.");
            seq.length=z.sequenceLength;seq.positions.insert(z.sequencePosition);
        }
    }
    for(const auto& [id,seq]:explicitSequences)
        if(seq.length&&(seq.legacy||int(seq.positions.size())!=seq.length))
            return Result::fail("Incomplete or mixed explicit sequence positions.");
    for (const auto& z : model.zones)
        if (std::none_of (model.groups.begin(), model.groups.end(), [&] (auto& g) { return g.id == z.folder; })) return Result::fail ("Zone references a missing group.");
    return Result::ok();
}

std::size_t sampleBytes (const Instrument& model, unsigned* sampleCount = nullptr)
{
    std::size_t bytes = 0;
    std::unordered_set<const Sample*> counted;
    counted.reserve(model.zones.size());
    for (const auto& zone : model.zones)
        if (const auto* sample = zone.mapping.sample.get(); sample != nullptr
            && counted.insert(sample).second)
        {
            bytes += sample->bytes();
        }
    if (sampleCount) *sampleCount = static_cast<unsigned> (counted.size());
    return bytes;
}

bool decodeFrames (AudioFormatReader& reader, int first, int count, float* left, float* right)
{
    float* channels[] { left, right };
    AudioBuffer<float> buffer (channels, right ? 2 : 1, count);
    if (! reader.read (&buffer, 0, count, first, true, right != nullptr)) return false;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int frame = 0; frame < count; ++frame)
        {
            auto& value = channels[ch][frame];
            value = std::isfinite (value) ? jlimit (-1.0f, 1.0f, value) : 0.0f;
        }
    return true;
}

// Keep a bounded number of seekable file readers across all instruments.
// Only import, disk-worker and offline render threads can call this pool.
class SampleReaderPool
{
    struct Entry
    {
        File file;
        int64 size = 0, modified = 0;
        std::unique_ptr<AudioFormatReader> reader;
    };
public:
    bool read (const File& file, int64 size, int64 modified, int first, int count, float* left, float* right)
    {
        std::lock_guard lock (mutex);
        if (file.getSize() != size || file.getLastModificationTime().toMilliseconds() != modified) return false;
        auto found = std::find_if (entries.begin(), entries.end(), [&] (const auto& e)
        { return e.file == file && e.size == size && e.modified == modified; });
        if (found == entries.end())
        {
            opens.fetch_add (1, std::memory_order_relaxed);
            auto reader = openSampleReader (file);
            if (! reader || reader->numChannels != (right ? 2u : 1u)
                || static_cast<int64> (first) + count > reader->lengthInSamples) return false;
            if (entries.size() >= readerLimit)
            {
                entries.erase (entries.begin());
                evictions.fetch_add (1, std::memory_order_relaxed);
            }
            entries.push_back ({ file, size, modified, std::move (reader) });
        }
        else
        {
            hits.fetch_add (1, std::memory_order_relaxed);
            if (found != entries.end() - 1) std::rotate (found, found + 1, entries.end());
        }
        return decodeFrames (*entries.back().reader, first, count, left, right);
    }
    std::atomic<std::uint64_t> opens { 0 }, hits { 0 }, evictions { 0 };
private:
    // Match the maximum polyphony of one demanding native instrument.
    // The limit is global, including simultaneous sampler instances.
    static constexpr std::size_t readerLimit = 128;
    std::mutex mutex;
    std::vector<Entry> entries;
};

const std::shared_ptr<SampleReaderPool>& sampleReaders()
{
    static const auto pool = std::make_shared<SampleReaderPool>();
    return pool;
}

// Immutable prefix must cover every authored trigger start. Round up to
// complete pages so the first streamed page has the usual alignment.
int requiredOffsetPreload(const Zone& z)
{
    if(z.offsetController<0 && !z.randomOffsetDepth && !z.sourceOffsetDepth)return 0;
    return static_cast<int>(std::clamp(maximumOffsetStart(z)+1,std::int64_t(0),std::int64_t(std::numeric_limits<int>::max())));
}
bool coversOffsetPreload(const Sample& s,int required)
{
    return required<=s.frameCount() && (!s.stream || std::size_t(required)<=s.left.size());
}
Result readSample (const File& file, std::size_t budget, std::shared_ptr<const Sample>& output, std::atomic<bool>* cancelled = nullptr,
                   StreamLayout layout = StreamLayout::standard,int requiredPreload=0)
{
    if (! file.existsAsFile()) return Result::fail ("Missing sample");
    const auto sizeBefore=file.getSize(), timeBefore=file.getLastModificationTime().toMilliseconds();
    auto reader = openSampleReader (file);
    if (! reader || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples < 2
        || reader->lengthInSamples >= std::numeric_limits<int>::max()
        || ! std::isfinite (reader->sampleRate) || reader->sampleRate < 1000 || reader->sampleRate > 768000)
        return Result::fail ("Choose a readable mono/stereo WAV, AIFF, FLAC (when enabled), or supported macOS CAF sample within Studio's frame limit.");

    const int frames = static_cast<int> (reader->lengthInSamples);
    const auto floatFrameBytes = reader->numChannels * sizeof (float);
    const auto fullBytes = static_cast<std::uint64_t> (frames) * floatFrameBytes;
    const bool stereo = reader->numChannels == 2;
    const auto pageFrames=pageFramesFor(layout);
    if(requiredPreload<0||requiredPreload>frames)return Result::fail("Controller offset exceeds recording length.");
    const auto preloadLimit=static_cast<int>(std::min<std::int64_t>(frames,std::max<std::int64_t>(2*pageFrames,
        ((std::int64_t(requiredPreload)+pageFrames-1)/pageFrames)*pageFrames)));
    const auto residentLimit=layout==StreamLayout::compact?2*pageFrames:residentSampleFrames;
    const bool streamed = preloadLimit<frames && (frames > residentLimit || fullBytes > std::min (budget, maxSampleBytes));
    const auto preload = streamed ? preloadLimit : frames;
    const auto memory = static_cast<std::size_t> (preload) * floatFrameBytes
        + (streamed ? StreamCache::capacityBytes (stereo, frames, layout) : 0);
    if(memory>maxSampleBytes||memory>budget)
        return Result::fail ("Sample exceeds Studio's resident/preload memory budget.");

    const SharedSamplePool::Key key{file.getFullPathName().toStdString(),sizeBefore,timeBefore,layout,preload};
    String failure;
    const auto outcome=sharedSamples().acquire(key,budget,memory,output,[&]() -> std::shared_ptr<const Sample>
    {
    const auto reject=[&](String message)->std::shared_ptr<const Sample>{failure=std::move(message);return {};};
    if(cancelled&&cancelled->load())return reject("Import cancelled.");
    auto sample = std::make_shared<Sample>();
    sample->rate = reader->sampleRate;
    sample->totalFrames = frames;
    sample->sourceBytes = sizeBefore; sample->sourceTime = timeBefore;
    for (const auto& key : { String ("MidiUnityNote"), String (AiffAudioFormat::appleRootNote) })
        if (reader->metadataValues.containsKey (key))
        {
            const auto text = reader->metadataValues.getValue (key, {});
            if (text.isNotEmpty() && text.containsOnly ("0123456789") && text.getIntValue() <= 127) { sample->rootNote = text.getIntValue(); break; }
        }
    if (reader->metadataValues.getValue ("NumSampleLoops", "0").getIntValue() > 0
        && reader->metadataValues.getValue ("Loop0Type", "-1") == "0")
    {
        const auto a = sfz::integer (reader->metadataValues.getValue ("Loop0Start", "").toStdString());
        const auto b = sfz::integer (reader->metadataValues.getValue ("Loop0End", "").toStdString());
        if (a && b && *a >= 0 && *b > *a && *b < frames)
        { sample->embeddedLoopStart = *a; sample->embeddedLoopEnd = *b + 1; }
    }
    sample->left.resize (static_cast<std::size_t> (preload));
    if (stereo) sample->right.resize (static_cast<std::size_t> (preload));
    for (int offset = 0; offset < preload; offset += 4096)
    {
        if (cancelled && cancelled->load()) return reject ("Import cancelled.");
        const int count = jmin (4096, preload - offset);
        if (! decodeFrames (*reader, offset, count, sample->left.data() + offset,
                           stereo ? sample->right.data() + offset : nullptr))
            return reject ("Could not decode the sample attack.");
    }
    if (streamed)
    {
        auto sharedPool = sampleReaders();
        const auto size = sample->sourceBytes, modified = sample->sourceTime;
        sample->stream = std::make_shared<StreamCache> (frames, stereo,
            [sharedPool, file, size, modified] (int first, int count, float* left, float* right)
            { return sharedPool->read (file, size, modified, first, count, left, right); },layout,preload);
        if (! sample->stream->prime (preload))
            return reject ("Could not read the first streaming page.");
        if (preload < frames-pageFrames && ! sample->stream->prime (preload + pageFrames))
            return reject ("Could not read the second streaming page.");
        StreamWorker::instance().add (sample->stream);
    }
    if(file.getSize()!=sizeBefore||file.getLastModificationTime().toMilliseconds()!=timeBefore)
        return reject("Sample changed during loading.");
    return sample;
    });
    if(cancelled&&cancelled->load()){output.reset();return Result::fail("Import cancelled.");}
    if(outcome==SharedSamplePool::Outcome::budgetExceeded)
        return Result::fail("Sampler memory budget reached (256 MiB per instrument, 768 MiB shared PCM/cache pool). Unload instruments or use smaller mappings.");
    if(outcome!=SharedSamplePool::Outcome::ready)return Result::fail(failure.isEmpty()?"Cannot load sample.":failure);
    if(file.getSize()!=sizeBefore||file.getLastModificationTime().toMilliseconds()!=timeBefore)
    {output.reset();return Result::fail("Sample changed during loading.");}
    return Result::ok();
}

bool primeZone (const Zone& z)
{
    if (! validStartRange(z) || (z.splitEnd && z.sample && !validLoop(z,z.sample->frameCount()))) return false;
    if (! z.sample || ! z.sample->stream) return true;
    auto& stream = *z.sample->stream;
    const auto pageFrames=stream.framesPerPage();
    const auto prime = [&] (int frame)
    {
        return stream.prime (frame)
            && (frame > z.sample->frameCount() - pageFrames - 1 || stream.prime (frame + pageFrames));
    };
    const auto boundary=static_cast<int>(z.sample->left.size());
    return (!z.reverse ? prime(z.start) : (stream.prime(z.end-1)&&stream.prime(std::max(z.start,z.end-1-pageFrames)))) && (!z.splitEnd || (prime(z.splitStart)&&stream.prime(z.end-1))) && (! z.loop || (prime (z.loopStart)
        && stream.prime (std::max (z.loopStart, z.loopEnd - 1))))
        && (requiredOffsetPreload(z)==0 || boundary>=z.sample->frameCount() || prime(boundary));
}

Result readEmbeddedSample (const SampleZone& entry, std::size_t budget, std::shared_ptr<const Sample>& output,
                           std::atomic<bool>* cancelled)
{
    const auto& source = *entry.soundFont;
    if (static_cast<std::size_t> (source.frames) > budget / sizeof (float))
        return Result::fail ("Embedded sample exceeds Studio's memory limit.");
    auto stream = entry.file.createInputStream();
    if (! stream) return Result::fail ("Missing SoundFont bank.");
    const auto chunk = soundFontPCM (*stream, soundFontEnd (*stream));
    if (! chunk || source.offset < chunk.offset || source.offset > chunk.offset + chunk.size
        || (source.offset - chunk.offset) % 2 != 0
        || source.frames * juce::int64 (2) > chunk.offset + chunk.size - source.offset
        || ! stream->setPosition (source.offset))
        return Result::fail ("Embedded sample exceeds the bank's PCM data. Rescan the SoundFont.");
    auto sample = std::make_shared<Sample>();
    sample->sourceBytes = entry.file.getSize(); sample->sourceTime = entry.file.getLastModificationTime().toMilliseconds();
    sample->rate = source.rate;
    sample->left.resize (static_cast<std::size_t> (source.frames));
    std::array<unsigned char, 8192> bytes {};
    for (int offset = 0; offset < source.frames; offset += static_cast<int> (bytes.size() / 2))
    {
        if (cancelled && cancelled->load()) return Result::fail ("Import cancelled.");
        const auto count = jmin (source.frames - offset, static_cast<int> (bytes.size() / 2));
        if (stream->read (bytes.data(), count * 2) != count * 2) return Result::fail ("Truncated SoundFont PCM.");
        for (int frame = 0; frame < count; ++frame)
            sample->left[static_cast<size_t> (offset + frame)] =
                static_cast<int16_t> (ByteOrder::littleEndianShort (bytes.data() + frame * 2)) / 32768.0f;
    }
    output = std::move (sample);
    return Result::ok();
}

bool currentSample (const SampleZone& z, const File& file, std::optional<SoundFontSample> source = {})
{
    return z.file == file && z.soundFont == source && z.mapping.sample && file.existsAsFile()
        && z.mapping.sample->sourceBytes == file.getSize()
        && z.mapping.sample->sourceTime == file.getLastModificationTime().toMilliseconds();
}

void prepareSamples (Instrument& next, const Instrument& current, std::atomic<bool>* cancelled = nullptr,
                     std::atomic<int>* regionsCompleted = nullptr)
{
    const auto layout=(next.compactStreaming||next.zones.size()>previousZoneCapacity)?StreamLayout::compact:StreamLayout::standard;
    // Index candidates by file once instead of scanning every unrelated
    // region for each sample. Keep the existing identity checks, ordering,
    // memory accounting and per-region stream priming.
    std::map<String,std::vector<const SampleZone*>> nextByFile,currentByFile;
    std::map<String,int> requiredByFile;
    for(const auto& entry:next.zones){
        const auto key=entry.file.getFullPathName();
        nextByFile[key].push_back(&entry);
        requiredByFile[key]=std::max(requiredByFile[key],requiredOffsetPreload(entry.mapping));
    }
    for(const auto& entry:current.zones)currentByFile[entry.file.getFullPathName()].push_back(&entry);
    int processed=0;
    for (auto& entry : next.zones)
    {
        if (cancelled && cancelled->load()) return;
        const ScopeGuard count{[&]{if(regionsCompleted)regionsCompleted->store(++processed);}};
        auto& sample = entry.mapping.sample;
        if (entry.file == File() && entry.alchemyPath.isNotEmpty()) { sample.reset(); continue; }
        const auto key=entry.file.getFullPathName();
        const auto required=requiredByFile[key];
        const auto find=[&](const auto& index)->const SampleZone*{
            const auto candidates=index.find(key);
            if(candidates==index.end())return nullptr;
            for(const auto* zone:candidates->second)
                if(currentSample(*zone,entry.file,entry.soundFont)&&coversOffsetPreload(*zone->mapping.sample,required)&&
                   (!next.compactStreaming||entry.soundFont||
                    (zone->mapping.sample->stream
                        ? zone->mapping.sample->stream->framesPerPage()==pageFramesFor(layout)
                        : zone->mapping.sample->frameCount()<=2*pageFramesFor(layout))))return zone;
            return nullptr;
        };
        if(auto* loaded=find(nextByFile))
            sample=loaded->mapping.sample;
        else if(auto* previous=find(currentByFile);
                previous&&previous->file.existsAsFile()
                    &&previous->mapping.sample->bytes()<=maxBankBytes-sampleBytes(next))
            sample=previous->mapping.sample;
        else
        {
            const auto budget = maxBankBytes - sampleBytes (next);
            entry.problem = (entry.soundFont ? readEmbeddedSample (entry, budget, sample, cancelled)
                                            : readSample (entry.file, budget, sample, cancelled, layout,required)).getErrorMessage();
        }

        if (! sample) continue;
        if (entry.mapping.start >= sample->frameCount() || entry.mapping.end > sample->frameCount())
        { entry.problem = "Sample boundaries exceed file length"; sample.reset(); continue; }
        const auto frames = sample->frameCount();
        if (entry.mapping.loopEnd == 0) entry.mapping.loopEnd = frames;
        if (entry.mapping.loop && ! validLoop (entry.mapping, frames))
        {
            entry.problem = "Loop is outside the sample. Adjust the loop in Loops.";
        }
        if (! primeZone (entry.mapping)) entry.problem = "Could not prime sample start or loop from disk.";
    }
}
}

namespace
{
thread_local ProjectSamplePreparation* preparedProject=nullptr;
}

ScopedProjectSamplePreparation::ScopedProjectSamplePreparation(ProjectSamplePreparation* next)
    : previous(preparedProject)
{
    preparedProject=next;
}
ScopedProjectSamplePreparation::~ScopedProjectSamplePreparation(){preparedProject=previous;}

ProjectSamplePreparation::Progress ProjectSamplePreparation::progress() const
{
    const ScopedLock lock(progressLock);
    return {total.load(),completed.load(),regions.load(),regionsCompleted.load(),currentName};
}

bool ProjectSamplePreparation::matchesProject(const File& file) const
{
    return source==file&&file.existsAsFile()&&file.getSize()==size
        &&file.getLastModificationTime().toMilliseconds()==modified;
}

Result ProjectSamplePreparation::prepare(const File& project,const File& catalog,
                                        std::atomic<bool>& cancelled)
{
    source=project;size=project.getSize();modified=project.getLastModificationTime().toMilliseconds();
    if(cancelled.load())return Result::fail("Project loading cancelled.");
    auto started=Time::getMillisecondCounterHiRes();
    document=XmlDocument::parse(project);
    measured.xmlMs=Time::getMillisecondCounterHiRes()-started;
    started=Time::getMillisecondCounterHiRes();
    if(!document||!document->hasTagName("EDIT"))return Result::fail("Could not read this Studio project.");
    struct Source{String raw,name;};
    std::vector<Source> documents;
    std::function<void(const XmlElement&,String)> visit=[&](const XmlElement& element,String name){
        if(cancelled.load())return;
        if(element.hasTagName("TRACK")&&element.getStringAttribute("name").isNotEmpty())
            name=element.getStringAttribute("name");
        // Tracktion may normalize plugin type identifiers. This private
        // state property is authoritative for identifying sampler data.
        if(element.hasTagName("PLUGIN")&&element.hasAttribute("studioSamplerState")){
            auto raw=element.getStringAttribute("studioSamplerState");
            if(raw.isNotEmpty())documents.push_back({std::move(raw),name.isNotEmpty()?name:String("Studio Sampler")});
        }
        for(auto* child:element.getChildIterator())visit(*child,name);
    };
    visit(*document,{});
    measured.discoveryMs=Time::getMillisecondCounterHiRes()-started;
    {
        const ScopedLock lock(progressLock);
        total.store(static_cast<int>(documents.size()));
        currentName=documents.empty()?String():documents.front().name;
    }
    entries.reserve(documents.size());
    for(auto& sourceState:documents){
        if(cancelled.load())return Result::fail("Project loading cancelled.");
        {
            const ScopedLock lock(progressLock);
            currentName=sourceState.name;
            regions.store(0);regionsCompleted.store(0);
        }
        Entry entry;entry.raw=std::move(sourceState.raw);
        started=Time::getMillisecondCounterHiRes();
        auto result=readProjectInstrumentDocument(entry.raw,project.getParentDirectory(),entry.instrument,catalog);
        measured.definitionMs+=Time::getMillisecondCounterHiRes()-started;
        entry.error=result.getErrorMessage();
        if(result.failed())entry.instrument={};
        {
            const ScopedLock lock(progressLock);
            currentName=entry.instrument.name;
            regions.store(static_cast<int>(entry.instrument.zones.size()));
            regionsCompleted.store(0);
        }
        started=Time::getMillisecondCounterHiRes();
        prepareSamples(entry.instrument,{},&cancelled,&regionsCompleted);
        measured.samplesMs+=Time::getMillisecondCounterHiRes()-started;
        if(cancelled.load())return Result::fail("Project loading cancelled.");
        entries.push_back(std::move(entry));
        {
            const ScopedLock lock(progressLock);
            completed.fetch_add(1);
            regions.store(0);regionsCompleted.store(0);
        }
    }
    if(!matchesProject(project))return Result::fail("Project changed during loading. Open it again.");
    return Result::ok();
}

bool ProjectSamplePreparation::consume(const String& raw,const File& base,
                                       Instrument& next,String& error)
{
    if(base!=source.getParentDirectory()){++directoryMisses;return false;}
    const auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& entry){return entry.raw==raw;});
    if(found==entries.end()){++stateMisses;return false;}
    next=std::move(found->instrument);error=std::move(found->error);
    entries.erase(found);
    ++reused;
    return true;
}

Plugin::Plugin (const te::PluginCreationInfo& info) : te::Plugin (info)
{
    loadState();
    startTimerHz (10);
}

Plugin::~Plugin()
{
    stopTimer();
    windowState->hideWindowForShutdown();
    notifyListenersOfDeletion();
}

void registerPlugin (te::Engine& engine) { engine.getPluginManager().createBuiltInType<Plugin>(); }

Plugin::BusLayout Plugin::getBusses() const
{
    BusLayout layout;
    layout.outputs.push_back (te::ChannelConfiguration::stereo());
    return layout;
}

File Plugin::projectDirectory() const
{
    const auto file = edit.editFileRetriever ? edit.editFileRetriever() : File();
    return file == File() ? File() : file.getParentDirectory();
}

void Plugin::loadState()
{
    Instrument next;
    const auto raw = state.getProperty (presetState).toString();
    if(raw.isNotEmpty()&&preparedProject&&preparedProject->consume(raw,projectDirectory(),next,restoreError))
    {
        publish(std::move(next));
        return;
    }
    if (raw.isNotEmpty())
    {
        const auto result = readProjectInstrumentDocument(raw, projectDirectory(), next, library::directory().getChildFile("Catalog.xml"));
        restoreError = result.getErrorMessage();
        if (result.failed()) next = {};
    }
    else
        restoreError.clear();

    prepareSamples (next, model);
    publish (std::move (next));
}

void Plugin::valueTreePropertyChanged (ValueTree& tree, const Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (tree, property);
    if (tree == state && property == presetState && ! writing) loadState();
}

void Plugin::change (Instrument next, bool markDirty, bool designOnly)
{
    if (markDirty) next.dirty = true;
    const auto document = encode (next, projectDirectory(), true);
    const auto xml = document.toString (XmlElement::TextFormat().singleLine());
    if (xml.getNumBytesAsUTF8() > presetByteLimit(document)) return;

    const ScopedValueSetter<bool> transaction (writing, true);
    if (auto* undo = getUndoManager()) undo->beginNewTransaction ("Edit Studio Sampler");
    state.setProperty (presetState, xml, getUndoManager());
    restoreError.clear();
    if (designOnly)
    {
        model.design = std::move(next.design);
        model.dirty = next.dirty;
        ++modelRevision;
    }
    else
        publish (std::move (next));
}

void Plugin::timerCallback()
{
    const std::lock_guard lock(bankWriter);
    if (retired && borrowed.load() != retired.get()) retired.reset();
}

void Plugin::publish (Instrument next)
{
    const auto sameSamples = std::ranges::equal (model.zones, next.zones, [] (const auto& a, const auto& b)
    {
        return a.mapping.sample == b.mapping.sample
            && std::ranges::equal(a.mapping.controllerFades, b.mapping.controllerFades,
                [](const auto& x, const auto& y) { return x == y || (x.number < 0 && y.number < 0); });
    });
    if (! sameSamples) ++sampleRevision;
    const bool sameSwitches = std::ranges::equal (model.groups, next.groups, [] (const auto& a, const auto& b)
    {
        const auto& x = a.playback; const auto& y = b.playback;
        return a.id == b.id && x.trigger == y.trigger && x.key == y.key && x.controller == y.controller
            && x.ccLow == y.ccLow && x.ccHigh == y.ccHigh && x.ccInitial==y.ccInitial && x.channel == y.channel && x.releaseTrigger == y.releaseTrigger
             && x.switchDefault == y.switchDefault && x.keyHigh==y.keyHigh && x.switchLow==y.switchLow && x.switchHigh==y.switchHigh
             && x.noteOverlap==y.noteOverlap && x.releaseKey==y.releaseKey && x.extraCcCount==y.extraCcCount && x.extraCc==y.extraCc;
    });
    if (! sameSwitches) ++switchRevision;
    auto bank = std::make_unique<RenderBank>();
    bank->settings = next.settings;
    bank->hybrid = next.hybrid;
    bank->mix = next.mix;
    bank->rack = next.fxRack;
    bank->rooms = prepareRackRoomPlans(bank->rack);
    bank->outputDb = next.settings.gainDb;
    const bool effectsEnabled = std::ranges::any_of(bank->rack,[](const auto& lane){return !lane.empty();});
    bank->useMixer = effectsEnabled || bank->mix.samplesLevelDb!=0 || bank->mix.samplesPan!=0
        || bank->mix.synthPan!=0 || bank->mix.masterPan!=0;
    if (bank->useMixer) bank->settings.gainDb=0; // Shared master trim is after all three lanes.
    bank->sampleRevision = sampleRevision; bank->switchRevision = switchRevision;
    for (const auto& group : next.groups) { auto g = group.playback; g.id = group.id; bank->groups.push_back (g); }
    for (const auto& entry : next.zones) { auto z = entry.mapping; z.folder = entry.folder; bank->zones.push_back (std::move (z)); }

    bank->buildIndex();
    {
        const std::lock_guard lock(bankWriter);
        if (current && current->hybrid.factoryId == bank->hybrid.factoryId)
            bank->synth = current->synth;
        else
            bank->synth = makeHybridRuntime(bank->hybrid, hybridRate);
        if (effectsEnabled)
        {
            if (current && current->effects && FxRackRuntime::compatible(current->rack,bank->rack))
                bank->effects=current->effects;
            else
                bank->effects=std::make_shared<FxRackRuntime>(bank->rack,bank->rooms,hybridRate);
        }
        publishRenderBank(std::move(bank));
    }
    model = std::move (next);
    loadedBytes = sampleBytes (model, &loadedSamples);
    ++modelRevision;
}

void Plugin::publishRenderBank(std::unique_ptr<RenderBank> bank)
{
    rackLatency.store(bank->effects ? bank->effects->latencySamples()/hybridRate : 0.0,std::memory_order_relaxed);
    std::array<double,3> tails {};
    for(std::size_t lane=0;lane<bank->rack.size();++lane)
        for(const auto& slot:bank->rack[lane])
        {
            if(slot.bypassed)continue;
            if(slot.kind==FxKind::reverb && slot.values[0]>0) tails[lane]+=10.;
            if(slot.kind==FxKind::delay)
            {
                const auto& v=slot.values;
                const auto feedback=std::clamp(double(v[5])*.01,0.,.95);
                const double seconds=v[9]>.5f?6.:std::max(v[3],v[4])*.001;
                tails[lane]+=v[15]>.5f ? 120. : seconds*(feedback>.001?std::ceil(std::log(.001)/std::log(feedback))+1:1);
            }
        }
    rackTail.store(std::min(120.,std::max(tails[0],tails[1])+tails[2]),std::memory_order_relaxed);
    published.store (bank.get());
    auto previous = std::move (current);
    current = std::move (bank);
    const auto* reading = borrowed.load();
    if (retired.get() != reading) retired.reset();
    if (previous && previous.get() == reading) retired = std::move (previous);
}

std::shared_ptr<obsidian::Runtime> Plugin::makeHybridRuntime(const HybridLayer& h, double sampleRate)
{
    if (h.factoryId.isEmpty()) return {};
    const auto patch = obsidian::factoryPreset(obsidian::factoryPresetIndex(h.factoryId));
    obsidian::Plan plan;
    String warning;
    if (obsidian::parsePatch(patch["preset"]["patch"],plan,warning).failed()) return {};
    auto runtime = std::make_shared<obsidian::Runtime>(plan,sampleRate);
    return runtime->valid() ? runtime : nullptr;
}

Result Plugin::editInstrumentDesign(InstrumentDesign design, std::optional<unsigned> expectedRevision)
{
    if (expectedRevision && *expectedRevision != modelRevision)
        return Result::fail("Instrument changed while its design was open.");
    if (auto valid=validateInstrumentDesign(design); valid.failed()) return valid;
    if (design == model.design) return Result::ok();
    auto next = model;
    next.design = std::move(design);
    const auto previous = modelRevision;
    change(std::move(next), true, true);
    return modelRevision != previous ? Result::ok() : Result::fail("Instrument design exceeds the native preset size limit.");
}

const FxSlot* Plugin::effectTarget(const DesignFxTarget& target) const
{
    return findFxSlot(model.fxRack,target.instance.toStdString());
}

Result Plugin::editEffectControl(const DesignFxTarget& target,float value)
{
    if (!std::isfinite(value)) return Result::fail("Invalid effect control value.");
    auto rack=model.fxRack;
    auto* slot=findFxSlot(rack,target.instance.toStdString());
    if (!slot) return Result::fail("Effect no longer exists.");
    if (target.parameter=="enabled")
        slot->bypassed=value<.5f;
    else if (const auto index=fxParameterIndex(slot->kind,target.parameter.toStdString()))
    {
        const auto p=fxSlotParameters(slot->kind)[*index];
        slot->values[*index]=jlimit(p.low,p.high,value);
    }
    else return Result::fail("Effect parameter no longer exists.");
    return editFxRack(std::move(rack));
}

Result Plugin::editFxRack(FxRack rack)
{
    if (!validFxRack(rack)) return Result::fail("Invalid sampler effects rack.");
    if (rack==model.fxRack) return Result::ok();
    auto next=model;
    next.fxRack=std::move(rack);
    const auto previous=modelRevision;
    const auto previousLatency=getLatencySeconds();
    change(std::move(next),true);
    if (previousLatency!=getLatencySeconds() && (edit.getTransport().isPlaying() || edit.getTransport().isRecording()))
        edit.restartPlayback();
    return modelRevision!=previous ? Result::ok() : Result::fail("Effects rack exceeds the native preset size limit.");
}

Result Plugin::editHybrid(HybridLayer layer)
{
    if ((!layer.factoryId.isEmpty() && obsidian::factoryPresetIndex(layer.factoryId) < 0)
        || !std::isfinite(layer.levelDb) || layer.levelDb < -60 || layer.levelDb > 0
        || layer.low < 0 || layer.high > 127 || layer.low > layer.high
        || layer.cc < -1 || layer.cc > 127 || layer.keyswitch < -1 || layer.keyswitch > 127)
        return Result::fail("Invalid synth layer setting.");
    auto next = model;
    next.hybrid = std::move(layer);
    change(std::move(next),true);
    return Result::ok();
}

Result Plugin::editLayerMix(LayerMix mix)
{
    const auto inside=[](float value, float lo, float hi)
    { return std::isfinite(value) && value>=lo && value<=hi; };
    if (!inside(mix.samplesLevelDb,-60.f,12.f) || !inside(mix.samplesPan,-1.f,1.f)
        || !inside(mix.synthPan,-1.f,1.f) || !inside(mix.masterPan,-1.f,1.f))
        return Result::fail("Invalid layer level or pan.");
    if (mix == model.mix) return Result::ok();
    auto next = model;
    next.mix = mix;
    const auto before = changeCount();
    change(std::move(next), true);
    return changeCount()==before ? Result::fail("Couldn't save layer mix to the instrument.") : Result::ok();
}

Result Plugin::loadSample (const File& file, int replace)
{
    Instrument next; auto result = prepareSample (model, file, replace, next);
    if (result.wasOk()) change (std::move (next), true);
    return result;
}
Result Plugin::prepareSample (Instrument initial, const File& file, int replace, Instrument& next, std::atomic<bool>* cancelled)
{
    if (cancelled && cancelled->load()) return Result::fail ("Import cancelled.");
    const auto& model = initial;
    if (replace < -1 || replace >= static_cast<int> (model.zones.size()))
        return Result::fail ("Select a sample zone.");
    if (replace == -1 && model.zones.size() >= maxZones)
        return Result::fail ("This instrument has reached its zone limit.");

    next = model;
    SampleZone entry;
    entry.folder = model.groups.front().id;
    entry.file = file;
    entry.soundFont.reset();
    if (replace >= 0)
    {
        entry.folder = next.zones[static_cast<std::size_t> (replace)].folder;
        entry.mapping = next.zones[static_cast<std::size_t> (replace)].mapping;
        next.zones[static_cast<std::size_t> (replace)].mapping.sample.reset();
    }

    auto existing = std::find_if (next.zones.begin(), next.zones.end(), [&] (const auto& z)
    {
        return currentSample (z, file);
    });
    if (existing != next.zones.end())
        entry.mapping.sample = existing->mapping.sample;
    else if (const auto result = readSample (file, maxBankBytes - sampleBytes (next), entry.mapping.sample, cancelled); result.failed())
        return result;

    const auto frames = entry.mapping.sample->frameCount();
    if (entry.mapping.start >= frames || entry.mapping.end > frames) return Result::fail ("Replacement is shorter than the saved sample boundaries. Reset the boundaries first.");
    if (entry.mapping.loopEnd == 0) entry.mapping.loopEnd = frames;
    if (! validLoop (entry.mapping, frames))
    {
        if (entry.mapping.loop) return Result::fail ("The replacement is too short for the saved loop. Adjust or disable the loop first.");
        entry.mapping.loopStart = 0;
        entry.mapping.loopEnd = frames;
    }
    if (! primeZone (entry.mapping)) return Result::fail ("Could not prime replacement sample from disk.");
    if (replace >= 0)
        next.zones[static_cast<std::size_t> (replace)] = std::move (entry);
    else
        next.zones.push_back (std::move (entry));

    return Result::ok();
}

std::vector<studio::ArticulationMapping> Plugin::articulations() const
{
    std::vector<studio::ArticulationMapping> result;
    for (const auto& group : model.groups)
    {
        const auto& g = group.playback;
        if (g.trigger == GroupTrigger::normal || g.releaseTrigger || g.noteOverlap>=0 || g.extraCcCount>0) continue; // Compound gates cannot be represented by one articulation message.
        studio::ArticulationMapping mapping { "sampler-group-" + String (group.id), group.name,
            g.trigger == GroupTrigger::keyswitch ? studio::ArticulationMessage::keyswitch : studio::ArticulationMessage::controller,
            g.channel ? g.channel : 1, g.trigger == GroupTrigger::keyswitch ? g.key : g.controller,
            g.trigger == GroupTrigger::keyswitch ? 100 : g.ccLow, 0 };
        if (studio::validArticulation (mapping)) result.push_back (std::move (mapping));
    }
    return result;
}

bool Plugin::articulationActive(const studio::ArticulationMapping& mapping,int previewChannel) const
{
    if(mapping.message!=studio::ArticulationMessage::keyswitch)return false;
    const auto g=std::find_if(model.groups.begin(),model.groups.end(),[&](const auto& entry){
        return mapping.id=="sampler-group-"+String(entry.id);
    });
    if(g==model.groups.end())return false;
    const auto channel=g->playback.channel?g->playback.channel:jlimit(1,16,previewChannel);
    const int key=activeKeyswitch(channel);
    return key>=g->playback.key&&key<=std::max(g->playback.key,g->playback.keyHigh);
}

std::vector<studio::ArticulationMapping> Plugin::noteArticulations(int channel) const
{
    auto result=articulations();
    std::set<int> playableGroups;
    for(const auto& z:model.zones)if(z.mapping.sample&&z.problem.isEmpty())playableGroups.insert(z.folder);
    std::erase_if(result,[&](const auto& a){
        if(a.message!=studio::ArticulationMessage::keyswitch)return true;
        const auto g=std::find_if(model.groups.begin(),model.groups.end(),[&](const auto& entry){
            return a.id=="sampler-group-"+String(entry.id);
        });
        return g==model.groups.end()||g->playback.mute
            ||(g->playback.channel&&g->playback.channel!=channel)
            ||!playableGroups.count(g->id);
    });
    for(auto& a:result)a.channel=channel;
    return result;
}

std::array<String,12> Plugin::keyboardSwitchNames(int channel) const
{
    std::array<String,12> result;
    if(!current||!current->indexed||channel<1||channel>16)return result;
    const auto mappings=noteArticulations(channel);
    for(int note=0;note<12;++note){
        const int alias=current->switchAliases[static_cast<std::size_t>(channel-1)][static_cast<std::size_t>(note)];
        const int key=alias>=0?alias:note;
        for(const auto& a:mappings)
            if(a.number==key){result[static_cast<std::size_t>(note)]=a.name;break;}
    }
    return result;
}

int Plugin::authoredSwitchForInput(int channel,int note) const noexcept
{
    if(!current||!current->indexed||channel<1||channel>16||note<0||note>127)return -1;
    if(current->switchChannels[static_cast<std::size_t>(note)]&(1u<<(channel-1)))return note;
    return note<12?current->switchAliases[static_cast<std::size_t>(channel-1)][static_cast<std::size_t>(note)]:-1;
}

void Plugin::clearNoteArticulationChase() noexcept
{
    for(auto& value:noteArticulationChase)value.store(0,std::memory_order_release);
}

void Plugin::queueNoteArticulationChase(int channel,int note)
{
    const int actual=authoredSwitchForInput(channel,note);
    if(actual<0)return;
    noteArticulationChase[static_cast<std::size_t>(channel-1)].store(
        (switchRevision<<8)|std::uint64_t(actual+1),std::memory_order_release);
}

void Plugin::undoMapping (bool redo)
{
    if (auto* undo = getUndoManager()) { if (redo) undo->redo(); else undo->undo(); }
}
void Plugin::duplicateZone (int index)
{
    if (! isPositiveAndBelow (index, static_cast<int> (model.zones.size())) || model.zones.size() >= maxZones) return;
    auto next = model; next.zones.push_back (next.zones[static_cast<std::size_t> (index)]); change (std::move (next), true);
}
void Plugin::editGroups (std::vector<InstrumentGroup> groups)
{
    if (groups.empty() || groups.size() > maxGroups) return;
    std::array<bool, maxGroups> used {};
    for (auto& g : groups)
    {
        g.playback.id = g.id;
        if (! validGroup (g.playback) || used[static_cast<std::size_t> (g.id)]) return;
        used[static_cast<std::size_t> (g.id)] = true;
        if (g.name.trim().isEmpty()) g.name = "Group";
    }
    auto next = model; next.groups = std::move (groups);
    for (auto& z : next.zones)
        if (std::none_of (next.groups.begin(), next.groups.end(), [&] (auto& g) { return g.id == z.folder; })) z.folder = next.groups.front().id;
    change (std::move (next), true);
}
void Plugin::moveZone (int index, int folder)
{
    if (! isPositiveAndBelow (index, static_cast<int> (model.zones.size()))) return;
    auto next = model; next.zones[static_cast<std::size_t> (index)].folder = folder; change (std::move (next), true);
}
Result Plugin::proposeImport (const juce::Array<File>& files, bool automatic, Instrument& next, String& summary)
{
    return prepareImport (model, files, automatic, next, summary);
}
// Explicit sample-layer extraction. Obsidian retains the surrounding graph.
// Use the same validated zones and loop endpoints as the native graph loader.
Result Plugin::prepareAlchemy(const File& file, Instrument& next, String& summary, std::atomic<bool>* cancelled)
{
    namespace acp = obsidian::alchemyA1;
    if (!file.existsAsFile() || file.getSize()>2*1024*1024) return Result::fail("Cannot read Alchemy preset.");
    var root;
    String report;
    obsidian::Plan plan;
    Instrument proposed;
    proposed.name=file.getFileNameWithoutExtension().substring(0,80);
    if (auto r=acp::translate(file.loadFileAsString(),proposed.name,root,report,acp::Playback::directLibrary,{},&plan); r.failed())
        return r;
    const auto library=alchemy::Library::read();
    const auto nodes=root["preset"]["patch"]["nodes"];
    int layers=0;
    float master=1;
    for (const auto& n : plan.definition.nodes)
        if (n.kind==obsidian::Kind::mixer || n.kind==obsidian::Kind::output) master*=n.gain;
    for (const auto& n : plan.definition.nodes)
    {
        const auto& layer=n.source.layers[0];
        if (!layer.bank) continue;
        ++layers;
        // A single fully wet low-pass can use the sampler's region cutoff.
        // Complex topology and resonance stay in the Obsidian graph.
        float cutoff=0;
        int filterCount=0;
        for (const auto& f : plan.definition.nodes)
            if (f.kind==obsidian::Kind::filter && (f.id==6 || (f.inputs.size()==1 && f.inputs.front()==n.id)))
            {
                ++filterCount;
                if (!f.dualFilter && f.filter.model==obsidian::FilterModel::lowpass && f.filter.wet==1)
                    cutoff=f.filter.cutoff;
            }
        var paths;
        for (const auto& node : *nodes.getArray())
            if (int(node["id"])==n.id) paths=node["localZones"];
        int index=0;
        for (const auto& zone : layer.bank->zones)
        {
            if (cancelled && cancelled->load()) return Result::fail("Import cancelled.");
            SampleZone entry;
            entry.alchemyPath=paths[index++]["file"].toString();
            if (auto r=library.resolve(entry.alchemyPath,entry.file); r.failed()) return r;
            auto& z=entry.mapping;
            z.root=zone.root; z.low=zone.loKey; z.high=zone.hiKey;
            z.soft=std::max(1,zone.loVel); z.hard=zone.hiVel;
            z.loop=zone.loopEnd>0; z.loopStart=zone.loopStart; z.loopEnd=zone.loopEnd; z.loopCrossfade=0;
            auto& env=z.sfz;
            env.enabled=true; env.sustainLoop=z.loop;
            if (filterCount==1) env.lowpassHz=cutoff;
            env.attack=layer.values[13]; env.hold=layer.character.hold; env.decay=layer.values[14];
            env.sustain=layer.values[15]; env.release=layer.values[16]; env.pan=100*n.pan;
            env.keyTrack=layer.character.fixedKey ? 0 : 100;
            const double tune=zone.tune+layer.analogTune;
            env.transpose=static_cast<int>(std::round(tune));
            z.cents=float(100*(tune-env.transpose));
            const float level=zone.gain*n.gain*master;
            if (level==0) continue;
            z.gainDb=Decibels::gainToDecibels(level);
            if (z.gainDb < -60 || !validMapping(z))
                return Result::fail("Alchemy tuning, level or mapping exceeds Studio Sampler limits.");
            proposed.zones.push_back(std::move(entry));
        }
    }
    if (proposed.zones.empty()) return Result::fail("This sound has no audible sample layers. Open the ACP in Obsidian.");
    plan={};
    prepareSamples(proposed,{},cancelled);
    if (cancelled && cancelled->load()) return Result::fail("Import cancelled.");
    for (const auto& z : proposed.zones)
        if (!z.mapping.sample || z.problem.isNotEmpty()) return Result::fail(z.alchemyPath+"  "+z.problem);
    summary="Alchemy sample layers only. "+String(layers)+" sources, "+String(int(proposed.zones.size()))+" zones. "
        "Direct playback, all matching layers, WAV/AIFF forward loops, estimated tuning and AHDSR at 120 BPM. "
        "Velocity zero is note-off. Source pan and single wet low-pass cutoff only. No resonance, complex filters, oscillators, grains, original matrix, ACP markers, warp, fades, effects or snapshots. "
        "Open the ACP in Obsidian for the hybrid graph.";
    next=std::move(proposed);
    return Result::ok();
}

Result Plugin::prepareImport (Instrument initial, const juce::Array<File>& paths, bool automatic, Instrument& next, String& summary, std::atomic<bool>* cancelled, std::atomic<int>* progress)
{
    next = std::move (initial);
    juce::Array<File> files;
    const auto aborted = [&] { return cancelled && cancelled->load(); };
    for (const auto& f : paths)
    {
        if (aborted()) return Result::fail ("Import cancelled.");
        if (f.isDirectory())
            for (const auto& item : RangedDirectoryIterator (f, true, "*", File::findFiles, File::FollowSymlinks::no))
            { if (aborted()) return Result::fail ("Import cancelled."); files.add (item.getFile()); }
        else files.add (f);
    }
    std::sort (files.begin(), files.end(), [] (const File& a, const File& b) { return a.getFullPathName() < b.getFullPathName(); });
    int completed = 0;
    int accepted = 0, unsupported = 0, provisional = 0;
    StringArray errors;
    std::vector<Zone> mapping;
    for (const auto& file : files)
    {
        if (aborted()) return Result::fail ("Import cancelled.");
        if (progress) progress->store (++completed * 100 / jmax (1, files.size()));
        if (! file.hasFileExtension ("wav;wave;aif;aiff;aifc;caf;flac")) { ++unsupported; continue; }
        if (next.zones.size() >= maxZones) { errors.add (file.getFileName() + ": zone limit (" + String(maxZones) + ")"); continue; }
        SampleZone entry; entry.folder = next.groups.front().id; entry.file = file;
        auto cached = std::find_if (next.zones.begin(), next.zones.end(), [&] (const auto& z) { return currentSample (z, file); });
        if (cached != next.zones.end()) entry.mapping.sample = cached->mapping.sample;
        else if (auto result = readSample (file, maxBankBytes - sampleBytes (next), entry.mapping.sample, cancelled); result.failed())
        { errors.add (file.getFileName() + ": " + result.getErrorMessage()); continue; }
        entry.mapping.loopEnd = entry.mapping.sample->frameCount();
        if (auto note = filenameNote (file.getFileName().toStdString())) entry.mapping.root = *note;
        else if (entry.mapping.sample->rootNote >= 0) entry.mapping.root = entry.mapping.sample->rootNote;
        else { entry.mapping.root = jlimit (0, 127, 48 + accepted); ++provisional; }
        if (auto velocity = filenameVelocity (file.getFileName().toStdString())) { entry.mapping.soft = velocity->first; entry.mapping.hard = velocity->second; }
        if (! automatic) entry.mapping.low = entry.mapping.high = entry.mapping.root;
        mapping.push_back (entry.mapping); next.zones.push_back (std::move (entry)); ++accepted;
    }
    if (automatic) spreadMapping (mapping);
    summary = String (accepted) + " files accepted / zones created; " + String (unsupported) + " unsupported; "
        + String (errors.size()) + " errors.\nC4 = MIDI 60. " + String (provisional) + " provisional roots (no pitch detection).\n";
    const auto offset = next.zones.size() - mapping.size();
    for (std::size_t i = 0; i < mapping.size(); ++i)
    {
        next.zones[offset + i].mapping = mapping[i];
        summary += next.zones[offset + i].file.getFileName() + ": root " + String (mapping[i].root)
            + ", keys " + String (mapping[i].low) + "-" + String (mapping[i].high) + "\n";
    }
    summary += errors.joinIntoString ("\n");
    return accepted ? Result::ok() : Result::fail (summary);
}

Result Plugin::prepareGuided (const GuidedBuild& options, const juce::Array<File>& paths, Instrument& output,
                              String& report, std::atomic<bool>* cancelled, std::atomic<int>* progress)
{
    const auto aborted=[&]{return cancelled&&cancelled->load();};
    const auto fail=[&](String why){report=why;return Result::fail(why);};
    if(aborted())return fail("Cancelled.");
    if(options.name.trim().isEmpty()||options.name.length()>120||options.firstNote<0||options.firstNote>127)
        return fail("Enter a name and a valid first note (0–127).");
    const bool drums=options.layout==GuidedBuild::Layout::percussion;
    if(drums&&options.roundRobin)return fail("Round robin is available for pitched recordings with matching root/velocity ranges.");
    juce::Array<File> files;
    int visited=0, ignored=0;
    const auto consider=[&](const File& file)
    {
        if(file.hasFileExtension("wav;wave;aif;aiff;aifc;caf;flac")&&file.existsAsFile()&&!file.isSymbolicLink())
            files.addIfNotAlreadyThere(file);
        else ++ignored;
    };
    for(const auto& path:paths)
    {
        if(aborted())return fail("Cancelled.");
        if(path.isDirectory())
        {
            if(path.isSymbolicLink()||path==File::getSpecialLocation(File::userHomeDirectory)||path.getParentDirectory()==path)
                return fail("Choose a specific recordings folder.");
            for(const auto& item:RangedDirectoryIterator(path,true,"*",File::findFiles,File::FollowSymlinks::no))
            {
                if(aborted())return fail("Cancelled.");
                if(++visited>20000)return fail("Folder exceeds 20,000 entries. Choose a smaller folder.");
                consider(item.getFile());
                if(files.size()>maxZones)return fail("Too many recordings for one instrument.");
            }
        }
        else consider(path);
    }
    if(files.isEmpty()||files.size()>maxZones)return fail("Choose 1–"+String(maxZones)+" supported recordings.");
    if(drums&&files.size()>128-options.firstNote)return fail("Not enough MIDI keys above the first drum note.");
    std::sort(files.begin(),files.end(),[](const File& a,const File& b){
        const int order=a.getFileName().compareNatural(b.getFileName());
        return order!=0?order<0:a.getFullPathName()<b.getFullPathName();
    });
    Instrument proposed;proposed.name=options.name.trim();
    if(drums)proposed.groups.front().name="Percussion";
    using Layer=std::pair<int,int>;
    std::map<int,std::map<Layer,std::vector<std::size_t>>> layers;
    StringArray details;
    int explicitRoots=0;
    for(const auto& file:files)
    {
        if(aborted())return fail("Cancelled.");
        SampleZone entry;entry.file=file;
        auto& z=entry.mapping;
        if(auto r=readSample(file,maxBankBytes-sampleBytes(proposed),z.sample,cancelled);r.failed())
            return fail(file.getFileName()+": "+r.getErrorMessage());
        if(drums)z.root=options.firstNote+static_cast<int>(proposed.zones.size());
        else
        {
            const auto note=filenameNote(file.getFileName().toStdString());
            const int embedded=z.sample->rootNote;
            if(note&&embedded>=0&&*note!=embedded)
                return fail(file.getFileName()+": filename and embedded root disagree. Use Build > Mapping to resolve.");
            if(note||embedded>=0){z.root=note?*note:embedded;++explicitRoots;}
            else if(files.size()==1)z.root=options.firstNote;
            else return fail(file.getFileName()+": root note unknown. Rename with a note such as C4, or map in Build.");
            if(auto velocity=filenameVelocity(file.getFileName().toStdString()))
            {z.soft=velocity->first;z.hard=velocity->second;}
        }
        z.low=z.high=z.root;
        z.loopEnd=z.sample->frameCount();
        z.oneShot=options.playback==GuidedBuild::Playback::oneShot;
        if(options.playback==GuidedBuild::Playback::embeddedLoop)
        {
            z.loop=true;z.loopStart=z.sample->embeddedLoopStart;z.loopEnd=z.sample->embeddedLoopEnd;
            if(z.loopStart<0||z.loopEnd<0||!validLoop(z,z.sample->frameCount()))
                return fail(file.getFileName()+": no valid embedded forward loop. Choose Held or set a loop in Build.");
        }
        if(!validMapping(z)||!primeZone(z))return fail(file.getFileName()+": cannot prepare mapping or stream.");
        layers[z.root][{z.soft,z.hard}].push_back(proposed.zones.size());
        proposed.zones.push_back(std::move(entry));
        if(progress)progress->store(static_cast<int>(proposed.zones.size())*100/files.size());
    }
    int rr=0, gaps=0;
    for(const auto& [root, ranges]:layers)
    {
        int last=0;
        for(const auto& [range,indices]:ranges)
        {
            if(range.first<=last)return fail("Overlapping velocity layers at MIDI note "+String(root)+". Use non-overlapping ranges or edit Build.");
            if(range.first>last+1)++gaps;
            last=range.second;
            if(indices.size()>1)
            {
                if(!options.roundRobin)return fail("Multiple recordings share a root and velocity range at MIDI note "+String(root)+". Enable alternate takes or define layers.");
                if(++rr>maxSequences)return fail("More than "+String(maxSequences)+" independent alternate-take groups. Use Build for a smaller instrument.");
                for(auto i:indices)proposed.zones[i].mapping.group=rr;
            }
        }
        if(last<127)++gaps;
    }
    if(!drums&&options.spread)
    {
        std::vector<Zone> mapping;mapping.reserve(proposed.zones.size());
        for(const auto& e:proposed.zones)mapping.push_back(e.mapping);
        spreadMapping(mapping);
        for(std::size_t i=0;i<mapping.size();++i)proposed.zones[i].mapping=std::move(mapping[i]);
    }
    if(aborted())return fail("Cancelled.");
    for(const auto& e:proposed.zones)
        if(!currentSample(e,e.file))return fail(e.file.getFileName()+": recording changed while preparing.");
    report=proposed.name+"\n"+String(files.size())+" recordings; "+String(rr)+" alternate-take groups; "+String(ignored)+" unsupported/non-audio entries ignored.\n";
    report+=drums?"Each recording uses one successive key, in natural filename order.\n":
        (String(explicitRoots)+" roots read from names/metadata. "+(files.size()==1&&explicitRoots==0?String("Single recording uses your chosen root. "):String())+"No acoustic pitch detection.\n");
    if(gaps)report+="Warning: "+String(gaps)+" velocity gaps will be silent.\n";
    if(rr)report+="Alternate takes cycle in natural filename order.\n";
    report+="Review the key and velocity ranges below. C4 = MIDI 60. Original files are referenced, not modified.\n\n";
    for(const auto& e:proposed.zones)
    {
        const auto& z=e.mapping;
        report+=e.file.getFileName()+" | root "+MidiMessage::getMidiNoteName(z.root,true,true,4)
            +" | keys "+String(z.low)+"–"+String(z.high)+" | velocity "+String(z.soft)+"–"+String(z.hard)
            +(z.group?" | alternate group "+String(z.group):String())+"\n";
    }
    output=std::move(proposed);
    return Result::ok();
}

Result Plugin::prepareSfz (const File& definition, const Instrument& cache, Instrument& next, String& report,
                           std::atomic<bool>* cancelled, std::atomic<int>* progress,
                           const SfzRecovery* recovery)
{
    const auto aborted = [&] { return cancelled && cancelled->load(); };
    if (aborted()) return Result::fail ("Import cancelled.");
    if (! definition.existsAsFile() || ! definition.hasFileExtension ("sfz"))
        return Result::fail ("Choose an existing SFZ instrument.");
    const auto pathToFile = [] (const sfz::Path& path)
    {
        const auto utf8 = path.u8string();
        return File (String::fromUTF8 (reinterpret_cast<const char*> (utf8.data()), static_cast<int> (utf8.size())));
    };
    sfz::Document document;
    try
    {
        document = sfz::Parser().parse (sfz::path (definition.getFullPathName().toStdString()),
            [&] (const sfz::Path& path) -> std::optional<std::string>
            {
                if (aborted()) return {};
                const auto file = pathToFile (path);
                if ((recovery && ! recovery->permits (file)) || ! file.existsAsFile() || file.getSize() > 8 * 1024 * 1024) return {};
                MemoryBlock bytes;
                if (! file.loadFileAsData (bytes)) return {};
                if (bytes.getSize() == 0) return std::string();
                return std::string (static_cast<const char*> (bytes.getData()), bytes.getSize());
            }, maxZones, recovery != nullptr, recovery && recovery->resolveDefinition
                ? sfz::Resolver([&](const sfz::Path& path) {
                    const auto file=recovery->resolveDefinition(pathToFile(path));
                    return file==File()?sfz::Path{}:sfz::path(file.getFullPathName().toStdString());
                }) : sfz::Resolver{}, recovery ? recovery->installationMacros : sfz::MacroBindings{},
            recovery && recovery->sourceSyntax ? *recovery->sourceSyntax : sfz::SourceSyntax{});
    }
    catch (const std::exception& e) { return Result::fail ("Cannot parse SFZ: " + String (e.what())); }
    if (aborted()) return Result::fail ("Import cancelled.");
    if (! document.error.empty()) return Result::fail (String (document.error));
    if(recovery&&recovery->allowPartial&&recovery->reviewSourceRepair){
        if(auto repaired=recovery->reviewSourceRepair(document);repaired.failed())return repaired;
    }
    Instrument converted;
    std::map<std::string, std::string> classifications;
    std::optional<int> polyphony;
    std::optional<int> bend;
    bool uniformBend=true;
    float extraHeadroom=0;
    std::size_t bendRegions=0;
    const bool neutralChoke=sfz::neutralChoke(document);
    const bool fluteFallback=recovery&&recovery->fluteDynamicsFallback&&!sfz::hasCc1Gain(document);
    std::size_t polyphonyRegions = 0;
    std::size_t ungroupedRegions=0;
    std::map<int,int> sourceGroupLimits;
    bool scopedPolyphony=false;
    converted.name = definition.getFileNameWithoutExtension().substring (0, 120);
    converted.compactStreaming=recovery&&recovery->compactStreaming;
    if (recovery && recovery->reviewedPiano && std::any_of (document.regions.begin(), document.regions.end(),
        [] (const auto& region) { return sfz::get (region.ops, "studio_piano_tail") == "1"; }))
        if (const auto curve = sfz::pianoReleaseDecayCurve (document))
        {
            converted.settings.pianoDecayAvailable = true;
            converted.settings.pianoDecayTimes = *curve;
        }
    converted.settings.gainDb = 0;
    converted.groups.clear();
    std::set<std::string> warnings = std::move (document.warnings);
    bool limitedHeader = false;
    if(recovery){
        const auto pedal=recovery->reviewedPiano?sfz::PedalMapping{3,false,true}
            :sfz::pedalMapping(document,recovery->installationMacros,recovery->fluteDynamicsFallback);
        if(recovery->reviewedPiano){
            limitedHeader=true;
            warnings.insert("NL7.4.7 native piano damper/restrike policy; source per-note quota retained. No orchestral CC64 legato offset.");
        }
        converted.settings.pedalMode=static_cast<PedalMode>(pedal.mode);
        if(pedal.mixed){
            limitedHeader=true;
            warnings.insert("Mixed or unspecified sustain switches: native instrument-level pedal mode not applied.");
        }
        if(pedal.mode==1)warnings.insert("Source sustain switch off: CC64 will not sustain released notes.");
        if(pedal.mode==2){
            limitedHeader=true;
            warnings.insert("Garritan manual CC64 legato: pedal down softens sample attack using bounded 20 ms offset and minimum 5 ms ramp; longer source envelope and hold retained; note-off releases normally. Approximation, not original ARIA processing.");
            classifications["Studio CC64 legato"]="approximate native manual legato; polyphonic note overlap preserved";
        }
    }
    for (const auto& warning : warnings)
        if (warning.starts_with ("Unsupported header") || warning.starts_with ("Unsupported opcode in ignored header"))
            limitedHeader = true;
    const auto sourceEffects=sfz::sourceEffects(document);
    converted.sourceStageHint=sourceEffects.stageHint;
    if(sourceEffects.stageHint){
        warnings.insert("Source Stage pan/depth retained as an optional normalized native seat. Use Stage > Atlas > Use source instrument position; no automatic room, microphone or routing changes.");
        if(recovery)classifications["Source Stage"]="native seat hint only; proprietary microphone/room effect not reproduced";
    }
    if(sourceEffects.userEq)warnings.insert("Source instrument-level EQ module controls 1200-1204 are separate from per-region EQ; user EQ module not emulated.");
    std::map<std::string, int> groupIds;
    struct Sequence
    {
        int folder = 0, length = 0;
        bool explicitPositions = false;
        std::map<int, std::vector<int>> positions;
        bool complete() const { return static_cast<int>(positions.size()) == length; }
    };
    std::map<std::string, Sequence> sequences;
    int playable = 0, missing = 0, omitted = 0, streamed = 0;
    const auto& supported = sfz::translatedOpcodes();
    // GPO5 dense KS review: plan maximum immutable prefix across every
    // reference to a recording before decoding the first region. The real
    // mapping parser below remains authoritative and rejects unsupported
    // routes. This pass never replaces its boundary/loop validation.
    std::map<String,int> plannedPreloads;
    const auto preloadKey=[](const File& file){return file.getFullPathName().toLowerCase();};
    if(recovery&&recovery->planOffsetPreloads&&recovery->controllerOffsets){
        for(const auto& region:document.regions){
            if(aborted())return Result::fail("Import cancelled.");
            const auto& o=region.ops;
            const auto sample=sfz::get(o,"sample");
            if(sample.empty()||sample.front()=='*')continue;
            const auto start=sfz::integer(sfz::get(o,"offset","0"));
            if(!start||*start<0)continue;
            std::int64_t high=*start;
            bool any=false;
            for(const auto& [key,value]:o){
                if(!key.starts_with("offset_oncc")&&!key.starts_with("offset_cc"))continue;
                const auto cc=sfz::integer(key.substr(key.starts_with("offset_oncc")?11:9));
                const auto depth=sfz::integer(value);
                if(!cc||!depth||!((*cc>=0&&*cc<=127)||*cc==135||(*cc==131&&recovery->worldReviewed)||(*cc==260&&recovery->gpo5OffsetControl)))continue;
                any=true;high+=std::max(0,*depth);
            }
            if(!any)continue;
            try{
                const auto requested=pathToFile(sfz::samplePath(sfz::path(definition.getFullPathName().toStdString()),o));
                auto& planned=plannedPreloads[preloadKey(requested)];
                planned=std::max(planned,static_cast<int>(std::min<std::int64_t>(high+1,std::numeric_limits<int>::max())));
            }catch(const std::exception&){ /* Actual region parser reports the invalid path. */ }
        }
    }
    if(!plannedPreloads.empty())warnings.insert("NL7.4.5: maximum authored offset preload planned per source recording before decoding; shared immutable PCM avoids duplicate prefixes.");
    for (std::size_t n = 0; n < document.regions.size(); ++n)
    {
        if (aborted()) return Result::fail ("Import cancelled.");
        if (progress) progress->store (static_cast<int> (95 * n / document.regions.size()));
        const auto& o = document.regions[n].ops;
        std::string invalid;
        const auto prefix = "Region " + std::to_string (n + 1) + ": ";
        const auto warn = [&] (std::string reason) { warnings.insert (std::move (reason)); };
        const auto has = [&] (const std::string& k) { return o.count (k) != 0; };
        const auto get = [&] (const std::string& k, std::string fallback = {}) { return sfz::get (o, k, std::move (fallback)); };
        const auto integer = [&] (const std::string& k, int fallback, int lo, int hi)
        {
            if (! has (k)) return fallback;
            const auto v = sfz::integer (get (k));
            if (! v || *v < lo || *v > hi) { if (invalid.empty()) invalid = k + "=" + get (k); return fallback; }
            return *v;
        };
        const auto number = [&] (const std::string& k, double fallback, double lo, double hi)
        {
            if (! has (k)) return static_cast<float> (fallback);
            const auto v = sfz::number (get (k));
            if (! v || *v < lo || *v > hi) { if (invalid.empty()) invalid = k + "=" + get (k); return static_cast<float> (fallback); }
            return static_cast<float> (*v);
        };
        const auto note = [&] (const std::string& k, int fallback)
        {
            if (! has (k)) return fallback;
            const auto v = sfz::note (get (k));
            if (! v) { if (invalid.empty()) invalid = k + "=" + get (k); return fallback; }
            return *v;
        };
        const bool gosOffsets=recovery&&recovery->gosExpression;
        const int noteShift=gosOffsets?integer("note_offset",0,-127,127):0;
        const int octaveShift=gosOffsets?integer("octave_offset",0,-10,10):0;
        const int mappingShift=noteShift+12*octaveShift;
        if(gosOffsets&&(has("note_offset")||has("octave_offset"))){
            limitedHeader=true;
            warn("GOS offset review: authored control offsets shift mapping and root together; explicit transpose remains independent. Confirm pitch and range against ARIA.");
        }
        sfz::ModTranslation modulation;
        try{modulation=sfz::translateModulation(document,o,recovery&&recovery->gosExpression,recovery&&recovery->ioReviewedCutoff,recovery&&recovery->jabbReviewed,recovery&&recovery->combReviewed,recovery&&recovery->worldReviewed);}
        catch(const std::exception& e){return Result::fail(String(prefix+e.what()));}
        for(const auto& message:modulation.warnings){warn(message);limitedHeader=true;}
        const bool mapOffsets=!recovery||recovery->controllerOffsets;
        int offsetController=-1, offsetDepth=0,randomOffsetDepth=0,sourceOffsetDepth=0;
        bool randomOffsetSeen=false,sourceOffsetSeen=false;
        std::set<int> controllers;
        bool unsupportedCondition = false;
        const auto overlapGate=recovery&&recovery->worldReviewed?sfz::worldOverlapGate(o):std::optional<int>(-1);
        if(!overlapGate)return Result::fail(String(prefix+"Unsupported World note-overlap condition."));
        for (const auto& [key, value] : o)
        {
            if(mapOffsets&&(key.starts_with("offset_oncc")||key.starts_with("offset_cc")))
            {
                const auto controller=sfz::integer(key.substr(key.starts_with("offset_oncc")?11:9));
                const auto depth=sfz::integer(value);
                if(controller&&*controller==135&&depth&&!randomOffsetSeen)
                {
                    randomOffsetSeen=true;randomOffsetDepth=*depth;
                    if(recovery)classifications[key]="native trigger-time unipolar random sample offset (per voice)";
                    continue;
                }
                if(recovery&&recovery->gpo5OffsetControl&&controller&&*controller==260&&depth&&!sourceOffsetSeen)
                {
                    sourceOffsetSeen=true;sourceOffsetDepth=*depth;
                    classifications[key]="native instrument Offset parameter (260), independent of MIDI";
                    continue;
                }
                if(!controller||*controller<0||(*controller>127&&(!recovery||!recovery->worldReviewed||*controller!=131))||!depth||offsetController>=0)
                {
                    std::string routes;
                    for(const auto& [route,depthValue]:o)
                        if(route.starts_with("offset_oncc")||route.starts_with("offset_cc")
                            ||route.starts_with("offset_curvecc")||route.starts_with("offset_stepcc")||route.starts_with("offset_smoothcc"))
                            routes+=" "+route+"="+depthValue;
                    return Result::fail(String(prefix+"Unsupported sample offset route. Expected one MIDI CC, optional random source 135 and (GPO5 review only) one Offset parameter 260. Authored routes:"+routes));
                }
                offsetController=*controller;offsetDepth=*depth;
                if(recovery)classifications[key]=*controller==131?"native strike-velocity sample offset":"trigger-time native sample offset";
                continue;
            }
            if(mapOffsets&&(key.starts_with("offset_curvecc")||key.starts_with("offset_stepcc")||key.starts_with("offset_smoothcc")))
                return Result::fail(String(prefix+"Unsupported sample offset curve, step or smoothing."));
            if(modulation.consumed.count(key)){
                if(recovery)classifications[key]="native modulation mapping; event/curve semantics require playback validation";
                continue;
            }
            // Concert D's release-only loading preference is not a hi* gate.
            // Scope this exception to the reviewed native piano release policy
            // and the audited value; the native streaming budget remains binding.
            if(recovery&&recovery->reviewedPiano&&key=="hint_load_method"&&get("trigger")=="release"){
                if(sfz::integer(value)!=std::optional<int>(1))
                    return Result::fail("Unsupported reviewed piano release loading hint.");
                classifications[key]="source loading preference; native bounded streaming";
                continue;
            }
            if (recovery && recovery->reviewedPiano
                && (key == "ampeg_attack_shape" || key == "ampeg_decay_shape" || key == "ampeg_release_shape"
                    || key == "studio_piano_xfade" || key == "studio_piano_tail"))
            {
                classifications[key] = "authored stage shape mapped to native envelope";
                continue;
            }
            if(recovery&&recovery->reviewedPiano&&(key=="rt_decay1"||key=="rt_decay2"||key=="rt_decay3"||key=="rt_decay1_time"||key=="rt_decay2_time")){
                const auto v=sfz::number(value);
                if(!v||*v<0||*v>200||get("trigger")!="release")return Result::fail("Invalid piano release decay segment.");
                classifications[key]="native note-age-dependent release attenuation";
                continue;
            }
            if(recovery&&key=="note_polyphony"){
                const auto count=sfz::integer(value);
                if(!count||*count<1||*count>maxVoices)return Result::fail("Invalid source per-note polyphony.");
                classifications[key]="native per-note voice quota; short oldest-voice fade, separate release cohort";
                continue;
            }
            if (key == "polyphony" && recovery)
            {
                const auto count = sfz::integer (value);
                if (!count||*count<1||*count>maxVoices)return Result::fail("Invalid or out-of-range SFZ polyphony.");
                const auto sourceGroup=sfz::integer(get("group","0"));
                if(!sourceGroup||*sourceGroup<0)return Result::fail("Invalid source polyphony group.");
                if(*sourceGroup==0){
                    if(polyphony&&*polyphony!=*count)return Result::fail("Conflicting ungrouped SFZ polyphony.");
                    polyphony=*count;++polyphonyRegions;
                    classifications["polyphony (group 0)"]="translated to instrument-wide voice limit";
                }else{
                    const auto [it,inserted]=sourceGroupLimits.emplace(*sourceGroup,*count);
                    if(!inserted&&it->second!=*count)return Result::fail("Conflicting polyphony in the same source group.");
                    scopedPolyphony=true;
                    classifications["polyphony (positive group)"]="native source-group voice quota; separate attack and release cohorts";
                }
                continue;
            }
            if(recovery&&(recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&(key=="lorand"||key=="hirand")){
                classifications[key]="native event-shared random gate; rounded source endpoints";continue;
            }
            if(recovery&&!neutralChoke&&(sfz::timedChokeOpcode(key,value)||((recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&sfz::jabbChokeOpcode(key,value)))){
                classifications[key]="native timed choke approximation";
                continue;
            }
            if(recovery&&sfz::recoveryOpcode(key,value,neutralChoke)){
                classifications[key]=(key=="group"||key.starts_with("off_"))?"inert: no choke relationships":"translated or approximated by native playback";
                continue;
            }
            if(gosOffsets&&(key=="note_offset"||key=="octave_offset")){
                classifications[key]="GOS review: shifts incoming mapping and root together";
                continue;
            }
            if (supported.count (key))
            {
                if (recovery)
                    classifications[key] = key.ends_with ("_label") ? "display metadata"
                        : key.starts_with ("ampeg_") || key == "pan" ? "approximation using native playback"
                        : "handled by the native translator";
                continue;
            }
            if(recovery&&recovery->worldReviewed&&(key=="locc264"||key=="hicc264")){
                classifications[key]="native physical note-overlap gate, evaluated at strike";
                continue;
            }
            if (key.rfind ("locc", 0) == 0 || key.rfind ("hicc", 0) == 0)
            {
                const auto cc = sfz::integer (std::string_view (key).substr (4));
                if (cc && *cc >= 0 && *cc < 120) { controllers.insert (*cc);
                    if (recovery) classifications[key] = "translated to native controller gating";
                    continue; }
                unsupportedCondition = true;
            }
            // Never turn an unsupported gating condition into an always-on layer.
            if (key.rfind ("sw_", 0) == 0 || key.rfind ("on_", 0) == 0
                || key.rfind ("start_", 0) == 0 || key.rfind ("lo", 0) == 0 || key.rfind ("hi", 0) == 0
                || key == "group" || key == "off_by" || key == "off_mode" || key == "count")
                unsupportedCondition = true;
            warn ("Unsupported opcode: " + key);
            if (recovery) classifications[key] = "unsupported or requires investigation";
        }
        const auto trigger = sfz::lower (get ("trigger", "attack"));
        if(recovery&&!neutralChoke&&(has("off_by")||has("group"))&&get("off_mode")!="time"&&!((recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&sfz::jabbChokeOpcode("off_mode",get("off_mode"))))unsupportedCondition=true;
        if (unsupportedCondition || (trigger != "attack" && trigger != "release" && trigger != "release_key")
            || controllers.size() > maxAdditionalConditions)
        {
            ++omitted;
            warn (prefix + "omitted: unsupported or combined trigger/condition (including choke groups).");
            continue;
        }
        const auto sampleName = get ("sample");
        if (sampleName.empty() || sampleName.front() == '*')
        {
            ++omitted; warn (prefix + "omitted: missing sample opcode or unsupported generated sample."); continue;
        }
        SampleZone entry;
        auto& z = entry.mapping;
        z.sfz.enabled = true;
        if(recovery&&(recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&(has("lorand")||has("hirand"))){
            try{const auto gate=sfz::jabbRandomGate(o);z.randomLow=gate.first;z.randomHigh=gate.second;}
            catch(const std::exception& e){return Result::fail(String(prefix+e.what()));}
            warn("Garritan reviewed random ranges use a shared event draw; vendor random sequence is not reproduced.");
        }
        if(recovery&&!neutralChoke){
            z.chokeGroup=integer("group",0,0,std::numeric_limits<int>::max());
            z.offBy=integer("off_by",0,0,std::numeric_limits<int>::max());
            z.chokeSeconds=number("off_time",.01,0,100);
            if((recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&get("off_mode")=="fast")z.chokeSeconds=.01f;
            if((recovery->jabbReviewed||recovery->combReviewed||recovery->worldReviewed)&&get("off_mode")=="normal"){
                z.chokeSeconds=number("ampeg_release",.001,0,100);
                warn("Garritan reviewed normal choke uses the authored static release duration as a linear fade.");
            }
            if(z.chokeGroup||z.offBy){
                limitedHeader=true;
                warn("Source timed choke mapped to a linear native fade; original shape/curve is approximate.");
            }
        }
        auto& x = z.sfz;
        if(recovery){
            x.sourcePolyGroup=integer("group",0,0,std::numeric_limits<int>::max());
            if(x.sourcePolyGroup==0)++ungroupedRegions;
            if(x.sourcePolyGroup>0&&has("polyphony"))x.sourcePolyphony=integer("polyphony",0,1,maxVoices);
            if(has("note_polyphony")){x.sourceNotePolyphony=integer("note_polyphony",0,1,maxVoices);scopedPolyphony=true;}
            if(recovery->reviewedPiano&&(has("rt_decay1")||has("rt_decay2")||has("rt_decay3")||has("rt_decay1_time")||has("rt_decay2_time"))){
                const std::array<const char*,5> keys{"rt_decay1","rt_decay2","rt_decay3","rt_decay1_time","rt_decay2_time"};
                for(std::size_t i=0;i<keys.size();++i){
                    if(!has(keys[i]))return Result::fail("Incomplete piano release decay segments.");
                    x.releaseDecay[i]=number(keys[i],0,0,200);
                }
            }
        }
        x.mod=std::move(modulation.program);
        x.timbre=modulation.timbre;
        x.lowpassHz=modulation.legacyLowpassHz;
        z.root = note ("pitch_keycenter", 60);
        z.low = note ("lokey", 0); z.high = note ("hikey", 127);
        if(mappingShift!=0){
            const int low=z.low+mappingShift,high=z.high+mappingShift,root=z.root+mappingShift;
            if(low<0||high>127||root<0||root>127)
                return Result::fail(String(prefix+"GOS shifted mapping exceeds MIDI range."));
            z.low=low;z.high=high;z.root=root;
        }
        z.soft = std::max (1, integer ("lovel", 1, 0, 127)); z.hard = integer ("hivel", 127, 1, 127);
        const bool extendedVolume=recovery&&recovery->extendedSourceVolume;
        z.gainDb = number ("volume", 0, -60, extendedVolume?24:12); z.cents = number ("tune", 0, recovery?-2400:-100, recovery?2400:100);
        x.transpose = integer ("transpose", 0, -48, 48); x.keyTrack = integer ("pitch_keytrack", 100, 0, 200);
        if(recovery&&std::abs(z.cents)>100){const int semis=int(z.cents/100);x.transpose+=semis;z.cents-=100*semis;}
        x.pan = number ("pan", 0, -100, 100); x.velocityTrack = number ("amp_veltrack", 100, -100, 100);
        // The reviewed translator emits these only after validating the
        // effective source envelope and its trigger cohort.
        if (recovery && recovery->reviewedPiano)
        {
            x.shape.attack = number ("ampeg_attack_shape", 0, -25, 25);
            x.shape.decay = number ("ampeg_decay_shape", 0, -25, 25);
            x.shape.release = number ("ampeg_release_shape", 0, -25, 25);
            x.pianoControls = has ("studio_piano_xfade");
            x.pianoReleaseSample = x.pianoControls && get ("studio_piano_tail") == "1";
            x.pianoCrossfadeDepth = number ("studio_piano_xfade", 0, 0, 2);
        }
        x.attack = number ("ampeg_attack", 0, 0, 100);
        x.decay = number ("ampeg_decay", 0, 0, x.shape.active() ? 150. : 100.);
        x.sustain = number ("ampeg_sustain", 100, 0, 100) / 100;
        x.release = number ("ampeg_release", 0.001, 0, 100);
        if(recovery){
            if(has("bend_up")||has("bend_down")){
                const int up=integer("bend_up",200,0,2400),down=integer("bend_down",-200,-2400,0);
                if(up!=-down||(bend&&*bend!=up))uniformBend=false;
                bend=up;++bendRegions;x.sourceBend=true;x.bendUpCents=up;x.bendDownCents=down;
            }
            sfz::Cc1Gain cc1;
            try{cc1=sfz::cc1Gain(document,o,fluteFallback,true,recovery->fluteDynamicsFallback,recovery->jabbReviewed);}
            catch(const std::exception& e){return Result::fail(String(prefix+e.what()));}
            if(cc1.active){
                x.cc1GainEnabled=true;x.cc1Default=cc1.initial;x.cc1Gain=cc1.gain;x.cc1SmoothMs=cc1.smoothMs;
                warnings.insert(fluteFallback
                    ?"GPO4 Flute Solo Vib: approved fallback CC1 dynamics ppp–fff (2/128–128/128 gain, not original ARIA curve)."
                    :"CC1 amplitude/volume/crossfade translated to continuous native gain; 5 ms smoothing.");
                if(cc1.approximate){
                    limitedHeader=true; // Explicit approval for fallback or approximate source curves.
                    if(cc1.musicalRange)warnings.insert("Owner-requested musical dynamics: CC1 0/1 = ppp (2/128 of full gain), CC1 127 = fff; source curve shape retained for rising gain, explicit crossfade zeros preserved.");
                    if(!fluteFallback&&!cc1.musicalRange)warnings.insert("CC1 built-in curve shape or gain limit approximated; compare with original player.");
                }
            }
            try{
                const auto release=sfz::cc21Release(document,o);
                if(release.active){
                    x.cc21ReleaseEnabled=true;x.cc21Default=release.initial;x.cc21ReleaseSeconds=release.seconds;
                    warnings.insert("Source CC21 release-time curve mapped at note-off; native envelope shape remains approximate.");
                    if(release.approximate)limitedHeader=true;
                }
            }catch(const std::exception& e){return Result::fail(String(prefix+e.what()));}
            const bool worldSilent=recovery->worldReviewed&&sfz::number(get("amplitude"))==std::optional<double>(0)
                &&z.chokeGroup==99&&trigger=="release_key";
            const float a=cc1.amplitudeMapped||worldSilent?1.f:number("amplitude",100,.1,2000)*.01f;
            const bool silentChoke=worldSilent||(recovery->jabbReviewed&&sfz::number(get("group_amplitude"))==std::optional<double>(0)
                &&z.chokeGroup==3&&z.offBy==2&&trigger=="attack"&&(get("off_mode")=="normal"||get("off_mode")=="fast"));
            const float groupA=silentChoke?1.f:number("group_amplitude",100,.1,2000)*.01f;
            z.silentTrigger=silentChoke;
            if(silentChoke){
                limitedHeader=true;
                warn("Reviewed zero-amplitude source choke is an event-only region: verified recording retained, no audible voice or quota consumed.");
                classifications[worldSilent?"amplitude":"group_amplitude"]="native silent choke event; source sample preserved for direct audition";
            }
            const float authored=z.gainDb+20.f*std::log10(a*groupA);
            z.gainDb=std::clamp(authored,-60.f,12.f);
            x.sourceGainDb=std::max(0.f,authored-12.f);
            extraHeadroom=std::max(extraHeadroom,x.sourceGainDb);
            if(extendedVolume&&authored>12)
                warnings.insert("GPO5 authored positive source gain preserved in native source headroom; common attenuation protects relative gain. Compare level with ARIA.");
            x.hold=number("ampeg_hold",0,0,100);
            if(!x.timbre.lowpass&&sfz::lower(get("fil_type"))=="lpf_1p")x.lowpassHz=number("cutoff",20000,20,20000);
            else if(!x.timbre.lowpass&&has("cutoff")){
                warnings.insert("Base cutoff not applied: unsupported filter type.");
                classifications["cutoff"]="unsupported or requires investigation";
            }
            if(has("amplitude")||has("group_amplitude"))warnings.insert("Garritan amplitude percentages use native linear gain approximation.");
            if(x.lowpassHz>0)warnings.insert("Base one-pole low-pass translated; proprietary cutoff modulation and EQ require further validation.");
            if(fluteFallback)classifications["Studio CC1 fallback"]="approximate owner-requested dynamics for exact GPO4 Flute Solo Vib bank program";
        }
        x.fadeInLow = integer ("xfin_lovel", 0, 0, 127); x.fadeInHigh = integer ("xfin_hivel", 0, 0, 127);
        x.fadeOutLow = integer ("xfout_lovel", 127, 0, 127); x.fadeOutHigh = integer ("xfout_hivel", 127, 0, 127);
        const auto curve = sfz::lower (get ("xf_velcurve", "power"));
        x.powerFade = curve != "gain";
        if (curve != "power" && curve != "gain") invalid = "xf_velcurve=" + curve;
        z.offsetController=offsetController;
        z.offsetDepth=offsetDepth;
        z.randomOffsetDepth=randomOffsetDepth;
        z.sourceOffsetDepth=sourceOffsetDepth;
        if(sourceOffsetSeen){
            z.sourceOffsetDefault=integer("set_cc260",64,0,127);
            limitedHeader=true;
            warnings.insert("GPO5 parameter 260 mapped to native instrument Offset control; source legato group gating retained. Exact ARIA envelope and portamento behavior require audition.");
            if(!has("set_cc260"))warnings.insert("Parameter 260 has no authored initial value in this region; review fallback 64/127 based on explicit GPO5 long-string controls. Change Offset in Build > Advanced.");
        }
        if(offsetController==131) z.offsetDefault=0;
        else if(offsetController>=0) z.offsetDefault=integer("set_cc"+std::to_string(offsetController),0,0,127);
        z.start = integer ("offset", 0, 0, std::numeric_limits<int>::max() - 2);
        if (has ("end")) z.end = integer ("end", 0, 0, std::numeric_limits<int>::max() - 2) + 1;
        const auto mode = sfz::lower (get ("loop_mode"));
        if (! mode.empty() && mode != "no_loop" && mode != "one_shot" && mode != "loop_continuous" && mode != "loop_sustain")
            invalid = "loop_mode=" + mode;
        if (sfz::lower (get ("loop_type", "forward")) != "forward")
        { ++omitted; warn (prefix + "omitted: non-forward loop."); continue; }
        z.oneShot = mode == "one_shot" || trigger == "release" || trigger == "release_key";
        z.loop = ! z.oneShot && (mode == "loop_continuous" || mode == "loop_sustain");
        x.sustainLoop = mode == "loop_sustain";
        if (has ("loop_start")) z.loopStart = integer ("loop_start", 0, 0, std::numeric_limits<int>::max() - 2);
        if (has ("loop_end")) z.loopEnd = integer ("loop_end", 0, 0, std::numeric_limits<int>::max() - 2) + 1;
        z.loopCrossfade = 0; // SFZ does not add Studio's legacy 64-frame smoothing.
        const auto crossfade = number ("loop_crossfade", 0, 0, 10);

        Group g;
        g.noteOverlap=*overlapGate;
        if(g.noteOverlap>=0)warn("WORLD2.3: source 264 mapped to physical note overlap; vendor automatic note priority and release shaping are not reproduced.");
        g.releaseTrigger = trigger == "release" || trigger == "release_key";
        g.releaseKey = trigger == "release_key";
        const int lowChannel = integer ("lochan", 1, 1, 16), highChannel = integer ("hichan", 16, 1, 16);
        if (lowChannel == highChannel) g.channel = lowChannel;
        else if (lowChannel != 1 || highChannel != 16)
        { ++omitted; warn (prefix + "omitted: channel range not representable."); continue; }
        const bool rangeSwitch=has("sw_lolast")||has("sw_hilast");
        if (has ("sw_last") || rangeSwitch)
        {
            g.trigger = GroupTrigger::keyswitch;
            if(rangeSwitch){
                if(!has("sw_lolast")||!has("sw_hilast"))invalid="incomplete keyswitch range";
                g.key=note("sw_lolast",24);g.keyHigh=note("sw_hilast",g.key);
                if(has("sw_last")){
                    // GOS repeats an inherited singleton range as sw_last.
                    // Never discard differing gates or a wider range.
                    const bool same=recovery&&recovery->gosExpression&&g.key==g.keyHigh&&note("sw_last",-1)==g.key;
                    if(!same)invalid="conflicting keyswitch range";
                    else classifications["GOS duplicate keyswitch"]="identical singleton predicates retained as one switch";
                }
            }else g.key = note ("sw_last", 24);
            g.switchDefault = note ("sw_default", -1);
            const auto lo = note ("sw_lokey", g.key), hi = note ("sw_hikey", std::max(g.key,g.keyHigh));
            if (g.key < lo || std::max(g.key,g.keyHigh) > hi || (g.keyHigh!=-1&&g.keyHigh<g.key)) invalid = "keyswitch outside switch range";
            if(rangeSwitch||has("sw_lokey")||has("sw_hikey")){g.switchLow=lo;g.switchHigh=hi;}
        }
        for(const auto cc:controllers){
            const auto suffix=std::to_string(cc);
            const auto lo=integer("locc"+suffix,0,0,127),hi=integer("hicc"+suffix,127,0,127);
            if(lo>hi)invalid="reversed controller range";
            const int initial=recovery&&(recovery->gosExpression||recovery->worldReviewed)&&has("set_cc"+suffix)
                ?integer("set_cc"+suffix,-1,0,127):-1;
            if(initial>=0)classifications["set_cc"+suffix]="authored selection default until explicit MIDI or controller reset";
            if(g.trigger==GroupTrigger::normal){g.trigger=GroupTrigger::controller;g.controller=cc;g.ccLow=lo;g.ccHigh=hi;g.ccInitial=initial;}
            else if(g.extraCcCount<maxAdditionalConditions)g.extraCc[static_cast<std::size_t>(g.extraCcCount++)]={cc,lo,hi,initial};
            else invalid="too many controller conditions";
        }
        const int sequenceLength = integer ("seq_length", 1, 1, 100);
        const int sequencePosition = integer ("seq_position", 1, 1, 100);
        if (sequencePosition > sequenceLength) invalid = "seq_position exceeds seq_length";
        if (! invalid.empty() || ! validMapping (z) || ! validGroup (g)
            || (z.end && z.end <= z.start))
            return Result::fail (String (prefix + "invalid or out-of-range mapping: " + invalid));

        auto groupKey = std::to_string (static_cast<int> (g.trigger)) + ":" + std::to_string (g.key)
            + ":" + std::to_string (g.switchDefault) + ":" + std::to_string (g.controller)
            + ":" + std::to_string (g.ccLow) + ":" + std::to_string (g.ccHigh) + ":" + std::to_string(g.ccInitial)
            + ":" + std::to_string (g.channel) + ":" + std::to_string (g.releaseTrigger)
            + ":" + get ("group_label") + ":" + get ("sw_label")
            + ":" + std::to_string(g.keyHigh)+":"+std::to_string(g.switchLow)+":"+std::to_string(g.switchHigh)+":"+std::to_string(g.releaseKey)+":"+std::to_string(g.noteOverlap);
        for(int i=0;i<g.extraCcCount;++i){const auto& cc=g.extraCc[static_cast<std::size_t>(i)];groupKey+=":"+std::to_string(cc.controller)+":"+std::to_string(cc.low)+":"+std::to_string(cc.high)+":"+std::to_string(cc.initial);}
        auto existingGroup = groupIds.find (groupKey);
        if (existingGroup == groupIds.end())
        {
            if (converted.groups.size() >= maxGroups)
                return Result::fail ("SFZ exceeds Studio's articulation-group limit. No changes made.");
            g.id = static_cast<int> (converted.groups.size());
            const auto label = get ("sw_label", get ("group_label"));
            String name (label);
            if (name.isEmpty())
                name = g.trigger == GroupTrigger::keyswitch ? "Keyswitch " + String (g.key) + (g.keyHigh<0?String():("-"+String(g.keyHigh)))
                     : g.trigger == GroupTrigger::controller ? "CC " + String (g.controller) + " " + String (g.ccLow) + "-" + String (g.ccHigh)
                     : g.releaseKey ? "Key Release" : g.releaseTrigger ? "Release" : "Main";
            converted.groups.push_back ({ g.id, name.substring (0, 120), g });
            groupIds.emplace (groupKey, g.id);
            entry.folder = g.id;
        }
        else entry.folder = existingGroup->second;
        z.folder = entry.folder;

        try
        {
            entry.file = pathToFile (sfz::samplePath (sfz::path (definition.getFullPathName().toStdString()), o));
        }
        catch (const std::exception&) { return Result::fail (String (prefix + "invalid sample path.")); }
        const auto planned=plannedPreloads.find(preloadKey(entry.file));
        if (recovery)
        {
            File installed;
            if (auto result = recovery->installSample (entry.file, installed); result.failed())
                return Result::fail (String (prefix) + result.getErrorMessage());
            entry.file = installed;
        }
        const auto required=std::max(requiredOffsetPreload(z),planned==plannedPreloads.end()?0:planned->second);
        const auto reuse = [&] (const auto& e) { return currentSample (e, entry.file)&&coversOffsetPreload(*e.mapping.sample,required); };
        auto found = std::find_if (converted.zones.begin(), converted.zones.end(), reuse);
        if (found != converted.zones.end()) z.sample = found->mapping.sample;
        else if (auto old = std::find_if (cache.zones.begin(), cache.zones.end(), reuse);
                 old != cache.zones.end() && old->mapping.sample->bytes() <= maxBankBytes - sampleBytes (converted))
            z.sample = old->mapping.sample;
        else if (! entry.file.hasFileExtension ("wav;wave;aif;aiff;aifc;caf;flac"))
            entry.problem = "Unsupported sample encoding (WAV/AIFF or supported macOS CAF required)";
        else if (auto result = readSample (entry.file, maxBankBytes - sampleBytes (converted), z.sample, cancelled,
                 (converted.compactStreaming||document.regions.size()>previousZoneCapacity)?StreamLayout::compact:StreamLayout::standard,required); result.failed())
            entry.problem = result.getErrorMessage();
        if (aborted()) return Result::fail ("Import cancelled.");
        if (z.sample)
        {
            const int frames = z.sample->frameCount();
            if (z.start >= frames || z.end > frames)
                return Result::fail (String (prefix + "sample start/end exceeds recording length."));
            if (mode.empty() && ! z.oneShot && z.sample->embeddedLoopStart >= 0) z.loop = true;
            if (z.loop)
            {
                if (! has ("loop_start")) z.loopStart = std::max (z.start, z.sample->embeddedLoopStart);
                if (! has ("loop_end")) z.loopEnd = z.sample->embeddedLoopEnd > 0 ? z.sample->embeddedLoopEnd : (z.end ? z.end : frames);
                if (! validLoop (z, frames)) return Result::fail (String (prefix + "invalid loop bounds."));
                z.loopCrossfade = std::min (1000000, roundToInt (crossfade * z.sample->rate));
                if (z.loopCrossfade > (z.loopEnd - z.loopStart) / 4)
                    warn (prefix + "loop crossfade limited by native loop length.");
            }
            else if (z.loopEnd == 0) z.loopEnd = frames;
            if (!validStartRange(z))
            {
                const auto low=minimumOffsetStart(z);
                const auto high=maximumOffsetStart(z);
                return Result::fail(String(prefix+"Controller offset range exceeds sample, loop, or resident stream preload. ")
                    +"CC="+String(z.offsetController)+" depth="+String(z.offsetDepth)+" randomDepth="+String(z.randomOffsetDepth)+" sourceOffsetDepth="+String(z.sourceOffsetDepth)
                    +" start="+String(z.start)+" range="+String(static_cast<juce::int64>(low))+".."+String(static_cast<juce::int64>(high))
                    +" frames="+String(frames)+" end="+String(z.end)+" loopEnd="+String(z.loop?z.loopEnd:0)
                    +" residentFrames="+String(static_cast<juce::int64>(z.sample->left.size())));
            }
            if(randomOffsetSeen)
            {
                limitedHeader=true;
                warnings.insert("SFZ source 135 uses native uniform per-voice trigger randomization; exact ARIA random sequence and cross-layer correlation are not reproduced.");
            }
            if (primeZone (z)) { ++playable; if (z.sample->stream) ++streamed; }
            else { entry.problem = "Could not preload streamed start or loop"; z.sample.reset(); }
        }
        else if (z.loop)
        {
            // A missing recording with an unresolved implicit loop cannot
            // be safely persisted with fabricated loop boundaries.
            if (z.loopEnd <= z.loopStart + 1)
            {
                z.loop = false; x.sustainLoop = false;
                warn (prefix + "missing sample: implicit loop must be restored after relinking.");
            }
        }
        if (! z.sample)
        {
            ++missing;
            warn (prefix + entry.file.getFullPathName().toStdString() + ": " + entry.problem.toStdString());
        }

        if (sequenceLength > 1)
        {
            const bool authoredShift=gosOffsets&&has("note_offset");
            const auto sequenceKey = authoredShift
                ? "gos-offset:"+groupKey+":"+std::to_string(sequenceLength)
                : groupKey + ":" + std::to_string (z.low) + ":" + std::to_string (z.high)
                + ":" + std::to_string (z.soft) + ":" + std::to_string (z.hard) + ":" + std::to_string (sequenceLength);
            auto& sequence = sequences[sequenceKey];
            sequence.folder = z.folder;
            sequence.length = sequenceLength;
            if(authoredShift){
                sequence.explicitPositions=true;
                limitedHeader=true;
                warn("GOS shifted round robin: all authored positions share a counter; edge notes may lack a position. Verify repeated notes and boundary behavior against ARIA.");
            }
            auto& layers=sequence.positions[sequencePosition];
            if(!recovery&&!layers.empty())return Result::fail(String(prefix+"duplicate round-robin position; overlapping sequence layers require recovery."));
            layers.push_back(static_cast<int>(converted.zones.size()));
        }
        converted.zones.push_back (std::move (entry));
    }
    if (aborted()) return Result::fail ("Import cancelled.");
    if (playable == 0)
    {
        report = "No playable SFZ regions. " + String (missing) + " unavailable, " + String (omitted) + " omitted.\n";
        for (const auto& warning : warnings) report += String (warning) + "\n";
        return Result::fail (report);
    }
    if (recovery)
    {
        // Retain complete exact-range sequences and their existing counter scopes.
        // For the remaining fragments, accept different sample splits only if
        // every position covers the same playable keys and velocities. Folder
        // identity includes the switch, controllers, channel and release trigger.
        std::map<std::pair<int, int>, Sequence> fragments;
        for (auto it = sequences.begin(); it != sequences.end();)
        {
            const auto& source = it->second;
            if (source.complete()) { ++it; continue; }
            auto& combined = fragments[{ source.folder, source.length }];
            combined.length = source.length;
            combined.explicitPositions = true;
            for (const auto& [position, indices] : source.positions)
            {
                auto& target = combined.positions[position];
                target.insert(target.end(), indices.begin(), indices.end());
            }
            it = sequences.erase(it);
        }
        const auto equalCoverage=[&](const Sequence& sequence){
            if(!sequence.complete())return false;
            std::bitset<128 * 128> expected;
            for(const auto& [position,indices]:sequence.positions){
                std::bitset<128 * 128> coverage;
                for(const auto index:indices){
                    const auto& zone=converted.zones[static_cast<std::size_t>(index)].mapping;
                    for(int note=zone.low;note<=zone.high;++note)
                        for(int velocity=zone.soft;velocity<=zone.hard;++velocity)
                            coverage.set(static_cast<std::size_t>(note*128+velocity));
                }
                if(position==1)expected=coverage;
                else if(coverage!=expected)return false;
            }
            return true;
        };
        for (auto& [scope, sequence] : fragments)
        {
            if(!equalCoverage(sequence)&&recovery->mergeCompleteSequenceScopes){
                // Exact-range sequences may overlap the fragmented ranges.
                // Removing them before comparing the fragment masks can
                // produce a false gap. Recombine only the same articulation
                // folder (all trigger gates) and authored length, and only
                // accept if the full original union agrees at EVERY position.
                auto combined=sequence;
                std::vector<std::string> consumed;
                for(const auto& [key,other]:sequences){
                    if(other.folder!=scope.first||other.length!=scope.second)continue;
                    for(const auto& [position,indices]:other.positions){
                        auto& target=combined.positions[position];
                        target.insert(target.end(),indices.begin(),indices.end());
                    }
                    consumed.push_back(key);
                }
                if(!consumed.empty()&&equalCoverage(combined)){
                    for(const auto& key:consumed)sequences.erase(key);
                    sequence=std::move(combined);
                    limitedHeader=true;
                    warnings.insert("NL7.4.5 review: overlapping complete and fragmented round-robin ranges combined within the original articulation/length; identical full note/velocity coverage proven for every position. All layers and positions retained; shared counter scope requires audition.");
                }
            }
            if(!sequence.complete())return Result::fail("Incomplete SFZ round-robin sequence. No instrument was replaced.");
            if(!equalCoverage(sequence))return Result::fail("Incomplete SFZ round-robin sequence: position coverage differs. No instrument was replaced.");
            for(auto& [position,indices]:sequence.positions)std::sort(indices.begin(),indices.end());
            sequences.emplace("remapped:" + std::to_string(scope.first) + ":" + std::to_string(scope.second),
                              std::move(sequence));
        }
        if (!fragments.empty())
        {
            limitedHeader = true;
            warnings.insert("Round-robin positions use different sample ranges with identical note/velocity coverage. Original regions and positions are retained; the remapped ranges share a native sequence counter.");
        }
    }
    if (sequences.size() > maxSequences)
        return Result::fail ("SFZ exceeds Studio's "+String(maxSequences)+" independent round-robin sequences.");
    // Preserve seq_position order regardless of the source text ordering.
    // The native counter is per sequence group (not a complete SFZ state machine).
    int rr = 0;
    std::vector<SampleZone> ordered;
    std::set<int> sequenced;
    for (const auto& [key, sequence] : sequences)
    {
        if (!sequence.complete())
            return Result::fail ("Incomplete SFZ round-robin sequence. No instrument was replaced.");
        ++rr;
        const bool explicitPositions = sequence.explicitPositions
            || std::any_of(sequence.positions.begin(), sequence.positions.end(), [](const auto& slot) { return slot.second.size() > 1; });
        for (const auto& [position, layers] : sequence.positions)
        for(const auto index:layers)
        {
            auto& entry = converted.zones[static_cast<std::size_t> (index)];
            if (! entry.mapping.sample)
                return Result::fail ("Round-robin sequence contains an unavailable sample: "+entry.file.getFileName()
                    +" | "+(entry.problem.isNotEmpty()?entry.problem:String("No decoded sample"))
                    +" | required start prefix "+String(requiredOffsetPreload(entry.mapping))
                    +" frames. No instrument was replaced.");
            entry.mapping.group = rr;
            if(explicitPositions){entry.mapping.sequenceLength=sequence.length;entry.mapping.sequencePosition=position;}
            sequenced.insert (index);
            ordered.push_back (std::move (entry));
        }
    }
    if (! sequences.empty())
    {
        for (int i = 0; i < static_cast<int> (converted.zones.size()); ++i)
            if (! sequenced.count (i)) ordered.push_back (std::move (converted.zones[static_cast<std::size_t> (i)]));
        converted.zones = std::move (ordered);
        warnings.insert ("Round robin uses Studio's sequence-group counter; complex SFZ region counters are not emulated.");
    }
    if(recovery&&bend){
        if(uniformBend&&bendRegions==document.regions.size()){
            converted.settings.bendRange=float(*bend)/100.f;
            for(auto& e:converted.zones)e.mapping.sfz.sourceBend=false;
        }else{
            warnings.insert("Source asymmetric or region-dependent pitch bend retained in native per-region cents.");
        }
    }
    if(scopedPolyphony){
        limitedHeader=true;
        classifications["group"]="source-group polyphony identity, separate from native articulation and choke mapping";
        warnings.insert("Source group and note polyphony translated as native voice quotas: oldest matching live voice fades within 5 ms; channel/source isolated, attack and recorded release cohorts separate, natural tails excluded until global pool exhaustion. Vendor stealing behavior requires A/B.");
        for(const auto& [group,limit]:sourceGroupLimits)
            if(polyphony&&limit>*polyphony){
                // Lite JABB drum kits explicitly author a twelve-voice
                // global pool with a sixteen-voice cymbal group ceiling.
                if(recovery&&recovery->jabbReviewed&&*polyphony==12&&group==2&&limit==16
                   &&std::any_of(converted.zones.begin(),converted.zones.end(),[](const auto& e){return e.mapping.silentTrigger;}))
                    warnings.insert("JABB Lite drum kit: source global voice limit 12 takes precedence over group 2 ceiling 16; both authored limits retained.");
                else return Result::fail("Source group quota exceeds global instrument voice limit.");
            }
    }else for(auto& e:converted.zones)e.mapping.sfz.sourcePolyGroup=0;
    if(extraHeadroom>0){
        converted.settings.gainDb=-extraHeadroom;
        warnings.insert("High source group amplitude retained above the legacy zone slider; common instrument attenuation "+std::to_string(extraHeadroom)+" dB preserves relative gains. Adjust mixer gain after audition.");
    }
    warnings.insert ("Studio uses native linear ADSR and stereo balance; exact SFZ-player envelope/pan curves and CC behavior can differ.");
    warnings.insert ("WAV forward-loop metadata is read; implicit AIFF loop markers are not converted.");
    report = "SFZ: " + converted.name + "\n" + String (playable) + " playable regions | "
        + String (streamed) + " streamed | " + String (missing) + " unavailable | " + String (omitted)
        + " omitted.\n" + String (converted.groups.size()) + " articulation groups. "
        + String (sequences.size()) + " round-robin sequences.\n"
        + "Import replaces this sampler instrument only after confirmation. Source files are not modified.\n\n";
    if(recovery){
        int releaseRegions=0, sustainTails=0, shortReleases=0;
        std::set<String> releaseFiles;
        for(const auto& entry:converted.zones){
            const auto& z=entry.mapping;
            if(!z.sample)continue;
            const bool release=std::any_of(converted.groups.begin(),converted.groups.end(),
                [&](const auto& g){return g.id==entry.folder&&g.playback.releaseTrigger;});
            if(release){++releaseRegions;releaseFiles.insert(entry.file.getFullPathName());}
            else {
                const int end=z.end>0?z.end:z.sample->frameCount();
                if(z.loop&&z.sfz.sustainLoop&&end>z.loopEnd)++sustainTails;
                if(!z.oneShot&&z.sfz.release<.005f)++shortReleases;
            }
        }
        report+="Release inventory: "+String(releaseRegions)+" playable release-trigger regions, "
            +String(int(releaseFiles.size()))+" distinct installed release recording paths; "
            +String(sustainTails)+" sustain-loop regions with recorded post-loop audio; "
            +String(shortReleases)+" note regions with programmed release shorter than 5 ms.\n";
        if(converted.settings.pedalMode==PedalMode::legato)
            warnings.insert("G1.11 orchestral playback: minimum 5 ms note release, 3 ms release-trigger onset and blended-loop exit smoothing; longer original envelopes and recorded tails retained. Conservative pedal-down pitch-overlap compensation may reduce chords; unmapped release gain inherits consistent sounding CC1 at note-off when available.");
        report+="\n";
    }
    if (! warnings.empty()) report += "Compatibility notes (review before import):\n";
    for (const auto& warning : warnings) report += String (warning) + "\n";
    for (const auto& entry : converted.zones)
        report += entry.file.getFileName() + ": root " + String (entry.mapping.root)
            + ", keys " + String (entry.mapping.low) + "-" + String (entry.mapping.high)
            + (entry.problem.isNotEmpty() ? " | " + entry.problem : String()) + "\n";
    if (recovery)
    {

        if (polyphony)
        {
            if(polyphonyRegions!=ungroupedRegions)return Result::fail("Mixed default and explicit ungrouped polyphony is unsupported.");
            converted.settings.polyphony = *polyphony;
        }
        if (missing != 0 || omitted != 0)
            return Result::fail ("Incomplete instrument; no preset installed.\n" + report);
        const bool limited = limitedHeader || std::any_of (classifications.begin(), classifications.end(), [] (const auto& entry)
            { return entry.second == "unsupported or requires investigation"; });
        if (limited && ! recovery->allowPartial)
            return Result::fail ("Unsupported programming requires explicit approval.\n" + report);
        if (limited)
            report = "Imported with limitations. Review unsupported programming before use.\n" + report;
        else
            report = "Imported, awaiting playback validation.\n" + report;
        report += "\nOpcode compatibility\n";
        for (const auto& [key, status] : classifications)
            report += String (key) + ": " + String (status) + "\n";
    }
    if (progress && ! recovery) progress->store (100);
    next = std::move (converted);
    return Result::ok();
}

Result Plugin::prepareExs (const File& definition, const File& sampleRoot, const Instrument& cache,
                           Instrument& next, String& report, std::atomic<bool>* cancelled, std::atomic<int>* progress,
                           ExsImportSummary* summary, ExsBatchIndex* batchIndex)
{
    if (summary) *summary = {};
    const auto aborted = [&] { return cancelled && cancelled->load(); };
    if (aborted()) return Result::fail ("Import cancelled.");
    if (! definition.existsAsFile() || ! definition.hasFileExtension ("exs") || definition.getSize() > 32*1024*1024)
        return Result::fail ("Select a readable binary EXS instrument (maximum 32 MiB).");
    if (sampleRoot != File() && ! sampleRoot.isDirectory())
        return Result::fail ("The selected sample folder no longer exists.");
    MemoryBlock data;
    if (! definition.loadFileAsData (data) || data.getSize() < 84 || data.getSize() > 32*1024*1024)
        return Result::fail ("Cannot read EXS instrument.");
    exs::Document source;
    try
    {
        const auto* p = static_cast<const unsigned char*> (data.getData());
        source = exs::Parser::parse (exs::Bytes (p,p+data.getSize()), maxZones);
    }
    catch (const std::exception& e) { return Result::fail ("EXS: " + String (e.what())); }
    data.reset();
    auto warnings = std::move (source.warnings);
    const auto base = definition.getParentDirectory();
    const auto normalized = [] (const std::string& s) { return String (s).replaceCharacter ('\\','/'); };
    // A bounded local index is built lazily only when stored paths fail.
    // Never scan an entire disk, follow symlinks or pick among duplicate names.
    ExsBatchIndex privateIndex;
    auto& index = batchIndex && sampleRoot.isDirectory() ? *batchIndex : privateIndex;
    if (index.root != sampleRoot) { index = {}; index.root = sampleRoot; }
    auto& localFiles = index.files;
    auto& indexed = index.indexed;
    auto& truncated = index.truncated;
    auto indexLocal = [&]
    {
        if (indexed) return;
        indexed = true;
        juce::Array<File> roots;
        if (sampleRoot.isDirectory()) roots.add (sampleRoot);
        else
        {
            roots.add (base);
            for (const auto& name : { "Samples", "Sampler Files", "EXSamples" })
            {
                const auto folder = base.getParentDirectory().getChildFile (name);
                if (folder.isDirectory()) roots.addIfNotAlreadyThere (folder);
            }
        }
        int count = 0;
        std::set<String> seen;
        for (const auto& root : roots)
        {
            if (root == File::getSpecialLocation (File::userHomeDirectory) || root.getParentDirectory() == root)
            { truncated = true; continue; }
            for (const auto& item : RangedDirectoryIterator (root, true, "*", File::findFiles, File::FollowSymlinks::no))
            {
                if (aborted()) return;
                if (++count > (batchIndex ? 100000 : 20000)) { truncated = true; return; }
                const auto file = item.getFile();
                if (! file.hasFileExtension ("wav;wave;aif;aiff;aifc;caf;flac") && ! extensionlessAiffStream (file)) continue;
                if (seen.insert (file.getFullPathName()).second)
                    localFiles[file.getFileName().toLowerCase()].push_back (file);
            }
        }
    };
    struct Resolved { File file; String problem; };
    auto resolve = [&] (const exs::Source& sample) -> Resolved
    {
        const auto filename = normalized (sample.filename);
        const auto name = filename.fromLastOccurrenceOf ("/", false, false);
        const auto directory = normalized (sample.directory);
        const auto fallback = base.getChildFile (name);
        if (name.isEmpty() || name == "." || name == "..") return { fallback, "Invalid sample name" };
        // Prefer exact stored paths over basename matching. A user-chosen
        // relocated folder takes precedence over an obsolete stored path.
        const auto relative = [&](const File& folder, const String& path) -> File
        {
            if (path.isEmpty() || File::isAbsolutePath (path)) return {};
            const auto candidate = folder.getChildFile (path);
            return candidate.isAChildOf (folder) ? candidate : File();
        };
        juce::Array<File> candidates;
        if (sampleRoot.isDirectory())
        {
            candidates.add (relative (sampleRoot, filename));
            candidates.add (sampleRoot.getChildFile (name));
        }
        if (File::isAbsolutePath (filename)) candidates.add (File (filename));
        if (File::isAbsolutePath (directory)) candidates.add (File (directory).getChildFile (name));
        else if (auto folder = relative (base, directory); folder != File()) candidates.add (folder.getChildFile (name));
        candidates.add (relative (base, filename)); candidates.add (fallback);
        for (const auto& candidate : candidates)
            if (candidate != File() && candidate.existsAsFile()) return { candidate, {} };
        indexLocal();
        if (truncated) return { fallback, "Local sample search limit reached; choose a narrower folder or locate sample" };
        const auto it = localFiles.find (name.toLowerCase());
        if (it != localFiles.end())
        {
            if (it->second.size() == 1) return { it->second.front(), {} };
            return { fallback, "Ambiguous sample filename; locate the original recording manually" };
        }
        return { fallback, "Sample not found; use Locate Sample or choose a relocated sample folder" };
    };
    std::map<int,Resolved> resolved;
    std::map<int,int> groupIds;
    Instrument converted;
    converted.name = definition.getFileNameWithoutExtension().substring (0,120);
    const auto definitionName=definition.getFileName().toStdString();
    converted.compactStreaming=exs::auditedCompactPiano(definitionName,source);
    const auto layout=converted.compactStreaming?StreamLayout::compact:StreamLayout::standard;
    if(converted.compactStreaming)
        warnings.insert("EXS17: Yamaha Grand Piano uses bounded compact disk streaming; playback and sustain need auditory verification.");
    converted.settings.gainDb = source.amplitude.gainKnown ? source.amplitude.gainDb : -6.f;
    if(source.amplitude.envelopeKnown)
    {
        converted.settings.attack=source.amplitude.attack; converted.settings.decay=source.amplitude.decay;
        converted.settings.sustain=source.amplitude.sustain; converted.settings.release=source.amplitude.release;
    }
    converted.groups.clear();
    int playable=0, missing=0, omitted=0, streaming=0;
    struct Sequence { std::map<int,int> positions; int length=0; };
    std::map<String,Sequence> sequences;
    std::set<int> expectedRR;
    for (const auto& [id,g] : source.groups)
        if (g.condition==2 && !g.mute && !g.unsupported && g.rrChain<0)
            if (!expectedRR.insert(g.sequence).second)
                return Result::fail ("EXS has multiple round-robin groups sharing a sequence position; cannot safely merge them.");
    if (!expectedRR.empty())
    {
        int pos=*expectedRR.begin();
        if (pos != -1 && pos != 0) return Result::fail ("Unsupported EXS round-robin start position.");
        for (int n:expectedRR) if(n!=pos++) return Result::fail ("Incomplete EXS round-robin group positions.");
    }

    for (std::size_t n=0;n<source.regions.size();++n)
    {
        if (aborted()) return Result::fail ("Import cancelled.");
        if (progress) progress->store (static_cast<int>(100*(n+1)/source.regions.size()));
        const auto& r=source.regions[n];
        const auto prefix="Region "+std::to_string(n+1)+": ";
        exs::Group g;
        if (r.group>=0) g=source.groups.at(r.group);
        else if(source.ungroupedSelector>=0){g.nativeSelector=source.ungroupedSelector;g.name="Chord bank";}
        if (r.unsupported || g.unsupported || r.source<0)
        { ++omitted; warnings.insert(prefix+"unsupported playback rule or empty zone omitted."); continue; }
        SampleZone entry;
        auto& z=entry.mapping;
        z.root=r.root; z.low=std::max(r.low,g.low); z.high=std::min(r.high,g.high);
        z.soft=std::max(r.soft,g.soft); z.hard=std::min(r.hard,g.hard);
        if (z.low>z.high || z.soft>z.hard)
        { ++omitted; warnings.insert(prefix+"empty intersection of group and zone ranges."); continue; }
        z.start=r.start; z.end=r.end;
        z.oneShot=r.oneShot; z.loop=r.loop;z.reverse=r.reverse;z.pingPong=r.pingPong; z.loopStart=r.loopStart; z.loopEnd=r.loopEnd;
        z.splitStart=r.tailStart; z.splitEnd=r.tailEnd;
        z.loopCrossfade=0;
        z.sfz.enabled=true; z.sfz.sustainLoop=r.releaseTail; z.sfz.keyTrack=r.pitch?100:0;
        z.sfz.attack=converted.settings.attack; z.sfz.decay=converted.settings.decay;
        z.sfz.sustain=converted.settings.sustain; z.sfz.release=converted.settings.release;
        if(source.amplitude.envelopeKnown)
        {
            z.sfz.hold=source.amplitude.hold;
            z.sfz.attack=std::clamp(z.sfz.attack+g.envelopeOffset[0]/1000.f,0.f,100.f);
            z.sfz.decay=std::clamp(z.sfz.decay+g.envelopeOffset[1]/1000.f,0.f,100.f);
            z.sfz.sustain=std::clamp(z.sfz.sustain+g.envelopeOffset[2]/100.f,0.f,1.f);
            z.sfz.release=std::clamp(z.sfz.release+g.envelopeOffset[3]/1000.f,0.f,100.f);
        }
        
        z.sfz.fadeInLow=r.fadeInLow;z.sfz.fadeInHigh=r.fadeInHigh;
        z.sfz.fadeOutLow=r.fadeOutLow;z.sfz.fadeOutHigh=r.fadeOutHigh;
        if(source.amplitude.velocityKnown)z.sfz.velocityTrack=source.amplitude.velocity;
        const int cents=r.fine+100*r.coarse;
        z.sfz.transpose=cents/100; z.cents=static_cast<float>(cents%100);
        z.gainDb=static_cast<float>(std::clamp(r.gain+g.volume,-60,12));
        z.sfz.pan=static_cast<float>(std::clamp((r.pan+g.pan)*2,-100,100));
        if(r.gain+g.volume < -60 || r.gain+g.volume > 12)
            warnings.insert("Combined group and zone gain limited to native range.");
        if (!validMapping(z)) return Result::fail (String(prefix+"unsupported tuning or native mapping."));
        auto existing=groupIds.find(r.group);
        if(existing==groupIds.end())
        {
            if(converted.groups.size()>=maxGroups) return Result::fail("EXS exceeds Studio's articulation-group limit.");
            const int id=static_cast<int>(converted.groups.size());
            Group playback; playback.id=id; playback.mute=g.mute; playback.releaseTrigger=g.release;playback.releaseKey=g.release;
            if(g.nativeSelector>=0)
            {
                playback.trigger=GroupTrigger::controller;playback.controller=20;
                playback.ccLow=g.nativeSelector*9;playback.ccHigh=g.nativeSelector==13?127:playback.ccLow+8;playback.ccInitial=0;
                if(g.extendedRule==3)
                {
                    playback.extraCc[0]={g.controller,g.ccLow,g.ccHigh,0};
                    playback.extraCcCount=1;
                }
            }
            else if(g.condition==1){playback.trigger=GroupTrigger::keyswitch;playback.key=g.key;playback.switchDefault=-1;}
            else if(g.condition==3){playback.trigger=GroupTrigger::controller;playback.controller=g.controller;playback.ccLow=g.ccLow;playback.ccHigh=g.ccHigh;}
            else if(g.condition==5)playback.channel=g.channel;
            else if(g.condition==6 && !source.articulationSwitches.empty())
            {
                playback.trigger=GroupTrigger::keyswitch;playback.key=g.key;
                playback.switchDefault=source.articulationSwitches.begin()->second;
            }
            if(!validGroup(playback))return Result::fail("Invalid EXS group mapping.");
            auto name=String(g.name).trim();
            if(name.isEmpty())name=r.group<0?"Ungrouped":"Group "+String(r.group);
            converted.groups.push_back({id,name.substring(0,120),playback});
            groupIds.emplace(r.group,id); entry.folder=id;
        }
        else entry.folder=existing->second;
        z.folder=entry.folder;
        if(g.polyphony>0){z.sfz.sourcePolyGroup=entry.folder+1;z.sfz.sourcePolyphony=g.polyphony;}
        const auto& sample=source.samples.at(r.source);
        if (!resolved.count(r.source)) resolved.emplace(r.source,resolve(sample));
        const auto& found=resolved.at(r.source);
        entry.file=found.file; entry.problem=found.problem;
        if (aborted())return Result::fail("Import cancelled.");
        if(entry.problem.isEmpty())
        {
            const auto reuse=[&](const auto& e){return currentSample(e,entry.file)&&
                (!converted.compactStreaming||(e.mapping.sample->stream
                    ? e.mapping.sample->stream->framesPerPage()==pageFramesFor(layout)
                    : e.mapping.sample->frameCount()<=2*pageFramesFor(layout)));};
            auto same=std::find_if(converted.zones.begin(),converted.zones.end(),reuse);
            if(same!=converted.zones.end())z.sample=same->mapping.sample;
            else if(auto old=std::find_if(cache.zones.begin(),cache.zones.end(),reuse);
                    old!=cache.zones.end() && old->mapping.sample->bytes()<=maxBankBytes-sampleBytes(converted))
                z.sample=old->mapping.sample;
            else if(auto result=readSample(entry.file,maxBankBytes-sampleBytes(converted),z.sample,cancelled,layout);result.failed())
                entry.problem=result.getErrorMessage();
        }
        if(aborted())return Result::fail("Import cancelled.");
        if(z.sample)
        {
            const auto repairedEnd=exs::auditedDrumEnd(definitionName,source.name,
                entry.file.getParentDirectory().getFileName().toStdString(),entry.file.getFileName().toStdString(),
                sample,r,z.sample->frameCount(),z.sample->rate,z.sample->stereo()?2:1);
            if(repairedEnd>0)
            {
                z.end=repairedEnd;
                warnings.insert(prefix+sample.filename+": EXS17 audited local recording revision; end "+
                    std::to_string(r.end)+" -> "+std::to_string(repairedEnd)+" frames; audition required.");
            }
            if((sample.frames>0 && sample.frames!=z.sample->frameCount() && repairedEnd==0) ||
               (sample.rate>0 && std::abs(sample.rate-z.sample->rate)>0.5) ||
               (sample.channels>0 && sample.channels!=(z.sample->stereo()?2:1)))
            { entry.problem="Recording does not match EXS length/rate/channel metadata; locate original";z.sample.reset(); }
        }
        if(z.sample)
        {
            const auto frames=z.sample->frameCount();
            if(z.start>=frames || z.end>frames || (z.loop&&!validLoop(z,frames)))
            {entry.problem="EXS trim or loop exceeds source length";z.sample.reset();}
            else
            {
                if(z.loop)
                {
                    const double wanted=r.crossfadeMs*z.sample->rate/1000.0;
                    z.loopCrossfade=static_cast<int>(std::min<double>(1000000,wanted));
                    if(z.loopCrossfade>(z.loopEnd-z.loopStart)/4)
                        warnings.insert("Loop crossfade limited to a quarter of native loop length.");
                }
                else z.loopEnd=frames;
                if(!primeZone(z)){entry.problem="Cannot prime disk-streamed zone";z.sample.reset();}
            }
        }
        if(z.sample){++playable;if(z.sample->stream)++streaming;}
        else
        {
            ++missing;
            if(z.loop && sample.rate>0)z.loopCrossfade=static_cast<int>(std::min<double>(1000000,static_cast<double>(r.crossfadeMs)*sample.rate/1000.0));
            warnings.insert(prefix+entry.file.getFileName().toStdString()+": "+entry.problem.toStdString());
        }
        if(g.condition==2 && !g.mute)
        {
            if(g.release)return Result::fail("Release-trigger round robin not representable in this EXS conversion.");
            const auto key=String(g.rrChain)+":"+String(z.low)+":"+String(z.high)+":"+String(z.soft)+":"+String(z.hard);
            auto& sequence=sequences[key];
            if(g.rrChain>=0)sequence.length=g.rrLength;
            if(!sequence.positions.emplace(g.rrChain>=0?g.rrPosition:g.sequence,static_cast<int>(converted.zones.size())).second)
                return Result::fail("Overlapping layers in EXS round robin cannot be safely converted.");
        }
        converted.zones.push_back(std::move(entry));
    }
    if(aborted())return Result::fail("Import cancelled.");
    if(summary) *summary = {playable, missing, omitted};
    if(playable==0)
    {
        report="No playable EXS zones. "+String(missing)+" unavailable, "+String(omitted)+" omitted.\n";
        for(const auto& w:warnings)report+=String(w)+"\n";
        return Result::fail(report);
    }
    if(sequences.size()>maxSequences)return Result::fail("EXS exceeds native "+String(maxSequences)+" round-robin sequence limit.");
    if(!sequences.empty())
    {
        std::vector<SampleZone> ordered;
        std::set<int> used;int rr=0;
        for(const auto& [key,seq]:sequences)
        {
            if(seq.positions.size()!=(seq.length>0?static_cast<std::size_t>(seq.length):expectedRR.size()))return Result::fail("Incomplete round-robin layers in EXS; no partial conversion.");
            ++rr;
            for(const auto& [position,index]:seq.positions)
            {
                if(seq.length>0?(position<0||position>=seq.length):!expectedRR.count(position))return Result::fail("Unexpected EXS round-robin position.");
                auto& e=converted.zones[static_cast<std::size_t>(index)];
                if(!e.mapping.sample)return Result::fail("Round-robin source unavailable; resolve all sequence samples before import.");
                e.mapping.group=rr; used.insert(index); ordered.push_back(std::move(e));
            }
        }
        for(int i=0;i<static_cast<int>(converted.zones.size());++i)
            if(!used.count(i))ordered.push_back(std::move(converted.zones[static_cast<std::size_t>(i)]));
        converted.zones=std::move(ordered);
        warnings.insert("Round robin uses native matched-range counters, not Logic's complete group rule engine.");
    }
    if(!source.amplitude.gainKnown)warnings.insert("Original master level unavailable; native -6 dB headroom used.");
    if(!source.amplitude.envelopeKnown)warnings.insert("Native ADSR is used; original amplitude envelope unavailable.");
    if(!source.amplitude.velocityKnown)warnings.insert("Native velocity response used; original velocity sensitivity unavailable.");
    warnings.insert("Untranslated EXS synthesis and modulation parameters may affect sound.");
    if(omitted>0)warnings.insert("Partial import only: do not treat omitted playback rules as a finished translation.");
    if(!source.articulationSwitches.empty())
        for(const auto& [id,key]:source.articulationSwitches)
            warnings.insert("Source articulation ID "+std::to_string(id)+" -> Studio MIDI keyswitch "+std::to_string(key)+(id==source.articulationSwitches.begin()->first?" (default)":""));
    report="EXS24: "+converted.name+"\n"+String(playable)+" playable zones | "+String(streaming)+" streamed | "
        +String(missing)+" unavailable | "+String(omitted)+" omitted.\n"
        +String(static_cast<int>(converted.groups.size()))+" groups, "+String(static_cast<int>(sequences.size()))+" round-robin sequences.\n"
        +"Master level: "+String(converted.settings.gainDb,1)+" dB"+(source.amplitude.gainKnown?" (source parameter)":" (Studio default)")+"\n"
        +"Original recordings are referenced directly; no files are copied or modified.\n"
        +"Confirm to replace this instrument only.\n\nCompatibility notes:\n";
    for(const auto& w:warnings)report+=String(w)+"\n";
    next=std::move(converted);
    return Result::ok();
}

Result Plugin::prepareXmlInstrument (const File& input, const Instrument& cache, Instrument& next,
                                     String& report, BankImportMedia& media, std::atomic<bool>* cancelled, std::atomic<int>* progress)
{
    using Attr = std::map<std::string,std::string>;
    const auto aborted=[&]{return cancelled&&cancelled->load();};
    const auto fail=[](const std::string& message){throw std::runtime_error(message);};
    constexpr int xmlLimit=8*1024*1024;
    if(aborted())return Result::fail("Import cancelled.");
    if(!input.existsAsFile()||!input.hasFileExtension("dspreset;dslibrary;nki")||media.directory!=File())
        return Result::fail("Select an accessible Decent Sampler preset/library or legacy Kontakt NKI.");
    const auto originalSize=input.getSize();
    const auto originalTime=input.getLastModificationTime();
    File definition=input;
    const bool kontakt=input.hasFileExtension("nki");
    std::set<std::string> warnings;
    try
    {
        if(input.hasFileExtension("dslibrary"))
        {
            ZipFile archive(input);
            if(archive.getNumEntries()<1||archive.getNumEntries()>8192)fail("Invalid or oversized Decent Sampler ZIP directory.");
            const auto root=media.parent!=File()?media.parent:File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio").getChildFile("Imported Sound Banks");
            if(auto r=root.createDirectory();r.failed())return r;
            const auto dir=root.getChildFile(Uuid().toString());
            if(dir.exists())fail("Cannot create unique library staging folder.");
            if(auto r=dir.createDirectory();r.failed())return r;
            media.directory=dir;
            std::set<String> paths;
            std::vector<std::pair<int,File>> entries;
            std::int64_t total=0;
            int presets=0;
            for(int i=0;i<archive.getNumEntries();++i)
            {
                if(aborted())fail("Import cancelled.");
                const auto* e=archive.getEntry(i);
                if(!e||e->isSymbolicLink||e->uncompressedSize<0)fail("Invalid or symbolic-link ZIP entry.");
                const auto name=e->filename.replaceCharacter('\\','/');
                if(name.isEmpty()||name.startsWithChar('/')||name.containsChar(':'))
                    fail("Unsafe ZIP path.");
                const auto parts=StringArray::fromTokens(name,"/","");
                for(const auto& part:parts)if(part==".."||part==".")fail("Unsafe ZIP path component.");
                if(name.endsWithChar('/'))continue;
                const auto target=dir.getChildFile(name);
                if(!target.isAChildOf(dir)||!paths.insert(target.getFullPathName().toLowerCase()).second)
                    fail("Unsafe or duplicate ZIP path.");
                if(!target.hasFileExtension("dspreset;wav;wave;aif;aiff;aifc;flac;caf"))continue;
                if(e->uncompressedSize>512ll*1024*1024||total>2ll*1024*1024*1024-e->uncompressedSize)
                    fail("Decent library exceeds native extraction limits.");
                total+=e->uncompressedSize;
                if(target.hasFileExtension("dspreset"))
                {
                    if(e->uncompressedSize>xmlLimit)fail("Decent preset exceeds XML size limit.");
                    definition=target;++presets;
                }
                entries.emplace_back(i,target);
            }
            if(presets!=1)fail("This version imports one-preset .dslibrary archives; extract a multi-preset library and choose its .dspreset.");
            if(dir.getBytesFreeOnVolume()<total+16*1024*1024)fail("Not enough space for Decent library extraction.");
            std::array<char,65536> buffer {};
            for(const auto& [i,target]:entries)
            {
                if(aborted())fail("Import cancelled.");
                if(auto r=target.getParentDirectory().createDirectory();r.failed())return r;
                std::unique_ptr<InputStream> stream(archive.createStreamForEntry(i));
                auto out=target.createOutputStream();
                if(!stream||!out)fail("Cannot extract Decent library entry.");
                const auto expected=archive.getEntry(i)->uncompressedSize;
                std::int64_t written=0;
                while(written<expected)
                {
                    if(aborted())fail("Import cancelled.");
                    const auto n=stream->read(buffer.data(),static_cast<int>(std::min<std::int64_t>(buffer.size(),expected-written)));
                    if(n<=0||!out->write(buffer.data(),static_cast<std::size_t>(n)))fail("Truncated or unwritable ZIP entry.");
                    written+=n;
                }
                if(stream->read(buffer.data(),1)!=0)fail("ZIP entry exceeds declared size.");
                out->flush();
                if(out->getStatus().failed())fail("Cannot flush extracted library entry.");
            }
            warnings.insert("Accepted archive recordings are retained in the Studio imported media folder; back them up with presets.");
        }
        if(definition.getSize()<=0||definition.getSize()>32ll*1024*1024)fail("Definition exceeds size limit.");
        MemoryBlock data;
        if(!definition.loadFileAsData(data)||data.getSize()>32u*1024*1024)fail("Cannot read instrument definition.");
        auto parse=[&](const void* bytes,std::size_t length)->std::unique_ptr<XmlElement>
        {
            if(length==0||length>xmlLimit)return {};
            const auto xml=String::fromUTF8(static_cast<const char*>(bytes),static_cast<int>(length));
            if(xml.containsIgnoreCase("<!DOCTYPE")||xml.containsIgnoreCase("<!ENTITY"))return {};
            // Bound structural nesting before invoking the recursive XML parser.
            const auto rawXml=xml.toStdString();
            int tags=0,depth=0;
            for(std::size_t i=0;i<rawXml.size();)
            {
                if(rawXml[i]!='<'){++i;continue;}
                if(rawXml.compare(i,4,"<!--")==0)
                {auto end=rawXml.find("-->",i+4);if(end==std::string::npos)return {};i=end+3;continue;}
                if(rawXml.compare(i,9,"<![CDATA[")==0)
                {auto end=rawXml.find("]]>",i+9);if(end==std::string::npos)return {};i=end+3;continue;}
                if(rawXml.compare(i,2,"<?")==0)
                {auto end=rawXml.find("?>",i+2);if(end==std::string::npos)return {};i=end+2;continue;}
                if(i+1>=rawXml.size()||rawXml[i+1]=='!'||++tags>50000)return {};
                const bool close=rawXml[i+1]=='/';
                char quote=0;auto end=i+1;
                for(;end<rawXml.size();++end)
                {
                    const char c=rawXml[end];
                    if(quote){if(c==quote)quote=0;}
                    else if(c=='"'||c=='\'')quote=c;
                    else if(c=='>')break;
                    else if(c=='<')return {};
                }
                if(end>=rawXml.size())return {};
                if(close)--depth;else if(rawXml[end-1]!='/')++depth;
                if(depth<0||depth>64)return {};
                i=end+1;
            }
            if(depth!=0)return {};
            return XmlDocument::parse(xml);
        };
        std::unique_ptr<XmlElement> xml;
        if(data.getSize()==0)fail("Empty instrument definition.");
        const auto* raw=static_cast<const unsigned char*>(data.getData());
        if(!kontakt)xml=parse(raw,data.getSize());
        else
        {
            // Only readable legacy K2 XML payloads. No encryption, monolith,
            // NCW decompression or modern Kontakt container emulation.
            if(raw[0]=='<'||(data.getSize()>=3&&raw[0]==0xef&&raw[1]==0xbb&&raw[2]==0xbf))
                xml=parse(raw,data.getSize());
            for(std::size_t pos=0;!xml&&pos+1<std::min<std::size_t>(256,data.getSize());++pos)
            {
                if(aborted())fail("Import cancelled.");
                const bool gzip=pos==0&&raw[pos]==0x1f&&raw[pos+1]==0x8b;
                const bool zlib=raw[pos]==0x78&&((int(raw[pos])*256+raw[pos+1])%31==0)&&!(raw[pos+1]&32);
                if(!gzip&&!zlib)continue;
                MemoryInputStream compressed(raw+pos,data.getSize()-pos,false);
                GZIPDecompressorInputStream decoder(&compressed,false,gzip?GZIPDecompressorInputStream::gzipFormat:GZIPDecompressorInputStream::zlibFormat);
                MemoryBlock decoded;std::array<char,8192> block {};
                while(!aborted())
                {
                    const auto n=decoder.read(block.data(),static_cast<int>(block.size()));
                    if(n<=0)break;
                    if(decoded.getSize()+static_cast<std::size_t>(n)>xmlLimit){decoded.reset();break;}
                    decoded.append(block.data(),static_cast<std::size_t>(n));
                }
                auto candidate=parse(decoded.getData(),decoded.getSize());
                if(candidate&&candidate->hasTagName("K2_Container"))xml=std::move(candidate);
            }
        }
        if(aborted())fail("Import cancelled.");
        if(!xml||!xml->hasTagName(kontakt?"K2_Container":"DecentSampler"))
            fail(kontakt?"No supported readable legacy Kontakt K2 XML mapping. Modern, protected or monolithic NKI is not supported.":"Invalid or unsupported Decent Sampler XML.");
        const auto attrs=[](const XmlElement& element)
        {
            Attr a;for(int i=0;i<element.getNumAttributes();++i)a[element.getAttributeName(i).toStdString()]=element.getAttributeValue(i).toStdString();
            for(const auto& [alias,key]:std::array<std::pair<const char*,const char*>,4>{{
                {"ampEnvAttack","attack"},{"ampEnvDecay","decay"},{"ampEnvSustain","sustain"},{"ampEnvRelease","release"}}})
                if(a.count(alias)){a[key]=a[alias];a.erase(alias);}
            return a;
        };
        const auto values=[](const XmlElement& element)
        {
            Attr a;
            const auto read=[&](const XmlElement& parent)
            {
                for(auto* v=parent.getFirstChildElement();v;v=v->getNextElement())
                    if(v->hasTagName("V"))a[v->getStringAttribute("name").toStdString()]=v->getStringAttribute("value").toStdString();
            };
            if(auto* p=element.getChildByName("Parameters"))read(*p);
            read(element);return a;
        };
        const auto get=[](const Attr& a,const std::string& k,std::string fallback={})
        {auto it=a.find(k);return it==a.end()?fallback:it->second;};
        const auto num=[&](const Attr& a,const std::string& k,double fallback,double lo,double hi)
        {
            if(!a.count(k))return fallback;
            auto n=sfz::number(get(a,k));
            if(!n||*n<lo||*n>hi)fail("Invalid or unsupported value: "+k+"="+get(a,k));
            return *n;
        };
        const auto integer=[&](const Attr& a,const std::string& k,int fallback,int lo,int hi)
        {
            if(!a.count(k))return fallback;
            auto n=sfz::integer(get(a,k));
            if(!n||*n<lo||*n>hi)fail("Invalid integer: "+k+"="+get(a,k));
            return *n;
        };
        const auto boolean=[&](const Attr& a,const std::string& k,bool fallback)
        {
            if(!a.count(k))return fallback;
            auto v=sfz::lower(get(a,k));
            if(v=="true"||v=="yes"||v=="1")return true;
            if(v=="false"||v=="no"||v=="0")return false;
            fail("Invalid boolean: "+k);return false;
        };
        const auto db=[&](const Attr& a,const std::string& k)
        {
            auto text=get(a,k,"1");
            const auto low=sfz::lower(text);
            if(!kontakt&&low.size()>2&&low.substr(low.size()-2)=="db")
            {
                auto n=sfz::number(text.substr(0,text.size()-2));if(!n||*n< -120||*n>24)fail("Invalid dB gain");return *n;
            }
            auto n=sfz::number(text);if(!n||*n<0||*n>16)fail("Invalid linear gain");
            return *n==0?-120.0:20*std::log10(*n);
        };
        const auto overlay=[](Attr& a,const Attr& b){for(const auto& [k,v]:b)a[k]=v;};
        const XmlElement* groups=nullptr;
        Attr top;
        if(kontakt)
        {
            const auto* programs=xml->getChildByName("Programs");
            const auto* program=programs?programs->getChildByName("K2_Program"):nullptr;
            if(!program||program->getNextElementWithTagName("K2_Program"))fail("Only single-program legacy Kontakt mappings are supported.");
            groups=program->getChildByName("Groups");top=values(*program);
            warnings.insert("Kontakt legacy XML mapping subset; scripts, group start conditions, modulators, effects, envelopes and native Kontakt tuning curves are not emulated.");
        }
        else
        {
            groups=xml->getChildByName("groups");
            if(groups&&groups->getNextElementWithTagName("groups"))fail("Multiple Decent Sampler groups containers.");
            if(groups)top=attrs(*groups);
            warnings.insert("Decent Sampler UI bindings, effects, modulation, velocity response and envelope shapes are not reproduced; native equivalents are used.");
        }
        if(!groups)fail("Instrument has no supported groups.");
        Instrument converted;converted.name=input.getFileNameWithoutExtension().substring(0,120);
        converted.settings.gainDb=0;converted.groups.clear();
        int playable=0,missing=0,omitted=0,streamed=0,seen=0,groupIndex=0;
        std::map<String,int> groupIds;
        struct Sequence{int length=0;std::map<int,int> positions;};
        std::map<String,Sequence> sequences;
        for(auto* group=groups->getFirstChildElement();group;group=group->getNextElement())
        {
            if(!group->hasTagName(kontakt?"K2_Group":"group"))continue;
            ++groupIndex;
            const auto ga=kontakt?values(*group):attrs(*group);
            const auto* zones=kontakt?group->getChildByName("Zones"):group;
            if(!zones)continue;
            for(auto* node=zones->getFirstChildElement();node;node=node->getNextElement())
            {
                if(aborted())fail("Import cancelled.");
                if(!node->hasTagName(kontakt?"Zone":"sample"))
                {if(node->hasTagName("oscillator")){++omitted;warnings.insert("Generated oscillator omitted.");}continue;}
                if(++seen>maxZones)fail("Instrument exceeds Studio's region limit; no partial conversion.");
                const auto za=kontakt?values(*node):attrs(*node);
                Attr a=top;overlay(a,ga);overlay(a,za);
                SampleZone e;auto& z=e.mapping;auto& x=z.sfz;x.enabled=true;
                Group g;
                std::string seqMode="always";int seqLength=0,seqPosition=1;
                std::string path;
                const auto frameMax=std::numeric_limits<int>::max()-2;
                if(kontakt)
                {
                    // Explicit legacy XML group start rules are not evaluated.
                    if(group->getChildByName("StartOptions")||group->getChildByName("GroupStartOptions")||group->getChildByName("StartConditions")||
                       boolean(a,"reverse",false))
                    {++omitted;warnings.insert("Kontakt start-condition or reverse group omitted.");continue;}
                    path=get(za,"sampleFile");
                    z.root=integer(za,"rootKey",60,0,127);z.low=integer(za,"lowKey",0,0,127);z.high=integer(za,"highKey",127,0,127);
                    z.soft=std::max(1,integer(za,"lowVelo",0,0,127));z.hard=integer(za,"highVelo",127,0,127);
                    for(const Attr* level:std::array<const Attr*,2>{&top,&ga})
                    {
                        z.low=std::max(z.low,integer(*level,"lowKey",0,0,127));z.high=std::min(z.high,integer(*level,"highKey",127,0,127));
                        z.soft=std::max(z.soft,integer(*level,"lowVelocity",0,0,127));z.hard=std::min(z.hard,integer(*level,"highVelocity",127,0,127));
                    }
                    z.gainDb=static_cast<float>(std::clamp(db(top,"volume")+db(ga,"volume")+db(za,"zoneVolume"),-60.0,12.0));
                    if(db(top,"volume")<=-120||db(ga,"volume")<=-120||db(za,"zoneVolume")<=-120){++omitted;continue;}
                    x.keyTrack=boolean(a,"keyTracking",true)?100:0;
                    g.releaseTrigger=boolean(a,"releaseTrigger",false);
                    z.oneShot=g.releaseTrigger;
                    z.start=integer(za,"sampleStart",0,0,frameMax);z.end=integer(za,"sampleEnd",0,0,frameMax);
                    const int mode=integer(za,"loopMode",0,0,2);
                    z.loop=mode!=0&&!z.oneShot;x.sustainLoop=mode==1;
                    z.loopStart=integer(za,"loopStart",0,0,frameMax);z.loopEnd=integer(za,"loopEnd",0,0,frameMax);
                    x.attack=converted.settings.attack;x.decay=converted.settings.decay;x.sustain=converted.settings.sustain;x.release=converted.settings.release;
                    warnings.insert("Kontakt tuning/pan and loop endpoint conventions vary by writer; pitch/pan adjustments are not converted in this initial subset.");
                    if(get(za,"zoneTune","1")!="1"||a.count("tune"))warnings.insert("Kontakt tuning fields require reference-player comparison.");
                }
                else
                {
                    const auto trigger=get(a,"trigger","attack");seqMode=get(a,"seqMode","always");
                    bool unsupported=trigger!="attack"&&trigger!="release";
                    unsupported|=get(a,"sampleMode","normal")!="normal"||boolean(a,"retriggerEnabled",false)||
                        boolean(a,"reverse",false)||num(a,"delay",0,0,100000)>0||a.count("silencedByTags")||
                        a.count("loHoldTime")||a.count("hiHoldTime")||num(a,"glideTime",0,0,100)>0;
                    unsupported|=seqMode!="always"&&seqMode!="round_robin";
                    unsupported|=integer(top,"globalTranspose",0,-48,48)!=0||integer(ga,"transpose",0,-48,48)!=0;
                    std::set<int> cc;
                    for(const auto& [k,v]:a)
                    {
                        if(k.rfind("onLoCC",0)==0||k.rfind("onHiCC",0)==0)unsupported=true;
                        if(k.rfind("loCC",0)==0||k.rfind("hiCC",0)==0)
                        {auto n=sfz::integer(std::string_view(k).substr(4));if(!n||*n<0||*n>=120)unsupported=true;else cc.insert(*n);}
                    }
                    if(cc.size()>1)unsupported=true;
                    const int loCh=integer(a,"loChannel",1,1,16),hiCh=integer(a,"hiChannel",16,1,16);
                    if(loCh==hiCh)g.channel=loCh;else if(loCh!=1||hiCh!=16)unsupported=true;
                    if(unsupported){++omitted;warnings.insert("Unsupported Decent trigger, sequence, transpose, stretch or gating rule omitted.");continue;}
                    if(!cc.empty())
                    {
                        const auto suffix=std::to_string(*cc.begin());
                        if(!a.count("loCC"+suffix)||!a.count("hiCC"+suffix))fail("Incomplete Decent CC condition.");
                        g.trigger=GroupTrigger::controller;g.controller=*cc.begin();
                        g.ccLow=integer(a,"loCC"+suffix,0,0,127);g.ccHigh=integer(a,"hiCC"+suffix,127,0,127);
                    }
                    path=get(za,"path");
                    if(!a.count("rootNote"))fail("Decent sample missing rootNote.");
                    z.root=integer(a,"rootNote",60,0,127);z.low=integer(a,"loNote",0,0,127);z.high=integer(a,"hiNote",127,0,127);
                    z.soft=std::max(1,integer(a,"loVel",0,0,127));z.hard=integer(a,"hiVel",127,0,127);
                    const auto globalGain=db(top,top.count("globalVolume")?"globalVolume":"volume");
                    const auto groupGain=db(ga,ga.count("groupVolume")?"groupVolume":"volume");
                    const auto sampleGain=db(za,"volume");
                    const auto gain=globalGain+groupGain+sampleGain;
                    if(globalGain<=-120||groupGain<=-120||sampleGain<=-120){++omitted;continue;}
                    if(gain< -60||gain>12)warnings.insert("Combined Decent sample gain limited to native range.");
                    z.gainDb=static_cast<float>(std::clamp(gain,-60.0,12.0));
                    x.pan=static_cast<float>(std::clamp(num(a,"pan",0,-100,100)+num(ga,"groupPan",0,-100,100)+num(top,"globalPan",0,-100,100),-100.0,100.0));
                    const auto track=num(a,"pitchKeyTrack",1,0,1);x.keyTrack=roundToInt(track*100);
                    const auto tune=(num(top,"globalTuning",0,-48,48)+num(ga,"groupTuning",0,-48,48)+num(a,"tuning",0,-48,48))*(boolean(a,"tuningIgnoresKeyTrack",false)?1:track);
                    x.transpose=static_cast<int>(tune);z.cents=static_cast<float>((tune-x.transpose)*100);
                    x.velocityTrack=static_cast<float>(100*num(a,"ampVelTrack",1,0,1));
                    const auto env=[&](const char* alias,const char* key,double fallback,double hi)
                    {return static_cast<float>(num(a,a.count(alias)?alias:key,fallback,0,hi));};
                    x.attack=env("ampEnvAttack","attack",converted.settings.attack,100);
                    x.decay=env("ampEnvDecay","decay",converted.settings.decay,100);
                    x.sustain=env("ampEnvSustain","sustain",1,1);
                    x.release=env("ampEnvRelease","release",converted.settings.release,100);
                    g.mute=!boolean(a,"enabled",true);g.releaseTrigger=trigger=="release";
                    z.oneShot=!boolean(a,"ampEnvEnabled",true)||g.releaseTrigger;
                    if(!boolean(a,"ampEnvEnabled",true)){x.attack=0;x.decay=0;x.sustain=1;}
                    z.start=integer(a,"start",0,0,frameMax);
                    z.end=a.count("end")?integer(a,"end",0,0,frameMax)+1:0;
                    z.loop=boolean(a,"loopEnabled",false)&&!z.oneShot;x.sustainLoop=!boolean(a,"loopDuringRelease",true);
                    z.loopStart=integer(a,"loopStart",0,0,frameMax);
                    z.loopEnd=a.count("loopEnd")?integer(a,"loopEnd",0,0,frameMax)+1:0;
                    z.loopCrossfade=integer(a,"loopCrossfade",0,0,1000000);
                    if(z.loopCrossfade&&get(a,"loopCrossfadeMode","equal_power")!="linear")warnings.insert("Equal-power loop crossfade approximated by native linear crossfade.");
                    if(seqMode=="round_robin"){seqLength=integer(a,"seqLength",0,0,128);seqPosition=integer(a,"seqPosition",1,1,128);}
                }
                if(z.low>z.high||z.soft>z.hard){++omitted;continue;}
                if(path.empty())fail("Sample path missing.");
                const auto name=String(path).replaceCharacter('\\','/');
                if(name.containsChar(':'))fail("Unsupported encoded or drive-relative sample reference.");
                e.file=File::isAbsolutePath(name)?File(name):definition.getParentDirectory().getChildFile(name);
                if(media.directory!=File()&&!e.file.isAChildOf(media.directory))fail("Archive preset refers outside extracted library.");
                if(!e.file.hasFileExtension("wav;wave;aif;aiff;aifc;caf;flac"))
                    e.problem="Unsupported sample encoding (protected/NCW/embedded audio not supported)";
                else
                {
                    const auto reuse=[&](const auto& old){return currentSample(old,e.file);};
                    auto found=std::find_if(converted.zones.begin(),converted.zones.end(),reuse);
                    if(found!=converted.zones.end())z.sample=found->mapping.sample;
                    else if(auto old=std::find_if(cache.zones.begin(),cache.zones.end(),reuse);old!=cache.zones.end()&&old->mapping.sample->bytes()<=maxBankBytes-sampleBytes(converted))z.sample=old->mapping.sample;
                    else if(auto r=readSample(e.file,maxBankBytes-sampleBytes(converted),z.sample,cancelled);r.failed())e.problem=r.getErrorMessage();
                }
                if(z.sample)
                {
                    const int frames=z.sample->frameCount();
                    if(z.start>=frames||z.end>frames)fail("Sample trim exceeds recording length.");
                    if(z.loop)
                    {
                        if(!kontakt&&!a.count("loopStart")&&z.sample->embeddedLoopStart>=0)z.loopStart=z.sample->embeddedLoopStart;
                        if(z.loopEnd==0)z.loopEnd=z.sample->embeddedLoopEnd>0?z.sample->embeddedLoopEnd:(z.end?z.end:frames);
                        if(!validLoop(z,frames))fail("Invalid imported sample loop.");
                    }
                    else z.loopEnd=frames;
                    if(!primeZone(z))fail("Cannot prime streamed recording.");
                    ++playable;if(z.sample->stream)++streamed;
                }
                else
                {
                    ++missing;warnings.insert(e.file.getFullPathName().toStdString()+": "+e.problem.toStdString());
                    if(z.loop&&z.loopEnd<=z.loopStart+1){z.loop=false;x.sustainLoop=false;warnings.insert("Unavailable sample has unresolved loop; restore after locating it.");}
                }
                if((z.end&&z.end<=z.start)||!validMapping(z)||!validGroup(g))fail("Imported mapping exceeds native sampler limits.");
                const String groupKey=String(groupIndex)+":"+String(static_cast<int>(g.trigger))+":"+String(g.controller)+":"+String(g.ccLow)+":"+String(g.ccHigh)+":"+String(g.channel)+":"+String(int(g.releaseTrigger))+":"+String(int(g.mute));
                auto existing=groupIds.find(groupKey);
                if(existing==groupIds.end())
                {
                    if(converted.groups.size()>=maxGroups)fail("Instrument exceeds Studio's articulation-group limit.");
                    g.id=static_cast<int>(converted.groups.size());
                    auto label=group->getStringAttribute("name","Group "+String(groupIndex));
                    converted.groups.push_back({g.id,label.substring(0,120),g});groupIds.emplace(groupKey,g.id);e.folder=g.id;
                }
                else e.folder=existing->second;
                z.folder=e.folder;
                if(seqMode=="round_robin")
                {
                    if(g.releaseTrigger||g.mute)fail("Disabled or release-triggered round robin is not representable.");
                    const auto key=String(z.low)+":"+String(z.high)+":"+String(z.soft)+":"+String(z.hard)+":"+String(static_cast<int>(g.trigger))+":"+String(g.controller)+":"+String(g.ccLow)+":"+String(g.ccHigh)+":"+String(g.channel);
                    auto& seq=sequences[key];
                    if(seq.length&&seqLength&&seq.length!=seqLength)fail("Conflicting round-robin lengths.");
                    if(seqLength)seq.length=seqLength;
                    if(!seq.positions.emplace(seqPosition,static_cast<int>(converted.zones.size())).second)fail("Overlapping round-robin layers not representable.");
                }
                converted.zones.push_back(std::move(e));
                if(progress)progress->store(std::min(95,seen*95/maxZones));
            }
        }
        if(aborted())fail("Import cancelled.");
        if(!playable){std::string reason="No playable accessible recordings found.\n";for(const auto& w:warnings)reason+=w+"\n";fail(reason);}
        if(sequences.size()>maxSequences)fail("Too many independent round-robin sequences.");
        if(!sequences.empty())
        {
            std::vector<SampleZone> ordered;std::set<int> used;int rr=0;
            for(const auto& [key,seq]:sequences)
            {
                const int length=seq.length?seq.length:static_cast<int>(seq.positions.size());
                if(length!=static_cast<int>(seq.positions.size()))fail("Incomplete round-robin sequence.");
                int position=1;++rr;
                for(const auto& [p,index]:seq.positions)
                {
                    if(p!=position++)fail("Nonconsecutive round-robin positions.");
                    auto& e=converted.zones[static_cast<std::size_t>(index)];
                    if(!e.mapping.sample)fail("Round robin has missing sample; locate all members before conversion.");
                    e.mapping.group=rr;used.insert(index);ordered.push_back(std::move(e));
                }
            }
            for(int i=0;i<static_cast<int>(converted.zones.size());++i)if(!used.count(i))ordered.push_back(std::move(converted.zones[static_cast<std::size_t>(i)]));
            converted.zones=std::move(ordered);
            warnings.insert("Round robin uses native matched-range sequence counters.");
        }
        if(input.getSize()!=originalSize||input.getLastModificationTime()!=originalTime)fail("Source definition changed during import.");
        report=String(kontakt?"Legacy Kontakt XML: ":"Decent Sampler: ")+converted.name+"\n"+
            String(playable)+" playable regions | "+String(streamed)+" streamed | "+String(missing)+" unavailable | "+String(omitted)+" omitted.\n"+
            "Confirm to replace this instrument only. Original files unchanged.\n\nCompatibility notes:\n";
        for(const auto& w:warnings)report+=String(w)+"\n";
        if(media.directory!=File())report+="Retain extracted media: "+media.directory.getFullPathName()+"\n";
        if(progress)progress->store(100);
        next=std::move(converted);return Result::ok();
    }
    catch(const std::exception& e){return Result::fail("Instrument conversion: "+String(e.what()));}
}

Result Plugin::catalogSoundBank (const File& file, std::vector<BankProgram>& output, std::atomic<bool>* cancelled)
{
    if (! file.existsAsFile() || ! file.hasFileExtension ("sf2;sf3;dls;gig;p1;p3;s1;s3"))
        return Result::fail ("Select an existing SF2, SF3, DLS, GIG or extracted Akai P1/P3/S1/S3 file.");
    try
    {
        soundbank::Bank bank (sfz::path (file.getFullPathName().toStdString()));
        if (bank.programs.size() > 8192) return Result::fail ("Bank exceeds Studio's catalog limit (8192 programs).");
        std::vector<BankProgram> proposal;
        for (const auto& program : bank.programs)
        {
            if (cancelled && cancelled->load()) return Result::fail ("Import cancelled.");
            proposal.push_back ({ String (program.name), static_cast<int> (program.bank),
                                  static_cast<int> (program.number), program.drums });
        }
        output = std::move (proposal);
        return Result::ok();
    }
    catch (const std::exception& e) { return Result::fail ("Sound bank: " + String (e.what())); }
}

Result Plugin::prepareSoundBank (const File& file, int index, Instrument& next, String& report,
                                 BankImportMedia& media, std::atomic<bool>* cancelled, std::atomic<int>* progress)
{
    using namespace soundbank;
    const auto aborted = [&] { return cancelled && cancelled->load(); };
    if (aborted()) return Result::fail ("Import cancelled.");
    if (! file.existsAsFile() || ! file.hasFileExtension ("sf2;sf3;dls;gig;p1;p3;s1;s3") || media.directory != File())
        return Result::fail ("Select an existing bank and a fresh conversion.");
    const auto originalSize = file.getSize();
    const auto originalTime = file.getLastModificationTime();
    try
    {
        soundbank::Bank bank (sfz::path (file.getFullPathName().toStdString()));
        if (index < 0 || static_cast<std::size_t> (index) >= bank.programs.size())
            return Result::fail ("Invalid program selection.");
        auto mapping = bank.resolve (static_cast<std::size_t> (index), maxZones);
        if (aborted()) return Result::fail ("Import cancelled.");
        const auto& program = bank.programs[static_cast<std::size_t> (index)];
        Instrument converted;
        converted.name = String (program.name).substring (0, 120).trim();
        if (converted.name.isEmpty()) converted.name = "Sound bank program " + String (program.number);
        converted.settings.gainDb = -6; // headroom for layers
        converted.groups.front().name = "Bank regions";
        const auto root = media.parent != File() ? media.parent
            : File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Studio").getChildFile ("Imported Sound Banks");
        if (auto result = root.createDirectory(); result.failed()) return result;
        // UUID rather than a user-provided bank/patch string: no collisions or
        // path traversal, and cancellation can only remove this one directory.
        const auto dir = root.getChildFile (Uuid().toString());
        if (dir.exists()) return Result::fail ("Cannot create unique import folder.");
        if (auto result = dir.createDirectory(); result.failed()) return result;
        media.directory = dir;

        struct ConvertedAudio { Audio source; File file; std::shared_ptr<const Sample> sample; };
        std::vector<ConvertedAudio> extracted;
        const auto same = [] (const Audio& a,const Audio& b)
        {
            return a.encoding==b.encoding && a.offset==b.offset && a.bytes==b.bytes
                && a.lowBytes==b.lowBytes && a.channels==b.channels && a.rate==b.rate && a.frames==b.frames
                && a.external==b.external && a.externalSize==b.externalSize && a.externalTime==b.externalTime;
        };
        constexpr U64 maximumOutput = 2ull * 1024 * 1024 * 1024;
        U64 outputBytes = 0;
        int streamed = 0, position = 0;
        for (const auto& region : mapping.regions)
        {
            if (aborted()) return Result::fail ("Import cancelled.");
            const auto& src = region.audio;
            SampleZone entry;
            auto& z = entry.mapping;
            auto old = std::find_if (extracted.begin(), extracted.end(), [&] (const auto& e) { return same (src,e.source); });
            if (old != extracted.end())
            {
                entry.file = old->file; z.sample = old->sample;
            }
            else
            {
                int frames = src.frames, channels = src.channels, rate = src.rate;
                std::unique_ptr<AudioFormatReader> decoder;
                if (src.encoding == Encoding::vorbis)
                {
                   #if JUCE_USE_OGGVORBIS
                    OggVorbisAudioFormat ogg;
                    auto input = file.createInputStream();
                    if (! input) return Result::fail ("Cannot open SF3 compressed sample.");
                    decoder.reset (ogg.createReaderFor (new SubregionStream (input.release(), static_cast<int64> (src.offset),
                                                                           static_cast<int64> (src.bytes), true), true));
                    if (! decoder || decoder->lengthInSamples < 2 || decoder->lengthInSamples >= std::numeric_limits<int>::max()
                        || decoder->numChannels != 1 || std::abs (decoder->sampleRate - rate) > 0.5)
                        return Result::fail ("Unsupported or corrupt SF3 Vorbis sample (mono, matching sample rate required).");
                    frames = static_cast<int> (decoder->lengthInSamples);
                   #else
                    return Result::fail ("This Studio build has no Ogg Vorbis decoder; SF3 compressed samples cannot be imported.");
                   #endif
                }
                if (frames < 2 || channels < 1 || channels > 2)
                    return Result::fail ("Invalid decoded bank sample length or channels.");
                const int bits = src.encoding==Encoding::pcm8 || src.encoding==Encoding::pcm16 ? 16 : 24;
                const U64 bytes = U64(frames)*U64(channels)*U64(bits/8);
                if (bytes > maximumOutput - outputBytes || bytes > 512ull*1024*1024)
                    return Result::fail ("Sound bank conversion exceeds the 512 MiB/sample or 2 GiB/instrument disk limit.");
                if (dir.getBytesFreeOnVolume() < static_cast<int64> (bytes + 16*1024*1024))
                    return Result::fail ("Not enough disk space for bank conversion.");
                entry.file = dir.getChildFile ("Sample-" + String (static_cast<int> (extracted.size()+1)).paddedLeft ('0', 4) + ".wav");
                {
                    WavAudioFormat wav;
                    std::unique_ptr<OutputStream> stream = entry.file.createOutputStream();
                    if (! stream) return Result::fail ("Cannot create extracted WAV.");
                    auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (rate)
                        .withNumChannels (channels).withBitsPerSample (bits));
                    if (! writer) return Result::fail ("Cannot initialize extracted WAV writer.");
                    constexpr int chunk = 8192;
                    AudioBuffer<float> samples (channels,chunk);
                    for (int first=0;first<frames;)
                    {
                        if (aborted()) return Result::fail ("Import cancelled.");
                        const int count = std::min (chunk,frames-first);
                        if (decoder)
                        {
                            if (! decoder->read (&samples,0,count,first,true,channels>1))
                                return Result::fail ("SF3 Vorbis decoding failed.");
                        }
                        else
                        {
                            const int width = src.encoding==Encoding::pcm8 ? 1 : src.encoding==Encoding::pcm24 ? 3 : 2;
                            const auto raw = bank.readAudio (src,src.offset+U64(first)*channels*width,U64(count)*channels*width);
                            const auto low = src.encoding==Encoding::sf24 ? bank.read (src.lowBytes+U64(first),U64(count)) : Bytes{};
                            for (int n=0;n<count;++n)
                                for(int ch=0;ch<channels;++ch)
                                {
                                    const auto p=static_cast<std::size_t>((n*channels+ch)*width);
                                    float value=0;
                                    if(width==1) value=(int(raw[p])-128)/128.f;
                                    else if(width==2)
                                    {
                                        const int high=soundbank::s16(raw,p);
                                        value=low.empty()? high/32768.f : (high*256+int(low[static_cast<std::size_t>(n)]))/8388608.f;
                                    }
                                    else
                                    {
                                        const int v=int(raw[p])|(int(raw[p+1])<<8)|(int(raw[p+2])<<16);
                                        value=(v<0x800000?v:v-0x1000000)/8388608.f;
                                    }
                                    samples.setSample (ch,n,value);
                                }
                        }
                        if (! writer->writeFromAudioSampleBuffer (samples,0,count))
                            return Result::fail ("Could not write extracted WAV.");
                        first+=count;
                    }
                }
                outputBytes += bytes;
                if (auto result = readSample (entry.file,maxBankBytes-sampleBytes(converted),z.sample,cancelled); result.failed())
                    return result;
                if (z.sample->frameCount()!=frames || z.sample->stereo()!=(channels==2))
                    return Result::fail ("Extracted WAV length or channel count mismatch.");
                extracted.push_back ({src,entry.file,z.sample});
            }
            z.root=region.root;z.low=region.low;z.high=region.high;z.soft=region.soft;z.hard=region.hard;
            z.gainDb=region.gainDb;z.cents=region.cents;
            z.start=region.start;z.end=region.end;z.loop=region.loop;z.oneShot=region.oneShot;
            z.loopStart=region.loopStart;z.loopEnd=region.loop ? region.loopEnd : z.sample->frameCount();
            z.loopCrossfade=0;
            z.sfz.enabled=true;z.sfz.sustainLoop=region.sustainLoop;
            z.sfz.transpose=region.transpose;z.sfz.keyTrack=region.keyTrack;z.sfz.pan=region.pan;
            z.sfz.attack=region.attack;z.sfz.decay=region.decay;z.sfz.sustain=region.sustain;z.sfz.release=region.release;
            if (! validMapping(z) || (z.loop && ! validLoop(z,z.sample->frameCount())))
                return Result::fail ("Converted bank region has invalid native mapping or loop.");
            if (! primeZone(z)) return Result::fail ("Could not preload converted streaming loop.");
            if (z.sample->stream) ++streamed;
            converted.zones.push_back (std::move(entry));
            if(progress) progress->store(++position*100/static_cast<int>(mapping.regions.size()));
        }
        if (aborted()) return Result::fail ("Import cancelled.");
        if (! file.existsAsFile() || file.getSize()!=originalSize || file.getLastModificationTime()!=originalTime)
            return Result::fail ("The source bank changed while importing.");
        report="Sound bank: "+file.getFileName()+"\n"+converted.name+" | Bank "+String(static_cast<int>(program.bank))
            +" | Program "+String(static_cast<int>(program.number))+(program.drums?" | Percussion":"")
            +"\n"+String(static_cast<int>(converted.zones.size()))+" regions, "+String(static_cast<int>(extracted.size()))
            +" unique WAV recordings, "+String(streamed)+" streamed regions.\n"
            +"Extracted audio: "+String(static_cast<double>(outputBytes)/(1024*1024),2)+" MiB.\n"
            +"Confirm to replace this instrument only. Original bank unchanged.\n"
            +"Keep the extracted media for saved projects and presets:\n"+dir.getFullPathName()+"\n\nCompatibility notes:\n";
        for(const auto& w:mapping.warnings) report+=String(w)+"\n";
        report+="Native instrument gain starts at -6 dB for layered playback headroom.\n";
        next=std::move(converted);
        return Result::ok();
    }
    catch (const std::exception& e) { return Result::fail ("Sound bank conversion: "+String(e.what())); }
}

void Plugin::removeZone (int index)
{
    if (! isPositiveAndBelow (index, static_cast<int> (model.zones.size()))) return;
    auto next = model;
    next.zones.erase (next.zones.begin() + index);
    change (std::move (next), true);
}

Result Plugin::editZones (const std::vector<std::pair<int, Zone>>& edits)
{
    if (edits.empty()) return Result::fail ("Select one or more sample zones.");
    auto next = model;
    for (const auto& [i, z] : edits)
    {
        if (! isPositiveAndBelow (i, static_cast<int> (next.zones.size())) || ! validMapping (z)) return Result::fail ("Invalid note or velocity boundaries.");
        auto& entry = next.zones[static_cast<std::size_t> (i)];
        if(entry.mapping.splitEnd&&(z.start!=entry.mapping.start||z.end!=entry.mapping.end||
           z.loopStart!=entry.mapping.loopStart||z.loopEnd!=entry.mapping.loopEnd||z.splitStart!=entry.mapping.splitStart||z.splitEnd!=entry.mapping.splitEnd))
            return Result::fail("Split recording boundaries are read-only; reimport the source definition.");
        if (z.sample != entry.mapping.sample || z.start < 0 || z.end < 0 || (z.end && z.end <= z.start)
            || z.loopStart < 0 || z.loopEnd < z.loopStart
            || (z.sample && (z.start >= z.sample->frameCount() || z.end > z.sample->frameCount()))
            || (z.loop && z.sample && ! validLoop (z, z.sample->frameCount())))
            return Result::fail ("Keep loops inside sample boundaries with at least two frames. Disable Loop before trimming past it. No selected zones were changed.");
        if ((z.start != entry.mapping.start || z.loopStart != entry.mapping.loopStart || z.loopEnd != entry.mapping.loopEnd || z.loop != entry.mapping.loop)
            && ! primeZone (z)) return Result::fail ("Could not read the selected start or loop from disk.");
        entry.mapping = z; entry.problem.clear();
    }
    change (std::move (next), true); return Result::ok();
}
void Plugin::previewRange (int index, int first, int end)
{
    if (! isPositiveAndBelow (index, static_cast<int> (model.zones.size()))) return;
    const auto& z = model.zones[static_cast<std::size_t> (index)].mapping;
    if (z.sample && z.sample->stream && ! z.sample->stream->prime (first)) return;
    preview (3, 1, z.root, 100, index, first, end);
}

void Plugin::editZone (int index, const Zone& z)
{
    if (! isPositiveAndBelow (index, static_cast<int> (model.zones.size())) || ! validMapping (z)) return;
    auto next = model;
    auto& entry = next.zones[static_cast<std::size_t> (index)];
    if(entry.mapping.splitEnd&&(z.start!=entry.mapping.start||z.end!=entry.mapping.end||
       z.loopStart!=entry.mapping.loopStart||z.loopEnd!=entry.mapping.loopEnd||z.splitStart!=entry.mapping.splitStart||z.splitEnd!=entry.mapping.splitEnd))return;
    if (z.start < 0 || (z.end && z.end <= z.start) || (z.sample && (z.start >= z.sample->frameCount() || z.end > z.sample->frameCount()))) return;
    if (z.sample != entry.mapping.sample || z.loopStart < 0 || z.loopEnd < z.loopStart) return;
    if (z.loop && z.sample && ! validLoop (z, z.sample->frameCount())
        && (z.loopStart != entry.mapping.loopStart || z.loopEnd != entry.mapping.loopEnd || ! entry.mapping.loop))
        return;
    if ((z.start != entry.mapping.start || z.loopStart != entry.mapping.loopStart || z.loopEnd != entry.mapping.loopEnd || z.loop != entry.mapping.loop)
        && ! primeZone (z)) return;
    entry.mapping = z;
    if (z.sample && (! z.loop || validLoop (z, z.sample->frameCount()))) entry.problem.clear();
    change (std::move (next), true);
}

void Plugin::editSettings (const Settings& settings)
{
    auto next = model;
    next.settings = settings;
    change (std::move (next), true);
}

void Plugin::rename (String name)
{
    name = name.trim().substring (0, 120);
    if (name.isEmpty() || name == model.name) return;
    auto next = model;
    next.name = std::move (name);
    change (std::move (next), true);
}

Result Plugin::writeConvertedPreset (const Instrument& instrument, const File& file)
{
    if (! file.hasFileExtension ("studiosampler") || file.exists())
        return Result::fail ("Choose a new native preset path.");
    if (instrument.zones.empty()) return Result::fail ("Empty instrument.");
    for (const auto& zone : instrument.zones)
        if (! zone.mapping.sample || zone.problem.isNotEmpty() || ! currentSample (zone, zone.file, zone.soundFont))
            return Result::fail ("Unavailable or changed sample: " + zone.file.getFileName());
    auto next = instrument;
    next.preset = file.getFileNameWithoutExtension().substring (0, 120);
    next.dirty = false;
    TemporaryFile temp (file);
    if (! writeBoundedPreset(encode (next, file.getParentDirectory(), false), temp.getFile()))
        return Result::fail ("Could not write converted native preset.");
    return publishNewFile (temp.getFile(), file);
}

String instrumentDocument (const Instrument& model, const File& base)
{
    return encode (model, base, false).toString (XmlElement::TextFormat().singleLine());
}

Result readInstrumentDocument (const String& text, const File& base, Instrument& model)
{
    auto xml = parsePresetXml(text);
    return decode (xml.get(), base, model);
}

Result readProjectInstrumentDocument (const String& text, const File& base, Instrument& model, const File& registrationCatalog)
{
    auto xml = text.getNumBytesAsUTF8() <= maxPresetBytes && !text.containsIgnoreCase("<!DOCTYPE") ? XmlDocument::parse(text) : nullptr;
    return decode(xml.get(), base, model, &registrationCatalog);
}

Result writeImportedPreset (Instrument model, const File& file, std::atomic<bool>& cancelled)
{
    auto validation = model;
    prepareSamples (validation, {}, &cancelled);
    if (cancelled.load()) return Result::fail ("Import cancelled.");
    for (const auto& zone : validation.zones)
        if (zone.problem.isNotEmpty() || ! zone.mapping.sample)
            return Result::fail (zone.file.getFileName() + ": " + zone.problem);
    if (model.zones.empty()) return Result::fail ("No playable sample zones.");
    model.preset = model.name;
    model.dirty = false;
    TemporaryFile temporary (file);
    if (! writeBoundedPreset(encode (model, file.getParentDirectory(), false), temporary.getFile()))
        return Result::fail ("Could not write the imported Studio Sampler instrument.");
    if (cancelled.load()) return Result::fail ("Import cancelled.");
    return publishNewFile (temporary.getFile(), file);
}

Result Plugin::savePreset (const File& file)
{
    if (! file.hasFileExtension ("studiosampler")) return Result::fail ("Use the .studiosampler instrument extension.");
    for (const auto& zone : model.zones) if (zone.file == file) return Result::fail ("Cannot overwrite a source sample.");
    auto next = model;
    next.preset = file.getFileNameWithoutExtension().substring (0, 120);
    next.dirty = false;
    TemporaryFile temp (file);
    if (! writeBoundedPreset(encode (next, file.getParentDirectory(), false), temp.getFile())
        || ! temp.overwriteTargetFileWithTemporary())
        return Result::fail ("Could not save the Studio Sampler preset.");
    change (std::move (next), false);
    return Result::ok();
}

Result Plugin::loadPreset (const File& file)
{
    Instrument next; auto result = preparePreset (file, model, next);
    if (result.wasOk()) change (std::move (next), false);
    return result;
}
std::vector<Plugin::ArticulationChoice> Plugin::articulationChoices (const Instrument& source)
{
    std::vector<ArticulationChoice> result;
    GroupMask nonempty;
    for (const auto& z : source.zones)
        if (isPositiveAndBelow(z.folder, maxGroups)) nonempty.set(static_cast<std::size_t>(z.folder));
    for (int note = 0; note < 128; ++note)
    {
        StringArray names;
        for (const auto& group : source.groups)
        {
            const auto& p = group.playback;
            if (p.trigger == GroupTrigger::keyswitch && note >= p.key && note <= jmax(p.key, p.keyHigh)
                && isPositiveAndBelow(group.id, maxGroups) && nonempty.test(static_cast<std::size_t>(group.id)))
                names.addIfNotAlreadyThere(group.name);
        }
        if (!names.isEmpty()) result.push_back({ note, names.joinIntoString(" / ") });
    }
    if (result.empty() && !source.zones.empty()) result.push_back({ -1, source.name + " (all groups)" });
    return result;
}

static std::bitset<128> occupiedArticulationNotes (const Instrument& model)
{
    Bank layout;
    for (const auto& group : model.groups)
    {
        auto playback = group.playback;
        playback.id = group.id;
        layout.groups.push_back(playback);
    }
    for (const auto& entry : model.zones)
    {
        auto zone = entry.mapping;
        zone.folder = entry.folder;
        layout.zones.push_back(std::move(zone));
    }
    layout.buildIndex();
    std::bitset<128> notes;
    for (std::size_t note = 0; note < layout.switchChannels.size(); ++note)
        if (layout.switchChannels[note]) notes.set(note);
    for (const auto& aliases : layout.switchAliases)
        for (std::size_t note = 0; note < aliases.size(); ++note)
            if (aliases[note] >= 0) notes.set(note);
    return notes;
}

std::vector<int> Plugin::articulationNotes (const Instrument& destination, const Instrument& source)
{
    auto unavailable = occupiedArticulationNotes(destination);
    for (auto instrument : { &destination, &source })
        for (const auto& z : instrument->zones)
            for (int i = jmax(0, z.mapping.low); i <= jmin(127, z.mapping.high); ++i)
                unavailable.set(static_cast<std::size_t>(i));
    std::vector<int> result;
    for (int i = 0; i < 128; ++i)
        if (!unavailable.test(static_cast<std::size_t>(i))) result.push_back(i);
    return result;
}

Result Plugin::readArticulationSource (const File& file, Instrument& source)
{
    if (!file.hasFileExtension("studiosampler") || !file.existsAsFile())
        return Result::fail("Choose a converted Studio instrument (.studiosampler).");
    if (file.getSize() > maxPresetBytes) return Result::fail("Studio Sampler preset exceeds the size limit.");
    return readInstrumentDocument(file.loadFileAsString(), file.getParentDirectory(), source);
}

Result Plugin::prepareArticulationImport (const Instrument& destination, const Instrument& source,
    int sourceKey, int targetKey, Instrument& result, String& summary, std::atomic<bool>* cancelled,
    std::atomic<int>* progress)
{
    const auto choices = articulationChoices(source);
    const auto choice = std::ranges::find_if(choices, [=](const auto& c) { return c.key == sourceKey; });
    if (choice == choices.end()) return Result::fail("Choose a playable source articulation.");
    const auto notes = articulationNotes(destination, source);
    if (std::find(notes.begin(), notes.end(), targetKey) == notes.end())
        return Result::fail("That keyswitch conflicts with an existing switch or a playable note.");
    if (!destination.zones.empty() && destination.settings.pedalMode != source.settings.pedalMode)
        return Result::fail("The presets use different pedal modes. Match their pedal behavior before combining them.");
    if (!destination.zones.empty() && (source.settings.pedalMode == PedalMode::piano ||
        source.settings.pedalMode == PedalMode::liveLayers))
        return Result::fail("Piano and live-layer pedal instruments cannot safely share one articulation preset yet.");

    const auto withSwitch = [] (Group& group, int note, int defaultNote)
    {
        if (group.trigger == GroupTrigger::controller)
        {
            const CcCondition cc { group.controller, group.ccLow, group.ccHigh };
            const auto count = static_cast<std::size_t>(group.extraCcCount);
            if (std::find(group.extraCc.begin(), group.extraCc.begin() + count, cc) == group.extraCc.begin() + count)
            {
                if (group.extraCcCount >= maxAdditionalConditions) return false;
                group.extraCc[count] = cc;
                ++group.extraCcCount;
            }
        }
        group.trigger = GroupTrigger::keyswitch;
        group.key = note; group.keyHigh = -1;
        group.switchLow = -1; group.switchHigh = -1;
        group.switchDefault = defaultNote;
        return validGroup(group);
    };
    if (source.settings.pedalMode == PedalMode::liveLayers || source.settings.pedalMode == PedalMode::piano)
        return Result::fail("This specialized pedal mode cannot become a keyswitch without changing its playback behavior.");

    Instrument next = destination;
    if (destination.zones.empty())
    {
        next.name = source.name;
        next.settings = source.settings;
    }
    // Put an existing non-keyswitch instrument on a separate switch so the
    // incoming articulation replaces it instead of silently layering on top.
    int baseKey = -1;
    const bool destinationKeyed = std::ranges::any_of(destination.groups, [] (const auto& g)
        { return g.playback.trigger == GroupTrigger::keyswitch; });
    if (!destination.zones.empty() && !destinationKeyed)
    {
        for (int note : notes) if (note != targetKey) { baseKey = note; break; }
        if (baseKey < 0) return Result::fail("There is no free keyswitch for the original sound.");
        for (auto& g : next.groups)
            if (!withSwitch(g.playback, baseKey, baseKey))
                return Result::fail("An original group has too many CC conditions to add a keyswitch.");
    }
    const auto isIncluded = [=] (const InstrumentGroup& g)
    {
        const auto& p = g.playback;
        return p.trigger != GroupTrigger::keyswitch
            || (sourceKey >= p.key && sourceKey <= jmax(p.key, p.keyHigh));
    };
    std::map<int,int> folders;
    std::set<int> usedFolders, sequences, chokes, polyphony;
    for (const auto& g : next.groups) usedFolders.insert(g.id);
    for (const auto& z : next.zones)
    {
        sequences.insert(z.mapping.group);
        chokes.insert(z.mapping.chokeGroup); chokes.insert(z.mapping.offBy);
        polyphony.insert(z.mapping.sfz.sourcePolyGroup);
    }
    StringArray importedNames;
    for (auto g : source.groups)
    {
        if (!isIncluded(g) || !std::ranges::any_of(source.zones, [&] (const auto& z) { return z.folder == g.id; }))
            continue;
        if (g.playback.solo || std::ranges::any_of(destination.groups, [] (const auto& x) { return x.playback.solo; }))
            return Result::fail("Turn off solo in both instruments before combining them.");
        int id = 0;
        while (id < maxGroups && usedFolders.contains(id)) ++id;
        if (id == maxGroups) return Result::fail("Not enough free articulation groups.");
        folders.emplace(g.id, id); usedFolders.insert(id);
        g.id = g.playback.id = id;
        if (!withSwitch(g.playback, targetKey, destination.zones.empty() ? targetKey : -1))
            return Result::fail("A source group has too many CC conditions to add a keyswitch.");
        importedNames.addIfNotAlreadyThere(g.name);
        next.groups.push_back(std::move(g));
    }
    if (folders.empty()) return Result::fail("No source sample zones belong to that articulation.");

    std::set<int> externalSeq, externalChoke, externalPoly;
    for (const auto& entry : source.zones)
        if (!folders.contains(entry.folder))
        {
            const auto& z = entry.mapping;
            externalSeq.insert(z.group); externalChoke.insert(z.chokeGroup); externalChoke.insert(z.offBy);
            externalPoly.insert(z.sfz.sourcePolyGroup);
        }

    const auto remap = [] (int old, std::set<int>& used, std::map<int,int>& moved, int limit)
    {
        if (old <= 0) return old;
        if (auto found = moved.find(old); found != moved.end()) return found->second;
        int fresh = 1;
        while (fresh < limit && used.contains(fresh)) ++fresh;
        if (used.contains(fresh)) return -1;
        used.insert(fresh); moved.emplace(old, fresh); return fresh;
    };
    std::map<int,int> newSequences, newChokes, newPolyphony;
    const auto destinationSwitches = occupiedArticulationNotes(destination);
    for (auto entry : source.zones)
    {
        if (cancelled && cancelled->load()) return Result::fail("Import cancelled.");
        auto where = folders.find(entry.folder);
        if (where == folders.end()) continue;
        if (next.zones.size() == maxZones) return Result::fail("Not enough free sample zones.");
        auto& z = entry.mapping;
        for (int note = jmax(0, z.low); note <= jmin(127, z.high); ++note)
            if (destinationSwitches.test(static_cast<std::size_t>(note)))
                return Result::fail("An imported playable range overlaps an existing keyswitch or alternate switch note.");
        if ((z.group && externalSeq.contains(z.group)) ||
            (z.chokeGroup && externalChoke.contains(z.chokeGroup)) || (z.offBy && externalChoke.contains(z.offBy)) ||
            (z.sfz.sourcePolyGroup && externalPoly.contains(z.sfz.sourcePolyGroup)))
            return Result::fail("This articulation shares sequence, choke or voice-limit rules with unselected groups.");
        if (!destination.zones.empty() && (z.sfz.pianoControls ||
             (z.sourceOffsetDepth && destination.settings.sourceOffsetOverride != source.settings.sourceOffsetOverride)))
            return Result::fail("Some source zones depend on instrument-wide controls that differ from the destination.");
        if (destinationKeyed)
            for (const auto& prior : destination.zones)
                if (prior.mapping.low <= z.high && z.low <= prior.mapping.high)
                {
                    auto original = std::ranges::find_if(destination.groups, [&](const auto& g) { return g.id == prior.folder; });
                    if (original != destination.groups.end() && original->playback.trigger != GroupTrigger::keyswitch)
                        return Result::fail("An overlapping destination group has no keyswitch. Assign it one before importing.");
                }
        if (!destination.zones.empty())
        {
            const auto& a = destination.settings;
            const auto& b = source.settings;
            if (a.semitones != b.semitones || (!z.sfz.sourceBend && a.bendRange != b.bendRange))
                return Result::fail("The source relies on a different instrument-wide tuning or bend range.");
            if (!z.sfz.enabled && (a.attack != b.attack || a.decay != b.decay || a.sustain != b.sustain || a.release != b.release))
                return Result::fail("A source zone relies on a different instrument-wide amp envelope.");
        }
        z.group = remap(z.group, sequences, newSequences, maxSequences);
        z.chokeGroup = remap(z.chokeGroup, chokes, newChokes, std::numeric_limits<int>::max());
        z.offBy = remap(z.offBy, chokes, newChokes, std::numeric_limits<int>::max());
        z.sfz.sourcePolyGroup = remap(z.sfz.sourcePolyGroup, polyphony, newPolyphony, std::numeric_limits<int>::max());
        if (z.group < 0 || z.chokeGroup < 0 || z.offBy < 0 || z.sfz.sourcePolyGroup < 0)
            return Result::fail("Not enough free sequence or voice-rule IDs.");
        z.folder = entry.folder = where->second;
        next.zones.push_back(std::move(entry));
    }
    next.compactStreaming = next.compactStreaming || source.compactStreaming;
    const auto first = destination.zones.size();
    prepareSamples(next, destination, cancelled);
    if (progress) progress->store(100);
    if (cancelled && cancelled->load()) return Result::fail("Import cancelled.");
    for (std::size_t i = first; i < next.zones.size(); ++i)
    {
        const auto& entry = next.zones[i];
        if (!entry.mapping.sample || entry.problem.isNotEmpty() || !entry.file.existsAsFile())
            return Result::fail("Could not load source recording: " + entry.file.getFileName() +
                (entry.problem.isNotEmpty() ? "\n" + entry.problem : String()));
    }
    next.preset.clear(); next.dirty = true;
    next.sourceLibrary.clear(); next.sourceInstrument.clear(); // A new composite, not a registered original.
    next.name = (next.name + " + " + choice->name).substring(0, 120);
    const auto encoded = encode(next, File(), true);
    if (encoded.toString(XmlElement::TextFormat().singleLine()).getNumBytesAsUTF8() > presetByteLimit(encoded))
        return Result::fail("The combined instrument exceeds the preset size limit.");
    summary = "Import " + String(static_cast<int>(next.zones.size() - first)) + " sample zones in "
        + String(static_cast<int>(folders.size())) + " groups from " + source.name
        + " on MIDI keyswitch " + String(targetKey) + ".\n\n"
        + importedNames.joinIntoString(", ") + "\n\n";
    if (baseKey >= 0) summary += "The original sound stays the default on MIDI keyswitch " + String(baseKey) + ".\n\n";
    summary += "Existing WAVs stay in place. The destination's instrument-wide sound and output settings stay in effect. "
        "Use Save as a new preset to leave both originals untouched.";
    result = std::move(next);
    return Result::ok();
}

Result Plugin::preparePreset (const File& file, const Instrument& cache, Instrument& next, std::atomic<bool>* cancelled)
{
    if (file.getSize() > maxPresetBytes) return Result::fail ("Studio Sampler preset exceeds the size limit.");
    MemoryBlock bytes;
    if(!file.loadFileAsData(bytes)||bytes.getSize()>static_cast<std::size_t>(maxPresetBytes))
        return Result::fail("Cannot read Studio Sampler preset.");
    if (auto result = readInstrumentDocument (String::createStringFromData(bytes.getData(),static_cast<int>(bytes.getSize())), file.getParentDirectory(), next); result.failed()) return result;
    // IO4.1 compatibility: repair an already assembled IO3.3 FACTORY preset
    // in memory, only when its exact bytes match its original library
    // manifest. No files, sample bytes, user-edited presets or other libraries
    // are changed. Saving the corrected instrument persists ordinary native
    // modulation fields; there is no new preset schema.
    if(next.sourceLibrary=="studio.garritan.io.standard"
        &&next.sourceInstrument.startsWith("Banks/Standard/Instant Orchestra.bank.xml:")){
        const auto manifestFile=file.getSiblingFile("Library.xml");
        if(manifestFile.existsAsFile()&&!manifestFile.isSymbolicLink()
            &&manifestFile.getSize()>0&&manifestFile.getSize()<=64ll*1024*1024){
            const auto manifestText=manifestFile.loadFileAsString();
            auto manifest=manifestText.containsIgnoreCase("<!DOCTYPE")?nullptr:XmlDocument::parse(manifestText);
            if(manifest&&manifest->hasTagName("STUDIO_NATIVE_LIBRARY")
                &&manifest->getIntAttribute("version")==1
                &&manifest->getStringAttribute("id")==next.sourceLibrary
                &&manifest->getStringAttribute("translatorRevision")=="IO3.3"
                &&manifest->getStringAttribute("sampleStorage")=="per-source-converted"
                &&manifest->getIntAttribute("programs")==259&&manifest->getIntAttribute("regions")==14441){
                if(const auto* programs=manifest->getChildByName("INSTRUMENTS")){
                    for(auto* row:programs->getChildIterator()){
                        if(!row->hasTagName("INSTRUMENT")||row->getStringAttribute("sourceId")!=next.sourceInstrument
                            ||row->getStringAttribute("path")!=file.getFileName()
                            ||row->getStringAttribute("bankSha256")!="3d092ef4ac8d825387f53f712b2400f29d28d95a4aa3905005744d9b6f735107"
                            ||row->getStringAttribute("sha256")!=SHA256(bytes.getData(),bytes.getSize()).toHexString())continue;
                        if(row->getIntAttribute("regions")!=static_cast<int>(next.zones.size()))
                            return Result::fail("IO4.1: original factory preset region count changed.");
                        for(auto& zone:next.zones){
                            auto& f=zone.mapping.sfz;
                            if(!f.enabled||!sfz::appendIoCutoff(f.mod,f.timbre,f.lowpassHz))
                                return Result::fail("IO4.1: original factory cutoff mapping differs from reviewed source.");
                            f.lowpassHz=0;
                        }
                        break;
                    }
                }
            }
        }
    }
    prepareSamples (next, cache, cancelled);
    if (cancelled && cancelled->load()) return Result::fail ("Import cancelled.");
    if (next.preset.isEmpty()) next.preset = file.getFileNameWithoutExtension().substring (0, 120);
    next.dirty = false;
    return Result::ok();
}

Result Plugin::verifyStreamSources (bool checkOfflineErrors) const
{
    for (const auto& zone : model.zones)
    {
        const auto& sample = zone.mapping.sample;
        if (! sample || zone.problem.isNotEmpty() || ! zone.file.existsAsFile())
            return Result::fail ("Sampler source unavailable: " + zone.file.getFileName());
        if (sample->stream)
        {
            if (! currentSample (zone, zone.file, zone.soundFont))
                return Result::fail ("Streamed sample changed or disappeared: " + zone.file.getFileName());
            if (checkOfflineErrors && sample->stream->offlineErrors() != 0)
                return Result::fail ("Offline sample read failed: " + zone.file.getFileName());
        }
    }
    return Result::ok();
}

void Plugin::resetResourceDiagnostics()
{
    diagnosticBaseline = resourceTotals();
    diagnosticRevision = sampleRevision;
    renderer.resetPeakVoices();
}

InstrumentDiagnosticSnapshot Plugin::resourceSnapshot() const
{
    auto stats = resourceTotals();
    const auto delta = [] (auto& value, const auto& baseline)
    {
        if (value && baseline && *value >= *baseline) *value -= *baseline;
    };
    delta (stats.underruns, diagnosticBaseline.underruns);
    delta (stats.voiceSteals, diagnosticBaseline.voiceSteals);
    delta (stats.readerOpens, diagnosticBaseline.readerOpens);
    delta (stats.readerHits, diagnosticBaseline.readerHits);
    delta (stats.readerEvictions, diagnosticBaseline.readerEvictions);
    if (diagnosticRevision == sampleRevision)
    {
        delta (stats.readErrors, diagnosticBaseline.readErrors);
        delta (stats.requestDrops, diagnosticBaseline.requestDrops);
        delta (stats.evictions, diagnosticBaseline.evictions);
        delta (stats.pinDeferrals, diagnosticBaseline.pinDeferrals);
        delta (stats.pendingMisses, diagnosticBaseline.pendingMisses);
        delta (stats.evictionMisses, diagnosticBaseline.evictionMisses);
        delta (stats.unrequestedMisses, diagnosticBaseline.unrequestedMisses);
        delta (stats.contentionMisses, diagnosticBaseline.contentionMisses);
        delta (stats.protectedEvictions, diagnosticBaseline.protectedEvictions);
    }
    return stats;
}

InstrumentDiagnosticSnapshot Plugin::resourceTotals() const
{
    InstrumentDiagnosticSnapshot stats;
    stats.attribution = ResourceAttribution::measured;
    std::unordered_set<const Sample*> counted;
    counted.reserve (model.zones.size());
    std::uint64_t resident = 0, cache = 0, streamed = 0, errors = 0, drops = 0, evictions = 0, deferrals = 0;
    std::uint64_t extra = 0, queued = 0, evicted = 0, unscheduled = 0, contended = 0, protectedEvictions = 0;
    unsigned streams = 0, queueMs = 0, readyMs = 0;
    for (const auto& zone : model.zones)
        if (const auto* sample = zone.mapping.sample.get(); sample != nullptr && counted.insert (sample).second)
        {
            resident += sample->residentBytes();
            cache += sample->cacheBytes();
            if (const auto* stream = sample->stream.get())
            {
                ++streams;
                extra += stream->extraBytes();
                streamed += static_cast<std::uint64_t> (sample->frameCount()) * (sample->stereo() ? 2u : 1u) * sizeof (float);
                errors += stream->errors();
                drops += stream->requestDrops();
                evictions += stream->evictions();
                deferrals += stream->pinDeferrals();
                const auto misses = stream->missBreakdown();
                queued += misses.pending;
                evicted += misses.evicted;
                unscheduled += misses.unrequested;
                contended += misses.contention;
                protectedEvictions += misses.protectedEvictions;
                queueMs = std::max (queueMs, stream->peakQueueMs());
                readyMs = std::max (readyMs, stream->peakReadyMs());
            }
        }
    stats.sampleBytes = resident;
    stats.cacheBytes = cache + extra;
    stats.streamingBytes = streamed;
    stats.memoryBytes = loadedBytes + extra;
    stats.activeVoices = renderer.activeVoices();
    stats.peakVoices = renderer.peakVoices();
    stats.underruns = renderer.streamingMisses();
    stats.readErrors = errors;
    stats.requestDrops = drops;
    stats.voiceSteals = renderer.voiceSteals();
    if (streams > 0)
    {
        stats.evictions = evictions;
        stats.pinDeferrals = deferrals;
        stats.pendingMisses = queued;
        stats.evictionMisses = evicted;
        stats.unrequestedMisses = unscheduled;
        stats.contentionMisses = contended;
        stats.protectedEvictions = protectedEvictions;
        stats.queueMs = queueMs;
        stats.readyMs = readyMs;
        const auto& pool = *sampleReaders();
        stats.readerOpens = pool.opens.load (std::memory_order_relaxed);
        stats.readerHits = pool.hits.load (std::memory_order_relaxed);
        stats.readerEvictions = pool.evictions.load (std::memory_order_relaxed);
    }
    stats.detail = String (loadedSamples) + " sample(s) | " + String (streams) + " streamed | "
        + String (model.settings.polyphony) + " max voices. Shared recordings can contribute to multiple track totals.";
    return stats;
}

void Plugin::initialise (const te::PluginInitialisationInfo& info)
{
    rate = info.sampleRate;
    {
        const std::lock_guard lock(bankWriter);
        if (hybridRate != info.sampleRate)
        {
            hybridRate = info.sampleRate;
            if (current && (current->hybrid.factoryId.isNotEmpty() || current->effects))
            {
                auto next = std::make_unique<RenderBank>(*current);
                next->synth = makeHybridRuntime(next->hybrid, hybridRate);
                if (next->effects) next->effects=std::make_shared<FxRackRuntime>(next->rack,next->rooms,hybridRate);
                publishRenderBank(std::move(next));
            }
        }
    }
    rackTempo=std::make_unique<te::tempo::Sequence>(edit.tempoSequence.getInternalSequence());
    hybridControllers.fill(0);
    needsReset.store(true,std::memory_order_relaxed);
    renderer.prepare (rate);
    wasPlaying = false;
}

void Plugin::deinitialise()
{
    rackTempo.reset();
    renderer.panic();
    renderer.publishMeters();
    readIndex.store (writeIndex.load());
}

void Plugin::reset() { needsReset.store (true, std::memory_order_relaxed); }

bool Plugin::sendArticulation (const studio::ArticulationMapping& mapping)
{
    const auto verified = articulations();
    if (std::find (verified.begin(), verified.end(), mapping) == verified.end()) return false;
    const auto group=std::find_if(model.groups.begin(),model.groups.end(),[&](const auto& g){
        return mapping.id=="sampler-group-"+String(g.id);
    });
    if(group==model.groups.end())return false;
    const bool key = mapping.message == studio::ArticulationMessage::keyswitch;
    // A native omni keyswitch is a track-wide selection when clicked
    // in the UI. Direct MIDI keyswitches still remain channel-specific.
    // Do not broadcast explicit channel mappings or CC messages.
    const bool omni=key&&group->playback.channel==0;
    const int first=omni?0:mapping.channel-1;
    const int last=omni?15:first;
    const unsigned needed=unsigned(last-first+1)*(key?2u:1u);
    const auto write=writeIndex.load(std::memory_order_relaxed);
    if(write-readIndex.load(std::memory_order_acquire)+needed>queueSize)return false;
    auto cursor=write;
    for(int ch=first;ch<=last;++ch){
        queue[cursor++%queueSize]={2,ch,mapping.number,mapping.value,-1,sampleRevision,-1,-1,
            (key?0x90:0xb0)|ch,switchRevision};
        if(key)queue[cursor++%queueSize]={2,ch,mapping.number,0,-1,sampleRevision,-1,-1,0x80|ch,switchRevision};
    }
    writeIndex.store(cursor,std::memory_order_release);
    return true;
}

void Plugin::previewController (int channel, int cc, int value)
{
    if (channel >= 1 && channel <= 16 && cc >= 0 && cc <= 127)
        preview (controllerPreviewSource, channel, cc, jlimit (0, 127, value));
}

void Plugin::preview (int source, int channel, int note, int velocity, int zone, int first, int end)
{
    const auto write = writeIndex.load (std::memory_order_relaxed);
    if (write - readIndex.load (std::memory_order_acquire) >= queueSize)
    {
        previewOverflow.store (true, std::memory_order_release);
        return;
    }
    queue[write % queueSize] = { source, channel - 1, note, velocity, zone, sampleRevision, first, end };
    writeIndex.store (write + 1, std::memory_order_release);
}

void Plugin::applyToBuffer (const te::PluginRenderContext& context)
{
    auto* audio = context.destBuffer;
    if (audio == nullptr || audio->getNumChannels() == 0 || context.bufferNumSamples <= 0) return;

    // Publish the borrow before re-reading; if it changed, leave this block
    // untouched. The bounded retry keeps publication off the render thread.
    const auto* bank = published.load();
    borrowed.store (bank);
    if (bank != published.load())
    {
        borrowed.store (nullptr);
        return;
    }

    const auto* midi = context.bufferForMidiMessages;
    auto write = writeIndex.load (std::memory_order_acquire);
    auto read = readIndex.load (std::memory_order_relaxed);
    renderer.use (*bank);
    auto* synth = bank->synth.get();
    const auto synthPanic = [&]
    {
        if (synth) synth->clear();
        if (bank->effects) bank->effects->reset();
        hybridControllers.fill(0);
    };
    const auto synthMidi = [&](int status, int a, int b)
    {
        const int type=status & 0xf0, ch=status & 15;
        if (type==0xb0) hybridControllers[static_cast<std::size_t>(a)] = b;
        if (!synth) return;
        if (type==0x90 && b>0)
        {
            const auto note=static_cast<std::size_t>(a);
            if (a<bank->hybrid.low || a>bank->hybrid.high
                || (bank->switchChannels[note] & (1u<<ch))
                || (a<12 && bank->switchAliases[static_cast<std::size_t>(ch)][note]>=0)
                || !renderer.hybridSwitchMatches(bank->hybrid.keyswitch,ch)) return;
        }
        synth->midi(status,a,b);
    };
    const bool stopped = wasPlaying && ! context.isPlaying;
    if (needsReset.exchange (false, std::memory_order_relaxed) || (midi && midi->isAllNotesOff) || stopped)
    { renderer.panic(); synthPanic(); }
    wasPlaying = context.isPlaying;

    const bool overflow = previewOverflow.exchange (false, std::memory_order_acquire);
    if (overflow || stopped)
    {
        if (overflow) synthPanic();
        renderer.preview (1, 0, -1, 0);
        renderer.preview (2, 0, -1, 0);
        renderer.preview (3, 0, -1, 0);
        const auto latest = writeIndex.load (std::memory_order_acquire);
        // A switch selected after Stop is a valid control command. Preserve it
        // while flushing queued musical auditions from the previous transport.
        if (stopped && ! overflow && ! context.isRendering)
            for (auto i = read; i != latest; ++i)
            {
                const auto& event = queue[i % queueSize];
                if (event.status && event.bindingRevision == bank->switchRevision) renderer.midi (event.status, event.note, event.velocity);
            }
        read = write = latest;
    }
    if (! context.isRendering)
        for (; read != write; ++read)
        {
            const auto& event = queue[read % queueSize];
            if (event.status)
            {
                if (event.bindingRevision == bank->switchRevision) renderer.midi (event.status, event.note, event.velocity);
            }
            else if (event.source == controllerPreviewSource)
            {
                renderer.midi (0xb0 | event.channel, event.note, event.velocity);
                synthMidi(0xb0 | event.channel,event.note,event.velocity);
            }
            else if (event.zone < 0 || event.revision == bank->sampleRevision)
            {
                renderer.preview (event.source, event.channel, event.note, event.velocity, event.zone, event.first, event.end);
                if (event.source==1 && event.zone<0)
                {
                    if (event.note<0) { if (synth) synth->clear(); }
                    else synthMidi((event.velocity>0 ? 0x90 : 0x80) | event.channel,event.note,event.velocity);
                }
            }
        }
    readIndex.store (read, std::memory_order_release);
    if(context.isPlaying&&!context.isRendering)
        for(int ch=0;ch<16;++ch){
            const auto command=noteArticulationChase[static_cast<std::size_t>(ch)].exchange(0,std::memory_order_acq_rel);
            if(command&&(command>>8)==bank->switchRevision){
                const int note=int(command&255)-1;
                if(note>=0&&note<=127){
                    renderer.midi(0x90|ch,note,100);
                    renderer.midi(0x80|ch,note,0);
                }
            }
        }

    const auto start = context.bufferStartSample;
    const auto size = context.bufferNumSamples;
    auto* left = audio->getWritePointer (0, start);
    auto* right = audio->getNumChannels() > 1 ? audio->getWritePointer (1, start) : nullptr;
    const auto bpm = bank->effects && rackTempo ? rackTempo->getBpmAt(context.editTime.getStart()) : 120.0;
    const auto render = [&](int at, int frames)
    {
        if (frames<=0) return;
        const auto cc = bank->hybrid.cc<0 ? 1.f
            : hybridControllers[static_cast<std::size_t>(bank->hybrid.cc)] / 127.f;
        if (!bank->useMixer)
        {
            // Unmodified presets retain the original audio path, including mono choice.
            renderer.render(left+at,right?right+at:nullptr,frames,context.isRendering);
            if (synth) synth->render(left+at,right?right+at:nullptr,frames,
                fx::dbGain(bank->hybrid.levelDb+bank->outputDb)*cc);
            return;
        }

        // Rack effects never see pre-existing host audio. Fixed-size scratch also
        // preserves the same event timing when the host changes block sizes.
        constexpr int chunk=256;
        std::array<float,chunk> sl,sr,ol,orr;
        const float sampleLevel=fx::dbGain(bank->mix.samplesLevelDb);
        const float synthLevel=fx::dbGain(bank->hybrid.levelDb)*cc;
        const float masterLevel=fx::dbGain(bank->outputDb);
        for(int offset=0;offset<frames;)
        {
            const int n=std::min(chunk,frames-offset);
            std::fill_n(sl.data(),n,0.f);std::fill_n(sr.data(),n,0.f);
            std::fill_n(ol.data(),n,0.f);std::fill_n(orr.data(),n,0.f);
            renderer.render(sl.data(),sr.data(),n,context.isRendering);
            if(synth)synth->render(ol.data(),orr.data(),n,synthLevel);
            balanceStereo(sl.data(),sr.data(),n,sampleLevel,bank->mix.samplesPan);
            balanceStereo(ol.data(),orr.data(),n,1.f,bank->mix.synthPan);
            if(bank->effects)
            {
                bank->effects->process(bank->rack,bank->rooms,0,sl.data(),sr.data(),n,bpm);
                bank->effects->process(bank->rack,bank->rooms,1,ol.data(),orr.data(),n,bpm);
            }
            for(int i=0;i<n;++i){sl[i]+=ol[i];sr[i]+=orr[i];}
            if(bank->effects)bank->effects->process(bank->rack,bank->rooms,2,sl.data(),sr.data(),n,bpm);
            balanceStereo(sl.data(),sr.data(),n,masterLevel,bank->mix.masterPan);
            for(int i=0;i<n;++i)
            {
                if(right){left[at+offset+i]+=sl[i];right[at+offset+i]+=sr[i];}
                else left[at+offset+i]+=.5f*(sl[i]+sr[i]);
            }
            offset+=n;
        }
    };
    int offset = 0;
    if (midi)
    {
        constexpr int maxEventsPerBlock = 4096;
        int events=0;
        const bool sharedLive=!context.isPlaying&&!context.isRendering;
        const auto frameFor=[&](const auto& message){
            const auto time=message.getTimeStamp();
            return std::isfinite(time)?static_cast<int>(jlimit(0.0,double(size),time*rate+.5)):-1;
        };
        const auto valid=[](const auto& message){
            const auto length=message.getRawDataSize();
            const auto bytes=message.getRawData();
            return length>=2&&length<=3&&bytes[0]>=0x80&&bytes[0]<0xf0;
        };
        const auto isSwitch=[&](const auto& message){
            if(!valid(message)||!message.isNoteOn())return false;
            const int ch=message.getChannel()-1,note=message.getNoteNumber();
            return bank->indexed&&ch>=0&&ch<16&&
                ((bank->switchChannels[static_cast<size_t>(note)]&(1u<<ch))!=0
                ||(note<12&&bank->switchAliases[static_cast<size_t>(ch)][static_cast<size_t>(note)]>=0));
        };
        const auto deliver=[&](const auto& message){
            if(!valid(message))return;
            const auto bytes=message.getRawData();
            const int a=bytes[1]&127, b=message.getRawDataSize()==3?bytes[2]&127:0;
            const int ch=bytes[0]&15;
            // Shared-live keyswitch MIDI can originate on a different channel.
            // Keep it out of the synth even when the sampler shares that switch.
            const bool consumedLiveSwitch = sharedLive && bank->shareOmniLiveSwitches && (bytes[0]&0xf0)==0x90
                && b>0 && ((bank->switchChannels[static_cast<std::size_t>(a)] & (1u<<ch))
                    || (a<12 && bank->switchAliases[static_cast<std::size_t>(ch)][static_cast<std::size_t>(a)]>=0));
            renderer.midi(bytes[0],a,b,sharedLive);
            if (!consumedLiveSwitch) synthMidi(bytes[0],a,b);
        };
        // Bounded two-pass processing within each audio frame. Apply
        // ordinary note-offs/controllers in original order where possible,
        // but defer musical note-ons until all same-frame switches are set.
        // No allocations, locks, I/O or changes to host MIDI storage.
        for(auto* first=midi->begin();first!=midi->end();){
            const int frame=frameFor(*first);
            if(frame<0){++first;if(++events>maxEventsPerBlock){renderer.panic();synthPanic();break;}continue;}
            auto* last=first+1;
            while(last!=midi->end()&&frameFor(*last)==frame&&events+(last-first)<maxEventsPerBlock)++last;
            events+=int(last-first);
            if(events>maxEventsPerBlock||(events==maxEventsPerBlock&&last!=midi->end())){renderer.panic();synthPanic();break;}
            if(frame>offset){
                render(offset,frame-offset);
                offset=frame;
            }
            bool hasSwitch=false;
            for(auto* it=first;it!=last;++it)if(isSwitch(*it)){hasSwitch=true;break;}
            if(!hasSwitch||sharedLive){
                // Preserve original live event ordering.
                for(auto* it=first;it!=last;++it)deliver(*it);
            }else{
                // A switch must precede any musical attack at this frame;
                // earlier note-offs and CCs keep their relative ordering.
                for(auto* it=first;it!=last;++it)if(!it->isNoteOn()||isSwitch(*it))deliver(*it);
                for(auto* it=first;it!=last;++it)if(it->isNoteOn()&&!isSwitch(*it))deliver(*it);
            }
            first=last;
        }
    }

    render(offset,size-offset);
    renderer.publishMeters();
    borrowed.store (nullptr);
}
}
