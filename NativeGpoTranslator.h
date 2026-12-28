// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "GarritanRecovery.h"
#include "WorldReview.h"
#include "HarpsReview.h"

namespace studio::nativegpo
{
using namespace juce;
namespace fs=std::filesystem;
struct Inputs { File installation,wavs,conversionReport,outputParent; bool gos=false; bool gosPilot=false; bool pianoEnvelopesOnly=false; };
struct Summary { File directory,report; int banks=0,programs=0,candidates=0,blocked=0,verified=0; };
inline void require(bool good,const char* message){if(!good)throw std::runtime_error(message);}
inline bool sha(const String& s){
    return s.length()==64&&s.containsOnly("0123456789abcdefABCDEF");
}
inline bool safeRelative(const sfz::Path& p){
    if(p.empty()||p.is_absolute()||p.has_root_name()||p.has_root_directory())return false;
    for(const auto& part:p)if(part==".."||part=="."||part.empty()||part.string().find(':')!=std::string::npos)return false;
    return true;
}
inline String key(const sfz::Path& p){
    const auto s=p.generic_u8string();
    return String::fromUTF8(reinterpret_cast<const char*>(s.data()),int(s.size())).toLowerCase();
}
inline File child(const File& root,const sfz::Path& p){return recovery::localFile((recovery::localPath(root)/p).lexically_normal());}
inline File canonicalDirectory(const File& root){
    require(root.isDirectory()&&!root.isSymbolicLink(),"Choose a real directory, not a symbolic link.");
    return recovery::localFile(fs::canonical(recovery::localPath(root)));
}
// Check each component, not just the leaf. Existing source trees are read-only.
inline bool safeFile(const File& root,const File& file){
    const auto rel=recovery::localPath(file).lexically_relative(recovery::localPath(root));
    if(!safeRelative(rel)||!recovery::inside(root,file))return false;
    auto p=recovery::localPath(root);
    std::error_code ec;
    for(const auto& part:rel){p/=part;const auto s=fs::symlink_status(p,ec);if(ec||fs::is_symlink(s))return false;}
    return file.existsAsFile();
}
using Index=std::map<String,File>;
inline Index indexFiles(const File& root,const std::atomic<bool>& cancelled){
    Index out;int visited=0;
    for(fs::recursive_directory_iterator it(recovery::localPath(root)),end;it!=end;++it){
        if(cancelled.load())throw std::runtime_error("Cancelled.");
        if(++visited>50000)throw std::runtime_error("Source tree exceeds 50,000 entries.");
        const auto status=it->symlink_status();
        if(fs::is_symlink(status)){it.disable_recursion_pending();continue;}
        if(!fs::is_regular_file(status))continue;
        const auto k=key(it->path().lexically_relative(recovery::localPath(root)));
        if(!out.emplace(k,recovery::localFile(it->path())).second)
            throw std::runtime_error("Case-insensitive source path collision.");
    }
    return out;
}
inline File resolve(const File& root,const Index& index,const sfz::Path& requested){
    const auto r=requested.lexically_normal().lexically_relative(recovery::localPath(root));
    if(!safeRelative(r))throw std::runtime_error("Definition path escapes approved root.");
    const auto it=index.find(key(r));
    if(it==index.end()||!safeFile(root,it->second))throw std::runtime_error("Missing or unsafe full-relative definition path.");
    return it->second;
}
struct Recording { sfz::Path output; String sourceSha,wavSha; recovery::Pcm pcm; };
using Recordings=std::map<String,Recording>;
inline Recordings readReportDocument(const var& v,bool* gpo5=nullptr){
    require(v.isObject()&&v.getProperty("operation",{}).toString()=="convert"
        &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{})),"Report is not a completed recording conversion.");
    const auto rows=v.getProperty("recordings",{});const auto* a=rows.getArray();
    require(a&&a->size()>0&&a->size()<=20000,"Invalid conversion report recording inventory.");
    if(gpo5){
        *gpo5=v.getProperty("library_profile",{}).toString()=="GPO5";
        if(*gpo5){
            const auto count=v.getProperty("verified_recordings",{});
            require(v.getProperty("receipt_schema",{}).toString()=="studio.gpo5.nl72.aggregate.v1"
                &&(count.isInt()||count.isInt64())&&int64(count)==a->size(),
                "Select the reconciled NL7.2 GPO5 conversion inventory, not an individual batch.");
        }
    }
    Recordings out;std::set<String> outputs;
    for(const auto& row:*a){
        require(row.isObject(),"Invalid recording report entry.");
        const auto str=[&](const char* k){const auto x=row.getProperty(k,{});require(x.isString(),"Missing recording report string.");return x.toString();};
        const auto integer=[&](const char* k,int64 lo,int64 hi){const auto x=row.getProperty(k,{});require(x.isInt()||x.isInt64(),"Missing recording report integer.");const auto n=int64(x);require(n>=lo&&n<=hi,"Recording report integer out of range.");return n;};
        const auto status=str("status");
        require(status=="converted"||status=="reused","Report contains incomplete/skipped recordings; finish NL1 first.");
        const auto source=sfz::path(str("source").toStdString()),output=sfz::path(str("output").toStdString());
        require(safeRelative(source)&&safeRelative(output),"Unsafe recording path in report.");
        auto expected=source;expected.replace_extension(".wav");
        require(key(expected)==key(output)&&key(output.extension())==".wav","Report output does not match source relative path.");
        Recording rec;rec.output=output;rec.sourceSha=str("source_sha256").toLowerCase();rec.wavSha=str("wav_sha256").toLowerCase();
        require(sha(rec.sourceSha)&&sha(rec.wavSha),"Invalid source/WAV SHA-256 in report.");
        rec.pcm.bits=unsigned(integer("bits",16,24));require(rec.pcm.bits==16||rec.pcm.bits==24,"Unsupported PCM depth.");
        rec.pcm.channels=unsigned(integer("channels",1,2));rec.pcm.rate=unsigned(integer("rate",8000,384000));
        rec.pcm.frames=std::uint64_t(integer("frames",1,std::numeric_limits<int>::max()-2));
        require(outputs.insert(key(output)).second&&out.emplace(key(source),std::move(rec)).second,"Duplicate recording source or output path.");
    }
    return out;
}
inline var conversionDocument(const File& file){
    require(file.existsAsFile()&&!file.isSymbolicLink()&&file.getSize()>0&&file.getSize()<=32*1024*1024,
        "Select a completed conversion JSON (maximum 32 MiB).");
    return JSON::parse(file);
}
inline Recordings readReport(const File& file,bool* gpo5=nullptr){
    return readReportDocument(conversionDocument(file),gpo5);
}
// HARPS2: only the complete, separately verified stereo PCM inventory.
inline Recordings readHarpsReport(const File& file,const var& doc,const std::atomic<bool>& cancelled,
                                   StringArray& receiptHashes){
    require(doc.getProperty("library_profile",{}).toString()=="HARPS","Choose the complete HARPS conversion JSON.");
    auto out=readReportDocument(doc);
    require(out.size()==1124,"HARPS2 requires 1124 converted recordings.");
    std::map<String,var> original;
    int depth24=0,depth16=0;
    const auto inventory=doc.getProperty("recordings",{});
    for(const auto& row:*inventory.getArray()){
        auto k=key(sfz::path(row.getProperty("source",{}).toString().toStdString()));
        const auto& rec=out.at(k);
        require(rec.pcm.rate==44100&&rec.pcm.channels==2
            &&row.getProperty("byte_order",{}).toString()=="little"
            &&row.getProperty("approval_evidence",{}).toString().isNotEmpty()
            &&((rec.pcm.bits==24&&k.endsWith("0002182c.audio"))
               ||(rec.pcm.bits==16&&k.endsWith("0002102c.audio"))),
            "HARPS stereo PCM format or approval mismatch.");
        if(rec.pcm.bits==24)++depth24;else ++depth16;
        original.emplace(k,row);
    }
    require(depth24==914&&depth16==210,"Unexpected HARPS recording depth counts.");
    const auto hash=recovery::checksum(file,cancelled);
    const auto directory=canonicalDirectory(file.getParentDirectory());
    auto files=directory.findChildFiles(File::findFiles,false,"Studio Sample Verification*.json");
    require(files.size()<=2500,"Too many HARPS verification receipts.");
    String verifiedHash;
    for(const auto& receipt:files){
        require(!cancelled.load()&&safeFile(directory,receipt),"Cancelled or unsafe HARPS receipt.");
        const auto receiptHash=recovery::checksum(receipt,cancelled);
        auto v=conversionDocument(receipt);
        require(recovery::checksum(receipt,cancelled)==receiptHash,"HARPS receipt changed during read.");
        if(!v.getProperty("conversion_report_sha256",{}).toString().equalsIgnoreCase(hash))continue;
        require(v.getProperty("operation",{}).toString()=="verify"
            &&v.getProperty("complete",{}).isBool()&&bool(v.getProperty("complete",{}))
            &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{}))
            &&v.getProperty("expected",{}).toString()=="1124"
            &&v.getProperty("verified",{}).toString()=="1124"
            &&v.getProperty("unverified",{}).toString()=="0"
            &&v.getProperty("outside_batch",{}).toString()=="0","Incomplete HARPS verification receipt.");
        auto rows=v.getProperty("recordings",{});auto* a=rows.getArray();
        require(a&&a->size()==1124,"HARPS verification inventory differs.");
        std::set<String> seen;
        for(const auto& row:*a){
            auto k=key(sfz::path(row.getProperty("source",{}).toString().toStdString()));
            auto it=original.find(k);
            require(it!=original.end()&&seen.insert(k).second&&row.getProperty("status",{}).toString()=="verified","Invalid HARPS verification entry.");
            for(auto field:{"source","output","source_sha256","wav_sha256"})
                require(row.getProperty(field,{}).toString().equalsIgnoreCase(it->second.getProperty(field,{}).toString()),"HARPS verification fingerprint mismatch.");
        }
        if(verifiedHash.isEmpty())verifiedHash=receiptHash;
    }
    require(verifiedHash.isNotEmpty(),"Keep the matching HARPS verification JSON beside the full conversion JSON.");
    receiptHashes.add(hash);receiptHashes.add(verifiedHash);
    return out;
}
// IO3: use the owner's full inventory plus separately approved individual
// conversions. Do not accept a partial batch or silently replace a good row.
inline Recordings readIoReport(const File& file,const var& main,const std::atomic<bool>& cancelled,
                               StringArray& receiptHashes,int expected=2322){
    const auto valid=[](const var& v){
        return v.isObject()&&v.getProperty("operation",{}).toString()=="convert"
            &&v.getProperty("library_profile",{}).toString()=="IO"
            &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{}));
    };
    require(valid(main),"Select the completed Instant Orchestra conversion receipt.");
    const auto inventory=main.getProperty("recordings",{});const auto* rows=inventory.getArray();
    require(rows&&rows->size()==expected,"IO3 requires the complete recording inventory (2322 for the audited bank).");
    std::map<String,var> missing,replacements;
    std::set<String> seen;
    const auto sourceKey=[](const var& row){
        require(row.isObject()&&row.getProperty("source",{}).isString(),"Invalid IO recording entry.");
        auto source=sfz::path(row.getProperty("source",{}).toString().toStdString());
        require(safeRelative(source),"Unsafe IO source path.");
        return key(source);
    };
    for(const auto& row:*rows){
        const auto k=sourceKey(row);
        require(seen.insert(k).second,"Duplicate IO inventory path.");
        const auto status=row.getProperty("status",{}).toString();
        if(status=="skipped"||status=="outside_batch")missing.emplace(k,row);
        else require(status=="converted"||status=="reused","Incomplete IO recording inventory.");
    }
    if(!missing.empty()){
        const auto directory=canonicalDirectory(file.getParentDirectory());
        auto files=directory.findChildFiles(File::findFiles,false,"Studio Sample Individual Conversion*.json");
        require(files.size()<=2500,"Too many IO individual receipts.");
        for(const auto& receipt:files){
            require(!cancelled.load(),"Cancelled.");
            require(safeFile(directory,receipt),"Unsafe IO individual receipt.");
            const auto hash=recovery::checksum(receipt,cancelled);
            const auto v=conversionDocument(receipt);
            if(!valid(v))continue;
            const auto list=v.getProperty("recordings",{});const auto* a=list.getArray();
            require(a&&a->size()==1,"Expected one recording per IO individual receipt.");
            const auto& row=a->getReference(0);
            const auto k=sourceKey(row);
            if(!missing.count(k))continue;
            require(row.getProperty("approval_scope",{}).toString()=="individual recording"
                &&row.getProperty("approval_evidence",{}).toString().isNotEmpty(),
                "IO individual receipt lacks recording-specific approval.");
            const auto& original=missing.at(k);
            for(const auto* field:{"output","source_sha256"}){
                const auto old=original.getProperty(field,{}).toString();
                if(old.isNotEmpty())require(old.equalsIgnoreCase(row.getProperty(field,{}).toString()),
                    "IO individual receipt conflicts with main inventory.");
            }
            const auto existing=replacements.find(k);
            if(existing!=replacements.end()){
                for(const auto* field:{"output","source_sha256","wav_sha256","bits","channels","rate","frames"})
                    require(existing->second.getProperty(field,{}).toString().equalsIgnoreCase(row.getProperty(field,{}).toString()),
                        "Conflicting IO individual receipts.");
            }else replacements.emplace(k,row);
            require(recovery::checksum(receipt,cancelled)==hash,"IO individual receipt changed during read.");
            receiptHashes.addIfNotAlreadyThere(hash);
        }
        require(replacements.size()==missing.size(),"IO3 needs the missing individual conversion JSON files beside the selected full conversion JSON.");
    }
    Array<var> merged;
    for(const auto& row:*rows){
        const auto it=replacements.find(sourceKey(row));
        merged.add(it==replacements.end()?row:it->second);
    }
    auto document=var(new DynamicObject());
    document.getDynamicObject()->setProperty("operation","convert");
    document.getDynamicObject()->setProperty("cancelled",false);
    document.getDynamicObject()->setProperty("recordings",var(merged));
    return readReportDocument(document);
}
// JABB2 reconciles complete batch receipts and recording-specific approvals.
inline Recordings readJabbReport(const File& file,const var& main,const std::atomic<bool>& cancelled,
                                StringArray& hashes,int expected=5707){
    const auto valid=[](const var& v){return v.isObject()&&v.getProperty("operation",{}).toString()=="convert"
        &&v.getProperty("library_profile",{}).toString()=="JABB"
        &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{}));};
    require(valid(main),"Select a completed JABB full conversion report.");
    const auto list=main.getProperty("recordings",{});const auto* rows=list.getArray();
    require(rows&&rows->size()==expected,"JABB2 requires the full 5707-recording inventory.");
    const auto root=main.getProperty("source_root",{}).toString(), dest=main.getProperty("destination_root",{}).toString();
    require(root.isNotEmpty()&&dest.isNotEmpty(),"Missing JABB batch roots.");
    const auto sourceKey=[](const var& row){
        const auto source=sfz::path(row.getProperty("source",{}).toString().toStdString());
        require(safeRelative(source),"Unsafe JABB recording path.");return key(source);
    };
    std::map<String,var> inventory,ready;
    for(const auto& row:*rows)require(inventory.emplace(sourceKey(row),row).second,"Duplicate JABB inventory path.");
    auto accept=[&](var row,bool individual){
        auto k=sourceKey(row);
        if(individual){
            require(row.getProperty("approval_scope",{}).toString()=="individual recording"
                &&row.getProperty("approval_evidence",{}).toString().isNotEmpty(),"Missing JABB individual approval.");
            // Seven reviewed short clicks were converted with Basses as source root.
            for(int n:{4,25,29,30,34,37,43}){
                const auto name=String("bsclick ")+String(n)+"_0001102c.audio";
                if(k==name&&inventory.count("basses/"+name)){
                    auto output=row.getProperty("output",{}).toString();
                    require(output.equalsIgnoreCase(String("bsclick ")+String(n)+"_0001102c.wav"),"Unexpected short-click output path.");
                    row=row.clone();
                    row.getDynamicObject()->setProperty("source","Basses/"+row.getProperty("source",{}).toString());
                    row.getDynamicObject()->setProperty("output","Basses/"+output);
                    k=sourceKey(row);break;
                }
            }
        }
        require(inventory.count(k)!=0,"JABB receipt source absent from inventory.");
        require(inventory.at(k).getProperty("output",{}).toString().equalsIgnoreCase(row.getProperty("output",{}).toString()),"JABB output differs from inventory.");
        const auto status=row.getProperty("status",{}).toString();
        if(!individual&&(status=="outside_batch"||status=="skipped"))return;
        require(status=="converted"||status=="reused","Incomplete JABB recording receipt.");
        const bool stereo=k.endsWith("0002102c.audio");
        require(stereo||k.endsWith("0001102c.audio"),"Unknown JABB family.");
        require(row.getProperty("bits",{}).toString()=="16"&&row.getProperty("channels",{}).toString()==(stereo?"2":"1")
            &&row.getProperty("rate",{}).toString()=="44100"&&row.getProperty("byte_order",{}).toString()=="little","JABB layout differs from audited family.");
        auto [it,inserted]=ready.emplace(k,row);
        if(!inserted)for(const auto* field:{"output","source_sha256","wav_sha256","bits","channels","rate","frames","byte_order"})
            require(it->second.getProperty(field,{}).toString().equalsIgnoreCase(row.getProperty(field,{}).toString()),"Conflicting JABB receipts.");
    };
    for(const auto& row:*rows)accept(row,false);
    const auto directory=canonicalDirectory(file.getParentDirectory());
    auto files=directory.findChildFiles(File::findFiles,false,"Studio Sample*Conversion*.json");
    require(files.size()<=2500,"Too many JABB receipts.");
    for(const auto& receipt:files){
        // Directory enumeration uses a canonical root; the selected path may
        // use macOS /var rather than /private/var or a differently spelled parent.
        if(receipt==directory.getChildFile(file.getFileName()))continue;
        require(!cancelled.load(),"Cancelled.");
        require(safeFile(directory,receipt),"Unsafe JABB receipt.");
        const auto hash=recovery::checksum(receipt,cancelled);
        const auto v=conversionDocument(receipt);if(!valid(v))continue;
        const auto a=v.getProperty("recordings",{});const auto* batch=a.getArray();
        require(batch!=nullptr,"Invalid JABB receipt.");
        if(receipt.getFileName().startsWith("Studio Sample Individual Conversion")){
            require(batch->size()==1,"Expected one JABB individual recording.");accept(batch->getReference(0),true);
        }else{
            require(batch->size()==expected&&v.getProperty("source_root",{}).toString()==root
                &&v.getProperty("destination_root",{}).toString()==dest,"JABB batch inventory or roots differ.");
            std::set<String> seen;
            for(const auto& row:*batch){require(seen.insert(sourceKey(row)).second,"Duplicate JABB batch recording.");accept(row,false);}
        }
        require(recovery::checksum(receipt,cancelled)==hash,"JABB receipt changed during read.");
        hashes.addIfNotAlreadyThere(hash);
    }
    require(ready.size()==inventory.size(),"JABB2 requires both full conversion batches and every missing individual receipt beside the selected JSON.");
    Array<var> merged;for(const auto& [k,row]:ready)merged.add(row);
    auto document=var(new DynamicObject());document.getDynamicObject()->setProperty("operation","convert");
    document.getDynamicObject()->setProperty("cancelled",false);document.getDynamicObject()->setProperty("recordings",var(merged));
    return readReportDocument(document);
}
// COMB2: merge only locally verified complete inventory batches. Verification
// fingerprints bind the conversion bytes, and each verified row binds both
// sample hashes. Actual WAV bytes are checked again by verifyRecording.
inline Recordings readCombReport(const File& file,const var& main,const std::atomic<bool>& cancelled,
                                StringArray& hashes,int expected=2575){
    const auto valid=[](const var& v){return v.isObject()&&v.getProperty("operation",{}).toString()=="convert"
        &&v.getProperty("library_profile",{}).toString()=="COMB"
        &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{}));};
    require(valid(main),"Select a completed COMB conversion report.");
    const auto root=main.getProperty("source_root",{}).toString(),dest=main.getProperty("destination_root",{}).toString();
    require(root.isNotEmpty()&&dest.isNotEmpty(),"Missing COMB batch roots.");
    const auto sourceKey=[](const var& row){
        auto source=sfz::path(row.getProperty("source",{}).toString().toStdString());
        require(safeRelative(source),"Unsafe COMB source path.");return key(source);
    };
    const auto inventory=[&](const var& doc){
        const auto rows=doc.getProperty("recordings",{});const auto* list=rows.getArray();
        require(list&&list->size()==expected,"COMB2 requires the full recording inventory.");
        std::map<String,var> map;
        for(const auto& row:*list)require(map.emplace(sourceKey(row),row).second,"Duplicate COMB recording.");
        return map;
    };
    const auto original=inventory(main);
    const auto directory=canonicalDirectory(file.getParentDirectory());
    const auto selected=directory.getChildFile(file.getFileName());
    const auto selectedHash=recovery::checksum(selected,cancelled);
    std::map<String,std::pair<File,var>> batches,checks;
    batches.emplace(selectedHash,std::make_pair(selected,main));
    auto files=directory.findChildFiles(File::findFiles,false,"Studio Sample*.json");
    require(files.size()<=2500,"Too many COMB receipts.");
    for(const auto& receipt:files){
        if(receipt==selected)continue;
        require(!cancelled.load()&&safeFile(directory,receipt),"Cancelled or unsafe COMB receipt.");
        if(!receipt.getFileName().startsWith("Studio Sample Conversion")
           &&!receipt.getFileName().startsWith("Studio Sample Verification"))continue;
        const auto hash=recovery::checksum(receipt,cancelled);const auto v=conversionDocument(receipt);
        require(recovery::checksum(receipt,cancelled)==hash,"COMB receipt changed during read.");
        if(valid(v)&&v.getProperty("source_root",{}).toString()==root&&v.getProperty("destination_root",{}).toString()==dest)
            batches.emplace(hash,std::make_pair(receipt,v));
        else if(v.getProperty("operation",{}).toString()=="verify"
            &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{})))
            checks.emplace(hash,std::make_pair(receipt,v));
    }
    std::map<String,var> ready;
    bool selectedVerified=false;
    for(const auto& [checkHash,check]:checks){
        const auto& verify=check.second;
        const auto fingerprint=verify.getProperty("conversion_report_sha256",{}).toString();
        const auto found=batches.find(fingerprint);
        if(found==batches.end())continue;
        const auto& conversion=found->second;
        const auto batch=inventory(conversion.second),review=inventory(verify);
        require(batch.size()==original.size(),"COMB batch inventory differs.");
        int verified=0;
        for(const auto& [k,row]:batch){
            const auto old=original.find(k),vr=review.find(k);
            require(old!=original.end()&&vr!=review.end()
                &&old->second.getProperty("output",{}).toString().equalsIgnoreCase(row.getProperty("output",{}).toString()),
                "COMB inventory differs across reports.");
            const auto status=row.getProperty("status",{}).toString();
            const auto& evidence=vr->second;
            if(status=="outside_batch"){
                require(evidence.getProperty("status",{}).toString()=="outside_batch","COMB outside-batch verification mismatch.");
                continue;
            }
            require((status=="converted"||status=="reused")&&evidence.getProperty("status",{}).toString()=="verified",
                "COMB batch contains an unverified recording.");
            const bool stereo=k.endsWith("0002102c.audio");
            require(stereo||k.endsWith("0001102c.audio"),"Unknown COMB family.");
            require(row.getProperty("bits",{}).toString()=="16"&&row.getProperty("channels",{}).toString()==(stereo?"2":"1")
                &&row.getProperty("rate",{}).toString()=="44100"&&row.getProperty("byte_order",{}).toString()=="little"
                &&row.getProperty("approval_evidence",{}).toString().isNotEmpty(),"COMB recording layout or approval differs.");
            for(const auto* field:{"output","source_sha256","wav_sha256"})
                require(row.getProperty(field,{}).toString().equalsIgnoreCase(evidence.getProperty(field,{}).toString()),
                    "COMB conversion/verification fingerprint mismatch.");
            const auto [it,inserted]=ready.emplace(k,row);
            if(!inserted)for(const auto* field:{"output","source_sha256","wav_sha256","bits","channels","rate","frames","byte_order"})
                require(it->second.getProperty(field,{}).toString().equalsIgnoreCase(row.getProperty(field,{}).toString()),
                    "Conflicting COMB verified receipts.");
            ++verified;
        }
        require(verify.getProperty("verified",{}).toString()==String(verified)&&verified>0
            &&verify.getProperty("unverified",{}).toString()=="0","COMB verification totals differ.");
        require(recovery::checksum(conversion.first,cancelled)==fingerprint
            &&recovery::checksum(check.first,cancelled)==checkHash,"COMB receipt changed during reconciliation.");
        hashes.addIfNotAlreadyThere(fingerprint);hashes.addIfNotAlreadyThere(checkHash);
        if(fingerprint==selectedHash)selectedVerified=true;
    }
    require(selectedVerified&&ready.size()==original.size(),"COMB2 requires both conversion reports and their matching verification reports together.");
    Array<var> merged;for(const auto& [k,row]:ready)merged.add(row);
    auto doc=var(new DynamicObject());doc.getDynamicObject()->setProperty("operation","convert");
    doc.getDynamicObject()->setProperty("cancelled",false);doc.getDynamicObject()->setProperty("recordings",var(merged));
    return readReportDocument(doc);
}

