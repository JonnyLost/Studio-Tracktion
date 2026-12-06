// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AcousticLibrary.h"

namespace studio::acoustics::library
{
// This machine-local registry is deliberately separate from the portable
// manifest. Only it contains absolute paths. Offline roots remain registered.
struct RegisteredRoot { String id,name; File root; };
using Registry=std::vector<RegisteredRoot>;
inline constexpr int maxRoots=128;
inline File defaultRegistry()
{
    return defaultRoot().getSiblingFile("Acoustic Library Registry.xml");
}
inline Result readRegistry(const File& target,Registry& dest)
{
    if(target.isSymbolicLink())return Result::fail("Linked acoustic registry");
    if(!target.exists()){dest.clear();return Result::ok();}
    if(!target.existsAsFile()||target.getSize()<=0||target.getSize()>1024*1024)
        return Result::fail("Invalid acoustic registry size");
    auto content=target.loadFileAsString();
    if(content.containsIgnoreCase("<!DOCTYPE")||content.containsIgnoreCase("<!ENTITY"))return Result::fail("Unsupported registry XML declaration");
    auto xml=juce::XmlDocument::parse(content);
    if(!xml||!xml->hasTagName("STUDIO_ACOUSTIC_ROOTS")||xml->getIntAttribute("version")!=1)
        return Result::fail("Unsupported acoustic registry");
    Registry next;std::set<String> ids,paths;
    for(auto* x=xml->getFirstChildElement();x;x=x->getNextElement())
    {
        auto id=x->getStringAttribute("id"),name=x->getStringAttribute("name"),path=x->getStringAttribute("path");
        if(!x->hasTagName("ROOT")||next.size()>=maxRoots||!idValid(id)||name.trim().isEmpty()||
           !textBound(name,160)||!textBound(path,4096)||!File::isAbsolutePath(path)||
           !ids.insert(id).second||!paths.insert(path).second)
            return Result::fail("Invalid or duplicate registered root");
        next.push_back({id,name,File(path)});
    }
    dest=std::move(next);return Result::ok();
}
inline Result saveRegistry(const File& target,const Registry& roots)
{
    if(target.isSymbolicLink()||roots.size()>maxRoots)return Result::fail("Invalid registry destination");
    if(auto r=target.getParentDirectory().createDirectory();r.failed())return r;
    juce::XmlElement xml("STUDIO_ACOUSTIC_ROOTS");xml.setAttribute("version",1);
    std::set<String> ids,paths;
    for(const auto& entry:roots)
    {
        auto path=entry.root.getFullPathName();
        if(!idValid(entry.id)||entry.name.trim().isEmpty()||!textBound(entry.name,160)||
           !File::isAbsolutePath(path)||!textBound(path,4096)||!ids.insert(entry.id).second||
           !paths.insert(path).second)return Result::fail("Invalid registered root");
        auto* x=xml.createNewChildElement("ROOT");
        x->setAttribute("id",entry.id);x->setAttribute("name",entry.name);x->setAttribute("path",path);
    }
    juce::TemporaryFile temp(target);
    if(!xml.writeTo(temp.getFile())||temp.getFile().getSize()>1024*1024||!temp.overwriteTargetFileWithTemporary())
        return Result::fail("Cannot save acoustic registry");
    return Result::ok();
}
// Relocation is explicit; a second copy with the same ID cannot silently
// replace an already registered library. Caller serializes registry writes.
inline Result registerRoot(const File& registryFile,const File& root,Registry& dest,bool relocate=false)
{
    Catalog catalog;if(auto r=read(root,catalog);r.failed())return r;
    Registry roots;if(auto r=readRegistry(registryFile,roots);r.failed())return r;
    auto found=roots.end();
    for(auto it=roots.begin();it!=roots.end();++it)
    {
        if(it->root==root&&it->id!=catalog.id)return Result::fail("Root belongs to another library");
        if(it->id==catalog.id)found=it;
    }
    if(found!=roots.end())
    {
        if(found->root!=root&&!relocate)return Result::fail("Library ID already registered; explicit relocation required");
        found->root=root;found->name=catalog.name;
    }
    else
    {
        if(roots.size()>=maxRoots)return Result::fail("Registered library limit");
        roots.push_back({catalog.id,catalog.name,root});
    }
    if(auto r=saveRegistry(registryFile,roots);r.failed())return r;
    dest=std::move(roots);return Result::ok();
}
inline Result unregisterRoot(const File& registryFile,const String& id,Registry& dest)
{
    Registry roots;if(auto r=readRegistry(registryFile,roots);r.failed())return r;
    const auto it=std::find_if(roots.begin(),roots.end(),[&](const auto& entry){return entry.id==id;});
    if(it==roots.end())return Result::fail("Library not registered");
    roots.erase(it);if(auto r=saveRegistry(registryFile,roots);r.failed())return r;
    dest=std::move(roots);return Result::ok(); // never deletes any content
}
inline Result resolve(const Registry& roots,const Reference& ref,File& root)
{
    for(const auto& entry:roots)if(entry.id==ref.libraryId)
    {
        Catalog c;if(auto r=read(entry.root,c);r.failed())return r;
        if(c.id!=entry.id||!find(c,ref.presetId))return Result::fail("Registered root identity or preset mismatch");
        root=entry.root;return Result::ok();
    }
    return Result::fail("Acoustic library not registered");
}
struct LocatedPreset { Reference ref; File root; Preset preset; };
inline std::vector<LocatedPreset> browse(const Registry& roots,const String& query={},const String& category={},
                                         const String& collection={},bool favorites=false,
                                         juce::StringArray* unavailable=nullptr)
{
    std::vector<LocatedPreset> result;
    for(const auto& entry:roots)
    {
        Catalog c;
        if(read(entry.root,c).failed()||c.id!=entry.id)
        {
            if(unavailable)unavailable->add(entry.name+" ["+entry.id+"]");
            continue;
        }
        for(auto p:search(c,query,category,collection,favorites))
            result.push_back({{c.id,p.id},entry.root,std::move(p)});
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){
        const auto cmp=a.preset.name.compareNatural(b.preset.name);
        if(cmp!=0)return cmp<0;
        if(a.ref.libraryId!=b.ref.libraryId)return a.ref.libraryId<b.ref.libraryId;
        return a.ref.presetId<b.ref.presetId;
    });return result;
}
}
