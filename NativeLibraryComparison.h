// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioLibrary.h"
namespace studio::library
{
// Conservative audit: only compare verified native packages. Hash-named
// recordings identify exact WAV bytes, not necessarily all equivalent PCM.
// Preserve zone order, schema, group names, settings and all mapping fields.
struct NativeComparison {
    String name,family,id,signature;
    std::set<String> recordings;
};
inline NativeComparison comparisonEntry(const File& root,const XmlElement& row)
{
    NativeComparison e;
    e.name=row.getStringAttribute("name");e.family=row.getStringAttribute("family");e.id=row.getStringAttribute("id");
    auto preset=nativeLibrary::readPresetXml(root.getChildFile(row.getStringAttribute("path")));
    for(const auto* field:{"name","preset","dirty","sourceLibrary","sourceInstrument"})preset->removeAttribute(field);
    for(auto* zone:preset->getChildIterator())if(zone->hasTagName("ZONE"))e.recordings.insert(zone->getStringAttribute("relative"));
    // Equal serialized documents are a sufficient, not necessary, criterion.
    // Different schema/attribute order/defaults may cause conservative false negatives.
    e.signature=recovery::digest(preset->toString(XmlElement::TextFormat().singleLine()));
    return e;
}
inline String comparisonStatus(const NativeComparison& a,const NativeComparison& b)
{
    if(a.signature==b.signature&&a.recordings==b.recordings)return "identical_native_definition_and_wav_dependencies";
    if(a.recordings==b.recordings)return "same_wav_set_definition_differs";
    return "wav_dependencies_differ";
}
inline Result compareNativePackages(const Catalog& catalog,std::atomic<bool>& cancel,std::atomic<int>& progress,String& message)
{
    try{
        File left,right;
        for(const auto& e:catalog.entries)if(e.available){
            if(e.packageId==nativeLibrary::gpo4.id)left=e.source.getParentDirectory();
            if(e.packageId==nativeLibrary::gpo5.id)right=e.source.getParentDirectory();
        }
        nativegpo::require(left!=File()&&right!=File()&&left!=right,"Register both GPO4 Standard and GPO5 Standard first.");
        const auto l=nativeLibrary::verify(left,cancel,progress),r=nativeLibrary::verify(right,cancel,progress);
        nativegpo::require(l->getStringAttribute("id")==nativeLibrary::gpo4.id&&r->getStringAttribute("id")==nativeLibrary::gpo5.id,"Unexpected library identity.");
        auto load=[&](const File& root,const XmlElement& manifest){
            std::vector<NativeComparison> out;
            for(auto* row:manifest.getChildByName("INSTRUMENTS")->getChildIterator()){
                nativegpo::require(!cancel.load(),"Comparison cancelled.");
                // Recheck preset bytes before comparison, even after verification.
                const auto path=root.getChildFile(row->getStringAttribute("path"));
                nativeLibrary::verifyCandidate(root,path,row->getStringAttribute("name"),row->getStringAttribute("sha256"),cancel);
                out.push_back(comparisonEntry(root,*row));++progress;
            }
            return out;
        };
        const auto a=load(left,*l),b=load(right,*r);
        XmlElement report("STUDIO_NATIVE_COMPARISON");report.setAttribute("version",1);
        report.setAttribute("gpo4",left.getFullPathName());report.setAttribute("gpo5",right.getFullPathName());
        report.setAttribute("method","Same-name candidate pairs; strict native XML equality except root identity fields, exact WAV-file hash dependencies; no PCM equivalence inference or automatic deletion.");
        int identical=0,sameWav=0,different=0,only4=0,only5=0;
        std::set<String> matched;
        for(const auto& x:a){
            nativegpo::require(!cancel.load(),"Comparison cancelled.");
            bool found=false;
            for(const auto& y:b)if(x.name.equalsIgnoreCase(y.name)){
                found=true;matched.insert(y.id);
                const auto state=comparisonStatus(x,y);
                if(state=="identical_native_definition_and_wav_dependencies")++identical;
                else if(state=="same_wav_set_definition_differs")++sameWav;
                else ++different;
                auto* row=report.createNewChildElement("PAIR");
                row->setAttribute("name",x.name);row->setAttribute("gpo4Id",x.id);row->setAttribute("gpo5Id",y.id);
                row->setAttribute("gpo4Family",x.family);row->setAttribute("gpo5Family",y.family);
                row->setAttribute("status",state);row->setAttribute("gpo4Signature",x.signature);row->setAttribute("gpo5Signature",y.signature);
                row->setAttribute("gpo4WavCount",int(x.recordings.size()));row->setAttribute("gpo5WavCount",int(y.recordings.size()));
            }
            if(!found){++only4;auto* row=report.createNewChildElement("UNMATCHED");row->setAttribute("id",x.id);row->setAttribute("name",x.name);}
        }
        for(const auto& y:b)if(!matched.count(y.id)){++only5;auto* row=report.createNewChildElement("UNMATCHED");row->setAttribute("id",y.id);row->setAttribute("name",y.name);}
        report.setAttribute("gpo4Programs",int(a.size()));report.setAttribute("gpo5Programs",int(b.size()));
        report.setAttribute("identicalPairs",identical);report.setAttribute("sameWavSetPairs",sameWav);
        report.setAttribute("differentWavSetPairs",different);report.setAttribute("gpo4NoNameMatch",only4);report.setAttribute("gpo5NoNameMatch",only5);
        const auto desktop=File::getSpecialLocation(File::userDesktopDirectory);
        const auto target=desktop.getChildFile("Studio GPO4-GPO5 Comparison "+Uuid().toString()+".xml");
        nativegpo::require(!cancel.load()&&!target.exists()&&!target.isSymbolicLink()&&!target.isAChildOf(left)&&!target.isAChildOf(right),"Cannot publish comparison report safely.");
        nativegpo::require(report.writeTo(target),"Could not save comparison report.");
        message=String("Comparison complete (candidate pairs, not unique instruments). Identical: ")+String(identical)
            +" | Same WAV set, definition differs: "+String(sameWav)+" | Different WAV dependencies: "+String(different)
            +" | No same-name candidate GPO4/GPO5: "+String(only4)+"/"+String(only5)
            +"\nReport: "+target.getFullPathName()+"\nBoth libraries preserved.";
        return Result::ok();
    }catch(const std::exception& ex){return Result::fail(String::fromUTF8(ex.what()));}
}
}