// WORLD2 reconciles the owner's full inventory, verified exception batch and
// five individually approved recordings. Only the documented 4-byte source
// is allowed to remain missing. No synthetic or substituted audio.
inline Recordings readWorldReport(const File& file,const var& main,const std::atomic<bool>& cancelled,
                                 StringArray& hashes){
    const auto valid=[](const var& v){return v.isObject()&&v.getProperty("operation",{}).toString()=="convert"
        &&v.getProperty("library_profile",{}).toString()=="WORLD"
        &&v.getProperty("cancelled",{}).isBool()&&!bool(v.getProperty("cancelled",{}));};
    const auto sourceKey=[](const var& row){
        auto p=sfz::path(row.getProperty("source",{}).toString().toStdString());
        require(safeRelative(p),"Unsafe WORLD source path.");return key(p);
    };
    const auto inventory=[&](const var& doc,int count){
        const auto rows=doc.getProperty("recordings",{});const auto* a=rows.getArray();
        require(a&&a->size()==count,"Wrong WORLD recording inventory size.");
        std::map<String,var> out;
        for(const auto& row:*a)require(out.emplace(sourceKey(row),row).second,"Duplicate WORLD recording.");
        return out;
    };
    require(valid(main),"Choose the full WORLD conversion JSON.");
    const auto root=main.getProperty("source_root",{}).toString(),dest=main.getProperty("destination_root",{}).toString();
    require(root.isNotEmpty()&&dest.isNotEmpty(),"WORLD conversion roots missing.");
    const auto original=inventory(main,5947);
    const auto directory=canonicalDirectory(file.getParentDirectory());
    const auto selectedHash=recovery::checksum(file,cancelled);
    std::map<String,var> checks,batches,individuals;
    auto files=directory.findChildFiles(File::findFiles,false,"Studio Sample*.json");
    require(files.size()<=2500,"Too many WORLD receipts.");
    for(const auto& receipt:files){
        if(receipt==file)continue;
        if(!receipt.getFileName().startsWith("Studio Sample Conversion")
           &&!receipt.getFileName().startsWith("Studio Sample Verification")
           &&!receipt.getFileName().startsWith("Studio Sample Individual Conversion"))continue;
        require(!cancelled.load()&&safeFile(directory,receipt),"Cancelled or unsafe WORLD receipt.");
        const auto hash=recovery::checksum(receipt,cancelled);const auto v=conversionDocument(receipt);
        require(recovery::checksum(receipt,cancelled)==hash,"WORLD receipt changed during read.");
        if(v.getProperty("operation",{}).toString()=="verify"&&v.getProperty("cancelled",{}).isBool()
            &&!bool(v.getProperty("cancelled",{})))checks.emplace(hash,v);
        if(!valid(v))continue;
        if(v.getProperty("report_type",{}).toString()=="World percussion exception batch"
            &&v.getProperty("source_root",{}).toString()==root&&v.getProperty("destination_root",{}).toString()==dest)
            batches.emplace(hash,v);
        if(receipt.getFileName().startsWith("Studio Sample Individual Conversion"))individuals.emplace(hash,v);
    }
    std::map<String,var> ready;
    std::set<String> skipped;
    const auto add=[&](const String& k,const var& row){
        const bool stereo=k.endsWith("0002102c.audio");
        require(stereo||k.endsWith("0001102c.audio"),"Unknown WORLD sample family.");
        require(row.getProperty("bits",{}).toString()=="16"&&row.getProperty("channels",{}).toString()==(stereo?"2":"1")
            &&row.getProperty("rate",{}).toString()=="44100"&&row.getProperty("byte_order",{}).toString()=="little"
            &&row.getProperty("approval_evidence",{}).toString().isNotEmpty(),"WORLD recording layout or approval mismatch.");
        const auto status=row.getProperty("status",{}).toString();
        require(status=="converted"||status=="reused","WORLD recording was not converted.");
        require(ready.emplace(k,row).second,"Overlapping WORLD receipts.");
    };
    const auto verify=[&](const String& hash,const std::map<String,var>& conversion,int good,int bad){
        for(const auto& [checkHash,doc]:checks){
            if(doc.getProperty("conversion_report_sha256",{}).toString()!=hash)continue;
            const auto rows=doc.getProperty("recordings",{});const auto* a=rows.getArray();
            require(a&&a->size()==good+bad&&doc.getProperty("verified",{}).toString()==String(good)
                &&doc.getProperty("unverified",{}).toString()==String(bad)
                &&doc.getProperty("expected",{}).toString()==String(good+bad)
                &&doc.getProperty("outside_batch",{}).toString()=="0","WORLD verification totals differ.");
            std::set<String> seen;int failures=0;
            for(const auto& row:*a){
                if(row.getProperty("status",{}).toString()=="unverified"){++failures;continue;}
                require(row.getProperty("status",{}).toString()=="verified","Unexpected WORLD verification status.");
                const auto k=sourceKey(row);const auto it=conversion.find(k);
                require(it!=conversion.end()&&seen.insert(k).second,"Unexpected or duplicate WORLD verified recording.");
                require(it->second.getProperty("status",{}).toString()=="converted"||it->second.getProperty("status",{}).toString()=="reused","WORLD verification matched a skipped row.");
                for(const auto* field:{"output","source_sha256","wav_sha256"})
                    require(row.getProperty(field,{}).toString().equalsIgnoreCase(it->second.getProperty(field,{}).toString()),"WORLD verification fingerprint mismatch.");
            }
            require(int(seen.size())==good&&failures==bad,"WORLD verified inventory differs.");
            hashes.addIfNotAlreadyThere(hash);hashes.addIfNotAlreadyThere(checkHash);
            return true;
        }
        return false;
    };
    require(verify(selectedHash,original,5914,33),"Missing matching full WORLD verification JSON.");
    for(const auto& [k,row]:original){
        if(row.getProperty("status",{}).toString()=="skipped")skipped.insert(k);
        else add(k,row);
    }
    require(ready.size()==5914&&skipped.size()==33,"Unexpected WORLD main conversion totals.");
    bool batchFound=false;
    for(const auto& [hash,doc]:batches){
        const auto rows=inventory(doc,27);
        if(!verify(hash,rows,27,0))continue;
        require(!batchFound,"Conflicting WORLD exception batches.");
        for(const auto& [k,row]:rows){
            require(skipped.count(k)&&k.startsWith("percussion/")&&k.endsWith("0002102c.audio")
                &&row.getProperty("approval_scope",{}).toString()=="World percussion exception batch","Unexpected WORLD exception recording.");
            add(k,row);
        }
        batchFound=true;
    }
    require(batchFound,"Missing verified WORLD percussion exception batch.");
    const std::set<String> wanted={"percussion/egg shaker shake 1_0001102c.audio","percussion/egg shaker1_0001102c.audio",
        "percussion/egg shaker4_0001102c.audio","percussion/maraccashimultishake1_0001102c.audio","percussion/maraccashishake1_0001102c.audio"};
    for(const auto& [hash,doc]:individuals){
        auto rows=inventory(doc,1);
        const auto& [k,row]=*rows.begin();
        if(!wanted.count(k))continue;
        require(skipped.count(k)&&row.getProperty("approval_scope",{}).toString()=="individual recording","Unexpected WORLD individual recording.");
        add(k,row);hashes.addIfNotAlreadyThere(hash);
    }
    for(const auto& k:wanted)require(ready.count(k)!=0,"Missing WORLD individual conversion receipt.");
    require(ready.size()==5946&&original.count("percussion/207 tbtnbowl_0002102c.audio")
        &&!ready.count("percussion/207 tbtnbowl_0002102c.audio"),"WORLD inventory does not reconcile to the single documented missing recording.");
    Array<var> merged;for(const auto& [k,row]:ready)merged.add(row);
    auto doc=var(new DynamicObject());doc.getDynamicObject()->setProperty("operation","convert");
    doc.getDynamicObject()->setProperty("cancelled",false);doc.getDynamicObject()->setProperty("recordings",var(merged));
    return readReportDocument(doc);
}

