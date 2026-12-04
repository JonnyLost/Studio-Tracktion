// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string_view>
namespace studio::browserCatalog
{
// These are navigation facets, not new instrument or preset identities.
// Stable loader keys and Universal Instrument Catalog IDs remain independent.
enum class Source { all=1, appleSounds=2, appleEffects=3, garritan=5,
                    obsidian=6, synth=7, soundfont=8, imported=9, audioUnits=10,
                    tools=11, factory=12 };
constexpr bool includes(Source filter, Source actual)
{
    return filter==Source::all ? actual!=Source::appleEffects : filter==actual;
}
constexpr std::string_view family(std::string_view raw)
{
    if(raw=="Strings"||raw=="Orchestral Strings")return "Bowed Strings";
    if(raw=="Woodwinds"||raw=="Reeds"||raw=="Flutes & Pipes")return "Woodwinds";
    if(raw=="Brass")return "Brass";
    if(raw=="Harp")return "Harp & Plucked Strings";
    if(raw=="Keys"||raw=="Pianos"||raw=="Organs"||raw=="Keyboards")return "Pianos & Keyboards";
    if(raw=="Guitars"||raw=="Bass"||raw=="Guitars & plucked")return "Guitars & Bass";
    if(raw=="Percussion"||raw=="Chromatic Percussion")return "Drums & Percussion";
    if(raw=="Voices"||raw=="Choirs & Voices")return "Choirs & Voices";
    if(raw=="Ensembles & Choir")return "Ensembles";
    if(raw=="Synth"||raw=="Synth Sounds"||raw=="Synth Leads"||raw=="Synth Pads"||raw=="Electronic")return "Synthesizers";
    if(raw=="Synth Effects")return "Cinematic & Sound Design";
    if(raw=="World Instruments"||raw=="Sound Effects")return raw;
    return "Unclassified";
}
constexpr std::string_view gmFamily(int program)
{
    if(program<0||program>127)return "Unclassified";
    if(program>=48&&program<=51)return "Bowed Strings";
    if(program>=52&&program<=54)return "Choirs & Voices";
    if(program==55)return "Cinematic & Sound Design";
    if(program==46)return "Harp & Plucked Strings";
    if(program==47)return "Drums & Percussion";
    return family(program<8?"Pianos":program<16?"Chromatic Percussion":program<24?"Organs":
                  program<32?"Guitars":program<40?"Bass":program<48?"Orchestral Strings":
                  program<64?"Brass":program<72?"Reeds":program<80?"Flutes & Pipes":
                  program<88?"Synth Leads":program<96?"Synth Pads":program<104?"Synth Effects":
                  program<112?"World Instruments":program<120?"Percussion":"Sound Effects");
}
}
