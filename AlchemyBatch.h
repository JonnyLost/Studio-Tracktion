// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AlchemyA1.h"
#include <algorithm>
#include <atomic>
#include <unistd.h>

namespace studio::obsidian::alchemyBatch {
using namespace juce;
inline constexpr int limit=2048, maxBytes=2*1024*1024;
inline File destination(){
    return File::getSpecialLocation(File::userMusicDirectory).getChildFile("Studio/Instrument Library/Alchemy Presets");
}
inline String identity(const String& value){return String::toHexString(value.hashCode64());}
inline bool safePath(File f){
    if(f==File())return false;
    for(;;){if(f.isSymbolicLink())return false;auto parent=f.getParentDirectory();if(parent==f || parent==File())return true;f=parent;}
}
inline File bank(const File& root,const File& dest){
    return dest.getChildFile(File::createLegalFileName(root.getFileName()).substring(0,64)+"-"+identity(root.getFullPathName()));
}
inline File output(const File& root,const File& source,const File& dest){
    return bank(root,dest).getChildFile(source.getRelativePathFrom(root)+".obsidian");
}
struct Progress {
    std::atomic<bool> stop{false};
    std::atomic<int> total{0},converted{0},reused{0},blocked{0},conflicts{0};
    int completed()const{return converted.load()+reused.load()+blocked.load()+conflicts.load();}
};
struct Entry { File file; String id,name,pack,category,relative; };
inline std::vector<Entry> entries(const File& dest=destination()){
    std::vector<Entry> out;
    if(!dest.isDirectory()||!safePath(dest))return out;
    for(const auto& item:RangedDirectoryIterator(dest,true,"*.obsidian",File::findFiles,File::FollowSymlinks::no)){
        if(out.size()>=16384)break;
        const auto f=item.getFile();
        if(!safePath(f)||f.getSize()>maxBytes)continue;
        const auto obj=JSON::parse(f.loadFileAsString());
        const auto batch=obj["alchemyBatch"];
        if(obj["format"].toString()!="studio.obsidian.preset"||int(batch["version"])!=1)continue;
        const auto id=obj["preset"]["id"].toString();
        const auto name=obj["preset"]["name"].toString();
        if(!id.startsWith("alchemy-a9:")||name.isEmpty()||name.length()>80)continue;
        out.push_back({f,id,name,batch["pack"].toString(),batch["category"].toString(),batch["relative"].toString()});
    }
    return out;
}
inline Result run(const File& root,const File& dest,Progress& p,String& report){
    report="Alchemy A9 batch conversion (native approximations, not exact sound matches)\n";
    if(!root.isDirectory()||!safePath(root)||!safePath(dest)||root==dest||root.isAChildOf(dest)||dest.isAChildOf(root))
        return Result::fail("Choose separate, non-symlinked preset and Studio destination folders.");
    std::vector<File> files;
    bool limited=false;
    for(const auto& entry:RangedDirectoryIterator(root,true,"*.acp",File::findFiles,File::FollowSymlinks::no)){
        if(p.stop)return Result::fail("Cancelled during discovery.");
        if(files.size()>=limit){limited=true;break;}
        files.push_back(entry.getFile());
    }
    std::sort(files.begin(),files.end(),[](const File& a,const File& b){return a.getFullPathName()<b.getFullPathName();});
    p.total=int(files.size());
    if(files.empty())return Result::fail("No ACP presets found.");
    const auto targetBank=bank(root,dest);
    if(!safePath(targetBank)||targetBank.createDirectory().failed())return Result::fail("Could not create the Studio preset folder.");
    const auto playback=alchemy::registrationFile().existsAsFile()?alchemyA1::Playback::library:alchemyA1::Playback::inventory;
    for(const auto& source:files){
        if(p.stop)break;
        const auto rel=source.getRelativePathFrom(root);
        const auto label=rel.replaceCharacters("\r\n\t","   ");
        const auto resultFile=output(root,source,dest);
        var prepared;String review;
        const auto r=safePath(source)&&source.getSize()<=maxBytes
            ?alchemyA1::translate(source.loadFileAsString(),source.getFileNameWithoutExtension(),prepared,review,playback)
            :Result::fail("Unsafe or oversized ACP.");
        if(r.failed()){++p.blocked;report<<label<<"\tBLOCKED: "<<r.getErrorMessage()<<"\n";continue;}
        if(p.stop)break;
        const auto id="alchemy-a9:"+identity(root.getFullPathName())+":"+identity(rel);
        auto meta=alchemyA1::object();
        alchemyA1::put(meta,"version",1);alchemyA1::put(meta,"sourceRoot",root.getFullPathName());
        alchemyA1::put(meta,"relative",rel);
        const auto parent=source.getParentDirectory();
        const auto pack=rel.containsChar('/')?rel.upToFirstOccurrenceOf("/",false,false):root.getFileName();
        alchemyA1::put(meta,"pack",pack);
        alchemyA1::put(meta,"category",parent==root||parent.getFileName()==pack?String("Synth Sounds"):parent.getFileName());
        alchemyA1::put(prepared,"alchemyBatch",meta);
        alchemyA1::put(prepared["preset"],"id",id);
        // A8 generates random layer IDs for interactive imports. Normalize
        // the IDs and their matching routes only for reproducible batch files.
        for(const auto& node:*prepared["preset"]["patch"]["nodes"].getArray()){
            const auto patch=node["source"];
            if(!patch.isObject())continue;
            const auto layerID=id+":"+String(int(node["id"]));
            alchemyA1::put(patch["layers"][0],"id",layerID);
            for(const auto& route:*patch["modulation"]["routes"].getArray())
                alchemyA1::put(route,"layerID",layerID);
        }

        alchemyA1::put(prepared,"dirty",false);
        const auto json=JSON::toString(prepared,true);
        if(!resultFile.isAChildOf(targetBank)||!safePath(resultFile)||json.getNumBytesAsUTF8()>maxBytes){
            ++p.conflicts;report<<label<<"\tCONFLICT: unsafe destination or oversized native preset\n";continue;
        }
        if(resultFile.exists()){
            // Only reuse an exact, canonical copy. Never replace user edits or differently translated files.
            const auto existing=resultFile.getSize()<=maxBytes?resultFile.loadFileAsString():String();
            if(existing==json){++p.reused;report<<label<<"\tREUSED\n";}
            else{++p.conflicts;report<<label<<"\tCONFLICT: existing preset differs; left unchanged\n";}
            continue;
        }
        if(resultFile.getParentDirectory().createDirectory().failed()||!safePath(resultFile)){
            ++p.conflicts;report<<label<<"\tCONFLICT: cannot create destination\n";continue;
        }
        TemporaryFile temp(resultFile);
        // Publish only a complete file and never overwrite even if another process races us.
        if(!temp.getFile().replaceWithText(json)||
           ::link(temp.getFile().getFullPathName().toRawUTF8(),resultFile.getFullPathName().toRawUTF8())!=0){
            ++p.conflicts;report<<label<<"\tCONFLICT: could not publish preset\n";continue;
        }
        ++p.converted;report<<label<<"\tCONVERTED (approximate)\n";
    }
    report<<"\nDiscovered: "<<String(p.total.load())<<" | Converted: "<<String(p.converted.load())
          <<" | Reused: "<<String(p.reused.load())<<" | Blocked: "<<String(p.blocked.load())
          <<" | Conflicts: "<<String(p.conflicts.load())<<" | Unprocessed: "<<String(p.total.load()-p.completed())<<"\n";
    if(limited)report<<"Safety limit reached; select a smaller pack folder to scan more.\n";
    if(p.stop)report<<"Cancelled. Completed presets are retained; rerun the same folder to resume.\n";
    const auto log=targetBank.getNonexistentChildFile("A9 Conversion Report",".txt",false);
    if(!log.replaceWithText(report))return Result::fail("Preset results retained, but the report could not be saved.");
    report<<"\nSaved report: "<<log.getFullPathName();
    return p.stop?Result::fail("Cancelled"):limited?Result::fail("Safety limit reached"):Result::ok();
}
}