struct Verified { File file; int64 bytes=0; Time time; };
inline Verified verifyRecording(const File& root,const Recording& rec,const std::atomic<bool>& cancelled){
    const auto file=child(root,rec.output);
    require(safeFile(root,file),"Missing or unsafe converted WAV path.");
    const auto bytes=file.getSize();const auto time=file.getLastModificationTime();
    std::ifstream stream(recovery::localPath(file),std::ios::binary);
    const auto pcm=recovery::inspect(stream,std::uint64_t(bytes));
    require(pcm.bits==rec.pcm.bits&&pcm.channels==rec.pcm.channels&&pcm.rate==rec.pcm.rate&&pcm.frames==rec.pcm.frames,"WAV format or length differs from conversion report.");
    require(recovery::checksum(file,cancelled)==rec.wavSha,"Converted WAV SHA-256 mismatch.");
    require(file.getSize()==bytes&&file.getLastModificationTime()==time,"WAV changed during verification.");
    return {file,bytes,time};
}
// Review-only repair for an inspected mapping whose active region contains
// a comment before its final two authored opcodes. Do not generalize to
// arbitrary missing samples, change other regions or weaken polyphony rules.
// Caller must verify the exact bank, entry, dependency and receipt evidence.
inline Result restoreReviewedChoirRegion(sfz::Document& document,const sfz::Path& definition,
                                          const sfz::Path& expectedRecording,const std::string& sample,
                                          int root,int loopStart,int loopEnd,int polyphony)
{
    std::vector<sfz::Opcodes*> targets;
    std::set<std::pair<int,int>> gates;
    for(auto& region:document.regions){
        auto& o=region.ops;
        if(!sfz::get(o,"sample").empty())continue;
        // Parser expands key= into three inherited fields during assignment.
        const auto note=sfz::note(sfz::get(o,"pitch_keycenter"));
        const auto loKey=sfz::note(sfz::get(o,"lokey"));
        const auto hiKey=sfz::note(sfz::get(o,"hikey"));
        const auto start=sfz::integer(sfz::get(o,"loop_start"));
        const auto voices=sfz::integer(sfz::get(o,"polyphony"));
        const auto low=sfz::integer(sfz::get(o,"locc64"));
        const auto high=sfz::integer(sfz::get(o,"hicc64"));
        if(!note||*note!=root||!loKey||*loKey!=root||!hiKey||*hiKey!=root
            ||!start||*start!=loopStart||o.count("loop_end")
            ||sfz::get(o,"loop_mode")!="loop_continuous"
            ||sfz::get(o,"trigger","attack")!="attack"||sfz::get(o,"group","0")!="0"
            ||!voices||*voices!=polyphony||!low||!high
            ||!((*low==0&&*high==64)||(*low==65&&*high==127))
            ||!gates.emplace(*low,*high).second)
            return Result::fail("NL7.4.6 unexpected sampleless choir region; no repair applied.");
        auto proposed=o;proposed["sample"]=sample;
        if(key(sfz::samplePath(definition,proposed))!=key(expectedRecording.lexically_normal()))
            return Result::fail("NL7.4.6 choir recording path differs from inspected mapping.");
        targets.push_back(&o);
    }
    if(targets.size()!=2||gates.size()!=2||loopEnd<=loopStart)
        return Result::fail("NL7.4.6 expected exactly two complementary choir regions; no repair applied.");
    for(auto* o:targets){
        (*o)["sample"]=sample;
        (*o)["loop_end"]=std::to_string(loopEnd);
    }
    return Result::ok();
}
// Attack-only concert piano review adaptation. The two inspected definitions
// have nine velocity layers, one attack event per key/layer, the same five
// point amplitude envelope shape and fixed GUI defaults. Retain every
// sample, velocity range, key, loop and authored release duration.
// Do not use on the Concert D release engine or arbitrary SFZ patches.
inline Result prepareReviewedPiano(sfz::Document& d,int expectedRegions)
{
    try{
        require(int(d.regions.size())==expectedRegions,"Unexpected piano region inventory.");
        require(d.curves.count(8)&&!d.ambiguousCurves.count(8)&&d.curves.count(9)&&!d.ambiguousCurves.count(9),"Missing or conflicting piano curves.");
        auto curve=d.curves.at(8);
        std::map<int,double> points;
        for(auto& [k,v]:curve){
            if(k=="curve_index")continue;
            const auto index=k.starts_with("v")?sfz::integer(std::string_view(k).substr(1)):std::nullopt;
            const auto db=sfz::number(v);
            require(index&&*index>=0&&*index<=127&&db&&*db>=-60&&*db<=0&&points.emplace(*index,*db).second,"Invalid piano velocity curve.");
            v=std::to_string(*db/60.);
        }
        require(points.size()>=2&&points.count(0)&&points.count(127)&&points.at(127)==0,"Piano velocity curve endpoints differ.");
        const auto& dynamic=d.curves.at(9);
        const auto near=[](const std::optional<double>& v,double expected){
            return v&&std::abs(*v-expected)<=1e-9;
        };
        require(dynamic.size()==3&&near(sfz::number(sfz::get(dynamic,"v000")),.67)
            &&near(sfz::number(sfz::get(dynamic,"v127")),1.33),"Unexpected dynamic range curve.");
        auto regions=d.regions; // All or nothing; never mutate a partially validated document.
        std::set<std::tuple<int,int,int>> coverage;
        for(auto& region:regions){
            auto& o=region.ops;
            const auto exact=[&](const char* k,const char* v){
                require(sfz::get(o,k)==v,"Unexpected authored piano policy.");
            };
            const auto numeric=[&](const char* k,double lo,double hi){
                const auto value=sfz::number(sfz::get(o,k));
                if(!value||*value<lo-1e-9||*value>hi+1e-9)
                    throw std::runtime_error(std::string("Missing or invalid authored piano envelope: ")+k+"="+sfz::get(o,k));
                return *value;
            };
            exact("trigger","attack");exact("group","0");exact("off_mode","fast");
            exact("note_polyphony","3");exact("note_selfmask","on");exact("sustain_lo","64");
            exact("amp_veltrack","0");exact("hint_max_speed","1.5");
            require(numeric("global_volume",0,0)==0,"Unexpected piano global gain.");
            exact("var01_mod","mult");exact("var01_volume","1");
            exact("var01_curvecc131","8");exact("var01_oncc131","1");
            exact("var01_curvecc259","9");exact("var01_oncc259","1");
            require(numeric("set_cc258",63.5,63.5)==63.5&&numeric("set_cc259",63.5,63.5)==63.5,"Unexpected piano GUI defaults.");
            exact("eg01_ampeg","100");exact("eg01_sustain","3");
            numeric("eg01_level0",0,0);numeric("eg01_time0",0,0);numeric("eg01_shape0",0,0);
            numeric("eg01_level1",1,1);numeric("eg01_time1",.002,.002);numeric("eg01_shape1",0,0);
            numeric("eg01_level2",1,1);numeric("eg01_shape2",0,0);
            numeric("eg01_level4",0,0);numeric("eg01_shape3",-11,-11);
            exact("eg01_time4_curvecc258","1");
            const auto level=numeric("eg01_level3",0,1);
            require(level==0||level==1,"Unsupported piano sustain level.");
            const auto hold=numeric("eg01_time2",0,10);
            const auto decay=numeric("eg01_time3",0,150);
            const auto mode=sfz::get(o,"loop_mode");
            require(mode=="loop_continuous"||mode=="one_shot"||mode=="no_loop","Unexpected piano sample loop mode.");
            double release=.001, releaseShape=0, crossfadeDepth=0;
            if(o.count("eg01_time4")){
                release=numeric("eg01_time4",0,4);
                crossfadeDepth=numeric("eg01_time4_oncc258",0,2);releaseShape=numeric("eg01_shape4",-25,0);
            }else require(mode=="one_shot"&&!o.count("eg01_time4_oncc258")&&!o.count("eg01_shape4"),"Missing piano release envelope.");
            const auto lo=sfz::note(sfz::get(o,"lokey")),hi=sfz::note(sfz::get(o,"hikey"));
            const auto vl=sfz::integer(sfz::get(o,"lovel")),vh=sfz::integer(sfz::get(o,"hivel"));
            require(lo&&hi&&*lo==*hi&&*lo>=21&&*lo<=108&&vl&&vh&&*vl>=2&&*vh<=127&&*vl<=*vh
                &&coverage.emplace(*lo,*vl,*vh).second&&!sfz::get(o,"sample").empty(),"Unexpected piano key/velocity coverage.");
            require(!o.count("volume_oncc131")&&!o.count("ampeg_attack")&&!o.count("ampeg_release")
                &&!o.count("ampeg_attack_shape")&&!o.count("ampeg_decay_shape")&&!o.count("ampeg_release_shape")
                &&!o.count("studio_piano_xfade")&&!o.count("studio_piano_tail"),
                "Conflicting piano native mapping.");
            // Only the exact inspected opcode family can be removed. Unknown
            // variants fail closed rather than silently changing behavior.
            static const std::set<std::string> mapped{
                "note_selfmask","sustain_lo","hint_max_speed","global_volume","var01_mod","var01_volume",
                "var01_curvecc131","var01_oncc131","var01_curvecc259","var01_oncc259","set_cc258","set_cc259",
                "eg01_ampeg","eg01_sustain","eg01_level0","eg01_time0","eg01_shape0","eg01_level1","eg01_time1","eg01_shape1",
                "eg01_level2","eg01_time2","eg01_shape2","eg01_level3","eg01_time3","eg01_shape3",
                "eg01_level4","eg01_time4","eg01_time4_curvecc258","eg01_time4_oncc258","eg01_shape4"};
            for(const auto& [k,v]:o)
                require(!(k.starts_with("eg01_")||k.starts_with("var01_"))||mapped.count(k),"Unsupported piano envelope/variable opcode.");
            for(const auto& k:mapped)o.erase(k);
            o["volume_oncc131"]="60";o["volume_curvecc131"]="8";
            o["ampeg_attack"]="0.002";o["ampeg_hold"]=std::to_string(hold);
            o["ampeg_decay"]=std::to_string(decay);
            o["ampeg_decay_shape"]="-11";
            o["ampeg_release_shape"]=std::to_string(releaseShape);
            o["studio_piano_xfade"]=std::to_string(crossfadeDepth);
            o["ampeg_sustain"]=level==0?"0":"100";
            o["ampeg_release"]=std::to_string(release);
            o["polyphony"]="128";
        }
        // Verify each of the 88 keys has the authored contiguous 2..127
        // velocity coverage; 1 is intentionally not invented.
        for(int note=21;note<=108;++note){
            int next=2,layers=0;
            for(const auto& [k,lo,hi]:coverage)if(k==note){
                require(lo==next,"Piano velocity gap or overlap.");next=hi+1;++layers;
            }
            require(next==128&&layers==expectedRegions/88,"Unexpected piano velocity layer count.");
        }
        d.regions=std::move(regions);d.curves[8]=std::move(curve);
        d.warnings.insert("NL7.4.7 review: source dB velocity curve mapped to native strike-velocity modulation. Release Crossfade and Dynamic Range start at the authored midpoint.");
        d.warnings.insert("P1.1 piano review: retained original attack, hold, decay, sustain and release timing and signed stage shapes. Studio uses its native signed power curve; verify ARIA response. Source voice quota and native restrike retained.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
}
// Concert D: retain both complete strike cohorts and every authored
// release mapping. The original virtual controls are evaluated at their
// exact source defaults, not exposed as fabricated MIDI controller IDs.
inline Result prepareReviewedConcertD(sfz::Document& d,int layers=9)
{
    try{
        require(layers>0&&layers<=9&&int(d.regions.size())==(176+71)*layers,"Unexpected Concert D region inventory.");
        require(d.curves.count(10)&&!d.ambiguousCurves.count(10),"Missing Concert D release decay control curve.");
        const auto& curve=d.curves.at(10);
        const auto near=[](const std::optional<double>& v,double x){return v&&std::abs(*v-x)<1e-9;};
        require(near(sfz::number(sfz::get(curve,"v040")),2.7)&&near(sfz::number(sfz::get(curve,"v060")),4.4),"Unexpected Concert D release decay defaults.");
        const double releaseDecayTime=.01+2.7+(44.-40.)/20.*(4.4-2.7);
        auto up=d,down=d;up.regions.clear();down.regions.clear();
        std::vector<sfz::Region> tails;
        std::set<std::tuple<int,int,int>> coverage;
        for(auto region:d.regions){
            auto& o=region.ops;
            const auto exact=[&](const char* k,const char* v){require(sfz::get(o,k)==v,"Unexpected Concert D policy.");};
            const auto n=[&](const char* k,double lo,double hi){
                auto v=sfz::number(sfz::get(o,k));
                if(!v||*v<lo-1e-9||*v>hi+1e-9)throw std::runtime_error(std::string("Invalid Concert D opcode ")+k+"="+sfz::get(o,k));
                return *v;
            };
            exact("set_cc256","127");exact("set_cc257","44");exact("set_cc258","63.5");exact("set_cc259","63.5");
            // These are control labels/defaults; review uses the original
            // defaults. Preserve the MIDI CC64 gating on attack regions.
            for(const auto* k:{"set_cc256","set_cc257","label_cc256","label_cc257","label_cc258","label_cc259"})o.erase(k);
            if(sfz::get(o,"trigger")=="attack"){
                if(sfz::get(o,"locc64")=="0"&&sfz::get(o,"hicc64")=="63")up.regions.push_back(std::move(region));
                else if(sfz::get(o,"locc64")=="64"&&sfz::get(o,"hicc64")=="127")down.regions.push_back(std::move(region));
                else throw std::runtime_error("Unexpected Concert D attack pedal gate.");
                continue;
            }
            exact("trigger","release");exact("group","1");exact("note_polyphony","1");exact("note_selfmask","off");
            exact("hint_load_method","1");
            exact("off_mode","time");n("off_time",1.4,1.4);n("off_shape",2.7,2.7);
            exact("loop_mode","no_loop");exact("locc256","1");exact("hicc256","127");
            exact("volume_oncc256","-15");exact("volume_curvecc256","2");
            exact("amp_veltrack","0");exact("sustain_lo","64");n("global_volume",0,0);
            exact("var01_mod","mult");exact("var01_volume","1");
            exact("var01_curvecc131","8");exact("var01_oncc131","1");
            exact("var01_curvecc259","9");exact("var01_oncc259","1");
            exact("eg06_ampeg","100");exact("eg06_sustain","2");
            n("eg06_time0",0,0);n("eg06_level0",0,0);n("eg06_shape0",0,0);
            n("eg06_level1",1,1);n("eg06_shape1",0,0);n("eg06_level2",0,0);
            n("eg06_shape2",-11,-11);n("eg06_time2",.01,.01);
            exact("eg06_time1_curvecc258","1");exact("eg06_time2_curvecc257","10");exact("eg06_time2_oncc257","1");
            const double attack=n("eg06_time1",.001,1);
            const double crossfadeDepth=n("eg06_time1_oncc258",0,1);
            require(!o.count("studio_piano_xfade")&&!o.count("studio_piano_tail"),"Conflicting Concert D native control mapping.");
            n("rt_decay1",0,200);n("rt_decay2",0,200);n("rt_decay3",0,200);
            n("rt_decay1_time",0,200);n("rt_decay2_time",0,200);
            const auto lo=sfz::note(sfz::get(o,"lokey")),hi=sfz::note(sfz::get(o,"hikey"));
            const auto vl=sfz::integer(sfz::get(o,"lovel")),vh=sfz::integer(sfz::get(o,"hivel"));
            require(lo&&hi&&*lo==*hi&&*lo>=21&&*lo<=91&&vl&&vh&&*vl>=2&&*vh<=127&&*vl<=*vh
                &&coverage.emplace(*lo,*vl,*vh).second&&!sfz::get(o,"sample").empty(),"Unexpected Concert D release coverage.");
            static const std::set<std::string> mapped{"note_selfmask","sustain_lo","hint_max_speed","global_volume",
                "var01_mod","var01_volume","var01_curvecc131","var01_oncc131","var01_curvecc259","var01_oncc259",
                "set_cc258","set_cc259","volume_oncc256","volume_curvecc256","locc256","hicc256","off_mode","off_time","off_shape",
                "eg06_ampeg","eg06_sustain","eg06_time0","eg06_level0","eg06_shape0","eg06_level1","eg06_shape1","eg06_level2",
                "eg06_shape2","eg06_time2","eg06_time1","eg06_time1_curvecc258","eg06_time1_oncc258",
                "eg06_time2_curvecc257","eg06_time2_oncc257"};
            for(const auto& [k,v]:o)require(!(k.starts_with("eg")||k.starts_with("var01_"))||mapped.count(k),"Unsupported Concert D release envelope opcode.");
            for(const auto& k:mapped)o.erase(k);
            // No off_by relationship exists. Keep source group 1 for
            // one-release-per-note quota. Native release samples are one-shots.
            o["volume_oncc131"]="60";o["volume_curvecc131"]="8";
            o["ampeg_attack"]=std::to_string(attack);
            o["ampeg_decay"]=std::to_string(releaseDecayTime);
            o["ampeg_decay_shape"]="-11";
            o["studio_piano_xfade"]=std::to_string(crossfadeDepth);
            o["studio_piano_tail"]="1";
            o["ampeg_sustain"]="0";o["ampeg_release"]="0.005";
            tails.push_back(std::move(region));
        }
        for(int note=21;note<=91;++note){
            int next=2,count=0;
            for(const auto& [k,lo,hi]:coverage)if(k==note){require(lo==next,"Concert D release velocity gap or overlap.");next=hi+1;++count;}
            require(next==128&&count==layers,"Concert D release velocity coverage differs.");
        }
        auto result=prepareReviewedPiano(up,88*layers);if(result.failed())return result;
        result=prepareReviewedPiano(down,88*layers);if(result.failed())return result;
        require(int(tails.size())==71*layers,"Concert D release inventory differs.");
        d.regions=std::move(up.regions);
        d.regions.insert(d.regions.end(),std::make_move_iterator(down.regions.begin()),std::make_move_iterator(down.regions.end()));
        d.regions.insert(d.regions.end(),std::make_move_iterator(tails.begin()),std::make_move_iterator(tails.end()));
        d.curves[8]=std::move(up.curves[8]);
        d.warnings.insert(up.warnings.begin(),up.warnings.end());
        d.warnings.insert("NL7.4.8: both pedal attack cohorts and all release regions preserved. Release attenuation uses the three authored dB/sec segments and elapsed time from the latest strike to damper closure. Release Volume, Release Crossfade and Dynamic Range start at source defaults. Release Decay remains at source value 44; the release envelope keeps its signed shape. Exact ARIA voice stealing and retrigger behavior require audition.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
}
struct Program { File bank,definition; recovery::BankProgram entry; String bankHash,problem; };
inline std::vector<Program> programs(const File& root,const std::atomic<bool>& cancelled,int& bankCount,bool gpo5=false,bool gos=false,bool io=false,bool jabb=false,bool comb=false,bool world=false,bool harps=false){
    const auto definitions=canonicalDirectory(root.getChildFile("Instruments"));
    const auto banks=canonicalDirectory(root.getChildFile("Banks").getChildFile(world?"01 Standard":jabb||comb?"1Standard":"Standard"));
    require(recovery::inside(root,definitions)&&recovery::inside(root,banks),"Bank or Instruments root escapes installation.");
    const auto defs=indexFiles(definitions,cancelled),bankFiles=indexFiles(banks,cancelled);
    std::vector<Program> result;
    for(const auto& [k,file]:bankFiles){
        if(!k.endsWith(".bank.xml")||(gos&&k!="gos.bank.xml")||(io&&k!="instant orchestra.bank.xml")||(jabb&&k!="jabb_std.bank.xml")||(comb&&k!="cmb_std.bank.xml")||(world&&k!="world instruments.standard.bank.xml")||(harps&&k!="harps.bank.xml"))continue;
        require(safeFile(banks,file),"Unsafe Standard bank path.");
        ++bankCount;const auto hash=recovery::checksum(file,cancelled);
        const auto entries=recovery::readBank(file,true,harps?recovery::BankProfile::harpsStandard:world?recovery::BankProfile::worldStandard:comb?recovery::BankProfile::combStandard:jabb?recovery::BankProfile::jabbStandard:io?recovery::BankProfile::ioStandard:gos?recovery::BankProfile::gosStandard:gpo5?recovery::BankProfile::gpo5Standard:recovery::BankProfile::legacy);
        require(!entries.empty(),"Empty or invalid Standard bank.");
        require(recovery::checksum(file,cancelled)==hash,"Bank changed during enumeration.");
        for(const auto& entry:entries){
            Program p{file,{},entry,hash,{}};
            try{p.definition=resolve(definitions,defs,recovery::localPath(file).parent_path()/sfz::path(entry.path.toStdString()));}
            catch(const std::exception& e){p.problem=String::fromUTF8(e.what());}
            result.push_back(std::move(p));
            require(result.size()<=4096,"Standard program inventory exceeds 4096.");
        }
    }
    require(bankCount>0&&!result.empty(),"No Standard bank programs found.");
    return result;
}
inline bool pianoEnvelopeCandidate (const String& name)
{
    constexpr auto prefix = "Standard/05 Keyboards/Concert Pianos/";
    if (! name.startsWith (prefix)) return false;
    const auto piano = name.substring (static_cast<int> (std::char_traits<char>::length (prefix)));
    return piano == "Concert D Grand Piano" || piano == "Intimate D" || piano == "Resonant B";
}
// Exact registered program identity from the standalone Standard bank.
// Both trills are included so the pilot exercises all eight float recordings.
// The unregistered Basses Lite KS definition is not invented as a bank entry.
inline std::vector<Program> selectGosPilot(const std::vector<Program>& all){
    const std::array<std::pair<const char*,const char*>,7> wanted{{
        {"Violins 1/Violins 1 Long Bows/Violins 1 SusV","../../Instruments/Violins 1/1st Vln SusV.sfz"},
        {"Violins 1/Violins 1 Additional Techniques/Violins 1 Trills Half","../../Instruments/Violins 1/1st Vln Trills_Half.sfz"},
        {"Violins 1/Violins 1 Additional Techniques/Violins 1 Trills Whole","../../Instruments/Violins 1/1st Vln Trills_Whole.sfz"},
        {"Basses/Basses Lite/Basses Sus Lite Looped","../../Instruments/Basses/Basses Lite Sus.sfz"},
        {"Violins 1/Violins 1 Short Bows/Violins 1 Sul Tasto Alt 9","../../Instruments/Violins 1/Violins 1 Round Robin alt bow emulation 9 robins.sfz"},
        {"Full Strings/Full Strings Long/Full Strings Gentle 2","../../Instruments/Ashif Hollywood Strings/Full Strings Gentle 2.sfz"},
        {"Combos/Violins and Cellos Rich","../../Instruments/Combos/Violins and Cellos.sfz"}
    }};
    std::vector<Program> result;
    for(const auto& [name,path]:wanted){
        const auto matches=std::count_if(all.begin(),all.end(),[&](const auto& p){return p.entry.name==name;});
        require(matches==1,"GOS4.5 pilot program missing or ambiguous in Standard bank.");
        const auto it=std::find_if(all.begin(),all.end(),[&](const auto& p){return p.entry.name==name;});
        require(key(sfz::path(it->entry.path.toStdString()))==key(sfz::path(path)),
            "GOS4.5 pilot program definition differs from inspected bank.");
        result.push_back(*it);
    }
    return result;
}
inline String sourceId(const File& root,const Program& p){
    return p.bank.getRelativePathFrom(root)+":"+p.entry.id;
}
inline Result run(Inputs in,bool allowReviewCandidates,std::atomic<bool>& cancelled,std::atomic<int>& completed,
                  std::atomic<int>& currentPercent,Summary& summary){
    try{
        in.installation=canonicalDirectory(in.installation);in.wavs=canonicalDirectory(in.wavs);in.outputParent=canonicalDirectory(in.outputParent);
        require(recovery::separateDestination(in.installation,in.outputParent)&&recovery::separateDestination(in.wavs,in.outputParent),"Choose an output directory separate from both source trees.");
        const bool gos=in.gos;
        require(!in.gosPilot||gos,"GOS pilot requires standalone GOS mode.");
        bool gpo5=false,io=false,jabb=false,comb=false,world=false,harps=false;
        String reportHash;StringArray individualReceiptHashes;
        Recordings recordings;
        Index gosWavs;
        if(gos){
            require(in.conversionReport==File(),"GOS review verifies original WAVs directly; no GPO receipt accepted.");
            gosWavs=indexFiles(in.wavs,cancelled);
        }else{
            require(in.conversionReport.existsAsFile()&&!in.conversionReport.isSymbolicLink()&&in.conversionReport.getSize()>0&&in.conversionReport.getSize()<=32*1024*1024,"Invalid conversion report size or path.");
            reportHash=recovery::checksum(in.conversionReport,cancelled);
            const auto document=conversionDocument(in.conversionReport);
            io=document.getProperty("library_profile",{}).toString()=="IO";
            jabb=document.getProperty("library_profile",{}).toString()=="JABB";
            comb=document.getProperty("library_profile",{}).toString()=="COMB";
            world=document.getProperty("library_profile",{}).toString()=="WORLD";
            harps=document.getProperty("library_profile",{}).toString()=="HARPS";
            recordings=harps?readHarpsReport(in.conversionReport,document,cancelled,individualReceiptHashes):world?readWorldReport(in.conversionReport,document,cancelled,individualReceiptHashes):comb?readCombReport(in.conversionReport,document,cancelled,individualReceiptHashes):jabb?readJabbReport(in.conversionReport,document,cancelled,individualReceiptHashes):io?readIoReport(in.conversionReport,document,cancelled,individualReceiptHashes)
                :readReportDocument(document,&gpo5);
            require(recovery::checksum(in.conversionReport,cancelled)==reportHash,"Conversion report changed during read.");
        }
        auto list=programs(in.installation,cancelled,summary.banks,gpo5,gos,io,jabb,comb,world,harps);
        if(harps)require(summary.banks==1&&list.size()==37,"HARPS2 requires the audited 37-program Standard bank.");
        if(world)require(summary.banks==1&&list.size()==300,"WORLD2 requires the audited 300-program Standard bank.");
        if(comb)require(summary.banks==1&&list.size()==284,"COMB2 requires the audited 284-program Standard bank.");
        if(jabb)require(summary.banks==1&&list.size()==343,"JABB2 requires the audited 343-program Standard bank.");
        if(io)require(summary.banks==1&&list.size()==259,"IO3 requires the audited 259-program Instant Orchestra Standard bank.");
        const auto bankProgramCount=int(list.size());
        if(in.gosPilot)list=selectGosPilot(list);
        if (in.pianoEnvelopesOnly)
        {
            require (gpo5 && !gos && !io && allowReviewCandidates, "Choose the verified GPO5 originals and conversion report for piano envelope repair.");
            std::erase_if (list, [] (const Program& program) { return ! pianoEnvelopeCandidate (program.entry.name); });
            require (list.size() == 3, "Expected the three audited GPO5 concert piano programs.");
        }
        summary.programs=int(list.size());
        const auto defs=in.installation.getChildFile("Instruments");
        const auto definitionIndex=indexFiles(defs,cancelled);
        require(!cancelled.load(),"Cancelled before creating output.");
        summary.directory=in.outputParent.getChildFile(String(in.pianoEnvelopesOnly?"P1.1 Piano Envelope Review ":in.gosPilot?"GOS4.5 Pilot ":gos?"GOS4.6 Full Review ":harps?"HARPS2.1 Review ":world?"WORLD2.5 Review ":comb?"COMB2 Review ":jabb?"JABB5.1 Review ":io?"IO4.1 Review ":gpo5?"NL7.4 GPO5 Review ":"NL4 Review ")+Uuid().toString());
        require(fs::create_directory(recovery::localPath(summary.directory)),"Could not create unique NL4 review directory.");
        summary.report=summary.directory.getChildFile("Translation Report.xml");
        XmlElement report(in.pianoEnvelopesOnly?"STUDIO_P11_PIANO_REPORT":gos?"STUDIO_GOS4_REPORT":harps?"STUDIO_HARPS2_REPORT":world?"STUDIO_WORLD2_REPORT":comb?"STUDIO_COMB2_REPORT":jabb?"STUDIO_JABB2_REPORT":io?"STUDIO_IO3_REPORT":gpo5?"STUDIO_NL74_REPORT":"STUDIO_NL4_REPORT");report.setAttribute("version",1);report.setAttribute("scope",in.pianoEnvelopesOnly?"GPO5 concert piano envelopes":in.gosPilot?"GOS4.5 seven-program pilot":gos?"GOS4.6 full Standard bank review":harps?"HARPS2.1 full Standard bank review":world?"WORLD2.5 full Standard bank review":comb?"COMB2 full Standard bank review":jabb?"JABB5.1 full Standard bank review":io?"IO3 full Standard bank review":"Standard only");
        report.setAttribute("state","incomplete");report.setAttribute("translatorRevision",gos?(in.gosPilot?"GOS4.5":"GOS4.6.4"):harps?"HARPS2.1":world?"WORLD2.5":comb?"COMB2":jabb?"JABB5.1":io?"IO4.1":gpo5?"NL7.4.8.1":"NL4.3");if(!gos)report.setAttribute("conversionReportSha256",reportHash);
        if(world){report.setAttribute("sourceRecordings",5947);report.setAttribute("availableRecordings",5946);report.setAttribute("knownMissingRecording","Percussion/207 TbtnBowl_0002102C.audio");report.setAttribute("knownMissingReason","Owner observed a four-byte source file; no replacement generated.");}
        if(io||jabb||comb||world||harps){
            auto* receipts=report.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
            for(const auto& hash:individualReceiptHashes)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",hash);
        }
        report.setAttribute("sourceRoot",in.installation.getFullPathName());report.setAttribute("wavRoot",in.wavs.getFullPathName());
        report.setAttribute("bankCount",summary.banks);report.setAttribute("programCount",summary.programs);
        if(gos){report.setAttribute("bankProgramCount",bankProgramCount);report.setAttribute("pilot",in.gosPilot);}
        report.setAttribute("reviewCandidatesApproved",allowReviewCandidates);
        auto* rows=report.createNewChildElement("PROGRAMS");
        auto* used=report.createNewChildElement("VERIFIED_RECORDINGS");
        std::map<String,Verified> verified;
        const auto save=[&](){
            report.setAttribute("candidates",summary.candidates);report.setAttribute("blocked",summary.blocked);report.setAttribute("verifiedRecordings",summary.verified);
            TemporaryFile tmp(summary.report);
            return report.writeTo(tmp.getFile())&&tmp.overwriteTargetFileWithTemporary();
        };
        require(save(),"Cannot write initial NL4 report.");
        for(const auto& p:list){
            if(cancelled.load())break;
            currentPercent.store(0);
            auto* row=rows->createNewChildElement("PROGRAM");
            const auto id=sourceId(in.installation,p);
            row->setAttribute("id",id);row->setAttribute("name",p.entry.name);row->setAttribute("category",p.entry.category);
            row->setAttribute("bankSha256",p.bankHash);row->setAttribute("definition",p.entry.path);row->setAttribute("gui",p.entry.gui);if(gos)row->setAttribute("registrations",p.entry.registrations);
            String details,error;
            File publishedCandidate; // Only files created by this invocation may be removed.
            try{
                if(p.problem.isNotEmpty())throw std::runtime_error(p.problem.toStdString());
                require(recovery::checksum(p.bank,cancelled)==p.bankHash,"Bank changed after enumeration.");
                const auto definitionHash=recovery::checksum(p.definition,cancelled);
                row->setAttribute("definitionSha256",definitionHash);
                row->setAttribute("resolvedDefinition",p.definition.getRelativePathFrom(in.installation));
                auto macros=p.entry.macros;
                macros["$sample_dir"]=in.wavs.getFullPathName().replaceCharacter('\\','/').toStdString()+"/";
                sampler::Plugin::SfzRecovery recovery;
                recovery.allowPartial=allowReviewCandidates;
                sfz::SourceSyntax syntax;
                if(gos){
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                    recovery.gosExpression=true;
                    // No GPO5 virtual controller or product-specific repair assumptions.
                }
                if(harps){
                    require(p.entry.macros.count("$DIR")&&p.entry.macros.at("$DIR")=="$Banks/Standard/sample_dir",
                            "Unexpected HARPS bank sample directory.");
                    macros["$DIR"]=macros["$sample_dir"];
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                    if(allowReviewCandidates&&p.bankHash=="e94a725c2b32d41d472031288f81b506871a326d864538247aeb32889f28b38d"){
                        syntax.harpsReviewedDash=definitionHash=="f386a5c3c836de8b24b39db6b078da0533dcc472739a445f6cd2958dbcd5a62b" ||
                        definitionHash=="67c5dbcf4fe41cd9ab769ed42ff2fde57833d6218d59ddc0bffb416d7360a3fd" ||
                        definitionHash=="197a41955b0597b5551247f1efe0ac598aaa7eea05a2bf7bfa0db72b3f4db4d9" ||
                        definitionHash=="cdc02bb701724ed26178f0a2d59ba5de3ed09ae620384fceeda825437ada631b" ||
                        definitionHash=="6bdfad45a0abb60ba3a64dd0fda4b9a56f2e8c9e764fffb97f4d7caea22ac346";
                        const bool gliss=definitionHash=="cdc02bb701724ed26178f0a2d59ba5de3ed09ae620384fceeda825437ada631b" ||
                        definitionHash=="6bdfad45a0abb60ba3a64dd0fda4b9a56f2e8c9e764fffb97f4d7caea22ac346" ||
                        definitionHash=="079066c3513b9caff197aa77aa4b05d07542daeaed4ad0cf4482de22b8f82948" ||
                        definitionHash=="fe8f8e19f946b4c6585a479e6510dcb3bf1a02850d948965de746b62e6f90c1e" ||
                        definitionHash=="7e6b2bc46053d372f62d0f7b3b0526b0c8b95e501b67e674d0cf0889b15a6d95" ||
                        definitionHash=="ea1a7e00c1653f5d79952f73e29122a594222524cc16fc76780f8aa45de69224" ||
                        definitionHash=="2647706bced7fc65081ea9c2523518ca93ebefdc5d733e3d6635701365653572" ||
                        definitionHash=="5f0ab07d0b1809b68f0fe4c362029c53eb580fa2ced252be6f09e38e1c090717";
                        const bool lyons=definitionHash=="fb495e91d2abcb84bb6437b83ed98aebc21dd71dfc48d5d14d718be7ccf7b960";
                        // Existing compact streaming format, no sample conversion or engine change.
                        if(syntax.harpsReviewedDash||gliss||lyons||definitionHash=="ce809ed7562dc99a74fb23f8be6817cf34334eda63893ce82e77160e966fec91"){
                            recovery.compactStreaming=true;recovery.planOffsetPreloads=true;
                            row->setAttribute("streamingReview","Existing compact streaming with per-recording preload planning");
                        }
                        if(gliss||lyons)recovery.reviewSourceRepair=[gliss,lyons](sfz::Document& d)->Result{
                            try{sfz::prepareHarpsReview(d,gliss,lyons);return Result::ok();}
                            catch(const std::exception& e){return Result::fail(String(e.what()));}
                        };
                    }
                }
                if(world){
                    // Review-only; only the owner's inspected Standard bank
                    // uses the new preprocessing. Strict mode is unchanged.
                    if(allowReviewCandidates&&p.bankHash=="4ce7deb468184a3983c591a9b2300bd2fe0f4f6e59e1f5931e5c169a8e81b27f"){
                        recovery.worldReviewed=true;
                        if(definitionHash=="cce43745693b3052905d86d861ac052db3a59e8d505fcbabecbb8ac09c925140")syntax.worldSyntaxRepair=1;
                        if(definitionHash=="6ffb822c38dcd1f5631457ca8d4b8796850c0b0bbbe597c801baf95f400e2763")syntax.worldSyntaxRepair=2;
                        if(definitionHash=="feb308a15cd10599438deb7387b0e1e41f389d568f40fe020051d6cab0717752")syntax.worldSyntaxRepair=3;
                        if(definitionHash=="0aadbf62c7e5117c9e7710b83c3506eba1c18bd39c85c9cf8621d721bdca490f")syntax.worldSyntaxRepair=4;
                        if(definitionHash=="29ea204cf9a0456237db5aad92aa4525f5ea3a281d7da6e5b420c7aa449fa605"){
                            syntax.worldDense=true;recovery.compactStreaming=true;recovery.planOffsetPreloads=true;
                        }
                        if(definitionHash=="9592224d4bdaede668698013ee3e3100129e2522339d7a6003637a70c0524801"
                           ||definitionHash=="8e4f774e5700765e5128ddd77a4dc2b78b9ab598f7c8884b2041c272091748d7")
                            recovery.planOffsetPreloads=true;

                        recovery.reviewSourceRepair=[](sfz::Document& d)->Result{
                            sfz::prepareWorldReview(d,sampler::maxVoices);
                            return Result::ok();
                        };
                    }
                    macros["$Air"]=macros["$sample_dir"];
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                }
                if(comb){
                    recovery.combReviewed=allowReviewCandidates&&p.bankHash=="527aa57cc0a30b2dbcc53342f64f8ac7f2c326881df85277d4b7b7b2a7d31ed3";
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                }
                if(jabb){
                    recovery.jabbReviewed=allowReviewCandidates&&p.bankHash=="b6b442893f17222ff94ac36b18a34e68607c2b5b400a706d12b1432feb7a6be6";
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                }
                if(io){
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    syntax.ioReviewedHeaderComments=p.bankHash=="3d092ef4ac8d825387f53f712b2400f29d28d95a4aa3905005744d9b6f735107";
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                    recovery.ioReviewedCutoff=syntax.ioReviewedHeaderComments&&allowReviewCandidates;
                    if(syntax.ioReviewedHeaderComments && allowReviewCandidates){
                        const bool ioPercussion=definitionHash=="9113993ef4a724fa534bd505b61cbf06781d469a0424320552c1ad6b852f819f" || definitionHash=="ba99af373093dbdbc8b88b4d1f28ffba1d1f0ec6be83077867641a864615e52a";
                        if(ioPercussion) recovery.planOffsetPreloads=true;
                        recovery.reviewSourceRepair=[definitionHash,ioPercussion](sfz::Document& d)->Result{
                            const bool harp=definitionHash=="c9e4f6d0f52efb344915fba9c275618346c28dbf096564af09098f5c1c8dfed3" || definitionHash=="0b646fc361ec0b5b30378cfc3f44e18ade640ee6cef0051681b96eee74c8f517";
                            const bool organ=definitionHash=="ecceb2d5b73737cef1855fa7e0108c625ffd4b586294723de198d6b7cadd6e3f";
                            const bool deep=definitionHash=="ec8c1f61e8e927f16bffea0429b178c5c73c3f87a50ae9332099dcac32e31b53";
                            const bool pizz=definitionHash=="913b35ccdc400aea62d5cf7793846ca8ded575be59fb9f97871a998de21e46ca";
                            const bool strings=definitionHash=="037afc3a6aedf3a8e0ed3160e063bec9d612c385484fe8c6f0a3ba255c47cb77" || definitionHash=="8348234f726b9990798095dfa5b3c8dc81fdf52f596e6872b1d7572513d953a8" || definitionHash=="3f52bd893d358ed2c28376f9b4ec0d9801ad848ef1a95c18770c8cd12cdb2433" || definitionHash=="4660c3128c60cf4bcd5698cb85096c2f3917c723cf033152b27c744d307f1220" || definitionHash=="1b67679787ac95d118be23ce4a69a888ca2273d2732120c2840d75729f162cba";
                            for(auto& region:d.regions){
                                auto& o=region.ops;
                                auto fix=[&](const char* key,const char* before,const char* after){
                                    auto it=o.find(key);
                                    if(it!=o.end() && it->second==before){
                                        it->second=after;
                                        d.warnings.insert(std::string("IO3.2 review repair: ")+key+"="+before+" -> "+after);
                                    }
                                };
                                // IO3.3: preserve the live CC1 crescendo route,
                                // freeze conflicting CC34 at its authored zero default.
                                // Other regions retain CC34.
                                if(ioPercussion && sfz::get(o,"offset_cc34")=="5000"
                                    && sfz::get(o,"offset_oncc1")=="120000"
                                    && sfz::get(o,"set_cc34")=="0"
                                    && !o.count("offset_curvecc34") && !o.count("offset_stepcc34")
                                    && !o.count("offset_smoothcc34")){
                                    o.erase("offset_cc34");
                                    d.warnings.insert("IO3.3 review: conflicting CC34 sample offset fixed at authored default zero on crescendo regions; CC1 offset remains live. Audition crescendo response; CC34 is still live on other regions.");
                                }
                                if(harp) fix("pitch_keycenter","e4 k","e4");
                                if(organ) fix("hikey","c","c6");
                                if(deep && o.count("hikey") && o.at("hikey")=="f5") fix("lokey","b5","b4");
                                if(pizz) fix("tune","=8","8");
                                if(strings){
                                    fix("pan","o","0");
                                    for(const auto* amount:{"75","85","90"}){
                                        const auto malformed=std::string("0 pan_oncc33-")+amount;
                                        auto it=o.find("pan");
                                        if(it!=o.end() && it->second==malformed && !o.count("pan_oncc33")){
                                            it->second="0";
                                            o["pan_oncc33"]=std::string("-")+amount;
                                            d.warnings.insert("IO3.2 review repair: restored missing pan_oncc33 assignment.");
                                        }
                                    }
                                }
                                if(!o.count("ampeg_release_oncc21") && o.erase("ampeg_release_curvecc21"))
                                    d.warnings.insert("IO3.1: inactive CC21 release curve ignored because no modulation depth is authored; base release retained.");
                            }
                            return Result::ok();
                        };
                    }
                }
                if(gpo5){
                    // Only the filename stem convention actually observed in GPO5.
                    // Body-effect paths are audit metadata; no vendor DSP is executed.
                    syntax.includeFiles=512;
                    syntax.allowEntryRelativeFallback=true;
                    syntax.filenamePrefixes={"$B"};
                    macros["$install_dir"]=in.installation.getFullPathName().replaceCharacter('\\','/').toStdString();
                    recovery.sourceSyntax=&syntax;
                    recovery.controllerOffsets=true;
                    recovery.extendedSourceVolume=true;
                    recovery.gpo5OffsetControl=true;
                }
                // Owner-approved review-only repair. Both exact original
                // definition and bank must match; never override a binding.
                const bool choirFallback=!gos&&!gpo5&&!io&&!jabb&&!comb&&!world&&!harps&&allowReviewCandidates&&!macros.count("$legato_cc")
                    &&id=="Banks/Standard/GPO.CHR.bank.xml:000"
                    &&p.entry.name=="Standard/9. Choir/Full Choir Lite KS"
                    &&p.bankHash=="5a8f1e80d00e36c74688cd2a9964b510ddcc6a189180a550d5b07e69e7b388d1"
                    &&definitionHash=="cc32e68a82b67a966c5ffa633f27dca2348e8bb05531a8e95e13f8c1c4decb9d";
                if(choirFallback){
                    macros.emplace("$legato_cc","64");
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        d.warnings.insert("NL4.2 review-only choir repair: missing legato_cc inferred as CC64 from other Standard banks. Original value unverified; inspect amplitude and attack response against ARIA.");
                        row->setAttribute("sourceRepair","Missing choir legato_cc inferred as 64; review only");
                        return Result::ok();
                    };
                }
                const bool nl744=gpo5&&allowReviewCandidates&&p.bankHash=="5d2220afc7aa1ded9a1052edddf799ed85d42a53d4b37d0eb467abe3025e65f5";
                if(nl744&&(definitionHash=="e0e5a2d1065075b79a3d9cc2fc363d69ca52ac5b8ebc4014092d6a1a19640235"
                    ||definitionHash=="cb77dabf632dd3d33765b9ea604daebc4824c24efa08bebc959478997019917e"))
                    recovery.compactStreaming=true;
                const bool denseKS=nl744&&(definitionHash=="c319e988bcb07786e18927e35affd59b0e618268b3210899fb653e3e1d59f669"
                    ||definitionHash=="576dd7e16a8d079daa8817cd6bd10a285471e4feeb42720da601566523bc9138"
                    ||definitionHash=="e9cd83703d9742dd4ad8c0289643d2d152e019da7121aef083e5d0cdc14de85d"
                    ||definitionHash=="5fc532d76763e99f1dd89b6443403ad9707508c5e1894fc991acc421d6b32c23"
                    ||definitionHash=="19fda717af4259bbe58462c1593b87923d18d05a74227a090c8cb6697fb1dd02");
                if(denseKS){
                    recovery.compactStreaming=true;
                    recovery.planOffsetPreloads=true;
                }
                // GOS4.6.1: the authored bass alternates have overlapping ranges.
                // Reuse the full-union coverage proof; never waive missing coverage.
                const bool gosDetache=gos&&allowReviewCandidates
                    &&p.entry.name=="Basses/Basses Short Bows/Basses Grand Detache Alt"
                    &&definitionHash=="2ce4eccee13feba16a426cd2ce59b1e830a995f0d67504e26360974a8d02bfac";
                // IO3.3: parsed full note/velocity unions agree for both alternates
                // in both CC104 modes. Reuse the existing coverage proof and
                // original regions; never waive incomplete sequence coverage.
                const bool ioRoundRobin=io&&allowReviewCandidates
                    && p.bankHash=="3d092ef4ac8d825387f53f712b2400f29d28d95a4aa3905005744d9b6f735107"
                    && (definitionHash=="3f52bd893d358ed2c28376f9b4ec0d9801ad848ef1a95c18770c8cd12cdb2433"
                        ||definitionHash=="4660c3128c60cf4bcd5698cb85096c2f3917c723cf033152b27c744d307f1220");
                recovery.mergeCompleteSequenceScopes=ioRoundRobin||gosDetache||denseKS||(nl744&&(
                    definitionHash=="4d0fea9a4bea62bbaa2812b94ee3faff7e2262690c40b48c063e3c4992d4cc45"
                    ||definitionHash=="d49cfd0e4ce20061c6c90139be1699d9226e188285baffe482a0e307fcb2bf29"));
                // GOS4.6.2: exact reviewed definitions contain sampleless C4
                // placeholders and lose the shared 32-voice global on later masters.
                const bool gosCresc=gos&&allowReviewCandidates
                    &&p.bankHash=="a5b94783c7459c9925f9d95ef2017773a2f6320920f31a932ba55d8c2012d1d0"
                    &&((definitionHash=="c050ff7d341b54cc263b36825e3d8d6abbc34cacbb29e51c5979c0888f8c00d8"&&p.entry.name=="Full Strings/Full Strings Long/Full Strings Cresc-Dim")
                    ||(definitionHash=="1acacbeae59a1abfd6b3359ce39c5893aecd30c1ecb36d2e76ed719d6d7ef545"&&p.entry.name=="Full Strings/Full Strings Long/Full Strings Cresc-Dim Sordino")
                    ||(definitionHash=="728af84f01174a0db220d948db02396207e61576dc3f2e56d70077d169ef2630"&&p.entry.name=="Full Strings/Full Strings Long/Full Strings Cresc-Dim Huge"));
                if(gosCresc){
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            const auto control=recovery.resolveDefinition(in.installation.getChildFile("Instruments/Include/basic_template_controls.sfz"));
                            require(studio::recovery::checksum(control,cancelled)=="d92492991db6b121ddeda7ce18f1cae3797ae45cf545f57872913d3deb8d4e60","GOS control template differs from reviewed source.");
                            const bool huge=p.entry.name=="Full Strings/Full Strings Long/Full Strings Cresc-Dim Huge";
                            require(d.regions.size()==(huge?91u:54u),"Unexpected GOS Cresc-Dim region count.");
                            std::size_t placeholders=0;
                            for(auto& region:d.regions){
                                auto& o=region.ops;
                                if(!o.count("sample")){
                                    // The SFZ parser expands key into three inherited opcodes.
                                    for(const auto* field:{"lokey","hikey","pitch_keycenter"})
                                        require(o.count(field)&&sfz::note(o.at(field))==60,"Unexpected sampleless GOS region.");
                                    require(o.count("offset")&&sfz::integer(o.at("offset"))==2000
                                        &&o.count("lovel")&&sfz::integer(o.at("lovel"))==1
                                        &&o.count("hivel")&&sfz::integer(o.at("hivel"))==127,
                                        "Unexpected sampleless GOS placeholder parameters.");
                                    ++placeholders;
                                }
                                require(!o.count("group")||sfz::integer(o.at("group"))==0,"Unexpected GOS polyphony group.");
                                require(!o.count("polyphony")||sfz::integer(o.at("polyphony"))==32,"Unexpected GOS voice limit.");
                                o["polyphony"]="32";
                            }
                            require(placeholders==(huge?2u:1u),"Unexpected GOS placeholder count.");
                            d.regions.erase(std::remove_if(d.regions.begin(),d.regions.end(),[](const sfz::Region& region){return !region.ops.count("sample");}),d.regions.end());
                            d.warnings.insert("GOS4.6.4 review: shared 32-voice limit applied uniformly; original sampleless MIDI 60 placeholders excluded, no replacement recording inferred. Check range, layering and voice stealing against ARIA.");
                            row->setAttribute("sourceRepair","GOS4.6.4: uniform 32 voices; excluded "+String(static_cast<int>(placeholders))+" authored sampleless placeholders; review only");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String(e.what()));}
                    };
                }
                // GOS4.6.3: Ambient Noise omits the shared curve include.
                // Read the owner's exact local curve file, not an invented curve.
                if(gos&&allowReviewCandidates&&p.entry.name=="Extras/Ambient Noise"
                    &&definitionHash=="35a0251a5bba893e4d80a6339aadc49f4c76ed924d9fe87882a0110e3cfe1d18"){
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            require(d.regions.size()==5&&!d.curves.count(7)&&!d.ambiguousCurves.count(7),"Unexpected Ambient Noise mapping or curve conflict.");
                            const auto donor=recovery.resolveDefinition(in.installation.getChildFile("Instruments/Include/curves.sfz"));
                            require(recovery.permits(donor)&&studio::recovery::checksum(donor,cancelled)=="8a2512c8c5236d11c793c0df82a61ca462ff8d3736a068b93d3f29a9f221dcbd","GOS shared curves differ from inspected source.");
                            const auto parsed=sfz::Parser().parse(studio::recovery::localPath(donor),
                                [&](const sfz::Path& path)->std::optional<std::string>{
                                    const auto file=studio::recovery::localFile(path);
                                    if(cancelled.load()||file!=donor||!recovery.permits(file)||file.getSize()>8*1024*1024)return {};
                                    MemoryBlock bytes;if(!file.loadFileAsData(bytes))return {};
                                    // Parser requires a region. This sentinel is confined
                                    // to the donor document and is never imported.
                                    return std::string(static_cast<const char*>(bytes.getData()),bytes.getSize())+"\n<region> sample=curve-parser-sentinel.wav key=60\n";
                                },sampler::maxZones,true,[&](const sfz::Path& path){return studio::recovery::localPath(recovery.resolveDefinition(studio::recovery::localFile(path)));},macros,syntax);
                            require(parsed.error.empty()&&!parsed.ambiguousCurves.count(7)&&parsed.curves.count(7),"GOS shared curve 7 missing or ambiguous.");
                            require(parsed.curves.at(7).size()==129,"GOS curve 7 does not contain all 128 points.");
                            bool approx=false;const auto values=sfz::cc1Curve(parsed,7,approx);(void)values;
                            require(!approx,"GOS curve 7 would require interpolation.");
                            for(const auto& [index,curve]:parsed.curves){
                                require(!parsed.ambiguousCurves.count(index)&&!d.ambiguousCurves.count(index),"Ambiguous GOS shared curve.");
                                const auto existing=d.curves.find(index);
                                require(existing==d.curves.end()||existing->second==curve,"Conflicting GOS shared curve.");
                                d.curves.emplace(index,curve);
                            }
                            d.warnings.insert("GOS4.6.3 review: missing shared curve include recovered from checksum-verified local curves.sfz. Original five regions retained; ARIA controller behavior requires audition.");
                            row->setAttribute("sourceRepair","GOS4.6.3: restore local shared curves, including all 128 authored curve 7 points; review only");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String(e.what()));}
                    };
                }
                const bool organEffect=nl744&&definitionHash=="749a49240697f3f85f3f5315c0a1145c9aba1a724340bfb0c4036844dfe8bd95"
                    &&p.entry.name=="Standard/06 Pipe Organ/Full Organ 2"&&!macros.count("$custom_effect");
                if(organEffect){
                    macros.emplace("$custom_effect"," ");
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        d.warnings.insert("NL7.4.4 review-only Full Organ 2: undefined standalone custom_effect insertion left empty; original effect selection unknown. No vendor DSP reproduced.");
                        row->setAttribute("sourceRepair","Missing optional custom_effect insertion left empty; review only");
                        return Result::ok();
                    };
                }
                recovery.installationMacros=macros;
                recovery.fluteDynamicsFallback=!gos&&!gpo5&&!io&&!jabb&&!comb&&!world&&!harps&&p.entry.name=="Standard/1. Woodwinds/1. Flutes/Flute Solo Vib"&&p.bank.getFileName().equalsIgnoreCase("GPO.FLT.bank.xml")&&p.definition.getFileName().equalsIgnoreCase("Flute Solo V.sfz");
                std::map<File,String> dependencies;
                recovery.permits=[&](const File& f){
                    if(!safeFile(defs,f))return false;
                    dependencies.emplace(f,studio::recovery::checksum(f,cancelled));return true;
                };
                recovery.resolveDefinition=[&](const File& f){
                    if(!gos&&!gpo5&&!io&&!jabb&&!comb&&!world&&!harps)return resolve(defs,definitionIndex,studio::recovery::localPath(f));
                    // Mixed include roots need a nonthrowing *missing* result,
                    // but traversal, collisions and unsafe entries still fail closed.
                    const auto rel=studio::recovery::localPath(f).lexically_normal().lexically_relative(studio::recovery::localPath(defs));
                    require(safeRelative(rel),"SFZ dependency escapes approved Instruments root.");
                    const auto it=definitionIndex.find(key(rel));
                    if(it==definitionIndex.end())return File();
                    require(safeFile(defs,it->second),"Unsafe SFZ dependency.");
                    return it->second;
                };
                // Exact JABB5 combination contains the same accordion sample
                // and event routes as the standalone companion but omits curves 9/10.
                if(recovery.jabbReviewed&&p.entry.name=="Standard/09 Combinations/Keyboards KS Comb"
                   &&definitionHash=="729ca9ff3857b648ff881fc619e655194640c5e0e2544d9c059cc8b9ac2b6501"){
                    // JABB5.1: 399 unique recordings exceed the standard 256 MiB
                    // instrument budget. Use the existing persisted compact layout.
                    recovery.compactStreaming=true;
                    row->setAttribute("streamLayout","compact");
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            const auto donor=recovery.resolveDefinition(defs.getChildFile("06 Keyboards and Vibes/Accordion.sfz"));
                            require(recovery.permits(donor)&&studio::recovery::checksum(donor,cancelled)=="6334430b7bc27e9cfb45c238c79294d663885286d63bacf075ce2a6531028d60","JABB Accordion companion differs from inspected source.");
                            const auto parsed=sfz::Parser().parse(studio::recovery::localPath(donor),
                                [&](const sfz::Path& path)->std::optional<std::string>{
                                    const auto file=studio::recovery::localFile(path);
                                    if(cancelled.load()||!recovery.permits(file)||file.getSize()>8*1024*1024)return {};
                                    MemoryBlock bytes;if(!file.loadFileAsData(bytes))return {};
                                    return std::string(static_cast<const char*>(bytes.getData()),bytes.getSize());
                                },sampler::maxZones,true,[&](const sfz::Path& path){return studio::recovery::localPath(recovery.resolveDefinition(studio::recovery::localFile(path)));},macros,syntax);
                            require(parsed.error.empty(),"JABB Accordion companion failed parsing.");
                            sfz::repairJabbAccordionCurves(d,parsed);
                            row->setAttribute("sourceRepair","Missing curves 9/10 from checksum-verified matching local Accordion");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
                    };
                }
                // Two owner-inspected definitions reference an absent curve 12.
                // Only use the exact local release and two agreeing companion
                // definitions; never synthesize a curve or modify a source file.
                const bool altoMissingCurve=
                    (definitionHash=="b60fec3a3c931eacf42f830507f59c621d781038b2ce26e2254f38cb56cd6602"&&p.definition.getFileName()=="Alto Flute Plr2.sfz")
                    ||(definitionHash=="c78d14247bb8631b9ea22b1a5502af9aec6b0780ea3b6b547663e94c05c83224"&&p.definition.getFileName()=="Alto Flute Solo.sfz");
                if(!gos&&!gpo5&&!io&&!jabb&&!comb&&!world&&!harps&&allowReviewCandidates&&altoMissingCurve&&p.bank.getFileName().equalsIgnoreCase("GPO.FLT.bank.xml")){
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            require(!d.curves.count(12)&&!d.ambiguousCurves.count(12),"Expected missing alto flute curve, not a conflicting curve.");
                            const std::array<std::pair<const char*,const char*>,2> donors{{
                                {"Alto Flute Plr1.sfz","f0fe3600e1e7ed490315dce0a6d438330e10ec4caa4d97d0634d7534e5dc55d5"},
                                {"Alto Flute Plr3.sfz","d4d3baf84e447016b03a77a2dd317563b1b3e2413ed97c966ff874a9c9c991ed"}}};
                            std::optional<sfz::Opcodes> sharedCurve;
                            for(const auto& [name,hash]:donors){
                                const auto donor=recovery.resolveDefinition(p.definition.getSiblingFile(name));
                                require(recovery.permits(donor)&&studio::recovery::checksum(donor,cancelled)==hash,"Alto flute companion differs from inspected source.");
                                const auto parsed=sfz::Parser().parse(studio::recovery::localPath(donor),
                                    [&](const sfz::Path& path)->std::optional<std::string>{
                                        const auto file=studio::recovery::localFile(path);
                                        if(cancelled.load()||!recovery.permits(file)||file.getSize()>8*1024*1024)return {};
                                        MemoryBlock bytes;if(!file.loadFileAsData(bytes))return {};
                                        return std::string(static_cast<const char*>(bytes.getData()),bytes.getSize());
                                    },sampler::maxZones,true,[&](const sfz::Path& path){return studio::recovery::localPath(recovery.resolveDefinition(studio::recovery::localFile(path)));},macros);
                                require(parsed.error.empty()&&!parsed.ambiguousCurves.count(12)&&parsed.curves.count(12),"Companion curve missing or ambiguous.");
                                const auto& curve=parsed.curves.at(12);
                                require(curve.size()==129,"Companion curve does not contain all 128 points.");
                                bool approx=false;const auto values=sfz::cc1Curve(parsed,12,approx);(void)values;
                                require(!approx&&(!sharedCurve||*sharedCurve==curve),"Alto flute companion curves disagree.");
                                sharedCurve=curve;
                            }
                            require(sharedCurve.has_value(),"No agreed companion curve.");
                            d.curves.emplace(12,*sharedCurve);
                            d.warnings.insert("NL4.2 review-only repair: missing alto flute portamento curve 12 recovered from identical, checksum-verified local Plr1 and Plr3 definitions. Inferred intended association; compare with original player.");
                            row->setAttribute("sourceRepair","Missing curve 12 from matching local alto flute companions");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
                    };
                }
                const bool tubaLength=nl744&&definitionHash=="26fcb4ad71c08f576955c957fab3d1150e855afa6712c9e4cbf23d0b5bda43f2"
                    &&p.entry.name=="Standard/02 Brass/04 Tubas/SAM Tuba Solo KS";
                const bool gpo5Alto=nl744&&(definitionHash=="b914956515d6443682bed156d3d34d9ac69594b156bca1d193d44be7c548d0cb"
                    ||definitionHash=="9744abf7782a037df28ee8c11595b3cfc96dc5514a857b74fc1175f8e440326c");
                const bool gpo5Piccolo=nl744&&definitionHash=="a5dafb23d010b91c7c8243d1c6dbfa50ea9a9db35920263323a4fe9abc422d0f";
                if(tubaLength||gpo5Alto||gpo5Piccolo){
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            const auto parseDonor=[&](const char* name,const char* hash){
                                const auto donor=recovery.resolveDefinition(p.definition.getSiblingFile(name));
                                require(recovery.permits(donor)&&studio::recovery::checksum(donor,cancelled)==hash,"NL7.4.4 companion differs from inspected source.");
                                const auto parsed=sfz::Parser().parse(studio::recovery::localPath(donor),
                                    [&](const sfz::Path& path)->std::optional<std::string>{
                                        const auto file=studio::recovery::localFile(path);
                                        if(cancelled.load()||!recovery.permits(file)||file.getSize()>8*1024*1024)return {};
                                        MemoryBlock bytes;if(!file.loadFileAsData(bytes))return {};
                                        return std::string(static_cast<const char*>(bytes.getData()),bytes.getSize());
                                    },sampler::maxZones,true,[&](const sfz::Path& path){
                                        const auto resolved=recovery.resolveDefinition(studio::recovery::localFile(path));
                                        return resolved==File()?sfz::Path{}:studio::recovery::localPath(resolved);
                                    },macros,syntax);
                                require(parsed.error.empty(),"NL7.4.4 companion could not be parsed.");
                                return parsed;
                            };
                            if(tubaLength){
                                const auto donor=parseDonor("SAM Tuba Solo Staccato.sfz","8609b75387183d840af67f8fa605cee5557c14ab744540250ca96e6c7a52d343");
                                std::set<std::pair<std::string,int>> expected;
                                for(const auto& region:donor.regions){
                                    const auto& o=region.ops;
                                    const auto position=sfz::integer(sfz::get(o,"seq_position"));
                                    if(sfz::get(o,"seq_length")=="2"&&position&&(*position==1||*position==2))
                                        expected.emplace(sfz::get(o,"sample"),*position);
                                }
                                std::set<std::pair<std::string,int>> repaired;
                                for(auto& region:d.regions){
                                    auto& o=region.ops;
                                    if(!o.count("seq_position")||o.count("seq_length"))continue;
                                    const auto position=sfz::integer(sfz::get(o,"seq_position"));
                                    require(position&&expected.count({sfz::get(o,"sample"),*position})&&sfz::get(o,"sw_label")=="Staccato","Unexpected tuba sequence region.");
                                    o.emplace("seq_length","2");repaired.emplace(sfz::get(o,"sample"),*position);
                                }
                                require(!expected.empty()&&repaired==expected,"Tuba staccato sample/position inventory differs from companion.");
                                d.warnings.insert("NL7.4.4 review-only tuba staccato: missing seq_length=2 recovered from checksum-verified standalone staccato companion with identical recording and position inventory.");
                                row->setAttribute("sourceRepair","Tuba staccato length 2 from companion");
                                return Result::ok();
                            }
                            const int curveId=gpo5Alto?12:13;
                            require(!d.curves.count(curveId)&&!d.ambiguousCurves.count(curveId),"Expected missing curve, not conflicting curve.");
                            const auto donor=gpo5Alto?parseDonor("Alto Flute Plr1.sfz","3164275134d910ac97eed08de5a8111b1f794537590c47839d6c8161488be5d7")
                                :parseDonor("Tpt Piccolo Solo NV.sfz","853739c8739fe6a47379fce9fb245d6192a5169b21bda311c2f513c5e6bf3c83");
                            require(donor.curves.count(curveId)&&!donor.ambiguousCurves.count(curveId),"Companion curve unavailable.");
                            const auto& curve=donor.curves.at(curveId);
                            require(curve.size()==129,"Companion curve does not contain 128 points.");
                            if(gpo5Alto){
                                const auto second=parseDonor("Alto Flute Plr3.sfz","1ac136846578c1cff83e3a0b4be7c1b800de95676c07f287f0d24df737763fba");
                                require(second.curves.count(curveId)&&!second.ambiguousCurves.count(curveId)&&second.curves.at(curveId)==curve,"Alto flute companions disagree.");
                            }else{
                                require(d.curves.count(12)&&!d.ambiguousCurves.count(12),"Piccolo existing companion curve missing.");
                                auto alias=d.curves.at(12);alias["curve_index"]="13";
                                require(alias==curve,"Piccolo curve 12 does not match companion curve 13.");
                            }
                            d.curves.emplace(curveId,curve);
                            d.warnings.insert("NL7.4.4 review-only missing curve restored from checksum-verified original companion; compare musical response against ARIA.");
                            row->setAttribute("sourceRepair","Missing curve "+String(curveId)+" from matching local source");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
                    };
                }
                const bool tenorCommentRepair=nl744&&(
                    (definitionHash=="72aa034ce90555cdd30afb441bddf8151234edf333b456941f7541ad55f9dab3"
                        &&p.entry.name=="Standard/09 Choir/03 Tenors/01 Tenors KS")
                    ||(definitionHash=="f5f7001de1251d2b8a3356b5019336fd170964654fdede85a4d701264b7a14ab"
                        &&p.entry.name=="Standard/09 Choir/03 Tenors/02 Tenors Aah")
                    ||(definitionHash=="e0e5a2d1065075b79a3d9cc2fc363d69ca52ac5b8ebc4014092d6a1a19640235"
                        &&p.entry.name=="Standard/09 Choir/07 Full Choir/Full Choir KS"));
                if(tenorCommentRepair){
                    // All three definitions include the same local mapping
                    // twice: normal attack and pedal-selected legato.
                    // No new recording, loop inference or global voice policy.
                    recovery.reviewSourceRepair=[&](sfz::Document& d)->Result{
                        try{
                            const auto mapping=recovery.resolveDefinition(p.definition.getSiblingFile("Choir Mappings/Tenor_Aah_Map.sfz"));
                            const auto found=dependencies.find(mapping);
                            require(found!=dependencies.end()&&found->second=="f92060f4fab0a787a12b286d195e2e6a03cbb5c38f23e761ce4b2193ce432449",
                                "NL7.4.6 tenor mapping differs from inspected included source.");
                            require(studio::recovery::checksum(mapping,cancelled)==found->second,"Tenor mapping changed during preparation.");
                            const auto ext=macros.find("$EXT");
                            require(ext!=macros.end()&&ext->second=="_0002102C.audio","Unexpected tenor sample suffix.");
                            const auto source=sfz::path("Choir/Tenors Aah/Tenor003_0002102C.audio");
                            const auto recording=recordings.find(key(source));
                            require(recording!=recordings.end()
                                &&recording->second.sourceSha=="94cbbbb438c62246acd5933cbdcaef0c60e291a0bb79283e3b012ceb1b63b0a9"
                                &&recording->second.wavSha=="864d6af15a0931d8615919c1f2811d2ad5d674884a94fd458095f36ab1ccff55"
                                &&recording->second.pcm.frames==148070
                                &&recording->second.pcm.channels==2&&recording->second.pcm.bits==16&&recording->second.pcm.rate==44100,
                                "NL7.4.6 tenor recording differs from inspected verified receipt.");
                            const auto result=restoreReviewedChoirRegion(d,studio::recovery::localPath(p.definition),
                                studio::recovery::localPath(in.wavs)/source,"Tenor003"+ext->second,58,36180,142709,128);
                            if(result.failed())return result;
                            d.warnings.insert("NL7.4.6 review-only repair: two active tenor Aah regions for MIDI 58 had sample and loop endpoint hidden by an inline comment. Restored those exact local authored values; recording verified against conversion receipt. Original note-58 overlap with adjacent tenor mapping retained. Audition against ARIA; intended audible behavior is not independently verified.");
                            row->setAttribute("sourceRepair","Two tenor Aah regions: recover commented recording and loop endpoint; review only");
                            return Result::ok();
                        }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
                    };
                    if(p.entry.name.endsWith("/Full Choir KS")){
                        recovery.compactStreaming=true;
                        recovery.planOffsetPreloads=true;
                    }
                }
                const bool pianoReview=nl744&&(
                    (definitionHash=="ee28a0a5a2e9231e95787937a9d45051d12593964d0c951e7d6ff611516ed7ec"
                        &&p.entry.name=="Standard/05 Keyboards/Concert Pianos/Intimate D")
                    ||(definitionHash=="007418a97a330fd0531ebfc15f298384476fb98add9cc1bf7d1142831155d556"
                        &&p.entry.name=="Standard/05 Keyboards/Concert Pianos/Resonant B"));
                if(pianoReview){
                    recovery.reviewedPiano=true;
                    recovery.compactStreaming=true;
                    recovery.reviewSourceRepair=[&](sfz::Document& d){
                        auto result=prepareReviewedPiano(d,792);
                        if(result.wasOk())row->setAttribute("sourceRepair","P1.1 native piano review with authored envelope stages and controller defaults");
                        return result;
                    };
                }
                if(nl744&&definitionHash=="fbaf51f501b42e33e5ede710316fd738a8a05876bf2c5f338a8be6426879b4b7"
                    &&p.entry.name=="Standard/05 Keyboards/Concert Pianos/Concert D Grand Piano"){
                    recovery.reviewedPiano=true;
                    recovery.compactStreaming=true;
                    recovery.reviewSourceRepair=[&](sfz::Document& d){
                        auto result=prepareReviewedConcertD(d);
                        if(result.wasOk())row->setAttribute("sourceRepair","NL7.4.8 Concert D full region review; source defaults and native release decay");
                        return result;
                    };
                }
                require (! in.pianoEnvelopesOnly || recovery.reviewedPiano,
                    "Piano definition or bank differs from the checksum-verified original.");
                std::set<String> programRecordings;
                recovery.installSample=[&](const File& requested,File& installed)->Result{
                    try{
                        const auto rel=studio::recovery::localPath(requested).lexically_normal().lexically_relative(studio::recovery::localPath(in.wavs));
                        require(safeRelative(rel),"Sample reference escapes approved WAV tree.");
                        const auto k=key(rel);
                        if(gos){
                            require(key(rel.extension())==".wav","GOS requires an explicit WAV recording path.");
                            auto it=verified.find(k);
                            if(it==verified.end()){
                                const auto file=resolve(in.wavs,gosWavs,studio::recovery::localPath(requested));
                                const auto bytes=file.getSize();const auto time=file.getLastModificationTime();
                                require(bytes>0,"Empty GOS recording.");
                                std::ifstream stream(studio::recovery::localPath(file),std::ios::binary);
                                const auto evidence=studio::recovery::verifyGosWave(stream,std::uint64_t(bytes),cancelled);
                                require(evidence.pcm.frames<=std::uint64_t(std::numeric_limits<int>::max()-2),"GOS recording exceeds native frame capacity.");
                                require(evidence.overUnity==0,"GOS WAV exceeds full scale; native playback would clamp it.");
                                require(evidence.loops.size()<=1,"Multiple embedded GOS loops require review.");
                                for(const auto& loop:evidence.loops)
                                    require(loop.type==0&&loop.fraction==0&&loop.playCount==0,"Nonstandard embedded GOS loop requires review.");
                                const auto hash=studio::recovery::checksum(file,cancelled);
                                require(file.getSize()==bytes&&file.getLastModificationTime()==time,"GOS WAV changed during verification.");
                                it=verified.emplace(k,Verified{file,bytes,time}).first;
                                auto* item=used->createNewChildElement("WAV");
                                item->setAttribute("source",k);item->setAttribute("output",file.getRelativePathFrom(in.wavs));
                                item->setAttribute("sha256",hash);item->setAttribute("sourceSha256",hash);
                                item->setAttribute("bits",int(evidence.pcm.bits));item->setAttribute("channels",int(evidence.pcm.channels));
                                item->setAttribute("rate",int(evidence.pcm.rate));item->setAttribute("frames",String(static_cast<juce::int64>(evidence.pcm.frames)));
                                item->setAttribute("floatingPoint",evidence.pcm.floatingPoint);item->setAttribute("peak",evidence.peak);
                                if(evidence.unityNote)item->setAttribute("unityNote",String(static_cast<juce::int64>(*evidence.unityNote)));
                                if(evidence.pitchFraction)item->setAttribute("pitchFraction",String(static_cast<juce::int64>(*evidence.pitchFraction)));
                                for(const auto& loop:evidence.loops){
                                    auto* l=item->createNewChildElement("LOOP");l->setAttribute("cueId",String(static_cast<juce::int64>(loop.cueId)));
                                    l->setAttribute("type",String(static_cast<juce::int64>(loop.type)));l->setAttribute("start",String(static_cast<juce::int64>(loop.start)));l->setAttribute("endInclusive",String(static_cast<juce::int64>(loop.end)));
                                    l->setAttribute("fraction",String(static_cast<juce::int64>(loop.fraction)));l->setAttribute("playCount",String(static_cast<juce::int64>(loop.playCount)));
                                }
                                ++summary.verified;
                            }
                            const auto& v=it->second;
                            require(safeFile(in.wavs,v.file)&&v.file.getSize()==v.bytes&&v.file.getLastModificationTime()==v.time,"Verified GOS WAV changed or disappeared.");
                            installed=v.file;programRecordings.insert(k);return Result::ok();
                        }
                        if(world&&k=="percussion/207 tbtnbowl_0002102c.audio")return Result::fail("Known missing WORLD source: original contains only four bytes.");
                        const auto rec=recordings.find(k);
                        require(rec!=recordings.end(),"Full-relative recording path absent from NL1 conversion report.");
                        auto it=verified.find(k);
                        if(it==verified.end()){
                            it=verified.emplace(k,verifyRecording(in.wavs,rec->second,cancelled)).first;
                            auto* item=used->createNewChildElement("WAV");item->setAttribute("source",k);
                            item->setAttribute("output",key(rec->second.output));item->setAttribute("sha256",rec->second.wavSha);
                            item->setAttribute("sourceSha256",rec->second.sourceSha);++summary.verified;
                        }
                        const auto& v=it->second;
                        require(safeFile(in.wavs,v.file)&&v.file.getSize()==v.bytes&&v.file.getLastModificationTime()==v.time,"Verified WAV changed or disappeared.");
                        installed=v.file;programRecordings.insert(k);return Result::ok();
                    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
                };
                sampler::Instrument instrument;
                const auto converted=sampler::Plugin::prepareSfz(p.definition,{},instrument,details,&cancelled,&currentPercent,&recovery);
                if(converted.failed())throw std::runtime_error(converted.getErrorMessage().toStdString());
                require(!cancelled.load(),"Cancelled before publishing candidate.");
                require(studio::recovery::checksum(p.definition,cancelled)==definitionHash,"Definition changed during translation.");
                for(const auto& [file,hash]:dependencies)require(studio::recovery::checksum(file,cancelled)==hash,"SFZ dependency changed during translation.");
                require(studio::recovery::checksum(p.bank,cancelled)==p.bankHash,"Bank changed during translation.");
                instrument.name=p.entry.name.fromLastOccurrenceOf("/",false,false).substring(0,120);
                instrument.sourceInstrument=id;instrument.sourceLibrary=gos?"GOS - GOS4 review":harps?"Harps - HARPS2.1 review":world?"World Instruments - WORLD2.5 review":comb?"Concert and Marching Band 2 - COMB2 review":jabb?"Jazz and Big Band 3 - JABB5.1 review":io?"Instant Orchestra - IO3 review":gpo5?"GPO5 Standard - NL7.4 review":"GPO4 Standard - NL4.3 review";
                const auto target=summary.directory.getChildFile(studio::recovery::digest(id).substring(0,16)+".studiosampler");
                const auto saved=sampler::Plugin::writeConvertedPreset(instrument,target);
                if(saved.failed())throw std::runtime_error(saved.getErrorMessage().toStdString());
                publishedCandidate=target;
                sampler::Instrument reopened;
                const auto check=sampler::readInstrumentDocument(target.loadFileAsString(),target.getParentDirectory(),reopened);
                if(check.failed()||reopened.zones.size()!=instrument.zones.size()||reopened.groups.size()!=instrument.groups.size()){
                    throw std::runtime_error("Candidate failed native preset round-trip.");
                }
                row->setAttribute("status","review-candidate");row->setAttribute("preset",target.getFileName());
                row->setAttribute("presetSha256",studio::recovery::checksum(target,cancelled));
                row->setAttribute("regions",int(instrument.zones.size()));row->setAttribute("groups",int(instrument.groups.size()));
                row->setAttribute("recordings",int(programRecordings.size()));
                if(gos||io||jabb||comb||world||harps){
                    row->setAttribute("auditionStatus","pending-owner");
                    // Readable names are report metadata; hash-based filenames remain stable.
                }
                auto* refs=row->createNewChildElement("RECORDINGS");for(const auto& k:programRecordings)refs->createNewChildElement("REF")->setAttribute("source",k);
                auto* deps=row->createNewChildElement("DEPENDENCIES");for(const auto& [file,hash]:dependencies){auto* dep=deps->createNewChildElement("FILE");dep->setAttribute("path",file.getRelativePathFrom(in.installation));dep->setAttribute("sha256",hash);}
                ++summary.candidates;
            }catch(const std::exception& e){
                if(publishedCandidate!=File()&&!publishedCandidate.deleteFile())throw std::runtime_error("Could not remove incomplete candidate; review directory is incomplete.");
                row->removeAttribute("preset");row->removeAttribute("presetSha256");
                error=String::fromUTF8(e.what());row->setAttribute("status","blocked");++summary.blocked;
            }
            if(error.isNotEmpty())row->createNewChildElement("ERROR")->addTextElement(error);
            if(details.isNotEmpty())row->createNewChildElement("COMPATIBILITY")->addTextElement(details);
            ++completed;
            // Durable report after each program; unprocessed entries are counted below.
            require(save(),"Could not update NL4 translation report; review directory is incomplete.");
        }
        report.setAttribute("unprocessed",summary.programs-summary.candidates-summary.blocked);
        report.setAttribute("state",cancelled.load()?"cancelled":"review-complete");
        require(save(),"Cannot finalize NL4 report.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
}
}
