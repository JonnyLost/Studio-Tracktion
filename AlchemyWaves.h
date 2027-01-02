// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

namespace studio::obsidian::alchemyA1 {
using Spectrum=std::array<double,16>;
inline juce::var spectrumValues(const Spectrum& spectrum){
    juce::Array<juce::var> a;
    for(double gain:spectrum)a.add(gain);
    return juce::var(a);
}

// Explicit identifier allowlist. These short harmonic recipes are original
// design choices for review, not coefficients recovered from library data.
inline Spectrum originalSpectrum(const juce::String& path){
    if(!path.startsWith("Alchemy/Libraries/WaveOsc/")||!path.endsWith(".raw"))return {};
    const auto name=path.fromFirstOccurrenceOf("WaveOsc/",false,false).dropLastCharacters(4);
    if(name=="Sine/Sine - Add12")return {1,.55};
    if(name=="Sine/Sine - Add1248")return {1,.65,0,.42,0,0,0,.23};
    if(name=="Sine/Sine - Add18")return {1,0,0,0,0,0,0,.48};
    if(name=="Sine/Sine - AddP32")return {1,.28,.58,0,0,.2};
    if(name=="Sine/Sine - FM1006")return {1,.31,.06,.01};
    if(name=="Sine/Sine - FM7006")return {1,0,0,0,0,-.31,0,.31,0,0,0,0,-.05,0,.05};
    if(name=="Sine/Sine - Power 1p5")return {1,0,-.11,0,-.018};
    if(name=="Sine/Sine - Power4")return {1,0,-.43,0,.05};
    if(name=="Sine/Sine - Root 1")return {1,0,.15,0,.065,0,.035};
    if(name=="Sine/Sine - Vocal 2")return {1,.12,.31,.66,.29,.07,.13,.27};
    if(name=="Sine/Triangle - Asym 4")return {1,.26,-.1,-.05,.03};
    if(name=="Pulse/Pulse - Bi-Sine")return {1,-.5,0,.2};
    if(name=="Pulse/Pulse - Bi-Sq 16")return {1,-.7,.33,0,.2,-.23,.14,0,.11,-.14,.09,0,.077,-.1,.067};
    if(name=="Pulse/Pulse - Triangle")return {1,.22,-.11,.08,.04,0,-.02};
    if(name=="Saw/Saw - Bl - Sine")return {1,.25,.16,.125,.1,.083,.071,.062};
    if(name=="Square/Square - Bl Saw")return {1,.25,.33,.125,.2,.083,.14,.062,.11,.05,.09,.042,.077,.036,.066,.031};
    if(!name.startsWith("Complex/"))return {};
    const auto n=name.substring(8);
    if(n=="Big and Dirty")return {1,.74,.46,-.35,.4,-.12,.27,0,.3};
    if(n=="Buzz")return {1,.8,.7,.6,.5,.45,.4,.35,.3,.25,.2,.15,.1,.08,.06,.04};
    if(n=="Dark 1")return {1,.21,-.08};
    if(n=="Dark 2")return {1,.11,.19,-.04};
    if(n=="Drive Edge")return {1,.39,-.38,.12,.24,0,-.15,0,.13};
    if(n=="Eighties Notch")return {1,.51,0,0,.23,.19,.16,.14,.13,.11,.1};
    if(n=="Grind")return {1,-.33,.55,0,.32,.17,-.23,.15,.3,.12};
    if(n=="Harmonic Edge")return {1,.5,0,.45,0,0,0,.32,0,0,0,0,0,0,0,.22};
    if(n=="Noisy Hum")return {1,.18,-.13,.09,-.11,.09,.05,-.08,.06,.1};
    if(n=="Noisy Ringer")return {1,0,-.08,.09,.67,-.14,0,.13,-.41,.15};
    if(n=="Not Vox")return {1,.31,.14,.56,.65,.21,.06,.1,.36,.25};
    if(n=="Plastic Voice")return {1,.25,.55,.11,.42,.08,.05,.22,.16};
    if(n=="Saw Edge")return {1,.5,.33,.25,.2,.16,.14,.12,.24,.22,.2,.17};
    if(n=="Soft Edge")return {1,.32,.1,.06,.03,.09,.06};
    if(n=="Square Edge")return {1,0,.33,0,.2,0,.14,0,.25,0,.2,0,.16};
    if(n=="Square Heavy")return {1,0,.61,0,.32,0,.21,0,.13};
    if(n=="Thin Plastic")return {.4,.11,1,.35,.2,.12,.21};
    if(n=="Toy Piano")return {1,.16,.55,0,.08,.36,.04,0,.28};
    for(int i:{1,2,4,5,6,9})if(n=="Metallic 0"+juce::String(i)){
        Spectrum a{1};a[i+1]=.64;a[15-i/2]=-.39;return a;
    }
    for(int i:{1,8,10})if(n=="Thin Wave "+juce::String(i).paddedLeft('0',2)){
        Spectrum a{.38};a[i]=1;a[i+3]=.25;return a;
    }
    return {};
}
}
