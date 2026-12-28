// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "StudioSfz.h"

namespace studio::recovery
{
// Read only local, selected bank metadata. No external entities, URLs,
// original player code execution, or traversal outside the approved tree.
struct BankProgram
{
    juce::String name, category, path;
    sfz::MacroBindings macros;
    int priority=0; // Standard preferred to Notation.
    juce::String id,gui; // Exact source program identity for NL4.
    int registrations=1; // GOS may register the exact same program more than once.
};
enum class BankProfile { legacy, gpo5Standard, gosStandard, ioStandard, jabbStandard, combStandard, worldStandard, harpsStandard };
inline std::vector<BankProgram> readBank(const juce::File& file,bool strictStandard=false,
                                         BankProfile profile=BankProfile::legacy)
{
    if(!file.existsAsFile()||file.isSymbolicLink()||file.getSize()<=0||file.getSize()>2*1024*1024)
        throw std::runtime_error("Unreadable or oversized Garritan bank.");
    auto input=file.loadFileAsString().toStdString();
    const bool gos=profile==BankProfile::gosStandard;
    const bool io=profile==BankProfile::ioStandard;
    const bool jabb=profile==BankProfile::jabbStandard;
    const bool comb=profile==BankProfile::combStandard;
    const bool world=profile==BankProfile::worldStandard;
    const bool harps=profile==BankProfile::harpsStandard;
    // Some legacy banks contain literal <midi> inside a quoted XML
    // attribute. Escape only a literal '<' within an attribute, not tags.
    // Ignore comments as a unit so comment quotes cannot affect the parser.
    std::string escaped;escaped.reserve(input.size());
    bool inTag=false;char quote=0;
    for(size_t i=0;i<input.size();++i){
        if(!quote&&input.compare(i,4,"<!--")==0){
            const auto end=input.find("-->",i+4);
            if(end==std::string::npos)throw std::runtime_error("Unclosed bank comment.");
            escaped.append(input,i,end+3-i);i=end+2;continue;
        }
        const char c=input[i];
        if(quote){
            if(c==quote){quote=0;escaped+=c;}
            else if(c=='<')escaped+="&lt;";
            // GOS has an unescaped literal ampersand followed by a space in a program name.
            // Do not reinterpret entity references or broaden normalization for legacy banks.
            else if(gos&&c=='&'&&i+1<input.size()&&input[i+1]==' ')escaped+="&amp;";
            else escaped+=c;
        }else{
            if(c=='<'&&i+1<input.size()&&input[i+1]=='!')
                throw std::runtime_error("Bank declarations and external entities are unsupported.");
            if(c=='<')inTag=true;
            else if(c=='>')inTag=false;
            else if(inTag&&(c=='"'||c=='\''))quote=c;
            escaped+=c;
        }
    }
    if(quote)throw std::runtime_error("Unclosed bank attribute.");
    auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(escaped.data(),int(escaped.size())));
    if(!xml||!xml->hasTagName("AriaBank")||!xml->getStringAttribute("vendor").equalsIgnoreCase("Garritan"))
        throw std::runtime_error("Not a readable Garritan AriaBank.");
    const bool ordered=profile==BankProfile::gpo5Standard||gos||io||jabb||comb||world||harps;
    if((strictStandard||ordered)&&!xml->getStringAttribute("product").equalsIgnoreCase(
        gos?"Orchestral Strings":io?"Instant Orchestra":jabb?"Jazz and Big Band 3":comb?"Concert and Marching Band 2":world?"World Instruments":harps?"Harps":ordered?"Personal Orchestra 5":"Personal Orchestra 4"))
        throw std::runtime_error("Bank product does not match the selected Standard profile.");
    strictStandard|=ordered;
    auto define=[world](const juce::XmlElement& child,sfz::MacroBindings& macros){
        auto key=child.getStringAttribute("name").toStdString();
        auto value=child.getStringAttribute("value").toStdString();
        // WORLD Standard has two explicitly namespaced roll-control overrides.
        // Only these audited names are normalized; no other slash-containing
        // keys are accepted, and the existing per-element scope is retained.
        if(world&&(key=="Standard/$rollOff"||key=="Standard/$rollOn"))
            key=key.substr(std::string("Standard/").size());
        if(key.size()<2||key.size()>128||key.front()!='$'||!std::all_of(key.begin()+1,key.end(),sfz::ident)
           ||value.size()>8192||(!macros.count(key)&&macros.size()>=1024))throw std::runtime_error("Invalid bank macro.");
        macros[key]=std::move(value);
    };
    auto collect=[&](const juce::XmlElement& e,sfz::MacroBindings macros){
        for(auto* child:e.getChildIterator())if(child->hasTagName("Define"))define(*child,macros);
        return macros;
    };
    auto globals=ordered?sfz::MacroBindings{}:collect(*xml,{});
    std::vector<BankProgram> programs;
    std::set<juce::String> ids;
    for(auto* program:xml->getChildIterator()){
        if(ordered&&program->hasTagName("Define"))define(*program,globals);
        if(!program->hasTagName("AriaProgram"))continue;
        auto name=program->getStringAttribute("name");
        auto category=program->getStringAttribute("category");
        const int priority=(gos||io||jabb||harps)?2:name.startsWithIgnoreCase("Standard/")?2:name.startsWithIgnoreCase("Notation/")?1:0;
        if(strictStandard&&priority!=2)throw std::runtime_error("Non-Standard program in selected Standard bank.");
        const auto id=ordered?name:program->getStringAttribute("id");
        if(strictStandard&&id.isEmpty())throw std::runtime_error("Missing Standard program ID.");
        if(strictStandard&&!gos&&!ids.insert(id).second)throw std::runtime_error("Duplicate Standard program ID.");
        const auto inherited=collect(*program,globals);
        int elements=0;
        for(auto* element:program->getChildIterator())if(element->hasTagName("AriaElement"))++elements;
        if(elements!=1){if(strictStandard)throw std::runtime_error("Standard program has unsupported element count.");continue;} // no implicit flattening of layered instruments
        for(auto* element:program->getChildIterator())if(element->hasTagName("AriaElement")){
            auto path=element->getStringAttribute("path");
            if(!path.endsWithIgnoreCase(".sfz")||path.length()>2048||path.containsChar('$')){
                if(strictStandard)throw std::runtime_error("Invalid Standard program definition path.");
                continue;
            }
            BankProgram candidate{name,category,path,collect(*element,inherited),priority,id,program->getStringAttribute("gui")};
            if(gos&&!ids.insert(id).second){
                auto it=std::find_if(programs.begin(),programs.end(),[&](const auto& previous){return previous.id==id;});
                if(it==programs.end()||it->path!=candidate.path||it->category!=candidate.category
                   ||it->gui!=candidate.gui||it->macros!=candidate.macros)
                    throw std::runtime_error("Conflicting duplicate GOS program ID.");
                ++it->registrations;
                continue;
            }
            programs.push_back(std::move(candidate));
            if(programs.size()>8192)throw std::runtime_error("Bank program limit exceeded.");
        }
    }
    return programs;
}
}
