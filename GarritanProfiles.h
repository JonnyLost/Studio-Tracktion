// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include <array>
namespace studio::recovery
{
struct LibraryProfile { const char* id; const char* name; const char* version; };
inline constexpr std::array<LibraryProfile,11> profiles {{
    {"GPO4","Garritan Personal Orchestra 4","4"},
    {"GPO5","Garritan Personal Orchestra 5","5"},
    {"IO","Garritan Instant Orchestra","Unconfirmed"},
    {"JABB","Garritan Jazz & Big Band","Unconfirmed"},
    {"COMB","Garritan Concert & Marching Band","Unconfirmed"},
    {"HARPS","Garritan Harps","Unconfirmed"},
    {"WORLD","Garritan World Instruments","Unconfirmed"},
    {"GOS","Garritan Orchestral Strings","Unconfirmed"},
    {"CPO","Garritan Classic Pipe Organs","Unconfirmed"},
    {"STEINWAY","Garritan Authorized Steinway","Unconfirmed"},
    {"CUSTOM","Custom Garritan Library","Unconfirmed"}
}};
inline const LibraryProfile& profile(const juce::String& id)
{
    for(const auto& p:profiles) if(id==p.id)return p;
    return profiles.back();
}
struct Locations { juce::File definitions, recordings, destination; };
inline Locations readLocations(const juce::File& settings,const juce::String& id)
{
    if(!settings.existsAsFile()||settings.getSize()>1024*1024||settings.isSymbolicLink())return {};
    auto xml=juce::XmlDocument::parse(settings);if(!xml||!xml->hasTagName("GARRITAN_LOCATIONS"))return {};
    for(auto* e:xml->getChildIterator())if(e->hasTagName("LIBRARY")&&e->getStringAttribute("id")==id)
    {
        auto path=[&](const char* key){const auto value=e->getStringAttribute(key);return juce::File::isAbsolutePath(value)?juce::File(value):juce::File();};
        return {path("definitions"),path("recordings"),path("destination")};
    }
    return {};
}
inline bool saveLocations(const juce::File& settings,const juce::String& id,const Locations& paths)
{
    if(settings.isSymbolicLink()||settings.getParentDirectory().createDirectory().failed())return false;
    auto xml=settings.existsAsFile()&&settings.getSize()<1024*1024?juce::XmlDocument::parse(settings):nullptr;
    if(!xml||!xml->hasTagName("GARRITAN_LOCATIONS"))xml=std::make_unique<juce::XmlElement>("GARRITAN_LOCATIONS");
    juce::XmlElement* row=nullptr;for(auto* e:xml->getChildIterator())if(e->hasTagName("LIBRARY")&&e->getStringAttribute("id")==id){row=e;break;}
    if(!row)row=xml->createNewChildElement("LIBRARY");
    row->setAttribute("id",id);row->setAttribute("definitions",paths.definitions.getFullPathName());
    row->setAttribute("recordings",paths.recordings.getFullPathName());row->setAttribute("destination",paths.destination.getFullPathName());
    row->setAttribute("lastAnalyzed",juce::Time::getCurrentTime().toISO8601(true));
    juce::TemporaryFile temp(settings);return xml->writeTo(temp.getFile())&&temp.overwriteTargetFileWithTemporary();
}
}
